#pragma once
#include <QTimer>
#include <functional>
#include <memory>
#include <vector>

#include "motorpage.h"
#include "motorproto.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QVBoxLayout;

namespace dingcan {

class WaveformView;

// 达妙 (DAMIAO) debug page: any number of motors on either channel, each with its own control
// mode, per-motor active checkbox, online 0x7FF parameter config dialog, live feedback and chart.
class DmPage : public MotorPage {
    Q_OBJECT
public:
    explicit DmPage(BusLink *link, QWidget *parent = nullptr);
    QString title() const override { return QStringLiteral("达妙"); }
    void onFrame(int channel, quint32 id, bool extended, const QByteArray &data, double time) override;
    void onConnectionChanged(bool connected) override;
    void stopAll() override;

private:
    struct Motor {
        QWidget *card = nullptr;
        QComboBox *channel, *model, *mode;
        QSpinBox *canId, *masterId;
        QCheckBox *active;
        QDoubleSpinBox *p, *v, *kp, *kd, *t;
        QWidget *mitFields, *velFields;
        QLabel *state, *warn, *readout;
        QPushButton *enable, *disable;
        motor::DmRange customRange{"自定义", 12.5f, 25.0f, 200.0f};
        int series = 0;
        int slot = 0;
        bool enabled = false;
        motor::DmFeedback fb;
        bool seen = false;
        double lastRx = 0;
    };

    void addMotor();
    void removeMotor(Motor *m);
    void openConfig(Motor &m);
    void setMode(Motor &m);
    void updateRanges(Motor &m);
    void refreshConflicts();
    void enableAll();
    void sendCommand(Motor &m, quint8 command);
    void sendControl(Motor &m);
    void tick();
    void updateReadout(Motor &m);
    void report(const QString &text, bool error = false) { emit status(text, error); }
    Motor *find(int channel, quint32 id, const QByteArray &data);
    const motor::DmRange &range(const Motor &m) const;

    QVBoxLayout *list_;
    QPushButton *sendToggle_, *enableAllButton_, *stopAllButton_;
    QSpinBox *period_;
    QComboBox *window_;
    WaveformView *wave_;
    std::vector<std::unique_ptr<Motor>> motors_;
    QTimer timer_;
    int nextSlot_ = 0;
    std::function<bool(int channel, const motor::DmParamReply &)> paramHook_;
};

}  // namespace dingcan
