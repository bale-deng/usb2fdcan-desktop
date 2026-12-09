#pragma once
#include <QObject>
#include <QLocalServer>
#include <QLocalSocket>
#ifdef _WIN32
#include <QSerialPort>
#else
#include <QSocketNotifier>
#endif

#include "protocol.h"

namespace dingcan {

// One serial connection to the converter. Throws Error from the constructor and the send functions.
class Port : public QObject {
    Q_OBJECT
public:
    explicit Port(const QString &path, QObject *parent = nullptr);
    ~Port() override;

    void send(int channel, quint32 id, bool extended, const QByteArray &data);
    void configure(int channel, int mode, int nominal, int dataRate);
    void readConfig(int channel);
    quint64 crcErrors() const { return decoder_.crcErrors(); }

signals:
    void received(const QList<QByteArray> &bodies, int newCrcErrors);
    void failed(const QString &reason);

private:
    void write(const QByteArray &body);
    void onReadable();
    void handleChunk(const QByteArray &chunk);
    void publish(const QByteArray &stream);
    QLocalServer publisher_;
    QList<QLocalSocket *> subscribers_;

#ifdef _WIN32
    QSerialPort *serial_ = nullptr;
#else
    int fd_ = -1;
    QSocketNotifier *notifier_ = nullptr;
#endif
    Decoder decoder_;
};

}  // namespace dingcan
