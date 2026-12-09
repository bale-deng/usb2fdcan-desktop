#include "dmpage.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>
#include <algorithm>

#include "uiutil.h"
#include "waveform.h"

namespace dingcan {
namespace {

QDoubleSpinBox *spin(double lo, double hi, double value, int decimals, double step, QWidget *parent) {
    auto *s = new QDoubleSpinBox(parent);
    s->setRange(lo, hi);
    s->setDecimals(decimals);
    s->setSingleStep(step);
    s->setValue(value);
    s->setButtonSymbols(QAbstractSpinBox::NoButtons);
    s->setKeyboardTracking(false);
    return s;
}

}  // namespace

DmPage::DmPage(BusLink *link, QWidget *parent) : MotorPage(link, parent) {
    const int em = fontMetrics().height();
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(em, em, em, em);
    root->setSpacing(em * 3 / 4);

    auto *head = new QHBoxLayout;
    head->setSpacing(em / 2);
    head->addWidget(makeLabel(QStringLiteral("达妙电机调试"), "section", this));
    head->addStretch(1);
    auto *add = new QPushButton(QStringLiteral("＋ 添加电机"), this);
    setButtonKind(add, "primary");
    period_ = new QSpinBox(this);
    period_->setRange(1, 1000);
    period_->setValue(10);
    period_->setSuffix(QStringLiteral(" ms"));
    period_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    sendToggle_ = new QPushButton(QStringLiteral("开始周期发送"), this);
    stopAllButton_ = new QPushButton(QStringLiteral("全部失能"), this);
    setButtonKind(stopAllButton_, "danger");
    head->addWidget(add);
    head->addWidget(makeLabel(QStringLiteral("发送周期"), "muted", this));
    head->addWidget(period_);
    head->addWidget(sendToggle_);
    head->addWidget(stopAllButton_);
    root->addLayout(head);

    auto *split = new QSplitter(Qt::Vertical, this);
    split->setChildrenCollapsible(false);
    auto *scroll = new QScrollArea(split);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *host = new QWidget;
    host->setObjectName(QStringLiteral("transparent"));
    list_ = new QVBoxLayout(host);
    list_->setContentsMargins(0, 0, 0, 0);
    list_->setSpacing(em / 2);
    list_->addStretch(1);
    scroll->setWidget(host);
    scroll->setMinimumHeight(em * 14);  // always room for a whole motor card

    auto *chartBox = new QWidget(split);
    auto *chartLayout = new QVBoxLayout(chartBox);
    chartLayout->setContentsMargins(0, 0, 0, 0);
    auto *chartHead = new QHBoxLayout;
    chartHead->addWidget(makeLabel(QStringLiteral("波形"), "section", chartBox));
    chartHead->addStretch(1);
    window_ = new QComboBox(chartBox);
    for (int s : {5, 10, 20, 30})
        window_->addItem(QStringLiteral("%1 秒").arg(s), s);
    window_->setCurrentIndex(1);
    auto *pause = new QPushButton(QStringLiteral("暂停"), chartBox);
    pause->setCheckable(true);
    auto *clear = new QPushButton(QStringLiteral("清空"), chartBox);
    chartHead->addWidget(window_);
    chartHead->addWidget(pause);
    chartHead->addWidget(clear);
    chartLayout->addLayout(chartHead);
    wave_ = new WaveformView([this] { return link_->nowSeconds(); }, chartBox);
    wave_->setLanes({{QStringLiteral("位置"), QStringLiteral("rad"), true},
                     {QStringLiteral("速度"), QStringLiteral("rad/s"), true},
                     {QStringLiteral("力矩"), QStringLiteral("N·m"), true},
                     {QStringLiteral("温度"), QStringLiteral("℃"), false}});
    chartLayout->addWidget(wave_, 1);
    split->addWidget(scroll);
    split->addWidget(chartBox);
    chartBox->setMinimumHeight(em * 16);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 1);
    root->addWidget(split, 1);

