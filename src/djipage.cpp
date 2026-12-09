#include "djipage.h"

#include <QComboBox>
#include <QFontDatabase>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "uiutil.h"
#include "waveform.h"

namespace dingcan {
namespace {

const char *const kTypes[] = {"M3508 (C620)", "M2006 (C610)", "GM6020 · 电压", "GM6020 · 电流"};
constexpr motor::DjiType kTypeValues[] = {motor::DjiType::M3508, motor::DjiType::M2006, motor::DjiType::Gm6020Voltage,
                                          motor::DjiType::Gm6020Current};

QLabel *value(QWidget *parent) {
    auto *l = new QLabel(QStringLiteral("—"), parent);
    l->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    return l;
}

}  // namespace

DjiPage::DjiPage(BusLink *link, QWidget *parent) : MotorPage(link, parent) {
    const int em = fontMetrics().height();
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(em, em, em, em);
    root->setSpacing(em * 3 / 4);

    auto *head = new QHBoxLayout;
    head->setSpacing(em / 2);
    head->addWidget(makeLabel(QStringLiteral("大疆电机调试"), "section", this));
    head->addStretch(1);
    auto *add = new QPushButton(QStringLiteral("＋ 添加电机"), this);
    setButtonKind(add, "primary");
    period_ = new QSpinBox(this);
    period_->setRange(1, 1000);
    period_->setValue(2);
    period_->setSuffix(QStringLiteral(" ms"));
    period_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    sendToggle_ = new QPushButton(QStringLiteral("开始周期发送"), this);
    enableAllButton_ = new QPushButton(QStringLiteral("全部使能"), this);
    setButtonKind(enableAllButton_, "primary");
    auto *stop = new QPushButton(QStringLiteral("全部停止"), this);
    setButtonKind(stop, "danger");
    head->addWidget(add);
    head->addWidget(makeLabel(QStringLiteral("发送周期"), "muted", this));
    head->addWidget(period_);
    head->addWidget(sendToggle_);
    head->addWidget(enableAllButton_);
    head->addWidget(stop);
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
    wave_->setLanes({{QStringLiteral("角度"), QStringLiteral("°"), true},
                     {QStringLiteral("转速"), QStringLiteral("rpm"), true},
                     {QStringLiteral("电流"), QStringLiteral("反馈原始值"), true},
                     {QStringLiteral("温度"), QStringLiteral("℃"), false}});
    chartLayout->addWidget(wave_, 1);
    split->addWidget(scroll);
    split->addWidget(chartBox);
    chartBox->setMinimumHeight(em * 16);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 1);
    root->addWidget(split, 1);

    connect(add, &QPushButton::clicked, this, &DjiPage::addMotor);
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
    connect(enableAllButton_, &QPushButton::clicked, this, &DjiPage::enableAll);
    connect(stop, &QPushButton::clicked, this, &DjiPage::stopAll);
    connect(&timer_, &QTimer::timeout, this, &DjiPage::tick);
    connect(period_, &QSpinBox::valueChanged, this, [this](int ms) {
        if (timer_.isActive())
            timer_.setInterval(ms);
    });
    addMotor();
    unifyControlHeights(this, controlHeight(this));
}

motor::DjiType DjiPage::typeOf(const Motor &m) const { return kTypeValues[m.type->currentIndex()]; }

