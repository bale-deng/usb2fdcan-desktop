#include "framemodel.h"

#include <QBrush>
#include <QGuiApplication>
#include <QPalette>
#include <algorithm>
#include <cstring>

#include "protocol.h"

namespace dingcan {

FrameModel::FrameModel(quint64 capacity, QObject *parent)
    : QAbstractTableModel(parent), capacity_(capacity), ring_(new Record[capacity]) {
    clock_.start();
}

void FrameModel::start() {
    clock_.restart();
    lastNs_ = 0;
}

void FrameModel::push(const Record &r) {
    Record &dst = slot(total_);
    dst = r;
    dst.timeNs = static_cast<quint64>(clock_.nsecsElapsed());
    if (total_ == 0) {
        dst.flags |= FlagFirst;
        dst.deltaUs = 0;
    } else {
        dst.deltaUs = static_cast<quint32>(std::min<quint64>((dst.timeNs - lastNs_) / 1000, 0xffffffffu));
    }
    lastNs_ = dst.timeNs;
    ++total_;
}

void FrameModel::addFrame(int channel, quint32 id, bool extended, bool tx, const quint8 *data, int length) {
    Record r{};
    r.id = id;
    r.channel = static_cast<quint8>(channel);
    r.flags = static_cast<quint8>((extended ? FlagExtended : 0) | (tx ? FlagTx : 0));
    r.length = static_cast<quint8>(length);
    std::memcpy(r.data, data, static_cast<size_t>(length));
    push(r);
}

void FrameModel::addCrcError() {
    Record r{};
    r.flags = FlagCrcError;
    push(r);
}

void FrameModel::flush() {
    const quint64 oldest = total_ > capacity_ ? total_ - capacity_ : 0;
    if (first_ < oldest) {
        const quint64 drop = std::min(oldest - first_, shown_);
        if (drop > 0) {
            beginRemoveRows({}, 0, static_cast<int>(drop) - 1);
            first_ += drop;
            shown_ -= drop;
            endRemoveRows();
        }
        if (shown_ == 0)
            first_ = oldest;
    }
    if (!paused_ && total_ > first_ + shown_) {
        const quint64 n = total_ - first_ - shown_;
        beginInsertRows({}, static_cast<int>(shown_), static_cast<int>(shown_ + n) - 1);
        shown_ += n;
        endInsertRows();
    }
}

void FrameModel::clear() {
    beginResetModel();
    total_ = first_ = shown_ = 0;
    lastNs_ = 0;
    endResetModel();
}

const Record *FrameModel::recordAt(int row) const {
    if (row < 0 || static_cast<quint64>(row) >= shown_)
        return nullptr;
    const quint64 seq = first_ + static_cast<quint64>(row);
    if (total_ > capacity_ && seq < total_ - capacity_)
        return nullptr;  // already overwritten, waiting for the next flush
    return &ring_[seq % capacity_];
}

QString FrameModel::dataText(const Record &r) {
    if (r.flags & FlagCrcError)
        return QStringLiteral("CRC 错误：丢弃一段数据");
    static const char digits[] = "0123456789ABCDEF";
    QString s;
    s.reserve(r.length * 3 + 4);
    for (int i = 0; i < r.length; ++i) {
        if (i)
            s += (i % 8 == 0) ? QStringLiteral("  ") : QStringLiteral(" ");
        s += QLatin1Char(digits[r.data[i] >> 4]);
        s += QLatin1Char(digits[r.data[i] & 15]);
    }
    return s;
}

QVariant FrameModel::data(const QModelIndex &index, int role) const {
    const Record *r = recordAt(index.row());
    if (!r)
        return {};
    const bool crc = r->flags & FlagCrcError;
    const bool tx = r->flags & FlagTx;
    const int col = index.column();
    switch (role) {
    case Qt::DisplayRole:
        switch (col) {
        case Seq: return QString::number(first_ + static_cast<quint64>(index.row()) + 1);
        case Time: return QString::asprintf("%.6f", static_cast<double>(r->timeNs) / 1e9);
        case Delta:
            return (r->flags & FlagFirst) ? QStringLiteral("—") : QString::asprintf("%.3f", r->deltaUs / 1000.0);
        case Channel: return crc ? QStringLiteral("—") : QStringLiteral("CAN%1").arg(r->channel);
        case Direction: return crc ? QStringLiteral("—") : (tx ? QStringLiteral("↑ TX") : QStringLiteral("↓ RX"));
        case Id:
            if (crc) return QStringLiteral("—");
            return (r->flags & FlagExtended) ? QString::asprintf("0x%08X", r->id) : QString::asprintf("0x%03X", r->id);
        case Dlc: return crc ? QStringLiteral("—") : QString::number(r->length);
        case Data: return dataText(*r);
        }
        break;
    case Qt::TextAlignmentRole:
        return static_cast<int>(Qt::AlignCenter);
    case Qt::ForegroundRole: {
        const QPalette pal = QGuiApplication::palette();
        if (crc)
            return QBrush(QColor(0xd6, 0x45, 0x45));
        if (tx) {
            QColor c = pal.color(QPalette::Text);
            const QColor base = pal.color(QPalette::Base);
            return QBrush(QColor((c.red() * 6 + base.red() * 4) / 10, (c.green() * 6 + base.green() * 4) / 10,
                                 (c.blue() * 6 + base.blue() * 4) / 10));
        }
        return {};
    }
    case Qt::UserRole:
        return crc ? 0 : r->channel;
    }
    return {};
}

QVariant FrameModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    static const char *const names[] = {"#", "时间 (s)", "Δ (ms)", "通道", "方向", "ID", "DLC", "数据"};
    return section >= 0 && section < ColumnCount ? QString::fromUtf8(names[section]) : QVariant();
}

}  // namespace dingcan
