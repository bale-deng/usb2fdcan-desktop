#include <QApplication>

#include "mainwindow.h"

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("DingLab"));
    QApplication::setApplicationName(QStringLiteral("USB2FDCAN"));
    dingcan::MainWindow window;
    window.show();
    return app.exec();
}
