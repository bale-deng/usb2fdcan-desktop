#include "port.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QStandardPaths>
#ifndef _WIN32
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace dingcan {
namespace {

#ifndef _WIN32
[[noreturn]] void failErrno(const char *what) {
    throw Error(std::string(what) + ": " + std::strerror(errno));
}
#endif

void putLe32(QByteArray &b, quint32 v) {
    for (int i = 0; i < 4; ++i)
        b.append(static_cast<char>((v >> (8 * i)) & 0xff));
}

}  // namespace

Port::Port(const QString &path, QObject *parent) : QObject(parent) {
#ifdef _WIN32
    serial_ = new QSerialPort(this);
    serial_->setPortName(path);
    if (!serial_->open(QIODevice::ReadWrite)) {
        const QString msg = serial_->errorString();
        const QSerialPort::SerialPortError err = serial_->error();
        throw Error((err == QSerialPort::PermissionError ? "串口已被其他程序占用: " : "无法打开串口: ") +
                    msg.toStdString());
    }
    if (!serial_->setDataBits(QSerialPort::Data8) || !serial_->setParity(QSerialPort::NoParity) ||
        !serial_->setStopBits(QSerialPort::OneStop) || !serial_->setFlowControl(QSerialPort::NoFlowControl) ||
        !serial_->setBaudRate(4000000)) {
        const QString msg = serial_->errorString();
        serial_->close();
        throw Error("无法设置串口参数: " + msg.toStdString());
    }
    serial_->setDataTerminalReady(true);
    const QString device = QFileInfo(path).fileName();
    const QString endpoint = QStringLiteral("dinglab-") + device;
    publisher_.setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(endpoint);
    if (!publisher_.listen(endpoint))
        qWarning() << "DingLab subscription socket:" << publisher_.errorString();
#else
    fd_ = ::open(path.toLocal8Bit().constData(), O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd_ < 0)
        failErrno("无法打开串口");
    termios t{};
    if (::flock(fd_, LOCK_EX | LOCK_NB) < 0 || ::tcgetattr(fd_, &t) < 0) {
        const int saved = errno;
        ::close(fd_);
        fd_ = -1;
        errno = saved;
        failErrno(saved == EWOULDBLOCK ? "串口已被其他程序占用" : "无法配置串口");
    }
    cfmakeraw(&t);
    cfsetispeed(&t, B4000000);
    cfsetospeed(&t, B4000000);
    if (::tcsetattr(fd_, TCSANOW, &t) < 0) {
        const int saved = errno;
        ::close(fd_);
        fd_ = -1;
        errno = saved;
        failErrno("无法设置串口参数");
    }
    // The serial lock also serializes creation of the per-device subscription endpoint.
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    const QString device = QFileInfo(QFileInfo(path).canonicalFilePath()).fileName();
    const QString endpoint = runtime + "/dinglab-" + device + ".sock";
    publisher_.setSocketOptions(QLocalServer::UserAccessOption);
    if (!runtime.isEmpty()) {
        QLocalServer::removeServer(endpoint);
        if (!publisher_.listen(endpoint))
            qWarning() << "DingLab subscription socket:" << publisher_.errorString();
    }
#endif
    connect(&publisher_, &QLocalServer::newConnection, this, [this] {
        while (auto *client = publisher_.nextPendingConnection()) {
            client->setReadBufferSize(1);
            subscribers_.append(client);
            connect(client, &QLocalSocket::disconnected, this, [this, client] {
                subscribers_.removeAll(client);
                client->deleteLater();
            });
        }
    });
#ifdef _WIN32
    connect(serial_, &QSerialPort::readyRead, this, &Port::onReadable);
    connect(serial_, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError err) {
        if (err == QSerialPort::ResourceError) {
            serial_->close();
            emit failed(QStringLiteral("转换器已断开"));
        }
    });
#else
    notifier_ = new QSocketNotifier(fd_, QSocketNotifier::Read, this);
    connect(notifier_, &QSocketNotifier::activated, this, &Port::onReadable);
#endif
}

Port::~Port() {
    publisher_.close();
    for (auto *client : std::as_const(subscribers_))
        client->disconnect(this);
#ifdef _WIN32
    if (serial_) {
        serial_->disconnect(this);
        if (serial_->isOpen())
            serial_->close();
    }
#else
    delete notifier_;
    if (fd_ >= 0)
        ::close(fd_);
#endif
}

// Subscribers consume the adapter wire format, including CRC. Slow readers may reconnect.
void Port::publish(const QByteArray &stream) {
    const auto clients = subscribers_;
    for (auto *client : clients) {
        if (client->bytesToWrite() + stream.size() > 1024 * 1024 || client->write(stream) < 0)
            client->abort();
    }
}