void DjiPage::addMotor() {
    auto owned = std::make_unique<Motor>();
    Motor &m = *owned;
    const int em = fontMetrics().height();
    QVBoxLayout *cl;
    m.card = makeCard(cl, this);
    m.slot = nextSlot_++;

    QSet<int> usedIds;
    for (const auto &o : motors_)
        if (o->channel->currentIndex() == 0)
            usedIds.insert(o->id->value());
    int nextId = 1;
    while (usedIds.contains(nextId) && nextId < 8)
        ++nextId;

    m.channel = new QComboBox(m.card);
    m.channel->addItems({QStringLiteral("CAN1"), QStringLiteral("CAN2")});
    m.type = new QComboBox(m.card);
    for (const char *t : kTypes)
        m.type->addItem(QString::fromUtf8(t));
    m.id = new QSpinBox(m.card);
    m.id->setRange(1, 8);
    m.id->setValue(nextId);
    m.id->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m.command = new QSpinBox(m.card);
    m.command->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m.slider = new QSlider(Qt::Horizontal, m.card);
    m.enable = new QPushButton(QStringLiteral("使能输出"), m.card);
    m.enable->setCheckable(true);
    setButtonKind(m.enable, "primary");
    auto *zeroCmd = new QPushButton(QStringLiteral("指令清零"), m.card);
    auto *zeroAngle = new QPushButton(QStringLiteral("角度清零"), m.card);
    auto *remove = new QPushButton(QStringLiteral("移除"), m.card);
    setButtonKind(remove, "danger");

    auto *top = new QHBoxLayout;
    top->setSpacing(em / 2);
    top->addWidget(field(QStringLiteral("通道"), m.channel), 1);
    top->addWidget(field(QStringLiteral("型号"), m.type), 2);
    top->addWidget(field(QStringLiteral("电机 ID (拨码)"), m.id), 1);
    top->addWidget(field(QStringLiteral("电流指令 (原始值)"), m.command), 2);
    cl->addLayout(top);

    m.amps = makeLabel(QString(), "muted", m.card);
    auto *mid = new QHBoxLayout;
    mid->setSpacing(em / 2);
    mid->addWidget(m.slider, 1);
    mid->addWidget(m.amps);
    cl->addLayout(mid);

    // Feedback line: values only, no labels repeated per cell.
    m.angle = value(m.card);
    m.speed = value(m.card);
    m.current = value(m.card);
    m.temp = value(m.card);
    m.warn = makeLabel(QString(), "pill", m.card);
    m.warn->hide();
    auto *fb = new QHBoxLayout;
    fb->setSpacing(em);
    for (auto [name, label] : {std::pair{"角度", m.angle}, {"转速", m.speed}, {"电流", m.current}, {"温度", m.temp}}) {
        auto *cell = new QHBoxLayout;
        cell->setSpacing(em / 3);
        cell->addWidget(makeLabel(QString::fromUtf8(name), "muted", m.card));
        cell->addWidget(label);
        fb->addLayout(cell);
    }
    fb->addWidget(m.warn);
    fb->addStretch(1);
    fb->addWidget(m.enable);
    fb->addWidget(zeroCmd);
    fb->addWidget(zeroAngle);
    fb->addWidget(remove);
    cl->addLayout(fb);

    m.series = wave_->addSeries(QString(), m.slot);
    Motor *mp = &m;
    typeChanged(m);
    connect(m.type, &QComboBox::currentIndexChanged, this, [this, mp] { typeChanged(*mp); });
    connect(m.id, &QSpinBox::valueChanged, this, [this, mp] { typeChanged(*mp); });
    connect(m.channel, &QComboBox::currentIndexChanged, this, [this, mp] { typeChanged(*mp); });
    connect(m.slider, &QSlider::valueChanged, m.command, &QSpinBox::setValue);
    connect(m.command, &QSpinBox::valueChanged, this, [mp](int v) {
        const QSignalBlocker block(mp->slider);
        mp->slider->setValue(v);
    });
    connect(m.command, &QSpinBox::valueChanged, this, [this, mp] {
        mp->amps->setText(QStringLiteral("%1 %2")
                              .arg(motor::djiAmps(typeOf(*mp), mp->command->value()), 0, 'f', 2)
                              .arg(typeOf(*mp) == motor::DjiType::Gm6020Voltage ? QStringLiteral("(电压原始值)") : QStringLiteral("A")));
    });
    connect(m.enable, &QPushButton::toggled, this, [this, mp](bool on) { setEnabled(*mp, on); });
    connect(zeroCmd, &QPushButton::clicked, this, [mp] { mp->command->setValue(0); });
    connect(zeroAngle, &QPushButton::clicked, this, [this, mp] { zeroTurns(*mp); });
    connect(remove, &QPushButton::clicked, this, [this, mp] { removeMotor(mp); });
    list_->insertWidget(list_->count() - 1, m.card);
    unifyControlHeights(m.card, controlHeight(this));
    m.slider->setFixedHeight(controlHeight(this));
    motors_.push_back(std::move(owned));
}

