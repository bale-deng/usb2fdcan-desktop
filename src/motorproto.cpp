#include "motorproto.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace dingcan::motor {
namespace {

double clampTo(double v, double lo, double hi) { return std::min(std::max(v, lo), hi); }

quint32 toUnsigned(double v, double lo, double hi, int bits) {
    v = clampTo(v, lo, hi);
    return static_cast<quint32>((v - lo) * ((1u << bits) - 1u) / (hi - lo));
}

double toFloat(quint32 raw, double lo, double hi, int bits) {
    return raw * (hi - lo) / ((1u << bits) - 1u) + lo;
}

void putLe16(QByteArray &b, double counts) {
    const quint16 raw = static_cast<quint16>(static_cast<qint16>(clampTo(counts, -32768.0, 32767.0)));
    b.append(static_cast<char>(raw & 0xff));
    b.append(static_cast<char>(raw >> 8));
}

void putFloat(QByteArray &b, float v) {
    char raw[sizeof v];
    std::memcpy(raw, &v, sizeof v);  // protocol is little endian, as is every machine this runs on
    b.append(raw, sizeof v);
}

qint16 readLe16(const QByteArray &b, int at) {
    return static_cast<qint16>(static_cast<quint8>(b[at]) | (static_cast<quint8>(b[at + 1]) << 8));
}

}  // namespace

// ---- DM -----------------------------------------------------------------------------------

// Ranges as listed in the demo's header: P is always 12.5 rad, V and T depend on the motor.
const DmRange kDmModels[] = {
    {"DM4310", 12.5f, 30, 10},   {"DM4310 (48V)", 12.5f, 50, 10}, {"DM4340", 12.5f, 8, 28},
    {"DM4340 (48V)", 12.5f, 10, 28}, {"DM6006", 12.5f, 45, 20},   {"DM8006", 12.5f, 45, 40},
    {"DM8009", 12.5f, 45, 54},   {"DM10010L", 12.5f, 25, 200},    {"DM10010", 12.5f, 20, 200},
    {"DMH3510", 12.5f, 280, 1},  {"DMH6215", 12.5f, 45, 10},      {"DMG6220", 12.5f, 45, 10},
};
const int kDmModelCount = static_cast<int>(sizeof kDmModels / sizeof kDmModels[0]);

quint32 dmControlId(DmMode mode, int canId) {
    const quint32 offset = mode == DmMode::Mit ? 0x000 : mode == DmMode::PosSpeed ? 0x100 : 0x200;
    return offset + static_cast<quint32>(canId);
}

QByteArray dmCommand(quint8 command) {
    QByteArray b(7, static_cast<char>(0xFF));
    b.append(static_cast<char>(command));
    return b;
}

QByteArray dmMit(float p, float v, float kp, float kd, float t, const DmRange &r) {
    const quint32 pr = toUnsigned(p, -r.p, r.p, 16);
    const quint32 vr = toUnsigned(v, -r.v, r.v, 12);
    const quint32 kpr = toUnsigned(kp, 0, kDmKpMax, 12);
    const quint32 kdr = toUnsigned(kd, 0, kDmKdMax, 12);
    const quint32 tr = toUnsigned(t, -r.t, r.t, 12);
    const quint8 d[8] = {
        static_cast<quint8>(pr >> 8), static_cast<quint8>(pr & 0xff),
        static_cast<quint8>(vr >> 4), static_cast<quint8>(((vr & 0xf) << 4) | (kpr >> 8)),
        static_cast<quint8>(kpr & 0xff), static_cast<quint8>(kdr >> 4),
        static_cast<quint8>(((kdr & 0xf) << 4) | (tr >> 8)), static_cast<quint8>(tr & 0xff)};
    return QByteArray(reinterpret_cast<const char *>(d), 8);
}

QByteArray dmPosSpeed(float position, float speed) {
    QByteArray b;
    putFloat(b, position);
    putFloat(b, speed);
    return b;
}

QByteArray dmSpeed(float speed) {
    QByteArray b;
    putFloat(b, speed);
    return b;
}

bool dmDecode(const QByteArray &data, const DmRange &r, DmFeedback &out) {
    if (data.size() < 8)
        return false;
    const auto *d = reinterpret_cast<const quint8 *>(data.constData());
    out.canId = d[0] & 0x0f;
    out.state = d[0] >> 4;
    out.position = static_cast<float>(toFloat((d[1] << 8) | d[2], -r.p, r.p, 16));
    out.speed = static_cast<float>(toFloat((d[3] << 4) | (d[4] >> 4), -r.v, r.v, 12));
    out.torque = static_cast<float>(toFloat(((d[4] & 0xf) << 8) | d[5], -r.t, r.t, 12));
    out.mosTemp = d[6];
    out.rotorTemp = d[7];
    return true;
}