void Port::write(const QByteArray &body) {
    const QByteArray data = packet(body);
#ifdef _WIN32
    const qint64 written = serial_->write(data);
    if (written != data.size())
        throw Error("串口写入失败: " + serial_->errorString().toStdString());
    QElapsedTimer timer;
    timer.start();
    while (serial_->bytesToWrite() > 0) {
        const qint64 left = 250 - timer.elapsed();
        if (left <= 0 || !serial_->waitForBytesWritten(static_cast<int>(left))) {
            if (serial_->error() == QSerialPort::TimeoutError || timer.elapsed() >= 250)
                throw Error("串口写超时");
            throw Error("串口写入失败: " + serial_->errorString().toStdString());
        }
    }
#else
    qsizetype off = 0;
    QElapsedTimer timer;
    timer.start();
    while (off < data.size()) {
        const qint64 left = 250 - timer.elapsed();
        pollfd p{fd_, POLLOUT, 0};
        if (left <= 0 || (::poll(&p, 1, static_cast<int>(left)) <= 0 && errno != EINTR))
            throw Error("串口写超时");
        const ssize_t count = ::write(fd_, data.constData() + off, data.size() - off);
        if (count < 0) {
            if (errno == EAGAIN || errno == EINTR)
                continue;
            failErrno("串口写入失败");
        }
        off += count;
    }
#endif
    if (!subscribers_.isEmpty() && quint8(body[0]) == 0xa8)
        publish(data);
}

void Port::handleChunk(const QByteArray &chunk) {
    const quint64 before = decoder_.crcErrors();
    const QList<QByteArray> bodies = decoder_.feed(chunk);
    if (!subscribers_.isEmpty()) {
        QByteArray stream;
        for (const auto &body : bodies)
            if (quint8(body[0]) == 0xa9)
                stream.append(packet(body));
        if (!stream.isEmpty())
            publish(stream);
    }
    emit received(bodies, static_cast<int>(decoder_.crcErrors() - before));
}

void Port::onReadable() {
#ifdef _WIN32
    const QByteArray chunk = serial_->readAll();
    if (!chunk.isEmpty())
        handleChunk(chunk);
#else
    QByteArray chunk;
    QString error;
    char buf[65536];
    for (;;) {
        const ssize_t n = ::read(fd_, buf, sizeof buf);
        if (n > 0) {
            chunk.append(buf, n);
            if (static_cast<size_t>(n) < sizeof buf)
                break;
        } else if (n == 0) {
            error = QStringLiteral("转换器已断开");
            break;
        } else if (errno == EINTR) {
            continue;
        } else {
            if (errno != EAGAIN)
                error = QStringLiteral("串口读取失败: ") + QString::fromLocal8Bit(std::strerror(errno));
            break;
        }
    }
    if (!chunk.isEmpty())
        handleChunk(chunk);
    if (!error.isEmpty()) {
        notifier_->setEnabled(false);
        emit failed(error);
    }
#endif
}

void Port::send(int channel, quint32 id, bool extended, const QByteArray &data) {
    if ((channel != 1 && channel != 2) || id > (extended ? 0x1fffffffu : 0x7ffu))
        throw Error("通道或 CAN ID 超出范围");
    const int index = sizeIndex(static_cast<int>(data.size()));
    if (index < 0)
        throw Error("无效数据长度，可选 0–8、12、16、20、24、32、48、64 字节");
    QByteArray body;
    body.append(static_cast<char>(0xa8));
    body.append(static_cast<char>(channel));
    putLe32(body, id);
    body.append(static_cast<char>(extended ? 1 : 0));
    body.append(static_cast<char>(index));
    body.append(data);
    write(body);
}

void Port::configure(int channel, int mode, int nominal, int dataRate) {
    if ((channel != 1 && channel != 2) || mode < 0 || mode > 2 || (nominal != 0 && nominal != 1))
        throw Error("通道、模式或仲裁速率无效");
    if (dataRate < 0 || dataRate >= kSpeedCount || (mode != 2 && dataRate != nominal))
        throw Error("无 BRS 时，数据段和仲裁段速率必须相同");
    QByteArray body;
    for (int v : {0xaa, channel, mode, dataRate, nominal})
        body.append(static_cast<char>(v));
    write(body);
}

void Port::readConfig(int channel) {
    if (channel != 1 && channel != 2)
        throw Error("无效通道");
    QByteArray body;
    body.append(static_cast<char>(0xa6));
    body.append(static_cast<char>(channel));
    write(body);
}

}  // namespace dingcan
