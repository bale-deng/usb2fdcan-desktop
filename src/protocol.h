#pragma once
#include <QByteArray>
#include <QList>
#include <array>
#include <stdexcept>

#include <QString>

namespace dingcan {

struct Error : std::runtime_error {
    using std::runtime_error::runtime_error;
    QString text() const { return QString::fromUtf8(what()); }
};

inline constexpr std::array<int, 16> kSizes{0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 20, 24, 32, 48, 64};
inline constexpr int kSpeedCount = 5;
inline const char *const kSpeeds[kSpeedCount] = {"500 kbit/s", "1 Mbit/s", "2 Mbit/s", "4 Mbit/s", "5 Mbit/s"};
inline constexpr int kSpeedBps[kSpeedCount] = {500000, 1000000, 2000000, 4000000, 5000000};
inline const char *const kSpeedsShort[kSpeedCount] = {"500k", "1M", "2M", "4M", "5M"};

int sizeIndex(int length);                    // -1 when length is not a legal payload size
QByteArray packet(const QByteArray &body);    // body + CRC byte

// Splits the serial byte stream into CRC-checked packet bodies (header included, CRC removed).
class Decoder {
public:
    QList<QByteArray> feed(const QByteArray &chunk);
    quint64 crcErrors() const { return crcErrors_; }

private:
    QByteArray buffer_;
    quint64 crcErrors_ = 0;
};

}  // namespace dingcan