const char *dmStateName(int state) {
    switch (state) {
    case 0: return "失能";
    case 1: return "使能";
    case 8: return "超压";
    case 9: return "欠压";
    case 0xA: return "过流";
    case 0xB: return "MOS 过温";
    case 0xC: return "线圈过温";
    case 0xD: return "通信丢失";
    case 0xE: return "过载";
    default: return "未知";
    }
}

const DmRegInfo kDmRegs[] = {
    {0x00, "UV_Value", "欠压保护值 (V)", true},
    {0x01, "KT_Value", "扭矩系数 (N·m/A)", true},
    {0x02, "OT_Value", "过温保护值 (℃)", true},
    {0x03, "OC_Value", "过流保护值 (A)", true},
    {0x04, "ACC", "加速度 (rad/s²)", true},
    {0x05, "DEC", "减速度 (rad/s²)", true},
    {0x06, "MAX_SPD", "最大速度 (rad/s)", true},
    {0x07, "MST_ID", "反馈 Master ID", false},
    {0x08, "ESC_ID", "接收 CAN ID", false},
    {0x09, "TIMEOUT", "超时报警时间 (ms)", false},
    {0x0A, "CTRL_MODE", "控制模式 (1:MIT 2:位置速度 3:速度)", false},
    {0x15, "PMAX", "位置映射上限 (rad)", true},
    {0x16, "VMAX", "速度映射上限 (rad/s)", true},
    {0x17, "TMAX", "力矩映射上限 (N·m)", true},
    {0x18, "I_BW", "电流环带宽 (Hz)", true},
    {0x19, "KP_ASR", "速度环 Kp", true},
    {0x1A, "KI_ASR", "速度环 Ki", true},
    {0x1B, "KP_APR", "位置环 Kp", true},
    {0x1C, "KI_APR", "位置环 Ki", true},
    {0x23, "CAN_BR", "CAN 波特率代码", false},
};
const int kDmRegCount = static_cast<int>(sizeof kDmRegs / sizeof kDmRegs[0]);

namespace {

QByteArray dmParamFrame(int canId, quint8 op, quint8 rid, quint32 raw) {
    QByteArray b(8, '\0');
    b[0] = static_cast<char>(canId & 0xff);
    b[1] = static_cast<char>((canId >> 8) & 0xff);
    b[2] = static_cast<char>(op);
    b[3] = static_cast<char>(rid);
    for (int i = 0; i < 4; ++i)
        b[4 + i] = static_cast<char>((raw >> (8 * i)) & 0xff);
    return b;
}

}  // namespace

QByteArray dmParamRead(int canId, quint8 rid) { return dmParamFrame(canId, kDmParamRead, rid, 0); }

QByteArray dmParamWriteFloat(int canId, quint8 rid, float value) {
    quint32 raw = 0;
    std::memcpy(&raw, &value, sizeof raw);
    return dmParamFrame(canId, kDmParamWrite, rid, raw);
}

QByteArray dmParamWriteU32(int canId, quint8 rid, quint32 value) { return dmParamFrame(canId, kDmParamWrite, rid, value); }

QByteArray dmParamSave(int canId) { return dmParamFrame(canId, kDmParamSave, 0x01, 0); }

bool dmDecodeParamReply(const QByteArray &data, DmParamReply &out) {
    if (data.size() < 8)
        return false;
    const auto *d = reinterpret_cast<const quint8 *>(data.constData());
    const quint8 op = d[2];
    if (op != kDmParamRead && op != kDmParamWrite && op != kDmParamSave)
        return false;
    out.canId = d[0] | (d[1] << 8);
    out.op = op;
    out.rid = d[3];
    out.rawU32 = static_cast<quint32>(d[4]) | (static_cast<quint32>(d[5]) << 8) |
                 (static_cast<quint32>(d[6]) << 16) | (static_cast<quint32>(d[7]) << 24);
    std::memcpy(&out.rawFloat, &out.rawU32, sizeof out.rawFloat);
    return true;
}

// ---- DJI ----------------------------------------------------------------------------------

int djiLimit(DjiType type) {
    switch (type) {
    case DjiType::M3508: return 16384;
    case DjiType::M2006: return 10000;
    case DjiType::Gm6020Voltage: return 25000;
    case DjiType::Gm6020Current: return 16384;
    }
    return 0;
}

int djiMaxId(DjiType type) { return (type == DjiType::M3508 || type == DjiType::M2006) ? 8 : 7; }

quint32 djiFeedbackId(DjiType type, int id) {
    const bool gm = type == DjiType::Gm6020Voltage || type == DjiType::Gm6020Current;
    return (gm ? 0x204u : 0x200u) + static_cast<quint32>(id);
}

