#pragma once
#include <QByteArray>
#include <QWidget>

namespace dingcan {

// What a motor page needs from the main window. The pages never touch the serial port directly:
// everything goes through the one connection MainWindow owns, so frames sent from a motor page show
// up in the bus table and count towards the bus load like any other.
class BusLink {
public:
    virtual ~BusLink() = default;
    virtual bool connected() const = 0;
    // Sends one frame on channel 1 or 2. Extended frames use a 29-bit id. Returns false and sets
    // `error` when the frame could not be sent.
    virtual bool sendFrame(int channel, quint32 id, bool extended, const QByteArray &data, QString *error) = 0;
    virtual double nowSeconds() const = 0;  // seconds since the connection was opened
    virtual int channelMode(int channel) const = 0;  // 0 Classic, 1 FD, 2 FD+BRS
};

// One motor family's debug page. MainWindow forwards every received data frame to onFrame().
class MotorPage : public QWidget {
    Q_OBJECT
public:
    explicit MotorPage(BusLink *link, QWidget *parent = nullptr) : QWidget(parent), link_(link) {}
    virtual QString title() const = 0;
    virtual void onFrame(int channel, quint32 id, bool extended, const QByteArray &data, double time) = 0;
    virtual void onConnectionChanged(bool connected) = 0;
    virtual void stopAll() = 0;  // disable outputs and stop timers; called before the port closes

signals:
    void status(const QString &text, bool error);

protected:
    BusLink *link_;
};

}  // namespace dingcan
