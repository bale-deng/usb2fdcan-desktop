#include "dmpage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>
#include <algorithm>
#include <deque>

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
    enableAllButton_ = new QPushButton(QStringLiteral("全部使能"), this);
    setButtonKind(enableAllButton_, "primary");
    stopAllButton_ = new QPushButton(QStringLiteral("全部失能"), this);
    setButtonKind(stopAllButton_, "danger");
    head->addWidget(add);
    head->addWidget(makeLabel(QStringLiteral("发送周期"), "muted", this));
    head->addWidget(period_);
    head->addWidget(sendToggle_);
    head->addWidget(enableAllButton_);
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
    connect(enableAllButton_, &QPushButton::clicked, this, &DmPage::enableAll);
    connect(stopAllButton_, &QPushButton::clicked, this, &DmPage::stopAll);
    connect(&timer_, &QTimer::timeout, this, &DmPage::tick);
    connect(period_, &QSpinBox::valueChanged, this, [this](int ms) {
        if (timer_.isActive())
            timer_.setInterval(ms);
    });
    addMotor();
    unifyControlHeights(this, controlHeight(this));
}

const motor::DmRange &DmPage::range(const Motor &m) const {
    const int idx = m.model->currentIndex();
    if (idx >= 0 && idx < motor::kDmModelCount)
        return motor::kDmModels[idx];
    return m.customRange;
}

void DmPage::updateRanges(Motor &m) {
    const motor::DmRange &r = range(m);
    m.p->setRange(-r.p, r.p);
    m.v->setRange(-r.v, r.v);
    m.t->setRange(-r.t, r.t);
}

void DmPage::refreshConflicts() {
    for (auto &m : motors_) {
        bool dup = false;
        for (const auto &o : motors_) {
            if (o.get() != m.get() && o->channel->currentIndex() == m->channel->currentIndex() &&
                o->canId->value() == m->canId->value()) {
                dup = true;
                break;
            }
        }
        m->warn->setVisible(dup);
        if (dup) {
            m->warn->setText(QStringLiteral("● ID 冲突"));
            setProp(m->warn, "state", "error");
        }
    }
}

