#pragma once
#include <QtGlobal>
#include <array>

namespace dingcan {

enum class FrameFormat { Classic, Fd, FdBrs };

// Bits a frame occupies on the wire. `data` is only non-zero with bit rate switching and counts
// the bits sent at the data bit rate; everything else is sent at the nominal bit rate.
struct BitCount {
    int nominal = 0;
    int data = 0;
};

// Includes stuff bits (computed from the actual identifier and payload), CRC, ACK, EOF and the
// interframe space. The CAN FD figure follows the ISO 11898-1 field layout with the
// BRS and CRC-delimiter bits counted at the nominal and data rate respectively.
BitCount frameBits(FrameFormat format, quint32 id, bool extended, const quint8 *data, int length);

// CAN CRC-15 over `count` bits, one bit per byte, most significant first.
quint16 crc15(const quint8 *bits, int count);

// Time the frame keeps the bus busy.
double frameSeconds(FrameFormat format, int nominalBps, int dataBps, quint32 id, bool extended,
                    const quint8 *data, int length);

// Busy time over a sliding window of about 50 ms, kept in 5 ms buckets.
class LoadMeter {
public:
    static constexpr quint64 kBucketNs = 5000000;
    static constexpr int kBuckets = 10;

    void reset();
    void add(quint64 nowNs, double busSeconds);
    double load(quint64 nowNs) const;            // busy fraction, 1.0 = fully occupied
    double framesPerSecond(quint64 nowNs) const;

private:
    struct Bucket {
        quint64 index = ~quint64(0);
        double seconds = 0;
        quint32 frames = 0;
    };
    double windowSeconds(quint64 nowNs) const;

    std::array<Bucket, kBuckets> buckets_{};
};

}  // namespace dingcan