// Frames: 0 = 0x200, 1 = 0x1FF, 2 = 0x2FF, 3 = 0x1FE, 4 = 0x2FE.
int djiGroup(DjiType type, int id) {
    if (id < 1 || id > djiMaxId(type))
        return -1;
    switch (type) {
    case DjiType::M3508:
    case DjiType::M2006: return id <= 4 ? 0 : 1;
    case DjiType::Gm6020Voltage: return id <= 4 ? 1 : 2;
    case DjiType::Gm6020Current: return id <= 4 ? 3 : 4;
    }
    return -1;
}

int djiSlot(int id) { return (id - 1) & 3; }

quint32 djiGroupId(int group) {
    static const quint32 ids[kDjiGroups] = {0x200, 0x1FF, 0x2FF, 0x1FE, 0x2FE};
    return ids[group];
}

// C620 maps +-16384 to +-20 A, C610 +-10000 to +-10 A, GM6020 current +-16384 to +-3 A.
// The GM6020 voltage command has no current scale.
double djiAmps(DjiType type, double raw) {
    switch (type) {
    case DjiType::M3508: return raw * 20.0 / 16384.0;
    case DjiType::M2006: return raw * 10.0 / 10000.0;
    case DjiType::Gm6020Current: return raw * 3.0 / 16384.0;
    case DjiType::Gm6020Voltage: return raw;
    }
    return raw;
}

QByteArray djiFrame(const qint16 values[4]) {
    QByteArray b;
    for (int i = 0; i < 4; ++i) {
        const quint16 raw = static_cast<quint16>(values[i]);
        b.append(static_cast<char>(raw >> 8));
        b.append(static_cast<char>(raw & 0xff));
    }
    return b;
}

bool djiDecode(const QByteArray &data, DjiFeedback &out) {
    if (data.size() < 7)
        return false;
    const auto *d = reinterpret_cast<const quint8 *>(data.constData());
    out.encoder = (d[0] << 8) | d[1];
    out.rpm = static_cast<qint16>((d[2] << 8) | d[3]);
    out.current = static_cast<qint16>((d[4] << 8) | d[5]);
    out.temperature = d[6];
    return out.encoder < 8192;
}

// ---- HT -----------------------------------------------------------------------------------

quint32 htCommandId(int id) { return 0x18000u | static_cast<quint32>(id); }
quint32 htMitId(int id) { return 0x58000u | static_cast<quint32>(id); }
quint32 htFeedbackId(int id) { return 0x10000u | (static_cast<quint32>(id) << 8); }

QByteArray htSimple(quint8 mode) {
    QByteArray b;
    b.append(static_cast<char>(mode));
    b.append(static_cast<char>(kHtQuery));
    return b;
}

QByteArray htTorqueFrame(float torque) {
    QByteArray b = htSimple(kHtTorque);
    putLe16(b, torque * 100.0);
    return b;
}

QByteArray htPosSpeedFrame(float turns, float turnsPerSecond, float torqueLimit) {
    QByteArray b = htSimple(kHtPosSpeed);
    putLe16(b, turns * 10000.0);
    putLe16(b, turnsPerSecond * 4000.0);
    putLe16(b, torqueLimit * 100.0);
    return b;
}

QByteArray htMitFrame(float turns, float turnsPerSecond, float kp, float kd, float torque) {
    const quint32 p = toUnsigned(turns, -3.2768, 3.2767, 16);
    const quint32 v = toUnsigned(turnsPerSecond, -10, 10, 12);
    const quint32 t = toUnsigned(torque, -100, 100, 12);
    const quint32 kpr = toUnsigned(kp, -800, 800, 12);
    const quint32 kdr = toUnsigned(kd, -200, 200, 12);
    const quint8 d[8] = {
        static_cast<quint8>(p & 0xff), static_cast<quint8>(p >> 8),
        static_cast<quint8>(v & 0xff), static_cast<quint8>((v >> 8) | ((t & 0x0f) << 4)),
        static_cast<quint8>(t >> 4), static_cast<quint8>(kpr & 0xff),
        static_cast<quint8>((kpr >> 8) | ((kdr & 0x0f) << 4)), static_cast<quint8>(kdr >> 4)};
    return QByteArray(reinterpret_cast<const char *>(d), 8);
}

bool htDecode(const QByteArray &data, HtFeedback &out) {
    if (data.size() != 8 || static_cast<quint8>(data[0]) != kHtQuery)
        return false;
    out.fault = static_cast<quint8>(data[1]);
    out.turns = readLe16(data, 2) / 10000.0f;
    out.turnsPerSecond = readLe16(data, 4) / 4000.0f;
    out.torque = readLe16(data, 6) / 100.0f;
    return true;
}

}  // namespace dingcan::motor
