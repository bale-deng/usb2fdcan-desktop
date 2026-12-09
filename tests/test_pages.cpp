// MainWindow <-> pty with the three motor pages: checks the frames their buttons put on the wire and
// that feedback frames reach their readouts.
#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <pty.h>
#include <termios.h>
#include <unistd.h>

#include "djipage.h"
#include "dmpage.h"
#include "drawer.h"
#include "htpage.h"
#include "mainwindow.h"
#include "motorproto.h"
#include "protocol.h"

using namespace dingcan;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

static int master;

struct Sent { int channel; quint32 id; bool ext; QByteArray data; };

static void pump() {
    for (int i = 0; i < 6; ++i) { QApplication::processEvents(); usleep(8000); }
}

// Reads every frame the window wrote since the last call (wire format: a8 ch id32 ext dlc data crc).
static QList<Sent> drain() {
    pump();
    QByteArray raw;
    char buf[4096];
    for (;;) {
        const ssize_t n = ::read(master, buf, sizeof buf);
        if (n <= 0) break;
        raw.append(buf, n);
    }
    QList<Sent> out;
    int i = 0;
    while (i + 9 <= raw.size() && static_cast<quint8>(raw[i]) == 0xa8) {
        const int len = kSizes[static_cast<quint8>(raw[i + 7])];
        if (i + 9 + len > raw.size()) break;  // 8 header bytes, the payload, one CRC byte
        Sent s;
        s.channel = raw[i + 1];
        s.id = static_cast<quint8>(raw[i + 2]) | (static_cast<quint8>(raw[i + 3]) << 8) |
               (static_cast<quint8>(raw[i + 4]) << 16) | (static_cast<quint32>(static_cast<quint8>(raw[i + 5])) << 24);
        s.ext = raw[i + 6] != 0;
        s.data = raw.mid(i + 8, len);
        CHECK(packet(raw.mid(i, 8 + len)) == raw.mid(i, 9 + len));  // the CRC is right
        out << s;
        i += 9 + len;
    }
    return out;
}

static void feed(int channel, quint32 id, bool ext, const QByteArray &data) {
    QByteArray body;
    body.append(char(0xa9)); body.append(char(channel));
    for (int i = 0; i < 4; ++i) body.append(char((id >> (8 * i)) & 0xff));
    body.append(char(ext)); body.append(char(sizeIndex(data.size())));
    body.append(data);
    const QByteArray wire = packet(body);
    CHECK(::write(master, wire.constData(), wire.size()) == wire.size());
    pump();
}

template <class T> static T *child(QWidget *w) { auto *p = w->findChild<T *>(); CHECK(p); return p; }

static QPushButton *button(QWidget *w, const QString &text) {
    for (auto *b : w->findChildren<QPushButton *>())
        if (b->text() == text) return b;
    std::fprintf(stderr, "no button %s\n", qPrintable(text));
    std::exit(1);
}

static QSpinBox *spinWithMax(QWidget *w, int max) {
    for (auto *s : w->findChildren<QSpinBox *>())
        if (s->maximum() == max) return s;
    std::fprintf(stderr, "no spin box with max %d\n", max);
    std::exit(1);
}

