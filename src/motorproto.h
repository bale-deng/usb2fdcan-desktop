#pragma once
#include <QByteArray>
#include <QtGlobal>

// Wire formats of the three motor families. Pure functions, no I/O.
//   DM  (达妙):  src: USB2FDCAN-Demo-DM and ECR-PR cdd/motor/dm_motor
//   DJI (大疆):  src: ECR-PR cdd/motor/dji_motor (C620 / C610 / GM6020 manuals)
//   HT  (高擎):  src: ECR-PR cdd/motor/ht_motor. Its own comments say it may not be correct.
namespace dingcan::motor {

// ---- DM -----------------------------------------------------------------------------------
struct DmRange {
    const char *name;
    float p, v, t;  // mapping ranges +-p rad, +-v rad/s, +-t N.m; must equal what the motor is set to
};
extern const DmRange kDmModels[];
extern const int kDmModelCount;
inline constexpr float kDmKpMax = 500.0f, kDmKdMax = 5.0f;

enum class DmMode { Mit, PosSpeed, Speed };
enum : quint8 { kDmEnable = 0xFC, kDmDisable = 0xFD, kDmZero = 0xFE, kDmClearError = 0xFB };

quint32 dmControlId(DmMode mode, int canId);  // MIT: id, position-speed: 0x100+id, speed: 0x200+id
QByteArray dmCommand(quint8 command);         // seven 0xFF bytes and the command
QByteArray dmMit(float p, float v, float kp, float kd, float t, const DmRange &range);
QByteArray dmPosSpeed(float position, float speed);  // two little-endian floats
QByteArray dmSpeed(float speed);                     // one little-endian float, 4 bytes

struct DmFeedback {
    int canId = 0, state = 0;
    float position = 0, speed = 0, torque = 0;
    int mosTemp = 0, rotorTemp = 0;
};
bool dmDecode(const QByteArray &data, const DmRange &range, DmFeedback &out);
const char *dmStateName(int state);  // 0 disabled, 1 enabled, the rest are fault codes

// DAMIAO 0x7FF parameter read / write / save protocol.
inline constexpr quint32 kDmParamId = 0x7FF;
inline constexpr quint8 kDmParamRead = 0x33, kDmParamWrite = 0x55, kDmParamSave = 0xAA;

struct DmRegInfo {
    quint8 rid;
    const char *name;
    const char *desc;
    bool isFloat;
};
extern const DmRegInfo kDmRegs[];
extern const int kDmRegCount;

QByteArray dmParamRead(int canId, quint8 rid);
QByteArray dmParamWriteFloat(int canId, quint8 rid, float value);
QByteArray dmParamWriteU32(int canId, quint8 rid, quint32 value);
QByteArray dmParamSave(int canId);

struct DmParamReply {
    int canId = 0;
    quint8 op = 0;
    quint8 rid = 0;
    quint32 rawU32 = 0;
    float rawFloat = 0;
};
bool dmDecodeParamReply(const QByteArray &data, DmParamReply &out);

// ---- DJI ----------------------------------------------------------------------------------
enum class DjiType { M3508, M2006, Gm6020Voltage, Gm6020Current };

int djiLimit(DjiType type);              // raw command limit
int djiMaxId(DjiType type);              // 8 for M3508/M2006, 7 for GM6020
quint32 djiFeedbackId(DjiType type, int id);
int djiGroup(DjiType type, int id);      // which of the five control frames carries this motor, -1 if invalid
int djiSlot(int id);                     // position inside that frame, 0..3
quint32 djiGroupId(int group);           // 0x200, 0x1FF, 0x2FF, 0x1FE, 0x2FE
constexpr int kDjiGroups = 5;
double djiAmps(DjiType type, double raw);  // command or feedback current in amperes

QByteArray djiFrame(const qint16 values[4]);  // four big-endian int16
struct DjiFeedback {
    int encoder = 0;  // 0..8191
    int rpm = 0, current = 0, temperature = 0;
};
bool djiDecode(const QByteArray &data, DjiFeedback &out);

// ---- HT -----------------------------------------------------------------------------------
// All frames are extended frames. Units here are the protocol's own: turns, turns/s, N.m.
enum : quint8 { kHtQuery = 0x0E, kHtStop = 0x01, kHtBrake = 0x18, kHtTorque = 0x1B, kHtPosSpeed = 0x1F };
quint32 htCommandId(int id);   // 0x18000 | id
quint32 htMitId(int id);       // 0x58000 | id
quint32 htFeedbackId(int id);  // 0x10000 | id << 8

QByteArray htSimple(quint8 mode);  // {mode, 0x0E}: 0 query only, kHtStop, kHtBrake
QByteArray htTorqueFrame(float torque);
QByteArray htPosSpeedFrame(float turns, float turnsPerSecond, float torqueLimit);
QByteArray htMitFrame(float turns, float turnsPerSecond, float kp, float kd, float torque);

struct HtFeedback {
    int fault = 0;
    float turns = 0, turnsPerSecond = 0, torque = 0;
};
bool htDecode(const QByteArray &data, HtFeedback &out);

}  // namespace dingcan::motor
