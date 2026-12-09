#pragma once
#include <QFrame>
#include <QPropertyAnimation>
#include <QTimer>

class QPushButton;
class QStackedWidget;
class QVBoxLayout;

namespace dingcan {

class MotorPage;

// Floating side panel. A thin tab strip hugs the right edge of the window; moving the pointer onto
// it slides the panel out over the main content, and moving away (or Esc) slides it back. The pin
// button keeps it open. It is a child of the main window, not a separate window, so it follows the
// window around and needs no window manager support.
class Drawer : public QFrame {
    Q_OBJECT
public:
    explicit Drawer(QWidget *host);
    void addPage(MotorPage *page);
    bool open() const { return open_; }
    void setOpen(bool open);
    bool docked() const { return docked_; }
    void setDocked(bool docked);
    void relayout();                       // call when the host resizes
    int stripWidth() const { return tabWidth(); }  // width of the always-visible tab strip
    int currentIndex() const;
    void setCurrentIndex(int index);

    bool eventFilter(QObject *watched, QEvent *event) override;

signals:
    void opened(bool open);
    void dockRequested(bool docked);

private:
    int panelWidth() const;
    int tabWidth() const;
    QRect shownRect() const;
    QRect hiddenRect() const;
    bool pointerInside() const;
    void scheduleClose();

    QWidget *host_;
    QFrame *tabs_;
    QVBoxLayout *tabLayout_;
    QStackedWidget *stack_;
    QPushButton *pin_;
    QList<QPushButton *> tabButtons_;
    QPropertyAnimation slide_{this, "geometry"};
    QTimer closeTimer_, openTimer_;
    bool open_ = false;
    bool docked_ = false;
};

}  // namespace dingcan
