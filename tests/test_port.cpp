// End-to-end: MainWindow <-> pty. Feeds RX frames in split chunks and checks TX bytes on the wire.
#include <QApplication>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QFileInfo>
#include <QPushButton>
#include <QLineEdit>
#include <QComboBox>
#include <cstdio>
#include <cstdlib>
#include <pty.h>
#include <unistd.h>

#include "framemodel.h"
#include "mainwindow.h"
#include "protocol.h"

using namespace dingcan;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("DingLabTest"));
    QApplication::setApplicationName(QStringLiteral("test_port"));
    int master, slave;
    char name[256];
    CHECK(openpty(&master, &slave, name, nullptr, nullptr) == 0);
    MainWindow w;
    w.show();
    auto *portBox = w.findChild<QComboBox *>();
    portBox->setCurrentText(QString::fromLocal8Bit(name));
    const auto buttons = w.findChildren<QPushButton *>();
    QPushButton *connectButton = nullptr, *sendButton = nullptr;
    for (auto *b : buttons) {
        if (!connectButton && b->text() == QStringLiteral("连接串口")) connectButton = b;
        if (b->text() == QStringLiteral("发送数据") &&
            (!sendButton || b->mapTo(&w, QPoint(0, 0)).x() < sendButton->mapTo(&w, QPoint(0, 0)).x()))
            sendButton = b;  // CAN1 is the left-hand card
    }
    CHECK(connectButton && sendButton);
    connectButton->click();
    CHECK(connectButton->text() == QStringLiteral("断开串口"));

    const QString endpoint = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)
        + "/dinglab-" + QFileInfo(QString::fromLocal8Bit(name)).fileName() + ".sock";
    QLocalSocket subscribers[2];
    for (auto &subscriber : subscribers) {
        subscriber.connectToServer(endpoint);
        CHECK(subscriber.waitForConnected(1000));
    }
    QApplication::processEvents();
    QByteArray expectedStream;
    for (int seq = 0; seq < 1000; ++seq) {
        QByteArray body;
        body.append(char(0xa9)); body.append(char(2));
        for (int i = 0; i < 4; ++i) body.append(char((0x1abcde1u >> (8 * i)) & 0xff));
        body.append(char(1)); body.append(char(15));
        for (int i = 0; i < 4; ++i) body.append(char((seq >> (8 * i)) & 0xff));
        for (int i = 0; i < 60; ++i) body.append(char(i % 4 == 0 ? 0x0d : i % 4 == 1 ? 0xa9 : i % 4 == 2 ? 0xff : 0));
        const QByteArray wire = packet(body);
        expectedStream.append(wire);
        CHECK(::write(master, wire.constData(), 3) == 3);
        QApplication::processEvents();
        CHECK(::write(master, wire.constData() + 3, wire.size() - 3) == wire.size() - 3);
        QApplication::processEvents();
    }
    for (int i = 0; i < 50; ++i) { QApplication::processEvents(); usleep(20000); }
    CHECK(w.model()->rowCount() == 1000);
    const Record *last = w.model()->recordAt(999);
    CHECK(last && last->id == 0x1abcde1 && last->length == 64 && last->data[0] == 0xe7 && last->data[1] == 0x03);

    // TX: default form is CAN1, id 6E0, data 0D A9 00 FF.
    sendButton->click();
    QApplication::processEvents();
    unsigned char buf[64];
    usleep(50000);
    const ssize_t n = ::read(master, buf, sizeof buf);
    const QByteArray expect = packet(QByteArray::fromHex("a801e0060000000" "40d" "a900ff"));
    CHECK(n == expect.size());
    CHECK(QByteArray(reinterpret_cast<char *>(buf), int(n)) == expect);
    for (int i = 0; i < 10; ++i) { QApplication::processEvents(); usleep(20000); }
    CHECK(w.model()->rowCount() == 1001);
    for (auto &subscriber : subscribers)
        CHECK(subscriber.readAll() == expectedStream + expect);
    for (int col = 0; col < FrameModel::ColumnCount; ++col)
        CHECK(w.model()->index(0, col).data(Qt::TextAlignmentRole).toInt() == Qt::AlignCenter);
    std::puts("port ok");
    return 0;
}