void DmPage::addMotor() {
    auto owned = std::make_unique<Motor>();
    Motor &m = *owned;
    const int em = fontMetrics().height();
    QVBoxLayout *cl;
    m.card = makeCard(cl, this);
    m.slot = nextSlot_++;

    // Auto-pick the next unused CAN ID and Master ID on CAN1 so multi-motor setup works out of the box.
    QSet<int> usedCan, usedMaster;
    for (const auto &o : motors_) {
        if (o->channel->currentIndex() == 0) {
            usedCan.insert(o->canId->value());
            usedMaster.insert(o->masterId->value());
        }
    }
    int nextCan = 1;
    while (usedCan.contains(nextCan) && nextCan < 255)
        ++nextCan;
    int nextMaster = 0x11;
    while (usedMaster.contains(nextMaster) && nextMaster < 0x7ff)
        ++nextMaster;

    // Row 1: identity and control mode.
    m.channel = new QComboBox(m.card);
    m.channel->addItems({QStringLiteral("CAN1"), QStringLiteral("CAN2")});
    m.model = new QComboBox(m.card);
    for (int i = 0; i < motor::kDmModelCount; ++i)
        m.model->addItem(QString::fromUtf8(motor::kDmModels[i].name));
    m.model->addItem(QStringLiteral("自定义"));
    m.model->setCurrentIndex(7);  // DM10010L, the motor the demo is written for
    m.canId = new QSpinBox(m.card);
    m.canId->setRange(1, 255);
    m.canId->setValue(nextCan);
    m.canId->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m.masterId = new QSpinBox(m.card);
    m.masterId->setRange(0, 0x7ff);
    m.masterId->setValue(nextMaster);
    m.masterId->setDisplayIntegerBase(16);
    m.masterId->setPrefix(QStringLiteral("0x"));
    m.masterId->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m.mode = new QComboBox(m.card);
    m.mode->addItems({QStringLiteral("MIT"), QStringLiteral("位置速度"), QStringLiteral("速度")});
    m.active = new QCheckBox(QStringLiteral("参与发送"), m.card);
    m.active->setChecked(true);
    auto *top = new QHBoxLayout;
    top->setSpacing(em / 2);
    top->addWidget(field(QStringLiteral("通道"), m.channel), 1);
    top->addWidget(field(QStringLiteral("型号"), m.model), 2);
    top->addWidget(field(QStringLiteral("电机 ID"), m.canId), 1);
    top->addWidget(field(QStringLiteral("Master ID"), m.masterId), 1);
    top->addWidget(field(QStringLiteral("控制模式"), m.mode), 2);
    top->addWidget(m.active);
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

    // Row 3: state buttons, config dialog, and the live readout.
    m.enable = new QPushButton(QStringLiteral("使能"), m.card);
    setButtonKind(m.enable, "primary");
    m.disable = new QPushButton(QStringLiteral("失能"), m.card);
    auto *zero = new QPushButton(QStringLiteral("设零点"), m.card);
    auto *clearErr = new QPushButton(QStringLiteral("清除故障"), m.card);
    auto *config = new QPushButton(QStringLiteral("配置"), m.card);
    auto *remove = new QPushButton(QStringLiteral("移除"), m.card);
    setButtonKind(remove, "danger");
    m.state = makeLabel(QStringLiteral("● 无反馈"), "pill", m.card);
    m.warn = makeLabel(QString(), "pill", m.card);
    m.warn->hide();
    m.readout = new QLabel(m.card);
    m.readout->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    auto *bottom = new QHBoxLayout;
    bottom->setSpacing(em / 2);
    bottom->addWidget(m.enable);
    bottom->addWidget(m.disable);
    bottom->addWidget(zero);
    bottom->addWidget(clearErr);
    bottom->addWidget(config);
    bottom->addWidget(m.state);
    bottom->addWidget(m.warn);
    bottom->addWidget(m.readout, 1);
    bottom->addWidget(remove);
    cl->addLayout(bottom);

    m.series = wave_->addSeries(QStringLiteral("电机 %1").arg(m.slot + 1), m.slot);
    Motor *mp = &m;
    connect(m.mode, &QComboBox::currentIndexChanged, this, [this, mp] { setMode(*mp); });
    connect(m.model, &QComboBox::currentIndexChanged, this, [this, mp] { updateRanges(*mp); });
    const auto relabel = [this, mp] {
        wave_->renameSeries(mp->series, QStringLiteral("%1 · %2 · ID %3")
                                            .arg(mp->channel->currentText(), mp->model->currentText())
                                            .arg(mp->canId->value()));
        refreshConflicts();
    };
    connect(m.channel, &QComboBox::currentIndexChanged, this, relabel);
    connect(m.model, &QComboBox::currentIndexChanged, this, relabel);
    connect(m.canId, &QSpinBox::valueChanged, this, relabel);
    connect(m.enable, &QPushButton::clicked, this, [this, mp] { sendCommand(*mp, motor::kDmEnable); });
    connect(m.disable, &QPushButton::clicked, this, [this, mp] { sendCommand(*mp, motor::kDmDisable); });
    connect(zero, &QPushButton::clicked, this, [this, mp] { sendCommand(*mp, motor::kDmZero); });
    connect(clearErr, &QPushButton::clicked, this, [this, mp] { sendCommand(*mp, motor::kDmClearError); });
    connect(config, &QPushButton::clicked, this, [this, mp] { openConfig(*mp); });
    connect(remove, &QPushButton::clicked, this, [this, mp] { removeMotor(mp); });
    for (QDoubleSpinBox *box : {m.p, m.v, m.kp, m.kd, m.t})
        connect(box, &QDoubleSpinBox::editingFinished, this, [this, mp] {
            if (!timer_.isActive() && mp->enabled)
                sendControl(*mp);  // a typed change goes out at once, so it can be tried without the timer
        });
    relabel();
    updateRanges(m);
    setMode(m);
    list_->insertWidget(list_->count() - 1, m.card);
    unifyControlHeights(m.card, controlHeight(this));
    motors_.push_back(std::move(owned));
    refreshConflicts();
}

