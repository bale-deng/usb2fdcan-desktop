// Renders the main window with synthetic frames to a PNG: shot <out.png> [width height]
#include <QApplication>
#include <QSettings>
#include <QTimer>
#include <QComboBox>
#include <QPlainTextEdit>
#include <cstdio>

#include "bustable.h"
#include "framemodel.h"
#include "drawer.h"
#include "mainwindow.h"
#include "motorpage.h"

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("DingLabShot"));
    QApplication::setApplicationName(QStringLiteral("shot"));
    if (argc > 4)
        QSettings().setValue(QStringLiteral("ui/dark"), QString(argv[4]) != QStringLiteral("light"));
    dingcan::MainWindow w;
    if (argc > 3)
        w.resize(QString(argv[2]).toInt(), QString(argv[3]).toInt());
    quint8 data[64];
    for (int i = 0; i < 64; ++i) data[i] = quint8(i * 7);
    for (int i = 0; i < 400; ++i) {
        const bool ext = i % 3 == 0;
        w.model()->addFrame(1 + i % 2, ext ? 0x18FF50E5 : 0x6E0, ext, i % 5 == 0, data, i % 7 == 0 ? 64 : 4 + i % 5);
        if (i == 50) w.model()->addCrcError();
    }
    for (auto *c : w.findChildren<QComboBox *>()) {
        const int i = c->findText(QStringLiteral("64 字节"));
        if (i >= 0) c->setCurrentIndex(i);
    }
    // Synthetic load: CAN1 about 32 %, CAN2 about 88 % (override with env SHOT_LOAD="a,b").
    const QStringList levels = qEnvironmentVariable("SHOT_LOAD", "32,88").split(',');
    QTimer feed;
    QObject::connect(&feed, &QTimer::timeout, [&] {
        for (int ch = 1; ch <= 2; ++ch)
            w.loadMeter(ch).add(w.loadClockNs(), 0.01 * levels.value(ch - 1).toDouble() * 0.01);
    });
    feed.start(10);
    w.show();
    // SHOT_DRAWER=<page index> opens the side panel on that page; -1 or unset leaves it closed.
    const int drawerPage = qEnvironmentVariable("SHOT_DRAWER", "-1").toInt();
    QTimer::singleShot(300, [&] {
        if (drawerPage >= 0) {
            if (auto *d = w.findChild<dingcan::Drawer *>()) {
                d->setCurrentIndex(drawerPage);
                d->setOpen(true);
            }
        }
    });
    QTimer::singleShot(900, [&] {
        w.table()->selectRow(w.model()->rowCount() - 1);
        QTimer::singleShot(400, [&] {
            fprintf(stderr, "win=%dx%d table=%d,%d %dx%d detail=%d,%d %dx%d minH=%d\n", w.width(), w.height(),
                    w.table()->mapTo(&w, QPoint(0,0)).x(), w.table()->mapTo(&w, QPoint(0,0)).y(), w.table()->width(), w.table()->height(),
                    w.findChild<QPlainTextEdit*>()->mapTo(&w, QPoint(0,0)).x(), w.findChild<QPlainTextEdit*>()->mapTo(&w, QPoint(0,0)).y(),
                    w.findChild<QPlainTextEdit*>()->width(), w.findChild<QPlainTextEdit*>()->height(), w.minimumSizeHint().height());
            w.grab().save(QString::fromLocal8Bit(argv[1]));
            app.quit();
        });
    });
    return app.exec();
}