// The type decides the command range, the feedback id and which of the five control frames the
// motor lives in. A frame is shared by up to four motors, so two motors may not claim one slot.
void DjiPage::typeChanged(Motor &m) {
    const motor::DjiType type = typeOf(m);
    const QSignalBlocker b1(m.command), b2(m.slider);
    m.id->setMaximum(motor::djiMaxId(type));
    const int limit = motor::djiLimit(type);
    m.command->setRange(-limit, limit);
    m.slider->setRange(-limit, limit);
    m.slider->setSingleStep(std::max(1, limit / 100));
    m.slider->setPageStep(std::max(1, limit / 10));
    if (std::abs(m.command->value()) > limit)
        m.command->setValue(0), m.slider->setValue(0);
    m.amps->setText(QStringLiteral("%1 %2").arg(motor::djiAmps(type, m.command->value()), 0, 'f', 2)
                        .arg(type == motor::DjiType::Gm6020Voltage ? QStringLiteral("(电压原始值)") : QStringLiteral("A")));
    wave_->renameSeries(m.series, QStringLiteral("%1 · %2 · ID %3").arg(m.channel->currentText(), m.type->currentText()).arg(m.id->value()));
    m.seen = false;
    m.haveEncoder = false;
    m.rounds = 0;
    QString why;
    if (conflict(m, &why)) {
        m.enable->setChecked(false);
        report(why, true);
    }
}

// M3508 id 5..8 and GM6020 id 1..4 answer on the same feedback ids, and two motors in one control
// frame slot cannot be told apart, so a clash blocks enabling.
bool DjiPage::conflict(const Motor &m, QString *why) const {
    for (const auto &o : motors_) {
        if (o.get() == &m || o->channel->currentIndex() != m.channel->currentIndex())
            continue;
        if (motor::djiFeedbackId(typeOf(*o), o->id->value()) == motor::djiFeedbackId(typeOf(m), m.id->value())) {
            if (why)
                *why = QStringLiteral("%1 上已有电机占用反馈 ID 0x%2：M3508 的 ID 5–8 和 GM6020 的 ID 1–4 不能同时接在一条总线上")
                           .arg(m.channel->currentText())
                           .arg(motor::djiFeedbackId(typeOf(m), m.id->value()), 0, 16);
            return true;
        }
    }
    return false;
}

void DjiPage::setEnabled(Motor &m, bool on) {
    QString why;
    if (on && conflict(m, &why)) {
        report(why, true);
        const QSignalBlocker block(m.enable);
        m.enable->setChecked(false);
        return;
    }
    if (on && !link_->connected()) {
        report(QStringLiteral("请先连接串口"), true);
        const QSignalBlocker block(m.enable);
        m.enable->setChecked(false);
        return;
    }
    m.enabled = on;
    m.enable->setText(on ? QStringLiteral("停止输出") : QStringLiteral("使能输出"));
    setButtonKind(m.enable, on ? "danger" : "primary");
    // Disabling must reach the motor even when the timer is off, otherwise the last command stays latched.
    if (link_->connected())
        sendGroups();
}

void DjiPage::enableAll() {
    if (!link_->connected()) {
        report(QStringLiteral("请先连接串口"), true);
        return;
    }
    for (auto &m : motors_) {
        QString why;
        if (conflict(*m, &why)) {
            report(why, true);
            continue;
        }
        const QSignalBlocker block(m->enable);
        m->enable->setChecked(true);
        m->enabled = true;
        m->enable->setText(QStringLiteral("停止输出"));
        setButtonKind(m->enable, "danger");
    }
    sendGroups();
}

void DjiPage::zeroTurns(Motor &m) {
    m.zeroOffset += m.totalDeg;
    m.rounds = 0;
    m.haveEncoder = false;
    m.totalDeg = 0;
}

void DjiPage::removeMotor(Motor *m) {
    m->enable->setChecked(false);
    wave_->removeSeries(m->series);
    m->card->deleteLater();
    motors_.erase(std::remove_if(motors_.begin(), motors_.end(), [m](const auto &p) { return p.get() == m; }), motors_.end());
    if (link_->connected())
        sendGroups();
}

