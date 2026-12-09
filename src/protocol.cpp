#include "protocol.h"

namespace dingcan {
namespace {

std::array<quint8, 256> makeTable() {
    std::array<quint8, 256> table{};
    for (unsigned i = 0; i < 256; ++i) {
        unsigned x = i;
        for (int k = 0; k < 8; ++k)
            x = (x >> 1) ^ ((x & 1) ? 0x8c : 0);
        table[i] = static_cast<quint8>(x);
    }
    return table;
}

const std::array<quint8, 256> kTable = makeTable();

quint8 crc(const quint8 *p, qsizetype n) {
    quint8 c = 255;
    for (qsizetype i = 0; i < n; ++i)
        c = kTable[c ^ p[i]];
    return c;
}

}  // namespace

int sizeIndex(int length) {
    for (size_t i = 0; i < kSizes.size(); ++i)
        if (kSizes[i] == length)
            return static_cast<int>(i);
    return -1;
}

QByteArray packet(const QByteArray &body) {
    QByteArray out = body;
    out.append(static_cast<char>(crc(reinterpret_cast<const quint8 *>(body.constData()), body.size())));
    return out;
}

QList<QByteArray> Decoder::feed(const QByteArray &chunk) {
    buffer_.append(chunk);
    const auto *b = reinterpret_cast<const quint8 *>(buffer_.constData());
    const qsizetype n = buffer_.size();
    qsizetype off = 0;
    QList<QByteArray> out;
    while (off < n) {
        const quint8 tag = b[off];
        qsizetype size;
        if (tag == 0xa9) {
            if (n - off < 8)
                break;
            const quint8 dlc = b[off + 7];
            if (dlc >= kSizes.size() || b[off + 6] > 1 || (b[off + 1] != 1 && b[off + 1] != 2)) {
                ++off;
                continue;
            }
            size = 9 + kSizes[dlc];
        } else if (tag == 0xab || tag == 0xa5 || tag == 0xa7) {
            size = tag == 0xa7 ? 5 : 4;
        } else {
            ++off;
            continue;
        }
        if (n - off < size)
            break;
        if (crc(b + off, size - 1) != b[off + size - 1]) {
            ++crcErrors_;
            ++off;
            continue;
        }
        out.append(QByteArray(reinterpret_cast<const char *>(b + off), size - 1));
        off += size;
    }
    buffer_.remove(0, off);
    return out;
}

}  // namespace dingcan