static bool hasText(QWidget *w, const QString &part) {
    for (auto *l : w->findChildren<QLabel *>())
        if (l->text().contains(part)) return true;
    return false;
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("DingLabTest"));
    QApplication::setApplicationName(QStringLiteral("test_pages"));
    int slave;
    char name[256];
    CHECK(openpty(&master, &slave, name, nullptr, nullptr) == 0);
    {
        termios t{};
        tcgetattr(master, &t);
        cfmakeraw(&t);
        tcsetattr(master, TCSANOW, &t);
        const int fl = fcntl(master, F_GETFL);
        fcntl(master, F_SETFL, fl | O_NONBLOCK);
    }
    MainWindow w;
    w.show();
    child<QComboBox>(&w)->setCurrentText(QString::fromLocal8Bit(name));
    button(&w, QStringLiteral("连接串口"))->click();
    pump();
    (void)drain();

    auto *dm = child<DmPage>(&w);
    auto *dji = child<DjiPage>(&w);
    auto *ht = child<HtPage>(&w);

    // ---- 达妙: enable and disable are 7 x FF + command on the control id.
    button(dm, QStringLiteral("使能"))->click();
    QList<Sent> sent = drain();
    CHECK(sent.size() == 1 && sent[0].channel == 1 && sent[0].id == 0x001 && !sent[0].ext);
    CHECK(sent[0].data == QByteArray::fromHex("FFFFFFFFFFFFFFFC"));
    button(dm, QStringLiteral("失能"))->click();
    sent = drain();
    CHECK(sent.size() == 1 && sent[0].data == QByteArray::fromHex("FFFFFFFFFFFFFFFD"));
    button(dm, QStringLiteral("设零点"))->click();
    sent = drain();
    CHECK(sent.size() == 1 && sent[0].data == QByteArray::fromHex("FFFFFFFFFFFFFFFE"));
    // Feedback on master id 0x11: state 1, motor id 1, p/v/t at the middle, MOS 0x28 = 40, rotor 0x23 = 35.
    feed(1, 0x11, false, QByteArray::fromHex("11" "8000" "800" "800" "28" "23"));
    CHECK(hasText(dm, QStringLiteral("使能")));
    CHECK(hasText(dm, QStringLiteral("40")) && hasText(dm, QStringLiteral("35")));

    // ---- 大疆: set the command first, then enable. The frame carries the command in slot 0.
    spinWithMax(dji, 16384)->setValue(1000);
    (void)drain();
    button(dji, QStringLiteral("使能输出"))->click();
    sent = drain();
    CHECK(sent.size() == 1 && sent[0].channel == 1 && sent[0].id == 0x200 && !sent[0].ext);
    CHECK(sent[0].data == QByteArray::fromHex("03E8000000000000"));
    button(dji, QStringLiteral("停止输出"))->click();
    sent = drain();
    CHECK(sent.size() == 1 && sent[0].id == 0x200 && sent[0].data == QByteArray(8, '\0'));
    // Feedback for id 1 (0x201): encoder 4096, 100 rpm, current -100, 40 C.
    feed(1, 0x201, false, QByteArray::fromHex("1000" "0064" "FF9C" "28" "00"));
    CHECK(hasText(dji, QStringLiteral("100 rpm")));
    CHECK(hasText(dji, QStringLiteral("180.0")));  // 4096 of 8192 counts is 180 degrees
    CHECK(hasText(dji, QStringLiteral("40")));

    // ---- 高擎: extended frames. Torque 0 first; stop and brake have no payload beyond the mode byte.
    button(ht, QStringLiteral("发送一次"))->click();
    sent = drain();
    CHECK(sent.size() == 1 && sent[0].ext && sent[0].id == 0x18001);
    CHECK(sent[0].data == QByteArray::fromHex("1B0E0000"));
    button(ht, QStringLiteral("自由停转"))->click();
    sent = drain();
    CHECK(sent.size() == 1 && sent[0].ext && sent[0].id == 0x18001 && sent[0].data == QByteArray::fromHex("010E"));
    button(ht, QStringLiteral("刹车"))->click();
    sent = drain();
    CHECK(sent.size() == 1 && sent[0].data == QByteArray::fromHex("180E"));
    button(ht, QStringLiteral("查询状态"))->click();
    sent = drain();
    CHECK(sent.size() == 1 && sent[0].data == QByteArray::fromHex("000E"));
    // Feedback at 0x10100: 0.25 turn, 0.5 turn/s, 1 N.m.
    feed(1, 0x10100, true, QByteArray::fromHex("0E00C409D0076400"));
    CHECK(hasText(ht, QStringLiteral("0.2500")) && hasText(ht, QStringLiteral("0.500")));

    // ---- Multi-motor auto-increment IDs & shared Master ID feedback routing ----
    button(dm, QStringLiteral("＋ 添加电机"))->click();
    pump();
    auto dmSpins = dm->findChildren<QSpinBox *>();
    QList<int> dmCanIds, dmMasterIds;
    for (auto *s : dmSpins) {
        if (s->maximum() == 255)
            dmCanIds << s->value();
        else if (s->maximum() == 0x7ff)
            dmMasterIds << s->value();
    }
    CHECK(dmCanIds == QList<int>({1, 2}));
    CHECK(dmMasterIds == QList<int>({0x11, 0x12}));
    // Put both DM motors on Master ID 0x00 and ensure feedback for ID 2 reaches motor 2.
    for (auto *s : dmSpins) {
        if (s->maximum() == 0x7ff)
            s->setValue(0);
    }
    feed(1, 0x00, false, QByteArray::fromHex("12" "8000" "800" "800" "2A" "27"));
    CHECK(hasText(dm, QStringLiteral("42")) && hasText(dm, QStringLiteral("39")));

    button(ht, QStringLiteral("＋ 添加电机"))->click();
    pump();
    QList<int> htIds;
    for (auto *s : ht->findChildren<QSpinBox *>())
        if (s->maximum() == 126)
            htIds << s->value();
    CHECK(htIds == QList<int>({1, 2}));

    // ---- Drawer docking & undocking ----
    auto *drawer = child<Drawer>(&w);
    CHECK(!drawer->docked());
    button(drawer, QStringLiteral("固定"))->click();
    pump();
    CHECK(drawer->docked());
    button(drawer, QStringLiteral("浮动"))->click();
    pump();
    CHECK(!drawer->docked());

    // ---- Disconnect: the pages stop and nothing is left running.
    button(&w, QStringLiteral("断开串口"))->click();
    pump();
    std::puts("pages ok");
    return 0;
}