    connect(add, &QPushButton::clicked, this, &DmPage::addMotor);
    connect(window_, &QComboBox::currentIndexChanged, this, [this] { wave_->setWindowSeconds(window_->currentData().toInt()); });
    connect(pause, &QPushButton::toggled, this, [this, pause](bool on) {
        wave_->setPaused(on);
        pause->setText(on ? QStringLiteral("继续") : QStringLiteral("暂停"));
    });
    connect(clear, &QPushButton::clicked, wave_, &WaveformView::clear);
    connect(sendToggle_, &QPushButton::clicked, this, [this] {
        if (timer_.isActive()) {
            timer_.stop();
        } else {
            timer_.start(period_->value());
        }
        sendToggle_->setText(timer_.isActive() ? QStringLiteral("停止周期发送") : QStringLiteral("开始周期发送"));
        setButtonKind(sendToggle_, timer_.isActive() ? "primary" : "");
    });
    connect(stopAllButton_, &QPushButton::clicked, this, &DmPage::stopAll);
    connect(&timer_, &QTimer::timeout, this, &DmPage::tick);
    connect(period_, &QSpinBox::valueChanged, this, [this](int ms) {
        if (timer_.isActive())
            timer_.setInterval(ms);
    });
    addMotor();
    unifyControlHeights(this, controlHeight(this));
}

const motor::DmRange &DmPage::range(const Motor &m) const { return motor::kDmModels[m.model->currentIndex()]; }