// Builds every control frame that has at least one motor and sends it. A motor that is not
// enabled contributes 0, so switching one off does not leave its last command in the frame.
void DjiPage::sendGroups() {
    std::array<std::array<qint16, 4>, motor::kDjiGroups> values{};
    std::array<int, motor::kDjiGroups> channelOf{};
    std::array<bool, motor::kDjiGroups> used{};
    std::array<int, motor::kDjiGroups> frames{};
    for (int ch = 1; ch <= 2; ++ch) {
        values = {};
        used = {};
        for (const auto &m : motors_) {
            if (m->channel->currentIndex() + 1 != ch)
                continue;
            const int g = motor::djiGroup(typeOf(*m), m->id->value());
            if (g < 0)
                continue;
            used[static_cast<size_t>(g)] = true;
            values[static_cast<size_t>(g)][static_cast<size_t>(motor::djiSlot(m->id->value()))] =
                m->enabled ? static_cast<qint16>(m->command->value()) : qint16(0);
        }
        for (int g = 0; g < motor::kDjiGroups; ++g) {
            if (!used[static_cast<size_t>(g)])
                continue;
            QString error;
            if (!link_->sendFrame(ch, motor::djiGroupId(g), false, motor::djiFrame(values[static_cast<size_t>(g)].data()), &error)) {
                timer_.stop();
                sendToggle_->setText(QStringLiteral("开始周期发送"));
                setButtonKind(sendToggle_, "");
                report(error, true);
                return;
            }
        }
    }
    (void)channelOf;
    (void)frames;
}

void DjiPage::tick() {
    if (!link_->connected())
        return;
    sendGroups();
    const double now = link_->nowSeconds();
    for (auto &m : motors_) {
        const bool offline = m->seen && now - m->lastRx > 0.3;
        m->warn->setVisible(offline);
        if (offline)
            m->warn->setText(QStringLiteral("● 离线")), setProp(m->warn, "state", "error");
    }
}

DjiPage::Motor *DjiPage::find(int channel, quint32 feedbackId) {
    for (auto &m : motors_)
        if (m->channel->currentIndex() + 1 == channel && motor::djiFeedbackId(typeOf(*m), m->id->value()) == feedbackId)
            return m.get();
    return nullptr;
}

void DjiPage::onFrame(int channel, quint32 id, bool extended, const QByteArray &data, double time) {
    if (extended || id < 0x201 || id > 0x20B)
        return;
    Motor *m = find(channel, id);
    motor::DjiFeedback fb;
    if (!m || !motor::djiDecode(data, fb))
        return;
    // Multi-turn angle: count wraps of the 13-bit encoder.
    if (m->haveEncoder) {
        const int delta = fb.encoder - m->lastEncoder;
        if (delta > 4096)
            --m->rounds;
        else if (delta < -4096)
            ++m->rounds;
    }
    m->haveEncoder = true;
    m->lastEncoder = fb.encoder;
    m->totalDeg = (m->rounds * 8192.0 + fb.encoder) * 360.0 / 8192.0;
    const double shown = m->totalDeg + 0.0;
    m->seen = true;
    m->lastRx = time;
    m->warn->hide();

    const motor::DjiType type = typeOf(*m);
    m->angle->setText(QStringLiteral("%1°").arg(shown, 9, 'f', 1));
    m->speed->setText(QStringLiteral("%1 rpm").arg(fb.rpm, 6));
    m->current->setText(QStringLiteral("%1 (%2 A)").arg(fb.current, 6).arg(motor::djiAmps(type, fb.current), 0, 'f', 2));
    m->temp->setText(type == motor::DjiType::M2006 ? QStringLiteral("—") : QStringLiteral("%1 ℃").arg(fb.temperature));
    wave_->append(m->series, 0, time, shown);
    wave_->append(m->series, 1, time, fb.rpm);
    wave_->append(m->series, 2, time, fb.current);
    if (type != motor::DjiType::M2006)  // C610 sends no temperature byte
        wave_->append(m->series, 3, time, fb.temperature);
}

void DjiPage::onConnectionChanged(bool connected) {
    if (!connected) {
        for (auto &m : motors_) {
            const QSignalBlocker block(m->enable);
            m->enable->setChecked(false);
            m->enabled = false;
            m->enable->setText(QStringLiteral("使能输出"));
            setButtonKind(m->enable, "primary");
            m->seen = false;
            m->warn->hide();
        }
        timer_.stop();
        sendToggle_->setText(QStringLiteral("开始周期发送"));
        setButtonKind(sendToggle_, "");
    }
    wave_->clear();
}

// Zero every command and send it once before anything else happens, so the motors stop even if the
// port is about to close.
void DjiPage::stopAll() {
    timer_.stop();
    sendToggle_->setText(QStringLiteral("开始周期发送"));
    setButtonKind(sendToggle_, "");
    for (auto &m : motors_) {
        const QSignalBlocker block(m->enable);
        m->enable->setChecked(false);
        m->enabled = false;
        m->enable->setText(QStringLiteral("使能输出"));
        setButtonKind(m->enable, "primary");
    }
    if (link_->connected())
        sendGroups();
}

}  // namespace dingcan