void DmPage::removeMotor(Motor *m) {
    if (m->enabled)
        sendCommand(*m, motor::kDmDisable);
    wave_->removeSeries(m->series);
    m->card->deleteLater();
    motors_.erase(std::remove_if(motors_.begin(), motors_.end(), [m](const auto &p) { return p.get() == m; }), motors_.end());
    refreshConflicts();
}

void DmPage::openConfig(Motor &m) {
    const int em = fontMetrics().height();
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("达妙电机配置 · %1 · ID %2").arg(m.channel->currentText()).arg(m.canId->value()));
    dlg.setMinimumWidth(em * 46);
    auto *root = new QVBoxLayout(&dlg);
    root->setContentsMargins(em, em, em, em);
    root->setSpacing(em * 3 / 4);

    // ---- 1. Local card & mapping settings ----
    auto *localBox = new QGroupBox(QStringLiteral("本地控制与映射参数"), &dlg);
    auto *localLayout = new QVBoxLayout(localBox);
    localLayout->setSpacing(em / 2);

    auto *chBox = new QComboBox(localBox);
    chBox->addItems({QStringLiteral("CAN1"), QStringLiteral("CAN2")});
    chBox->setCurrentIndex(m.channel->currentIndex());

    auto *modelBox = new QComboBox(localBox);
    for (int i = 0; i < motor::kDmModelCount; ++i)
        modelBox->addItem(QString::fromUtf8(motor::kDmModels[i].name));
    modelBox->addItem(QStringLiteral("自定义"));
    modelBox->setCurrentIndex(m.model->currentIndex());

    auto *canSpin = new QSpinBox(localBox);
    canSpin->setRange(1, 255);
    canSpin->setValue(m.canId->value());
    canSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);

    auto *mstSpin = new QSpinBox(localBox);
    mstSpin->setRange(0, 0x7ff);
    mstSpin->setDisplayIntegerBase(16);
    mstSpin->setPrefix(QStringLiteral("0x"));
    mstSpin->setValue(m.masterId->value());
    mstSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);

    auto *row1 = new QHBoxLayout;
    row1->setSpacing(em / 2);
    row1->addWidget(field(QStringLiteral("通道"), chBox), 1);
    row1->addWidget(field(QStringLiteral("型号预设"), modelBox), 2);
    row1->addWidget(field(QStringLiteral("本地电机 ID"), canSpin), 1);
    row1->addWidget(field(QStringLiteral("本地 Master ID"), mstSpin), 1);
    localLayout->addLayout(row1);

    const motor::DmRange &curR = range(m);
    auto *pmaxLocal = spin(0.1, 1000.0, curR.p, 3, 0.5, localBox);
    auto *vmaxLocal = spin(0.1, 1000.0, curR.v, 3, 1.0, localBox);
    auto *tmaxLocal = spin(0.1, 1000.0, curR.t, 3, 1.0, localBox);
    auto *applyLocal = new QPushButton(QStringLiteral("应用本地设置"), localBox);
    setButtonKind(applyLocal, "primary");

    const auto syncLocalInputs = [modelBox, pmaxLocal, vmaxLocal, tmaxLocal, &m] {
        const int idx = modelBox->currentIndex();
        const bool custom = idx >= motor::kDmModelCount;
        const motor::DmRange r = custom ? m.customRange : motor::kDmModels[idx];
        pmaxLocal->setValue(r.p);
        vmaxLocal->setValue(r.v);
        tmaxLocal->setValue(r.t);
        pmaxLocal->setEnabled(custom);
        vmaxLocal->setEnabled(custom);
        tmaxLocal->setEnabled(custom);
    };
    syncLocalInputs();
    connect(modelBox, &QComboBox::currentIndexChanged, &dlg, syncLocalInputs);

    auto *row2 = new QHBoxLayout;
    row2->setSpacing(em / 2);
    row2->addWidget(field(QStringLiteral("位置映射 ±PMAX (rad)"), pmaxLocal), 1);
    row2->addWidget(field(QStringLiteral("速度映射 ±VMAX (rad/s)"), vmaxLocal), 1);
    row2->addWidget(field(QStringLiteral("力矩映射 ±TMAX (N·m)"), tmaxLocal), 1);
    row2->addWidget(applyLocal, 0, Qt::AlignBottom);
    localLayout->addLayout(row2);
    root->addWidget(localBox);

    // ---- 2. Online 0x7FF parameter read/write ----
    auto *onlineBox = new QGroupBox(QStringLiteral("在线参数配置（0x7FF 协议 · 建议先失能）"), &dlg);
    auto *onlineLayout = new QVBoxLayout(onlineBox);
    onlineLayout->setSpacing(em / 2);

    auto *statusLab = makeLabel(link_->connected() ? QStringLiteral("● 就绪") : QStringLiteral("● 串口未连接，仅可调整本地设置"),
                                "pill", onlineBox);
    if (!link_->connected())
        setProp(statusLab, "state", "error");
    auto *readAllBtn = new QPushButton(QStringLiteral("一键读取常用参数"), onlineBox);
    auto *syncRangeBtn = new QPushButton(QStringLiteral("同步量程到卡片"), onlineBox);
    auto *saveFlashBtn = new QPushButton(QStringLiteral("保存到 Flash"), onlineBox);
    setButtonKind(saveFlashBtn, "danger");

    auto *onlineBar = new QHBoxLayout;
    onlineBar->setSpacing(em / 2);
    onlineBar->addWidget(statusLab, 1);
    onlineBar->addWidget(readAllBtn);
    onlineBar->addWidget(syncRangeBtn);
    onlineBar->addWidget(saveFlashBtn);
    onlineLayout->addLayout(onlineBar);

    auto *grid = new QGridLayout;
    grid->setSpacing(em / 2);

    auto *escSpin = new QSpinBox(onlineBox);
    escSpin->setRange(1, 255);
    escSpin->setValue(m.canId->value());
    escSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);

    auto *mstRegSpin = new QSpinBox(onlineBox);
    mstRegSpin->setRange(0, 0x7ff);
    mstRegSpin->setDisplayIntegerBase(16);
    mstRegSpin->setPrefix(QStringLiteral("0x"));
    mstRegSpin->setValue(m.masterId->value());
    mstRegSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);

    auto *ctrlModeBox = new QComboBox(onlineBox);
    ctrlModeBox->addItem(QStringLiteral("1 · MIT"), 1);
    ctrlModeBox->addItem(QStringLiteral("2 · 位置速度"), 2);
    ctrlModeBox->addItem(QStringLiteral("3 · 速度"), 3);
    ctrlModeBox->setCurrentIndex(m.mode->currentIndex());

    auto *pmaxReg = spin(0.1, 1000.0, curR.p, 3, 0.5, onlineBox);
    auto *vmaxReg = spin(0.1, 1000.0, curR.v, 3, 1.0, onlineBox);
    auto *tmaxReg = spin(0.1, 1000.0, curR.t, 3, 1.0, onlineBox);
    auto *uvReg = spin(0.0, 200.0, 10.0, 2, 0.5, onlineBox);
    auto *otReg = spin(0.0, 200.0, 120.0, 1, 5.0, onlineBox);
    auto *ocReg = spin(0.0, 200.0, 20.0, 2, 0.5, onlineBox);

    bool waiting = false;
    int pendingTargetId = m.canId->value();
    QTimer replyTimeout(&dlg);
    replyTimeout.setSingleShot(true);
    replyTimeout.setInterval(600);
    std::deque<quint8> readQueue;
    QTimer queueTimer(&dlg);
    queueTimer.setInterval(70);

    const auto setOpStatus = [statusLab](const QString &text, const char *state) {
        statusLab->setText(QStringLiteral("● ") + text);
        setProp(statusLab, "state", state);
    };

    const auto sendParam = [&](int targetId, const QByteArray &payload, const QString &desc) {
        if (!link_->connected()) {
            setOpStatus(QStringLiteral("请先连接串口"), "error");
            return false;
        }
        QString err;
        if (!link_->sendFrame(chBox->currentIndex() + 1, motor::kDmParamId, false, payload, &err)) {
            setOpStatus(err, "error");
            return false;
        }
        waiting = true;
        pendingTargetId = targetId;
        replyTimeout.start();
        setOpStatus(QStringLiteral("已发送: ") + desc, "");
        return true;
    };

    connect(&replyTimeout, &QTimer::timeout, &dlg, [&] {
        if (waiting) {
            waiting = false;
            setOpStatus(QStringLiteral("参数应答超时（请确认电机已上电且波特率/ID正确）"), "error");
        }
    });

    const auto addRegRow = [&](int row, quint8 rid, const QString &labelText, QWidget *editor,
                               std::function<void()> onWrite) {
        grid->addWidget(makeLabel(labelText, "muted", onlineBox), row, 0);
        grid->addWidget(editor, row, 1);
        auto *rBtn = new QPushButton(QStringLiteral("读取"), onlineBox);
        auto *wBtn = new QPushButton(QStringLiteral("写入"), onlineBox);
        grid->addWidget(rBtn, row, 2);
        grid->addWidget(wBtn, row, 3);
        connect(rBtn, &QPushButton::clicked, &dlg, [&, rid, labelText] {
            sendParam(canSpin->value(), motor::dmParamRead(canSpin->value(), rid),
                      QStringLiteral("读 %1").arg(labelText));
        });
        connect(wBtn, &QPushButton::clicked, &dlg, std::move(onWrite));
    };

    addRegRow(0, 0x08, QStringLiteral("0x08 ESC_ID (接收 ID)"), escSpin, [&] {
        const int oldId = canSpin->value();
        const int newId = escSpin->value();
        if (sendParam(oldId, motor::dmParamWriteU32(oldId, 0x08, static_cast<quint32>(newId)),
                      QStringLiteral("写 ESC_ID=%1").arg(newId))) {
            pendingTargetId = newId;
            canSpin->setValue(newId);
            m.canId->setValue(newId);
        }
    });
    addRegRow(1, 0x07, QStringLiteral("0x07 MST_ID (Master ID)"), mstRegSpin, [&] {
        const int newMst = mstRegSpin->value();
        if (sendParam(canSpin->value(), motor::dmParamWriteU32(canSpin->value(), 0x07, static_cast<quint32>(newMst)),
                      QStringLiteral("写 MST_ID=0x%1").arg(newMst, 0, 16).toUpper())) {
            mstSpin->setValue(newMst);
            m.masterId->setValue(newMst);
        }
    });
    addRegRow(2, 0x0A, QStringLiteral("0x0A CTRL_MODE (控制模式)"), ctrlModeBox, [&] {
        const quint32 modeVal = static_cast<quint32>(ctrlModeBox->currentData().toInt());
        if (sendParam(canSpin->value(), motor::dmParamWriteU32(canSpin->value(), 0x0A, modeVal),
                      QStringLiteral("写 CTRL_MODE=%1").arg(modeVal))) {
            m.mode->setCurrentIndex(ctrlModeBox->currentIndex());
        }
    });
    addRegRow(3, 0x15, QStringLiteral("0x15 PMAX (位置上限 rad)"), pmaxReg, [&] {
        sendParam(canSpin->value(), motor::dmParamWriteFloat(canSpin->value(), 0x15, static_cast<float>(pmaxReg->value())),
                  QStringLiteral("写 PMAX"));
    });
    addRegRow(4, 0x16, QStringLiteral("0x16 VMAX (速度上限 rad/s)"), vmaxReg, [&] {
        sendParam(canSpin->value(), motor::dmParamWriteFloat(canSpin->value(), 0x16, static_cast<float>(vmaxReg->value())),
                  QStringLiteral("写 VMAX"));
    });
    addRegRow(5, 0x17, QStringLiteral("0x17 TMAX (力矩上限 N·m)"), tmaxReg, [&] {
        sendParam(canSpin->value(), motor::dmParamWriteFloat(canSpin->value(), 0x17, static_cast<float>(tmaxReg->value())),
                  QStringLiteral("写 TMAX"));
    });
    addRegRow(6, 0x00, QStringLiteral("0x00 UV_Value (欠压 V)"), uvReg, [&] {
        sendParam(canSpin->value(), motor::dmParamWriteFloat(canSpin->value(), 0x00, static_cast<float>(uvReg->value())),
                  QStringLiteral("写 UV_Value"));
    });
    addRegRow(7, 0x02, QStringLiteral("0x02 OT_Value (过温 ℃)"), otReg, [&] {
        sendParam(canSpin->value(), motor::dmParamWriteFloat(canSpin->value(), 0x02, static_cast<float>(otReg->value())),
                  QStringLiteral("写 OT_Value"));
    });
    addRegRow(8, 0x03, QStringLiteral("0x03 OC_Value (过流 A)"), ocReg, [&] {
        sendParam(canSpin->value(), motor::dmParamWriteFloat(canSpin->value(), 0x03, static_cast<float>(ocReg->value())),
                  QStringLiteral("写 OC_Value"));
    });
    grid->setColumnStretch(1, 1);
    onlineLayout->addLayout(grid);

    // Generic register row
    auto *genBox = new QComboBox(onlineBox);
    for (int i = 0; i < motor::kDmRegCount; ++i) {
        const auto &reg = motor::kDmRegs[i];
        genBox->addItem(QStringLiteral("0x%1 %2 · %3")
                            .arg(reg.rid, 2, 16, QLatin1Char('0'))
                            .toUpper()
                            .arg(QString::fromUtf8(reg.name), QString::fromUtf8(reg.desc)),
                        reg.rid);
    }
    auto *genRid = new QSpinBox(onlineBox);
    genRid->setRange(0, 0xff);
    genRid->setDisplayIntegerBase(16);
    genRid->setPrefix(QStringLiteral("0x"));
    genRid->setValue(motor::kDmRegs[0].rid);
    genRid->setButtonSymbols(QAbstractSpinBox::NoButtons);
    auto *genType = new QComboBox(onlineBox);
    genType->addItems({QStringLiteral("float"), QStringLiteral("uint32")});
    auto *genVal = new QLineEdit(QStringLiteral("0"), onlineBox);
    auto *genRead = new QPushButton(QStringLiteral("读取"), onlineBox);
    auto *genWrite = new QPushButton(QStringLiteral("写入"), onlineBox);

    connect(genBox, &QComboBox::currentIndexChanged, &dlg, [&](int idx) {
        if (idx >= 0 && idx < motor::kDmRegCount) {
            genRid->setValue(motor::kDmRegs[idx].rid);
            genType->setCurrentIndex(motor::kDmRegs[idx].isFloat ? 0 : 1);
        }
    });
    connect(genRead, &QPushButton::clicked, &dlg, [&] {
        sendParam(canSpin->value(), motor::dmParamRead(canSpin->value(), static_cast<quint8>(genRid->value())),
                  QStringLiteral("读 RID 0x%1").arg(genRid->value(), 2, 16, QLatin1Char('0')).toUpper());
    });
    connect(genWrite, &QPushButton::clicked, &dlg, [&] {
        bool ok = false;
        const quint8 rid = static_cast<quint8>(genRid->value());
        if (genType->currentIndex() == 0) {
            const float val = genVal->text().trimmed().toFloat(&ok);
            if (!ok) {
                setOpStatus(QStringLiteral("请输入合法浮点数"), "error");
                return;
            }
            sendParam(canSpin->value(), motor::dmParamWriteFloat(canSpin->value(), rid, val),
                      QStringLiteral("写 RID 0x%1").arg(rid, 2, 16, QLatin1Char('0')).toUpper());
        } else {
            const quint32 val = genVal->text().trimmed().toUInt(&ok, 0);
            if (!ok) {
                setOpStatus(QStringLiteral("请输入合法整数（支持 0x 前缀）"), "error");
                return;
            }
            sendParam(canSpin->value(), motor::dmParamWriteU32(canSpin->value(), rid, val),
                      QStringLiteral("写 RID 0x%1").arg(rid, 2, 16, QLatin1Char('0')).toUpper());
        }
    });

    auto *genRow = new QHBoxLayout;
    genRow->setSpacing(em / 2);
    genRow->addWidget(field(QStringLiteral("通用寄存器"), genBox), 3);
    genRow->addWidget(field(QStringLiteral("RID"), genRid), 1);
    genRow->addWidget(field(QStringLiteral("类型"), genType), 1);
    genRow->addWidget(field(QStringLiteral("数值"), genVal), 1);
    genRow->addWidget(genRead, 0, Qt::AlignBottom);
    genRow->addWidget(genWrite, 0, Qt::AlignBottom);
    onlineLayout->addLayout(genRow);
    root->addWidget(onlineBox);

    connect(&queueTimer, &QTimer::timeout, &dlg, [&] {
        if (readQueue.empty()) {
            queueTimer.stop();
            return;
        }
        const quint8 rid = readQueue.front();
        readQueue.pop_front();
        if (!sendParam(canSpin->value(), motor::dmParamRead(canSpin->value(), rid),
                       QStringLiteral("读寄存器 0x%1").arg(rid, 2, 16, QLatin1Char('0')).toUpper())) {
            readQueue.clear();
            queueTimer.stop();
        }
    });

    connect(readAllBtn, &QPushButton::clicked, &dlg, [&] {
        if (!link_->connected()) {
            setOpStatus(QStringLiteral("请先连接串口"), "error");
            return;
        }
        readQueue = {0x08, 0x07, 0x0A, 0x15, 0x16, 0x17, 0x00, 0x02, 0x03};
        queueTimer.start();
    });

    connect(syncRangeBtn, &QPushButton::clicked, &dlg, [&] {
        modelBox->setCurrentIndex(motor::kDmModelCount);
        pmaxLocal->setValue(pmaxReg->value());
        vmaxLocal->setValue(vmaxReg->value());
        tmaxLocal->setValue(tmaxReg->value());
        m.model->setCurrentIndex(motor::kDmModelCount);
        m.customRange.p = static_cast<float>(pmaxReg->value());
        m.customRange.v = static_cast<float>(vmaxReg->value());
        m.customRange.t = static_cast<float>(tmaxReg->value());
        updateRanges(m);
        setOpStatus(QStringLiteral("已同步在线 PMAX/VMAX/TMAX 到本地卡片"), "ok");
    });

    connect(saveFlashBtn, &QPushButton::clicked, &dlg, [&] {
        if (m.enabled && link_->connected())
            sendCommand(m, motor::kDmDisable);
        sendParam(canSpin->value(), motor::dmParamSave(canSpin->value()), QStringLiteral("保存参数到 Flash"));
    });

    connect(applyLocal, &QPushButton::clicked, &dlg, [&] {
        m.channel->setCurrentIndex(chBox->currentIndex());
        m.canId->setValue(canSpin->value());
        m.masterId->setValue(mstSpin->value());
        if (modelBox->currentIndex() >= motor::kDmModelCount) {
            m.customRange.p = static_cast<float>(pmaxLocal->value());
            m.customRange.v = static_cast<float>(vmaxLocal->value());
            m.customRange.t = static_cast<float>(tmaxLocal->value());
        }
        m.model->setCurrentIndex(modelBox->currentIndex());
        updateRanges(m);
        refreshConflicts();
        dlg.setWindowTitle(QStringLiteral("达妙电机配置 · %1 · ID %2").arg(m.channel->currentText()).arg(m.canId->value()));
        setOpStatus(QStringLiteral("本地设置已应用"), "ok");
    });

    auto *closeRow = new QHBoxLayout;
    closeRow->addStretch(1);
    auto *closeBtn = new QPushButton(QStringLiteral("关闭"), &dlg);
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    closeRow->addWidget(closeBtn);
    root->addLayout(closeRow);

    paramHook_ = [&](int channel, const motor::DmParamReply &r) {
        if (channel != chBox->currentIndex() + 1)
            return false;
        if (!waiting && readQueue.empty())
            return false;
        if (r.canId != pendingTargetId && r.canId != canSpin->value() && r.canId != m.canId->value())
            return false;
        waiting = false;
        replyTimeout.stop();
        if (r.op == motor::kDmParamSave) {
            setOpStatus(QStringLiteral("已保存到 Flash"), "ok");
            return true;
        }
        switch (r.rid) {
        case 0x08: escSpin->setValue(std::clamp(static_cast<int>(r.rawU32), 1, 255)); break;
        case 0x07: mstRegSpin->setValue(std::clamp(static_cast<int>(r.rawU32), 0, 0x7ff)); break;
        case 0x0A:
            if (r.rawU32 >= 1 && r.rawU32 <= 3)
                ctrlModeBox->setCurrentIndex(static_cast<int>(r.rawU32) - 1);
            break;
        case 0x15: pmaxReg->setValue(r.rawFloat); break;
        case 0x16: vmaxReg->setValue(r.rawFloat); break;
        case 0x17: tmaxReg->setValue(r.rawFloat); break;
        case 0x00: uvReg->setValue(r.rawFloat); break;
        case 0x02: otReg->setValue(r.rawFloat); break;
        case 0x03: ocReg->setValue(r.rawFloat); break;
        default: break;
        }
        if (genRid->value() == r.rid)
            genVal->setText(genType->currentIndex() == 0 ? QString::number(r.rawFloat, 'g', 6) : QString::number(r.rawU32));
        setOpStatus(QStringLiteral("应答 RID 0x%1 = %2 (u32: %3)")
                        .arg(r.rid, 2, 16, QLatin1Char('0'))
                        .toUpper()
                        .arg(r.rawFloat, 0, 'g', 6)
                        .arg(r.rawU32),
                    "ok");
        return true;
    };

    unifyControlHeights(&dlg, controlHeight(this));
    dlg.exec();
    paramHook_ = nullptr;
}