void DmPage::addMotor() {
    auto owned = std::make_unique<Motor>();
    Motor &m = *owned;
    const int em = fontMetrics().height();
    QVBoxLayout *cl;
    m.card = makeCard(cl, this);
    m.slot = nextSlot_++;

    // Row 1: identity and the buttons that change the motor's state.
    m.channel = new QComboBox(m.card);
    m.channel->addItems({QStringLiteral("CAN1"), QStringLiteral("CAN2")});
    m.model = new QComboBox(m.card);
    for (int i = 0; i < motor::kDmModelCount; ++i)
        m.model->addItem(QString::fromUtf8(motor::kDmModels[i].name));
    m.model->setCurrentIndex(7);  // DM10010L, the motor the demo is written for
    m.canId = new QSpinBox(m.card);
    m.canId->setRange(1, 255);
    m.canId->setValue(1);
    m.canId->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m.masterId = new QSpinBox(m.card);
    m.masterId->setRange(1, 0x7ff);
    m.masterId->setValue(0x11);
    m.masterId->setDisplayIntegerBase(16);
    m.masterId->setPrefix(QStringLiteral("0x"));
    m.masterId->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m.mode = new QComboBox(m.card);
    m.mode->addItems({QStringLiteral("MIT"), QStringLiteral("位置速度"), QStringLiteral("速度")});
    auto *top = new QHBoxLayout;
    top->setSpacing(em / 2);
    top->addWidget(field(QStringLiteral("通道"), m.channel), 1);
    top->addWidget(field(QStringLiteral("型号"), m.model), 2);
    top->addWidget(field(QStringLiteral("电机 ID"), m.canId), 1);
    top->addWidget(field(QStringLiteral("Master ID"), m.masterId), 1);
    top->addWidget(field(QStringLiteral("控制模式"), m.mode), 2);
    cl->addLayout(top);

    // Row 2: command values. MIT uses all five; position-speed uses p and v; speed uses v.
    m.p = spin(-12.5, 12.5, 0, 3, 0.1, m.card);
    m.v = spin(-280, 280, 0, 3, 0.5, m.card);
    m.kp = spin(0, motor::kDmKpMax, 0, 2, 1, m.card);
    m.kd = spin(0, motor::kDmKdMax, 0, 3, 0.1, m.card);
    m.t = spin(-200, 200, 0, 3, 0.1, m.card);
    auto *values = new QHBoxLayout;
    values->setSpacing(em / 2);
    values->addWidget(field(QStringLiteral("位置 p (rad)"), m.p), 1);
    values->addWidget(field(QStringLiteral("速度 v (rad/s)"), m.v), 1);
    m.mitFields = new QWidget(m.card);
    auto *mit = new QHBoxLayout(m.mitFields);
    mit->setContentsMargins(0, 0, 0, 0);
    mit->setSpacing(em / 2);
    mit->addWidget(field(QStringLiteral("Kp"), m.kp), 1);
    mit->addWidget(field(QStringLiteral("Kd"), m.kd), 1);
    mit->addWidget(field(QStringLiteral("力矩 t (N·m)"), m.t), 1);
    values->addWidget(m.mitFields, 3);
    cl->addLayout(values);

    // Row 3: state buttons and the live readout.
    m.enable = new QPushButton(QStringLiteral("使能"), m.card);
    setButtonKind(m.enable, "primary");
    m.disable = new QPushButton(QStringLiteral("失能"), m.card);
    auto *zero = new QPushButton(QStringLiteral("设零点"), m.card);
    auto *clearErr = new QPushButton(QStringLiteral("清除故障"), m.card);
    auto *remove = new QPushButton(QStringLiteral("移除"), m.card);
    setButtonKind(remove, "danger");
    m.state = makeLabel(QStringLiteral("● 无反馈"), "pill", m.card);
    m.readout = new QLabel(m.card);
    m.readout->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    auto *bottom = new QHBoxLayout;
    bottom->setSpacing(em / 2);
    bottom->addWidget(m.enable);
    bottom->addWidget(m.disable);
    bottom->addWidget(zero);
    bottom->addWidget(clearErr);
    bottom->addWidget(m.state);
    bottom->addWidget(m.readout, 1);
    bottom->addWidget(remove);
    cl->addLayout(bottom);

    m.series = wave_->addSeries(QStringLiteral("电机 %1").arg(m.slot + 1), m.slot);
    Motor *mp = &m;
    connect(m.mode, &QComboBox::currentIndexChanged, this, [this, mp] { setMode(*mp); });
    connect(m.model, &QComboBox::currentIndexChanged, this, [this, mp] {
        const motor::DmRange &r = range(*mp);
        mp->p->setRange(-r.p, r.p);
        mp->v->setRange(-r.v, r.v);
        mp->t->setRange(-r.t, r.t);
    });
    const auto relabel = [this, mp] {
        wave_->renameSeries(mp->series, QStringLiteral("%1 · %2 · ID %3")
                                            .arg(mp->channel->currentText(), mp->model->currentText())
                                            .arg(mp->canId->value()));
    };
    connect(m.channel, &QComboBox::currentIndexChanged, this, relabel);
    connect(m.model, &QComboBox::currentIndexChanged, this, relabel);
    connect(m.canId, &QSpinBox::valueChanged, this, relabel);
    connect(m.enable, &QPushButton::clicked, this, [this, mp] { sendCommand(*mp, motor::kDmEnable); });
    connect(m.disable, &QPushButton::clicked, this, [this, mp] { sendCommand(*mp, motor::kDmDisable); });
    connect(zero, &QPushButton::clicked, this, [this, mp] { sendCommand(*mp, motor::kDmZero); });
    connect(clearErr, &QPushButton::clicked, this, [this, mp] { sendCommand(*mp, motor::kDmClearError); });
    connect(remove, &QPushButton::clicked, this, [this, mp] { removeMotor(mp); });
    for (QDoubleSpinBox *box : {m.p, m.v, m.kp, m.kd, m.t})
        connect(box, &QDoubleSpinBox::editingFinished, this, [this, mp] {
            if (!timer_.isActive() && mp->enabled)
                sendControl(*mp);  // a typed change goes out at once, so it can be tried without the timer
        });
    relabel();
    setMode(m);
    list_->insertWidget(list_->count() - 1, m.card);
    unifyControlHeights(m.card, controlHeight(this));
    motors_.push_back(std::move(owned));
}

void DmPage::removeMotor(Motor *m) {
    if (m->enabled)
        sendCommand(*m, motor::kDmDisable);
    wave_->removeSeries(m->series);
    m->card->deleteLater();
    motors_.erase(std::remove_if(motors_.begin(), motors_.end(), [m](const auto &p) { return p.get() == m; }), motors_.end());
}

void DmPage::setMode(Motor &m) {
    const int mode = m.mode->currentIndex();
    m.mitFields->setVisible(mode == 0);
    m.p->parentWidget()->setVisible(mode != 2);
    m.v->parentWidget()->setVisible(true);
}

DmPage::Motor *DmPage::find(int channel, quint32 id) {
    for (auto &m : motors_)
        if (m->channel->currentIndex() + 1 == channel && static_cast<quint32>(m->masterId->value()) == id)
            return m.get();
    return nullptr;
}

