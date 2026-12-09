#pragma once
#include <QElapsedTimer>
#include <QMainWindow>
#include <QMargins>
#include <QTimer>
#include <array>
#include <memory>
#include <vector>

#include "busload.h"
#include "motorpage.h"
#include "port.h"

class QBoxLayout;
class QEvent;
class QGridLayout;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QSplitter;
class QToolButton;
class QWidget;

namespace dingcan {

class BusTable;
class LoadBar;
class FrameModel;

class Drawer;

class MainWindow : public QMainWindow, private BusLink {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    FrameModel *model() const { return model_; }
    BusTable *table() const { return table_; }
    LoadMeter &loadMeter(int channel) { return loads_[static_cast<size_t>(channel - 1)]; }
    quint64 loadClockNs() const { return static_cast<quint64>(loadClock_.nsecsElapsed()); }

protected:
    void resizeEvent(QResizeEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct ChannelUi {
        int number = 0;
        QComboBox *mode, *nominal, *rate;
        QWidget *configBody;
        QLabel *summary;
        QPushButton *read, *apply;
        bool applied = false;
        // Send panel.
        QLineEdit *id;
        QComboBox *format, *dlc;
        QSpinBox *interval;
        QPushButton *send, *periodic;
        QWidget *gridHost;
        QGridLayout *grid;
        std::vector<QLineEdit *> cells;
        int cols = 0;
        int cellWidth = 0;
        QTimer *timer;
    };

    QWidget *buildHeader();
    QWidget *buildConnection();
    QWidget *buildConfig();
    QWidget *buildBus();
    QWidget *buildDetail();
    void setDark(bool dark);
    void fitDetail();
    void setupDrawer();
    void setDrawerDocked(bool docked);
    // BusLink: the motor pages send and receive through this window's connection.
    bool connected() const override { return port_ != nullptr; }
    bool sendFrame(int channel, quint32 id, bool extended, const QByteArray &data, QString *error) override;
    double nowSeconds() const override { return static_cast<double>(loadClock_.nsecsElapsed()) / 1e9; }
    int channelMode(int channel) const override;
    void recordFrame(int channel, quint32 id, bool extended, bool tx, const quint8 *data, int length);
    void updateLoad();
    void unifyHeights();

    void refreshPorts();
    void togglePort();
    void connectPort();
    void disconnectPort(const QString &message);
    void onReceived(const QList<QByteArray> &bodies, int crcErrors);
    void onFailed(const QString &reason);
    void applyConfig(ChannelUi &ui);
    void readConfig(ChannelUi &ui);
    void syncRate(ChannelUi &ui);
    void updateSummary(ChannelUi &ui);
    bool parseSend(ChannelUi &ui, quint32 &id, bool &extended, QByteArray &data);
    void validateSend(ChannelUi &ui);
    bool sendOnce(ChannelUi &ui);
    void togglePeriodic(ChannelUi &ui);
    void stopPeriodic(ChannelUi &ui);
    void stopAllPeriodic();
    void limitDlc(ChannelUi &ui);
    void showCells(ChannelUi &ui);
    void layoutCells(ChannelUi &ui);
    void focusCell(ChannelUi &ui, int index);
    void onCellEdited(ChannelUi &ui, int index);
    void flush();
    void updateDetail();
    void updateStats();
    void setMessage(const QString &text, bool error = false);
    void setConnected(bool connected);
    void zoom(int direction);
    void layoutForWidth();
    void scrollToLatest();

    FrameModel *model_;
    BusTable *table_ = nullptr;
    std::unique_ptr<Port> port_;
    QTimer flushTimer_, queryTimer_;

    QComboBox *portBox_;
    QPushButton *connectButton_;
    QLabel *statePill_;
    QPushButton *themeButton_;
    std::array<ChannelUi, 2> ch_;
    QSplitter *vertSplit_ = nullptr, *configSplit_ = nullptr, *mainSplit_ = nullptr;
    QToolButton *configToggle_;
    QPushButton *pauseButton_, *latestButton_;
    QPlainTextEdit *detail_;
    QLabel *counts_, *message_;

    int pendingQuery_ = 0;
    quint64 rx_ = 0, tx_ = 0, crc_ = 0;
    bool follow_ = true;
    bool configStacked_ = false;
    bool dark_ = true;
    int ctrlH_ = 0;
    Drawer *drawer_ = nullptr;
    std::vector<MotorPage *> motorPages_;
    std::array<LoadMeter, 2> loads_;
    QElapsedTimer loadClock_;
    std::array<LoadBar *, 2> loadBar_{};
    std::array<QLabel *, 2> loadText_{};
    QScrollArea *scroll_ = nullptr;
    QMargins baseRootMargins_;
};

}  // namespace dingcan
