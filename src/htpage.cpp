#include "htpage.h"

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
#include <QStackedWidget>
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

// Safety limits for a first test, well inside what the protocol can carry.
constexpr double kTorqueLimit = 5.0;  // N.m
constexpr double kSpeedLimit = 5.0;   // turns/s

}  // namespace

HtPage::HtPage(BusLink *link, QWidget *parent) : MotorPage(link, parent) {
    const int em = fontMetrics().height();
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(em, em, em, em);
    root->setSpacing(em * 3 / 4);

    auto *head = new QHBoxLayout;
    head->setSpacing(em / 2);
    head->addWidget(makeLabel(QStringLiteral("高擎电机调试 · 3532 / 4438"), "section", this));
    head->addStretch(1);
    auto *add = new QPushButton(QStringLiteral("＋ 添加电机"), this);
    setButtonKind(add, "primary");
    period_ = new QSpinBox(this);
    period_->setRange(1, 1000);
    period_->setValue(10);
    period_->setSuffix(QStringLiteral(" ms"));
    period_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    sendToggle_ = new QPushButton(QStringLiteral("开始周期发送"), this);
    auto *stop = new QPushButton(QStringLiteral("全部停止输出"), this);
    setButtonKind(stop, "danger");
    head->addWidget(add);
    head->addWidget(makeLabel(QStringLiteral("发送周期"), "muted", this));
    head->addWidget(period_);
    head->addWidget(sendToggle_);
    head->addWidget(stop);
    root->addLayout(head);
    auto *note = makeLabel(QStringLiteral("协议来自 ECR-PR 的 ht_motor，作者注明可能不完全正确。请先小力矩、空载试验。"), "pill", this);
    note->setProperty("state", "error");
    note->setWordWrap(true);
    root->addWidget(note);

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
    wave_->setLanes({{QStringLiteral("位置"), QStringLiteral("圈"), true},
                     {QStringLiteral("速度"), QStringLiteral("圈/s"), true},
                     {QStringLiteral("力矩"), QStringLiteral("N·m"), true}});
    chartLayout->addWidget(wave_, 1);
    split->addWidget(scroll);
    split->addWidget(chartBox);
    chartBox->setMinimumHeight(em * 16);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 1);
    root->addWidget(split, 1);

    connect(add, &QPushButton::clicked, this, &HtPage::addMotor);
    connect(window_, &QComboBox::currentIndexChanged, this, [this] { wave_->setWindowSeconds(window_->currentData().toInt()); });
    connect(pause, &QPushButton::toggled, this, [this, pause](bool on) {
        wave_->setPaused(on);
        pause->setText(on ? QStringLiteral("继续") : QStringLiteral("暂停"));
    });
    connect(clear, &QPushButton::clicked, wave_, &WaveformView::clear);
    connect(sendToggle_, &QPushButton::clicked, this, [this] {
        if (timer_.isActive())
            timer_.stop();
        else
            timer_.start(period_->value());
        sendToggle_->setText(timer_.isActive() ? QStringLiteral("停止周期发送") : QStringLiteral("开始周期发送"));
        setButtonKind(sendToggle_, timer_.isActive() ? "primary" : "");
    });
    connect(stop, &QPushButton::clicked, this, &HtPage::stopAll);
    connect(&timer_, &QTimer::timeout, this, &HtPage::tick);
    connect(period_, &QSpinBox::valueChanged, this, [this](int ms) {
        if (timer_.isActive())
            timer_.setInterval(ms);
    });
    addMotor();
    unifyControlHeights(this, controlHeight(this));
}

