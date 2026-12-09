#pragma once
#include <QTimer>
#include <array>
#include <memory>
#include <vector>

#include "motorpage.h"
#include "motorproto.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;
class QVBoxLayout;

namespace dingcan {

class WaveformView;

// 大疆 (DJI) debug page: M3508, M2006 and GM6020. A control frame carries four motors, so the page
// always sends whole frames: the command of every motor in a group goes out together. Motors that
// are not enabled are sent as 0.
class DjiPage : public MotorPage {
    Q_OBJECT
public:
    explicit DjiPage(BusLink *link, QWidget *parent = nullptr);
    QString title() const override { return QStringLiteral("大疆"); }
    void onFrame(int channel, quint32 id, bool extended, const QByteArray &data, double time) override;
    void onConnectionChanged(bool connected) override;
    void stopAll() override;

private:
    struct Motor {
        QWidget *card = nullptr;
        QComboBox *channel, *type;
        QSpinBox *id, *command;
        QSlider *slider;
        QPushButton *enable;
        QLabel *angle, *speed, *current, *temp, *amps, *warn;
        int series = 0, slot = 0;
        bool enabled = false;
        // feedback
        bool seen = false;
        double lastRx = 0;
        int lastEncoder = 0, rounds = 0;
        bool haveEncoder = false;
        double zeroOffset = 0;  // total angle at the moment 清零 was pressed, in degrees
        double totalDeg = 0;
    };

    void addMotor();
    void removeMotor(Motor *m);
    void typeChanged(Motor &m);
    void setEnabled(Motor &m, bool on);
    void enableAll();
    void sendGroups();
    void tick();
    void zeroTurns(Motor &m);
    bool conflict(const Motor &m, QString *why) const;
    Motor *find(int channel, quint32 feedbackId);
    motor::DjiType typeOf(const Motor &m) const;
    void report(const QString &text, bool error = false) { emit status(text, error); }

    QVBoxLayout *list_;
    QPushButton *sendToggle_, *enableAllButton_;
    QSpinBox *period_;
    QComboBox *window_;
    WaveformView *wave_;
    std::vector<std::unique_ptr<Motor>> motors_;
    QTimer timer_;
    int nextSlot_ = 0;
};

}  // namespace dingcan
