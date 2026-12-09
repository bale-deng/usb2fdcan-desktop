#include "busload.h"

#include <algorithm>

#include "protocol.h"

namespace dingcan {
namespace {

constexpr int kMaxBits = 700;  // longest frame: extended CAN FD with 64 bytes, ~560 bits before stuffing

struct Bits {
    std::array<quint8, kMaxBits> v;
    int n = 0;
    void pushBit(unsigned bit) { v[static_cast<size_t>(n++)] = static_cast<quint8>(bit & 1); }
    void pushBits(quint32 value, int width) {
        for (int i = width - 1; i >= 0; --i)
            pushBit((value >> i) & 1);
    }
};

// Counts the stuff bits a transmitter inserts after every run of five equal bits. A stuff bit
// starts the next run. Bits before `split` are counted as nominal rate, the rest as data rate.
void countStuff(const Bits &b, int split, int &nominalStuff, int &dataStuff) {
    int last = -1, run = 0;
    for (int i = 0; i < b.n; ++i) {
        const int bit = b.v[static_cast<size_t>(i)];
        if (bit == last) {
            ++run;
        } else {
            last = bit;
            run = 1;
        }
        if (run == 5) {
            (i < split ? nominalStuff : dataStuff)++;
            last = bit ^ 1;
            run = 1;
        }
    }
}

}  // namespace

quint16 crc15(const quint8 *bits, int count) {
    quint16 crc = 0;
    for (int i = 0; i < count; ++i) {
        const bool next = ((bits[i] & 1) ^ ((crc >> 14) & 1)) != 0;
        crc = static_cast<quint16>((crc << 1) & 0x7fff);
        if (next)
            crc ^= 0x4599;
    }
    return crc;
}

BitCount frameBits(FrameFormat format, quint32 id, bool extended, const quint8 *data, int length) {
    const int code = sizeIndex(length);
    if (code < 0)
        return {};
    if (format == FrameFormat::Classic && length > 8)
        format = FrameFormat::Fd;
    const bool fd = format != FrameFormat::Classic;
    const bool brs = format == FrameFormat::FdBrs;

    Bits b;
    b.pushBit(0);  // SOF
    if (!extended) {
        b.pushBits(id & 0x7ff, 11);
        if (fd) {
            b.pushBit(0);  // RRS
            b.pushBit(0);  // IDE
            b.pushBit(1);  // FDF
            b.pushBit(0);  // reserved
        } else {
            b.pushBit(0);  // RTR
            b.pushBit(0);  // IDE
            b.pushBit(0);  // r0
        }
    } else {
        b.pushBits((id >> 18) & 0x7ff, 11);
        b.pushBit(1);  // SRR
        b.pushBit(1);  // IDE
        b.pushBits(id & 0x3ffff, 18);
        if (fd) {
            b.pushBit(0);  // RRS
            b.pushBit(1);  // FDF
            b.pushBit(0);  // reserved
        } else {
            b.pushBit(0);  // RTR
            b.pushBit(0);  // r1
            b.pushBit(0);  // r0
        }
    }
    int split = kMaxBits;  // first bit sent at the data rate
    if (fd) {
        b.pushBit(brs ? 1 : 0);  // BRS
        if (brs)
            split = b.n;
        b.pushBit(0);  // ESI
        b.pushBits(static_cast<quint32>(code), 4);
    } else {
        b.pushBits(static_cast<quint32>(length), 4);
    }
    for (int i = 0; i < length; ++i)
        b.pushBits(data[i], 8);

    if (!fd) {
        b.pushBits(crc15(b.v.data(), b.n), 15);
        int nominalStuff = 0, dataStuff = 0;
        countStuff(b, kMaxBits, nominalStuff, dataStuff);
        // CRC delimiter, ACK slot, ACK delimiter, EOF (7) and interframe space (3).
        return {b.n + nominalStuff + 13, 0};
    }

    int nominalStuff = 0, dataStuff = 0;
    countStuff(b, split, nominalStuff, dataStuff);
    // Stuff count (4) and CRC (17 or 21) carry fixed stuff bits: one before them and one after
    // every fourth bit.
    const int field = 4 + (length <= 16 ? 17 : 21);
    const int crcField = field + 1 + field / 4;
    // ACK slot, ACK delimiter, EOF (7) and interframe space (3) are always nominal rate.
    const int tail = 12;
    if (!brs)
        return {b.n + nominalStuff + dataStuff + crcField + 1 + tail, 0};
    return {split + nominalStuff + tail, (b.n - split) + dataStuff + crcField + 1};
}

double frameSeconds(FrameFormat format, int nominalBps, int dataBps, quint32 id, bool extended,
                    const quint8 *data, int length) {
    const BitCount bits = frameBits(format, id, extended, data, length);
    double seconds = static_cast<double>(bits.nominal) / nominalBps;
    if (bits.data > 0)
        seconds += static_cast<double>(bits.data) / dataBps;
    return seconds;
}

void LoadMeter::reset() { buckets_ = {}; }

void LoadMeter::add(quint64 nowNs, double busSeconds) {
    const quint64 index = nowNs / kBucketNs;
    Bucket &b = buckets_[index % kBuckets];
    if (b.index != index)
        b = Bucket{index, 0, 0};
    b.seconds += busSeconds;
    ++b.frames;
}

double LoadMeter::windowSeconds(quint64 nowNs) const {
    const quint64 cur = nowNs / kBucketNs;
    const quint64 covered = cur >= kBuckets - 1 ? (kBuckets - 1) * kBucketNs + nowNs % kBucketNs : nowNs;
    return static_cast<double>(std::max(covered, kBucketNs)) / 1e9;
}

double LoadMeter::load(quint64 nowNs) const {
    const quint64 cur = nowNs / kBucketNs;
    double busy = 0;
    for (const Bucket &b : buckets_)
        if (b.index <= cur && cur - b.index < kBuckets)
            busy += b.seconds;
    return busy / windowSeconds(nowNs);
}

double LoadMeter::framesPerSecond(quint64 nowNs) const {
    const quint64 cur = nowNs / kBucketNs;
    quint64 frames = 0;
    for (const Bucket &b : buckets_)
        if (b.index <= cur && cur - b.index < kBuckets)
            frames += b.frames;
    return static_cast<double>(frames) / windowSeconds(nowNs);
}

}  // namespace dingcan
