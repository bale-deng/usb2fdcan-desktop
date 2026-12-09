#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

#include "busload.h"
#include "protocol.h"

using namespace dingcan;

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

// Independent reference: builds the stuffed bit string explicitly instead of counting.
static int stuffedLength(const std::vector<int> &bits) {
    std::vector<int> out;
    int run = 0, last = -1;
    for (int bit : bits) {
        out.push_back(bit);
        if (bit == last) ++run; else { last = bit; run = 1; }
        if (run == 5) { out.push_back(bit ^ 1); last = bit ^ 1; run = 1; }
    }
    return static_cast<int>(out.size());
}

static void put(std::vector<int> &v, unsigned value, int width) {
    for (int i = width - 1; i >= 0; --i) v.push_back((value >> i) & 1);
}

int main() {
    // CRC property: appending the CRC to its message gives remainder zero.
    std::mt19937 rng(7);
    for (int round = 0; round < 200; ++round) {
        std::vector<quint8> bits(20 + rng() % 90);
        for (auto &b : bits) b = rng() & 1;
        const quint16 crc = crc15(bits.data(), static_cast<int>(bits.size()));
        for (int i = 14; i >= 0; --i) bits.push_back((crc >> i) & 1);
        CHECK(crc15(bits.data(), static_cast<int>(bits.size())) == 0);
    }

    // Hand-worked case: ID 0, no data. SOF..CRC is 34 dominant bits, which takes 6 stuff bits,
    // plus 13 trailing bits.
    {
        const BitCount c = frameBits(FrameFormat::Classic, 0, false, nullptr, 0);
        CHECK(c.nominal == 34 + 6 + 13 && c.data == 0);
    }

    // Classic frames against the reference stuffing, standard and extended.
    for (int round = 0; round < 500; ++round) {
        const bool ext = rng() & 1;
        const int length = rng() % 9;
        const quint32 id = rng() & (ext ? 0x1fffffffu : 0x7ffu);
        quint8 data[8];
        for (auto &d : data) d = rng();
        std::vector<int> bits{0};
        if (!ext) { put(bits, id, 11); put(bits, 0, 3); }
        else { put(bits, id >> 18, 11); put(bits, 3, 2); put(bits, id & 0x3ffff, 18); put(bits, 0, 3); }
        put(bits, length, 4);
        for (int i = 0; i < length; ++i) put(bits, data[i], 8);
        std::vector<quint8> raw(bits.begin(), bits.end());
        put(bits, crc15(raw.data(), static_cast<int>(raw.size())), 15);
        CHECK(frameBits(FrameFormat::Classic, id, ext, data, length).nominal == stuffedLength(bits) + 13);
        const int plain = (ext ? 67 : 47) + 8 * length;
        const int region = (ext ? 54 : 34) + 8 * length;
        const int bitsOnWire = frameBits(FrameFormat::Classic, id, ext, data, length).nominal;
        CHECK(bitsOnWire >= plain && bitsOnWire <= plain + (region - 1) / 4);
    }

    // CAN FD: without BRS everything is nominal, with BRS the payload moves to the data rate.
    quint8 payload[64];
    for (int i = 0; i < 64; ++i) payload[i] = static_cast<quint8>(i * 37);
    for (int n : kSizes) {
        const BitCount plain = frameBits(FrameFormat::Fd, 0x123, false, payload, n);
        const BitCount fast = frameBits(FrameFormat::FdBrs, 0x123, false, payload, n);
        CHECK(plain.data == 0 && fast.data > 0);
        // The BRS bit differs (0 vs 1), which can change the stuff bit count by a bit or two.
        CHECK(std::abs(plain.nominal - (fast.nominal + fast.data)) <= 2);
        CHECK(fast.data >= 8 * n);
    }
    // Faster data phase shortens the frame, never lengthens it.
    CHECK(frameSeconds(FrameFormat::FdBrs, 1000000, 5000000, 0x123, false, payload, 64) <
          frameSeconds(FrameFormat::FdBrs, 1000000, 1000000, 0x123, false, payload, 64));
    // A classic frame is rated at the nominal rate only.
    CHECK(frameSeconds(FrameFormat::Classic, 500000, 500000, 0x123, false, payload, 8) <
          frameSeconds(FrameFormat::Classic, 250000, 250000, 0x123, false, payload, 8));

    // Load meter: a 0.5 ms frame every millisecond keeps the bus 50 % busy. The window is the 9
    // complete 5 ms buckets before `now`, so 45 ms and 45 frames.
    {
        LoadMeter m;
        for (quint64 ms = 0; ms < 200; ++ms)
            m.add(ms * 1000000, 0.0005);
        CHECK(std::abs(m.load(200000000) - 0.5) < 1e-9);
        CHECK(std::abs(m.framesPerSecond(200000000) - 1000) < 1e-9);
        CHECK(m.load(5000000000) == 0);  // old frames fall out of the window
        m.reset();
        CHECK(m.load(0) == 0);
    }
    // Early in a session the window is the time elapsed so far, not a full 50 ms.
    {
        LoadMeter m;
        for (quint64 ms = 0; ms < 20; ++ms)
            m.add(ms * 1000000, 0.0005);
        CHECK(std::abs(m.load(20000000) - 0.5) < 1e-9);
    }
    std::puts("busload ok");
}