void HtPage::addMotor() {
    auto owned = std::make_unique<Motor>();
    Motor &m = *owned;
    const int em = fontMetrics().height();
    QVBoxLayout *cl;
    m.card = makeCard(cl, this);
    m.slot = nextSlot_++;

    m.channel = new QComboBox(m.card);
    m.channel->addItems({QStringLiteral("CAN1"), QStringLiteral("CAN2")});
    m.model = new QComboBox(m.card);
    m.model->addItems({QStringLiteral("3532"), QStringLiteral("4438")});
    m.id = new QSpinBox(m.card);
    m.id->setRange(1, 126);  // the protocol allows 1..126
    m.id->setValue(1);
    m.id->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m.mode = new QComboBox(m.card);
    m.mode->addItems({QStringLiteral("力矩"), QStringLiteral("位置速度"), QStringLiteral("MIT")});
    auto *top = new QHBoxLayout;
    top->setSpacing(em / 2);
    top->addWidget(field(QStringLiteral("通道"), m.channel), 1);
    top->addWidget(field(QStringLiteral("型号"), m.model), 1);
    top->addWidget(field(QStringLiteral("电机 ID (1–126)"), m.id), 1);
    top->addWidget(field(QStringLiteral("控制模式"), m.mode), 2);
    cl->addLayout(top);

    // One page of fields per control mode.
    m.torque = spin(-kTorqueLimit, kTorqueLimit, 0, 2, 0.05, m.card);
    m.turns = spin(-3.2768, 3.2767, 0, 4, 0.05, m.card);
    m.speed = spin(-kSpeedLimit, kSpeedLimit, 0.5, 3, 0.1, m.card);
    m.limit = spin(0, kTorqueLimit, 1, 2, 0.1, m.card);
    m.mitTurns = spin(-3.2768, 3.2767, 0, 4, 0.05, m.card);
    m.mitSpeed = spin(-kSpeedLimit, kSpeedLimit, 0, 3, 0.1, m.card);
    m.kp = spin(0, 800, 0, 2, 1, m.card);
    m.kd = spin(0, 200, 0, 3, 0.1, m.card);
    m.mitTorque = spin(-kTorqueLimit, kTorqueLimit, 0, 2, 0.05, m.card);
    m.modes = new QStackedWidget(m.card);
    const auto page = [&](std::initializer_list<std::pair<QString, QDoubleSpinBox *>> fields) {
        auto *w = new QWidget(m.modes);
        auto *l = new QHBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(em / 2);
        for (const auto &f : fields)
            l->addWidget(field(f.first, f.second), 1);
        m.modes->addWidget(w);
    };
    page({{QStringLiteral("目标力矩 (N·m)"), m.torque}});
    page({{QStringLiteral("目标位置 (圈)"), m.turns}, {QStringLiteral("速度限制 (圈/s)"), m.speed},
          {QStringLiteral("力矩限制 (N·m)"), m.limit}});
    page({{QStringLiteral("位置 (圈)"), m.mitTurns}, {QStringLiteral("速度 (圈/s)"), m.mitSpeed},
          {QStringLiteral("Kp"), m.kp}, {QStringLiteral("Kd"), m.kd}, {QStringLiteral("前馈力矩 (N·m)"), m.mitTorque}});
    cl->addWidget(m.modes);

    m.run = new QPushButton(QStringLiteral("开始输出"), m.card);
    m.run->setCheckable(true);
    setButtonKind(m.run, "primary");
    auto *sendOnce = new QPushButton(QStringLiteral("发送一次"), m.card);
    auto *query = new QPushButton(QStringLiteral("查询状态"), m.card);
    auto *stop = new QPushButton(QStringLiteral("自由停转"), m.card);
    auto *brake = new QPushButton(QStringLiteral("刹车"), m.card);
    auto *remove = new QPushButton(QStringLiteral("移除"), m.card);
    setButtonKind(remove, "danger");
    m.state = makeLabel(QStringLiteral("● 无反馈"), "pill", m.card);
    m.readout = new QLabel(m.card);
    m.readout->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    auto *bottom = new QHBoxLayout;
    bottom->setSpacing(em / 2);
    bottom->addWidget(m.run);
    bottom->addWidget(sendOnce);
    bottom->addWidget(query);
    bottom->addWidget(stop);
    bottom->addWidget(brake);
    bottom->addWidget(m.state);
    bottom->addWidget(m.readout, 1);
    bottom->addWidget(remove);
    cl->addLayout(bottom);

    m.series = wave_->addSeries(QString(), m.slot);
    Motor *mp = &m;
    const auto relabel = [this, mp] {
        wave_->renameSeries(mp->series, QStringLiteral("%1 · %2 · ID %3")
                                            .arg(mp->channel->currentText(), mp->model->currentText())
                                            .arg(mp->id->value()));
    };
    connect(m.channel, &QComboBox::currentIndexChanged, this, relabel);
    connect(m.model, &QComboBox::currentIndexChanged, this, relabel);
    connect(m.id, &QSpinBox::valueChanged, this, relabel);
    connect(m.mode, &QComboBox::currentIndexChanged, m.modes, &QStackedWidget::setCurrentIndex);
    connect(m.run, &QPushButton::toggled, this, [this, mp](bool on) { setRunning(*mp, on); });
    connect(sendOnce, &QPushButton::clicked, this, [this, mp] { sendControl(*mp); });
    connect(query, &QPushButton::clicked, this, [this, mp] { sendSimple(*mp, 0, QStringLiteral("查询状态")); });
    connect(stop, &QPushButton::clicked, this, [this, mp] {
        mp->run->setChecked(false);
        sendSimple(*mp, motor::kHtStop, QStringLiteral("自由停转"));
    });
    connect(brake, &QPushButton::clicked, this, [this, mp] {
        mp->run->setChecked(false);
        sendSimple(*mp, motor::kHtBrake, QStringLiteral("刹车"));
    });
    connect(remove, &QPushButton::clicked, this, [this, mp] { removeMotor(mp); });
    relabel();
    list_->insertWidget(list_->count() - 1, m.card);
    unifyControlHeights(m.card, controlHeight(this));
    motors_.push_back(std::move(owned));
}

