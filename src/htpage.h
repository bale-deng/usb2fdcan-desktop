#pragma once
#include <QTimer>
#include <memory>
#include <vector>

#include "motorpage.h"
#include "motorproto.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QVBoxLayout;

namespace dingcan {

class WaveformView;

// 高擎 (HT) debug page for the 3532 and 4438: position, speed and temperature display plus torque,
// position-speed and MIT control, multi-motor bus support, and per-motor config dialog.
class HtPage : public MotorPage {
    Q_OBJECT
public:
    explicit HtPage(BusLink *link, QWidget *parent = nullptr);
    QString title() const override { return QStringLiteral("高擎"); }
    void onFrame(int channel, quint32 id, bool extended, const QByteArray &data, double time) override;
    void onConnectionChanged(bool connected) override;
    void stopAll() override;

private:
    struct Motor {
        QWidget *card = nullptr;
        QComboBox *channel, *model, *mode;
        QSpinBox *id;
        QCheckBox *pollIdle;
        QStackedWidget *modes;
        QDoubleSpinBox *torque, *turns, *speed, *limit, *mitTurns, *mitSpeed, *kp, *kd, *mitTorque;
        QLabel *state, *warn, *readout;
        QPushButton *run;
        double maxTorque = 5.0, maxSpeed = 5.0, maxTurns = 3.2767, maxKp = 800.0, maxKd = 200.0;
        bool useCustomIds = false;
        quint32 customCmdId = 0, customMitId = 0, customFbId = 0;
        int series = 0, slot = 0;
        bool running = false, seen = false;
        double lastRx = 0;
        motor::HtFeedback fb;
    };

    void addMotor();
    void removeMotor(Motor *m);
    void openConfig(Motor &m);
    void applyLimits(Motor &m);
    void refreshConflicts();
    void startAll();
    void sendSimple(Motor &m, quint8 mode, const QString &what);
    void sendControl(Motor &m);
    void setRunning(Motor &m, bool on);
    void tick();
    bool send(Motor &m, quint32 id, const QByteArray &data);
    quint32 cmdId(const Motor &m) const;
    quint32 mitId(const Motor &m) const;
    quint32 fbId(const Motor &m) const;
    Motor *find(int channel, quint32 id);
    void report(const QString &text, bool error = false) { emit status(text, error); }

    QVBoxLayout *list_;
    QPushButton *sendToggle_, *startAllButton_;
    QSpinBox *period_;
    QComboBox *window_;
    WaveformView *wave_;
    std::vector<std::unique_ptr<Motor>> motors_;
    QTimer timer_;
    int nextSlot_ = 0;
};

}  // namespace dingcan