void DmPage::sendCommand(Motor &m, quint8 command) {
    QString error;
    // Enable, disable, zero and clear-error use the same id as the motor's control frames.
    const auto mode = static_cast<motor::DmMode>(m.mode->currentIndex());
    if (!link_->sendFrame(m.channel->currentIndex() + 1, motor::dmControlId(mode, m.canId->value()), false,
                          motor::dmCommand(command), &error)) {
        report(error, true);
        return;
    }
    if (command == motor::kDmEnable)
        m.enabled = true;
    else if (command == motor::kDmDisable)
        m.enabled = false;
    const char *what = command == motor::kDmEnable ? "使能" : command == motor::kDmDisable ? "失能"
                       : command == motor::kDmZero ? "设零点" : "清除故障";
    report(QStringLiteral("达妙 %1 ID %2：已发送%3").arg(m.channel->currentText()).arg(m.canId->value()).arg(QString::fromUtf8(what)));
}

void DmPage::sendControl(Motor &m) {
    const motor::DmRange &r = range(m);
    QByteArray data;
    const auto mode = static_cast<motor::DmMode>(m.mode->currentIndex());
    switch (mode) {
    case motor::DmMode::Mit:
        data = motor::dmMit(m.p->value(), m.v->value(), m.kp->value(), m.kd->value(), m.t->value(), r);
        break;
    case motor::DmMode::PosSpeed: data = motor::dmPosSpeed(m.p->value(), m.v->value()); break;
    case motor::DmMode::Speed: data = motor::dmSpeed(m.v->value()); break;
    }
    QString error;
    if (!link_->sendFrame(m.channel->currentIndex() + 1, motor::dmControlId(mode, m.canId->value()), false, data, &error)) {
        timer_.stop();
        sendToggle_->setText(QStringLiteral("开始周期发送"));
        setButtonKind(sendToggle_, "");
        report(error, true);
    }
}

void DmPage::tick() {
    // The motors only answer a control frame, so the periodic send is also what makes feedback arrive.
    for (auto &m : motors_) {
        if (!link_->connected())
            return;
        sendControl(*m);
        if (!timer_.isActive())
            return;
    }
    const double now = link_->nowSeconds();
    for (auto &m : motors_)
        if (m->seen && now - m->lastRx > 0.5)
            setProp(m->state, "state", "error"), m->state->setText(QStringLiteral("● 离线"));
}

void DmPage::onFrame(int channel, quint32 id, bool extended, const QByteArray &data, double time) {
    if (extended)
        return;
    Motor *m = find(channel, id);
    if (!m)
        return;
    motor::DmFeedback fb;
    if (!motor::dmDecode(data, range(*m), fb))
        return;
    m->fb = fb;
    m->seen = true;
    m->lastRx = time;
    wave_->append(m->series, 0, time, fb.position);
    wave_->append(m->series, 1, time, fb.speed);
    wave_->append(m->series, 2, time, fb.torque);
    wave_->append(m->series, 3, time, fb.rotorTemp);
    updateReadout(*m);
}

void DmPage::updateReadout(Motor &m) {
    const bool fault = m.fb.state >= 3;
    m.state->setText(QStringLiteral("● ") + QString::fromUtf8(motor::dmStateName(m.fb.state)));
    setProp(m.state, "state", fault ? "error" : m.fb.state == 1 ? "ok" : "");
    m.readout->setText(QStringLiteral("p %1  v %2  t %3  MOS %4℃  转子 %5℃")
                           .arg(m.fb.position, 7, 'f', 3).arg(m.fb.speed, 7, 'f', 2).arg(m.fb.torque, 6, 'f', 2)
                           .arg(m.fb.mosTemp).arg(m.fb.rotorTemp));
}

void DmPage::onConnectionChanged(bool connected) {
    if (!connected) {
        stopAll();
        for (auto &m : motors_) {
            m->seen = false;
            m->state->setText(QStringLiteral("● 无反馈"));
            setProp(m->state, "state", "");
        }
    }
    wave_->clear();
}

void DmPage::stopAll() {
    timer_.stop();
    sendToggle_->setText(QStringLiteral("开始周期发送"));
    setButtonKind(sendToggle_, "");
    for (auto &m : motors_)
        if (m->enabled && link_->connected())
            sendCommand(*m, motor::kDmDisable);
}

}  // namespace dingcan