void HtPage::removeMotor(Motor *m) {
    if (link_->connected())
        sendSimple(*m, motor::kHtStop, QStringLiteral("自由停转"));
    wave_->removeSeries(m->series);
    m->card->deleteLater();
    motors_.erase(std::remove_if(motors_.begin(), motors_.end(), [m](const auto &p) { return p.get() == m; }), motors_.end());
}

bool HtPage::send(Motor &m, quint32 id, const QByteArray &data) {
    QString error;
    // Every HT frame is an extended frame.
    if (link_->sendFrame(m.channel->currentIndex() + 1, id, true, data, &error))
        return true;
    timer_.stop();
    sendToggle_->setText(QStringLiteral("开始周期发送"));
    setButtonKind(sendToggle_, "");
    report(error, true);
    return false;
}

void HtPage::sendSimple(Motor &m, quint8 mode, const QString &what) {
    if (send(m, motor::htCommandId(m.id->value()), motor::htSimple(mode)))
        report(QStringLiteral("高擎 %1 ID %2：已发送%3").arg(m.channel->currentText()).arg(m.id->value()).arg(what));
}

void HtPage::sendControl(Motor &m) {
    const int id = m.id->value();
    switch (m.mode->currentIndex()) {
    case 0: send(m, motor::htCommandId(id), motor::htTorqueFrame(static_cast<float>(m.torque->value()))); break;
    case 1:
        send(m, motor::htCommandId(id),
             motor::htPosSpeedFrame(static_cast<float>(m.turns->value()), static_cast<float>(m.speed->value()),
                                    static_cast<float>(m.limit->value())));
        break;
    default:
        // The 8 data bytes of an MIT frame are all control fields, so the state query goes separately.
        if (send(m, motor::htMitId(id),
                 motor::htMitFrame(static_cast<float>(m.mitTurns->value()), static_cast<float>(m.mitSpeed->value()),
                                   static_cast<float>(m.kp->value()), static_cast<float>(m.kd->value()),
                                   static_cast<float>(m.mitTorque->value()))))
            send(m, motor::htCommandId(id), motor::htSimple(0));
        break;
    }
}

