#include <cstdio>
#include <cstdlib>

#include "motorproto.h"

using namespace dingcan::motor;

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

static QByteArray hex(const char *s) { return QByteArray::fromHex(s); }

int main() {
    // DM: command frames and ids.
    CHECK(dmCommand(kDmEnable) == hex("FFFFFFFFFFFFFFFC"));
    CHECK(dmCommand(kDmDisable) == hex("FFFFFFFFFFFFFFFD"));
    CHECK(dmCommand(kDmZero) == hex("FFFFFFFFFFFFFFFE"));
    CHECK(dmControlId(DmMode::Mit, 3) == 0x003 && dmControlId(DmMode::PosSpeed, 3) == 0x103 &&
          dmControlId(DmMode::Speed, 3) == 0x203);

    // DM MIT: all zeros sits at the middle of every range (p 0x8000, v/t 0x800, kp/kd 0).
    const DmRange r = kDmModels[7];  // DM10010L: 12.5 / 25 / 200
    CHECK(dmMit(0, 0, 0, 0, 0, r) == hex("7FFF7FF0000007FF") || dmMit(0, 0, 0, 0, 0, r) == hex("7FFF7FF0000007FF"));
    // Round trip through the feedback decoder: a feedback frame carries p, v, t in the same layout.
    {
        const QByteArray ctl = dmMit(3.5f, -7.25f, 0, 0, 40.0f, r);
        // Build a feedback frame from the same raw words: state 1, id 2, then p, v, t, temps.
        QByteArray fb;
        fb.append(char(0x12));
        fb.append(ctl.mid(0, 2));
        const quint8 v = ctl[2], vk = ctl[3];
        const quint8 t = ctl[7], tk = ctl[6];
        fb.append(char(v));
        fb.append(char((vk & 0xf0) | (tk & 0x0f)));
        fb.append(char(t));
        fb.append(char(40));
        fb.append(char(35));
        DmFeedback out;
        CHECK(dmDecode(fb, r, out));
        CHECK(out.state == 1 && out.canId == 2 && out.mosTemp == 40 && out.rotorTemp == 35);
        CHECK(std::abs(out.position - 3.5f) < 12.5f * 2 / 65535 * 2);
        CHECK(std::abs(out.speed - (-7.25f)) < 25.0f * 2 / 4095 * 2);
        CHECK(std::abs(out.torque - 40.0f) < 200.0f * 2 / 4095 * 2);
    }
    // Out of range values clamp instead of wrapping.
    CHECK(dmMit(100, 0, 0, 0, 0, r).left(2) == hex("FFFF"));
    CHECK(dmMit(-100, 0, 0, 0, 0, r).left(2) == hex("0000"));
    CHECK(dmSpeed(1.0f) == hex("0000803F") && dmSpeed(1.0f).size() == 4);
    CHECK(dmPosSpeed(1.0f, 2.0f) == hex("0000803F00000040"));

    // DM 0x7FF parameter protocol encode & decode.
    CHECK(dmParamRead(1, 0x15) == hex("0100331500000000"));
    CHECK(dmParamWriteFloat(2, 0x15, 12.5f) == hex("0200551500004841"));
    CHECK(dmParamWriteU32(1, 0x07, 0x12) == hex("0100550712000000"));
    CHECK(dmParamSave(3) == hex("0300AA0100000000"));
    {
        DmParamReply rep;
        CHECK(dmDecodeParamReply(hex("0200331500004841"), rep));
        CHECK(rep.canId == 2 && rep.op == kDmParamRead && rep.rid == 0x15 && std::abs(rep.rawFloat - 12.5f) < 1e-6f);
        CHECK(dmDecodeParamReply(hex("0100550712000000"), rep));
        CHECK(rep.canId == 1 && rep.op == kDmParamWrite && rep.rid == 0x07 && rep.rawU32 == 0x12);
        CHECK(!dmDecodeParamReply(hex("0100111500000000"), rep));
    }

    // DJI: frame ids, slots, groups.
    CHECK(djiGroup(DjiType::M3508, 1) == 0 && djiGroup(DjiType::M3508, 4) == 0 && djiGroup(DjiType::M3508, 5) == 1);
    CHECK(djiGroup(DjiType::M2006, 8) == 1 && djiGroup(DjiType::M2006, 9) == -1);
    CHECK(djiGroup(DjiType::Gm6020Voltage, 1) == 1 && djiGroup(DjiType::Gm6020Voltage, 5) == 2);
    CHECK(djiGroup(DjiType::Gm6020Current, 1) == 3 && djiGroup(DjiType::Gm6020Current, 7) == 4);
    CHECK(djiGroup(DjiType::Gm6020Voltage, 8) == -1);
    CHECK(djiGroupId(0) == 0x200 && djiGroupId(1) == 0x1FF && djiGroupId(2) == 0x2FF && djiGroupId(3) == 0x1FE &&
          djiGroupId(4) == 0x2FE);
    CHECK(djiSlot(1) == 0 && djiSlot(4) == 3 && djiSlot(5) == 0 && djiSlot(8) == 3);
    CHECK(djiFeedbackId(DjiType::M3508, 1) == 0x201 && djiFeedbackId(DjiType::M3508, 8) == 0x208);
    CHECK(djiFeedbackId(DjiType::Gm6020Voltage, 1) == 0x205 && djiFeedbackId(DjiType::Gm6020Current, 7) == 0x20B);
    // M3508 id 5..8 and GM6020 id 1..4 share feedback ids, which is why the page refuses to mix them.
    CHECK(djiFeedbackId(DjiType::M3508, 5) == djiFeedbackId(DjiType::Gm6020Voltage, 1));
    {
        const qint16 v[4] = {1000, -1000, 0, 16384};
        CHECK(djiFrame(v) == hex("03E8FC1800004000"));
        DjiFeedback fb;
        CHECK(djiDecode(hex("1FFF0064FF9C2800"), fb));
        CHECK(fb.encoder == 0x1FFF && fb.rpm == 100 && fb.current == -100 && fb.temperature == 0x28);
        CHECK(!djiDecode(hex("2000000000000000"), fb));  // encoder is 13 bits
        CHECK(!djiDecode(hex("1FFF"), fb));
    }
    CHECK(djiLimit(DjiType::M3508) == 16384 && djiLimit(DjiType::M2006) == 10000 && djiLimit(DjiType::Gm6020Voltage) == 25000);
    CHECK(std::abs(djiAmps(DjiType::M3508, 16384) - 20.0) < 1e-9 && std::abs(djiAmps(DjiType::M2006, 10000) - 10.0) < 1e-9);

    // HT: ids and the frames the ECR-PR comments give as examples.
    CHECK(htCommandId(1) == 0x18001 && htMitId(1) == 0x58001 && htFeedbackId(1) == 0x10100);
    CHECK(htTorqueFrame(-0.5f) == hex("1B0ECEFF"));            // "1B 0E CE FF  target torque -0.50"
    CHECK(htPosSpeedFrame(0.25f, 0.5f, 1.0f) == hex("1F0EC409D0076400"));  // "1F 0E C4 09 D0 07 64 00"
    CHECK(htSimple(kHtStop) == hex("010E") && htSimple(0) == hex("000E") && htSimple(kHtBrake) == hex("180E"));
    CHECK(htMitFrame(0, 0, 0, 0, 0).size() == 8);
    {
        HtFeedback fb;
        CHECK(htDecode(hex("0E00" "C409" "D007" "6400"), fb));
        CHECK(fb.fault == 0 && std::abs(fb.turns - 0.25f) < 1e-6 && std::abs(fb.turnsPerSecond - 0.5f) < 1e-6 &&
              std::abs(fb.torque - 1.0f) < 1e-6);
        CHECK(!htDecode(hex("0F00C409D0076400"), fb));  // not a state reply
        CHECK(!htDecode(hex("0E00C409"), fb));
    }
    std::puts("motor ok");
}
