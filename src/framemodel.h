#pragma once
#include <QAbstractTableModel>
#include <QElapsedTimer>
#include <memory>

namespace dingcan {

enum FrameFlag : quint8 { FlagExtended = 1, FlagTx = 2, FlagCrcError = 4, FlagFirst = 8 };

struct Record {
    quint64 timeNs;
    quint32 id;
    quint32 deltaUs;
    quint8 channel;
    quint8 flags;
    quint8 length;
    quint8 pad;
    quint8 data[64];
};

// Ring buffer of bus frames, addressed by absolute sequence number. New frames are stored at once
// but only shown to views on flush(), so a busy bus produces a bounded number of view updates.
class FrameModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { Seq, Time, Delta, Channel, Direction, Id, Dlc, Data, ColumnCount };

    explicit FrameModel(quint64 capacity, QObject *parent = nullptr);

    void start();  // zero the time base
    void addFrame(int channel, quint32 id, bool extended, bool tx, const quint8 *data, int length);
    void addCrcError();
    void flush();
    void clear();
    void setPaused(bool paused) { paused_ = paused; }
    bool paused() const { return paused_; }
    quint64 capacity() const { return capacity_; }
    quint64 stored() const { return total_ < capacity_ ? total_ : capacity_; }
    const Record *recordAt(int row) const;

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : static_cast<int>(shown_); }
    int columnCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : ColumnCount; }
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

    static QString dataText(const Record &r);

private:
    Record &slot(quint64 seq) { return ring_[seq % capacity_]; }
    void push(const Record &r);

    quint64 capacity_;
    std::unique_ptr<Record[]> ring_;
    quint64 total_ = 0;  // frames ever stored since the last clear
    quint64 first_ = 0;  // sequence number of row 0
    quint64 shown_ = 0;  // rows visible to views
    quint64 lastNs_ = 0;
    bool paused_ = false;
    QElapsedTimer clock_;
};

}  // namespace dingcan