void DmPage::setMode(Motor &m) {
    const int mode = m.mode->currentIndex();
    m.mitFields->setVisible(mode == 0);
    m.p->parentWidget()->setVisible(mode != 2);
    m.v->parentWidget()->setVisible(true);
}

DmPage::Motor *DmPage::find(int channel, quint32 id, const QByteArray &data) {
    const int fbCanId = data.isEmpty() ? -1 : (static_cast<quint8>(data[0]) & 0x0f);
    for (auto &m : motors_)
        if (m->channel->currentIndex() + 1 == channel && static_cast<quint32>(m->masterId->value()) == id &&
            (m->canId->value() & 0x0f) == fbCanId)
            return m.get();
    Motor *unique = nullptr;
    int count = 0;
    for (auto &m : motors_) {
        if (m->channel->currentIndex() + 1 == channel && static_cast<quint32>(m->masterId->value()) == id) {
            unique = m.get();
            ++count;
        }
    }
    return count == 1 ? unique : nullptr;
}

void DmPage::enableAll() {
    if (!link_->connected()) {
        report(QStringLiteral("请先连接串口"), true);
        return;
    }
    for (auto &m : motors_)
        if (m->active->isChecked())
            sendCommand(*m, motor::kDmEnable);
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
        if (!m->active->isChecked())
            continue;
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
    if (paramHook_) {
        motor::DmParamReply reply;
        if (motor::dmDecodeParamReply(data, reply) && paramHook_(channel, reply))
            return;
    }
    Motor *m = find(channel, id, data);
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
