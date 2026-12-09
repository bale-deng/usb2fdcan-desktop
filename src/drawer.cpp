#include "drawer.h"

#include <QApplication>
#include <QButtonGroup>
#include <QEnterEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

#include "motorpage.h"
#include "uiutil.h"

namespace dingcan {

Drawer::Drawer(QWidget *host) : QFrame(host), host_(host) {
    setObjectName(QStringLiteral("drawer"));
    setAttribute(Qt::WA_StyledBackground, true);
    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);

    tabs_ = new QFrame(this);
    tabs_->setObjectName(QStringLiteral("drawerTabs"));
    tabs_->setAttribute(Qt::WA_StyledBackground, true);
    tabLayout_ = new QVBoxLayout(tabs_);
    const int em = fontMetrics().height();
    tabLayout_->setContentsMargins(em / 4, em, em / 4, em / 2);
    tabLayout_->setSpacing(em / 2);
    tabLayout_->addStretch(1);
    pin_ = new QPushButton(QStringLiteral("固定"), tabs_);
    pin_->setCheckable(true);
    pin_->setToolTip(QStringLiteral("固定到主窗口右侧分栏（不再浮动遮挡）"));
    pin_->setProperty("kind", "ghost");
    tabLayout_->addWidget(pin_);
    row->addWidget(tabs_);

    stack_ = new QStackedWidget(this);
    stack_->setObjectName(QStringLiteral("drawerBody"));
    row->addWidget(stack_, 1);

    slide_.setDuration(160);
    slide_.setEasingCurve(QEasingCurve::OutCubic);
    closeTimer_.setSingleShot(true);
    closeTimer_.setInterval(350);
    openTimer_.setSingleShot(true);
    openTimer_.setInterval(120);
    connect(&closeTimer_, &QTimer::timeout, this, [this] {
        if (!pin_->isChecked() && !pointerInside() && QApplication::mouseButtons() == Qt::NoButton)
            setOpen(false);
    });
    connect(&openTimer_, &QTimer::timeout, this, [this] {
        if (!docked_ && tabs_->underMouse())
            setOpen(true);
    });
    connect(pin_, &QPushButton::toggled, this, [this](bool on) {
        pin_->setText(on ? QStringLiteral("浮动") : QStringLiteral("固定"));
        emit dockRequested(on);
    });
    host_->installEventFilter(this);
    tabs_->installEventFilter(this);
    stack_->installEventFilter(this);
    installEventFilter(this);
    setFocusPolicy(Qt::StrongFocus);
    setGeometry(hiddenRect());
    raise();
}

int Drawer::tabWidth() const { return fontMetrics().horizontalAdvance(QStringLiteral("达妙")) + fontMetrics().height() * 2; }

int Drawer::panelWidth() const {
    const int want = fontMetrics().height() * 62;
    return std::clamp(want, tabWidth() + fontMetrics().height() * 30, std::max(host_->width() - fontMetrics().height() * 2, 100));
}

QRect Drawer::shownRect() const {
    const int w = panelWidth();
    return QRect(host_->width() - w, 0, w, host_->height());
}

// Closed: only the tab strip stays inside the window.
QRect Drawer::hiddenRect() const {
    const int w = panelWidth();
    return QRect(host_->width() - tabWidth(), 0, w, host_->height());
}

void Drawer::setDocked(bool docked) {
    if (docked == docked_)
        return;
    docked_ = docked;
    {
        const QSignalBlocker block(pin_);
        pin_->setChecked(docked);
        pin_->setText(docked ? QStringLiteral("浮动") : QStringLiteral("固定"));
    }
    slide_.stop();
    openTimer_.stop();
    closeTimer_.stop();
    if (docked) {
        open_ = true;
        setMinimumWidth(tabWidth() + fontMetrics().height() * 34);
        setMaximumWidth(QWIDGETSIZE_MAX);
        emit opened(true);
    } else {
        setMinimumWidth(0);
        setMaximumWidth(QWIDGETSIZE_MAX);
        relayout();
    }
}

void Drawer::relayout() {
    if (docked_)
        return;
    slide_.stop();
    setGeometry(open_ ? shownRect() : hiddenRect());
    raise();
}

void Drawer::addPage(MotorPage *page) {
    stack_->addWidget(page);
    auto *button = new QPushButton(page->title(), tabs_);
    button->setCheckable(true);
    button->setProperty("kind", "tab");
    button->setToolTip(page->title());
    tabLayout_->insertWidget(tabLayout_->count() - 2, button);
    tabButtons_ << button;
    const int index = tabButtons_.size() - 1;
    connect(button, &QPushButton::clicked, this, [this, index] {
        setCurrentIndex(index);
        setOpen(true);
    });
    if (index == 0)
        button->setChecked(true);
    button->installEventFilter(this);
    relayout();
}

int Drawer::currentIndex() const { return stack_->currentIndex(); }

void Drawer::setCurrentIndex(int index) {
    stack_->setCurrentIndex(index);
    for (int i = 0; i < tabButtons_.size(); ++i)
        tabButtons_[i]->setChecked(i == index);
}

void Drawer::setOpen(bool open) {
    if (docked_ && !open)
        return;
    if (open == open_)
        return;
    open_ = open;
    if (docked_) {
        emit opened(true);
        return;
    }
    slide_.stop();
    slide_.setStartValue(geometry());
    slide_.setEndValue(open ? shownRect() : hiddenRect());
    slide_.start();
    raise();
    emit opened(open);
}

bool Drawer::pointerInside() const {
    return rect().contains(mapFromGlobal(QCursor::pos())) || (stack_->currentWidget() && stack_->currentWidget()->underMouse());
}

bool Drawer::eventFilter(QObject *watched, QEvent *event) {
    if (docked_)
        return QFrame::eventFilter(watched, event);
    if (watched == host_ && event->type() == QEvent::Resize)
        relayout();
    switch (event->type()) {
    case QEvent::Enter:
        if (watched == tabs_ && !open_)
            openTimer_.start();  // a short delay so sweeping the pointer past the edge does not open it
        closeTimer_.stop();
        break;
    case QEvent::Leave:
        if (watched == this || watched == tabs_ || watched == stack_) {
            openTimer_.stop();
            if (open_)
                scheduleClose();
        }
        break;
    case QEvent::KeyPress:
        if (open_ && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape && !pin_->isChecked()) {
            setOpen(false);
            return true;
        }
        break;
    default:
        break;
    }
    return QFrame::eventFilter(watched, event);
}

void Drawer::scheduleClose() { closeTimer_.start(); }

}  // namespace dingcan
