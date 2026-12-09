#include <cstdio>
#include <cstdlib>

#include "protocol.h"

using namespace dingcan;

#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

static QByteArray frame(int len, quint32 id, int ch) {
    QByteArray b;
    b.append(char(0xa9)); b.append(char(ch));
    for (int i = 0; i < 4; ++i) b.append(char((id >> (8 * i)) & 0xff));
    b.append(char(1)); b.append(char(sizeIndex(len)));
    for (int i = 0; i < len; ++i) b.append(char(i));
    return b;
}

int main() {
    // Every legal size, split at every byte boundary.
    for (int n : kSizes) {
        const QByteArray body = frame(n, 0x1abcde0, 1);
        const QByteArray wire = packet(body);
        for (int split = 0; split <= wire.size(); ++split) {
            Decoder d;
            QList<QByteArray> out = d.feed(wire.left(split));
            out += d.feed(wire.mid(split));
            CHECK(out.size() == 1 && out[0] == body && d.crcErrors() == 0);
        }
    }
    // Corrupted frame is counted and the decoder resynchronises on the next one.
    Decoder d;
    QByteArray bad = packet(frame(8, 0x123, 2));
    bad[10] = char(bad[10] ^ 0x55);
    const QByteArray good = packet(frame(4, 0x456, 1));
    const QList<QByteArray> out = d.feed(bad + good);
    CHECK(d.crcErrors() >= 1);
    CHECK(!out.isEmpty() && out.last() == frame(4, 0x456, 1));
    CHECK(sizeIndex(9) < 0 && sizeIndex(64) == 15);
    std::puts("protocol ok");
}