// Starting sends a first frame at once; the timer then repeats it. Stopping always sends a free
// stop so the motor is not left holding the last command.
void HtPage::setRunning(Motor &m, bool on) {
    if (on && !link_->connected()) {
        report(QStringLiteral("请先连接串口"), true);
        const QSignalBlocker block(m.run);
        m.run->setChecked(false);
        return;
    }
    m.running = on;
    m.run->setText(on ? QStringLiteral("停止输出") : QStringLiteral("开始输出"));
    setButtonKind(m.run, on ? "danger" : "primary");
    if (on)
        sendControl(m);
    else if (link_->connected())
        sendSimple(m, motor::kHtStop, QStringLiteral("自由停转"));
}

void HtPage::tick() {
    if (!link_->connected())
        return;
    for (auto &m : motors_) {
        if (m->running)
            sendControl(*m);
        else
            send(*m, motor::htCommandId(m->id->value()), motor::htSimple(0));  // query only, so feedback keeps flowing
        if (!timer_.isActive())
            return;
    }
    const double now = link_->nowSeconds();
    for (auto &m : motors_)
        if (m->seen && now - m->lastRx > 0.5) {
            m->state->setText(QStringLiteral("● 离线"));
            setProp(m->state, "state", "error");
        }
}

HtPage::Motor *HtPage::find(int channel, quint32 id) {
    for (auto &m : motors_)
        if (m->channel->currentIndex() + 1 == channel && motor::htFeedbackId(m->id->value()) == id)
            return m.get();
    return nullptr;
}

void HtPage::onFrame(int channel, quint32 id, bool extended, const QByteArray &data, double time) {
    if (!extended)
        return;
    Motor *m = find(channel, id);
    motor::HtFeedback fb;
    if (!m || !motor::htDecode(data, fb))
        return;
    m->fb = fb;
    m->seen = true;
    m->lastRx = time;
    wave_->append(m->series, 0, time, fb.turns);
    wave_->append(m->series, 1, time, fb.turnsPerSecond);
    wave_->append(m->series, 2, time, fb.torque);
    m->state->setText(fb.fault ? QStringLiteral("● 故障 0x%1").arg(fb.fault, 2, 16, QLatin1Char('0')).toUpper() : QStringLiteral("● 正常"));
    setProp(m->state, "state", fb.fault ? "error" : "ok");
    // The query frame has no temperature field, so only position, speed and torque are shown.
    m->readout->setText(QStringLiteral("位置 %1 圈  速度 %2 圈/s  力矩 %3 N·m")
                            .arg(fb.turns, 8, 'f', 4).arg(fb.turnsPerSecond, 7, 'f', 3).arg(fb.torque, 6, 'f', 2));
}

void HtPage::onConnectionChanged(bool connected) {
    if (!connected) {
        timer_.stop();
        sendToggle_->setText(QStringLiteral("开始周期发送"));
        setButtonKind(sendToggle_, "");
        for (auto &m : motors_) {
            const QSignalBlocker block(m->run);
            m->run->setChecked(false);
            m->running = false;
            m->run->setText(QStringLiteral("开始输出"));
            setButtonKind(m->run, "primary");
            m->seen = false;
            m->state->setText(QStringLiteral("● 无反馈"));
            setProp(m->state, "state", "");
        }
    }
    wave_->clear();
}

void HtPage::stopAll() {
    timer_.stop();
    sendToggle_->setText(QStringLiteral("开始周期发送"));
    setButtonKind(sendToggle_, "");
    for (auto &m : motors_) {
        const bool was = m->running;
        const QSignalBlocker block(m->run);
        m->run->setChecked(false);
        m->running = false;
        m->run->setText(QStringLiteral("开始输出"));
        setButtonKind(m->run, "primary");
        if (was && link_->connected())
            sendSimple(*m, motor::kHtStop, QStringLiteral("自由停转"));
    }
}

}  // namespace dingcan
