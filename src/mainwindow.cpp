#include "mainwindow.h"

#include <QApplication>
#include <QBoxLayout>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QFontDatabase>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QKeyEvent>
#include <QStandardItemModel>
#include <QStyle>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QScrollArea>
#include <QScrollBar>
#ifdef _WIN32
#include <QSerialPortInfo>
#endif
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QToolButton>
#include <QVBoxLayout>

#include "bustable.h"
#include "framemodel.h"
#include "dmpage.h"
#include "djipage.h"
#include "drawer.h"
#include "htpage.h"
#include "loadbar.h"
#include "theme.h"

namespace dingcan {
namespace {

constexpr quint64 kCapacity = 1000000;
const char *const kModes[] = {"Classic CAN", "CAN FD", "CAN FD + BRS"};
const char *const kModesShort[] = {"Classic", "FD", "FD+BRS"};

void repolish(QWidget *w) {
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->update();
}

void setProp(QWidget *w, const char *name, const QVariant &value) {
    if (w->property(name) == value)
        return;
    w->setProperty(name, value);
    repolish(w);
}

QLabel *makeLabel(const QString &text, const char *role, QWidget *parent = nullptr) {
    auto *l = new QLabel(text, parent);
    l->setProperty("role", role);
    if (QByteArray(role) == "pill")
        l->setAlignment(Qt::AlignCenter);
    return l;
}

// A rounded surface. The returned layout is the card's content layout.
QFrame *makeCard(QVBoxLayout *&layout, QWidget *parent = nullptr) {
    auto *card = new QFrame(parent);
    card->setObjectName(QStringLiteral("card"));
    layout = new QVBoxLayout(card);
    const int em = card->fontMetrics().height();
    layout->setContentsMargins(em, em * 3 / 4, em, em);
    layout->setSpacing(em * 3 / 4);
    return card;
}

// Caption above a control, as on the web tool.
QWidget *field(const QString &caption, QWidget *control, QLabel **captionOut = nullptr) {
    auto *w = new QWidget;
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(w->fontMetrics().height() / 5);
    auto *c = makeLabel(caption, "muted", w);
    c->setFixedHeight(w->fontMetrics().height());
    l->addWidget(c);
    l->addWidget(control);
    if (captionOut)
        *captionOut = c;
    return w;
}

void setButtonKind(QPushButton *b, const char *kind) { setProp(b, "kind", kind); }

}  // namespace

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), model_(new FrameModel(kCapacity, this)) {
    setWindowTitle(QStringLiteral("DingLab · USB2FDCAN"));
    QSettings settings;
    dark_ = settings.value(QStringLiteral("ui/dark"), true).toBool();
    applyTheme(dark_);

    auto *central = new QWidget(this);
    central->setObjectName(QStringLiteral("root"));
    auto *root = new QVBoxLayout(central);
    const int em = fontMetrics().height();
    loadClock_.start();
    ctrlH_ = em * 9 / 5 + 2;  // one height for every button, field, combo box and pill
    root->setContentsMargins(em, em * 3 / 4, em, em / 2);
    root->setSpacing(em * 3 / 4);
    root->addWidget(buildHeader());
    root->addWidget(buildConnection());
    // Cards are separated by draggable handles: channels above bus data, CAN1 beside CAN2.
    vertSplit_ = new QSplitter(Qt::Vertical, this);
    vertSplit_->setChildrenCollapsible(false);
    vertSplit_->setHandleWidth(em * 3 / 4);
    vertSplit_->addWidget(buildConfig());
    vertSplit_->addWidget(buildBus());
    vertSplit_->setStretchFactor(0, 0);
    vertSplit_->setStretchFactor(1, 1);
    root->addWidget(vertSplit_, 1);
    // Scrolls instead of squashing the cards when the window is smaller than the content.
    scroll_ = new QScrollArea(this);
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->setWidget(central);
    scroll_->installEventFilter(this);
    mainSplit_ = new QSplitter(Qt::Horizontal, this);
    mainSplit_->setChildrenCollapsible(false);
    mainSplit_->setHandleWidth(em * 3 / 4);
    mainSplit_->addWidget(scroll_);
    setCentralWidget(mainSplit_);

    counts_ = new QLabel(this);
    message_ = new QLabel(this);
    message_->setProperty("role", "status");
    statusBar()->setSizeGripEnabled(false);
    statusBar()->addWidget(counts_);
    statusBar()->addPermanentWidget(message_);

    flushTimer_.setInterval(50);
    connect(&flushTimer_, &QTimer::timeout, this, &MainWindow::flush);
    flushTimer_.start();
    queryTimer_.setSingleShot(true);
    queryTimer_.setInterval(1000);
    connect(&queryTimer_, &QTimer::timeout, this, [this] {
        if (pendingQuery_) {
            pendingQuery_ = 0;
            setMessage(QStringLiteral("读取配置超时"), true);
        }
    });

    const QFontMetrics fm = fontMetrics();
    setMinimumSize(fm.horizontalAdvance(QLatin1Char('M')) * 70, fm.height() * 30);
    table_->setPointSize(settings.value(QStringLiteral("table/points"), table_->pointSize()).toDouble());
    if (!restoreGeometry(settings.value(QStringLiteral("window/geometry")).toByteArray()))
        resize(fm.horizontalAdvance(QLatin1Char('M')) * 130, fm.height() * 58);
    vertSplit_->restoreState(settings.value(QStringLiteral("window/splitV")).toByteArray());
    configSplit_->restoreState(settings.value(QStringLiteral("window/splitH")).toByteArray());
    unifyHeights();
    setupDrawer();
    const int page = settings.value(QStringLiteral("drawer/page"), 0).toInt();
    if (page >= 0 && page < static_cast<int>(motorPages_.size()))
        drawer_->setCurrentIndex(page);
    if (settings.value(QStringLiteral("drawer/docked"), false).toBool()) {
        setDrawerDocked(true);
        mainSplit_->restoreState(settings.value(QStringLiteral("window/splitMain")).toByteArray());
    }
    setConnected(false);
    refreshPorts();
    updateStats();
    layoutForWidth();
}

void MainWindow::unifyHeights() {
    for (QWidget *w : findChildren<QWidget *>()) {
        if (qobject_cast<QPushButton *>(w) || qobject_cast<QToolButton *>(w) || qobject_cast<QComboBox *>(w) ||
            qobject_cast<QSpinBox *>(w)) {
            w->setFixedHeight(ctrlH_);
        } else if (auto *e = qobject_cast<QLineEdit *>(w)) {
            // The editor inside a combo box or spin box is sized by its parent.
            if (!qobject_cast<QComboBox *>(e->parentWidget()) && !qobject_cast<QSpinBox *>(e->parentWidget()))
                e->setFixedHeight(ctrlH_);
        } else if (auto *l = qobject_cast<QLabel *>(w); l && l->property("role").toString() == QLatin1String("pill")) {
            l->setFixedHeight(l->property("compact").toBool() ? ctrlH_ * 4 / 5 : ctrlH_);
        }
    }
}

MainWindow::~MainWindow() = default;

void MainWindow::closeEvent(QCloseEvent *event) {
    QSettings settings;
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("table/points"), table_->pointSize());
    settings.setValue(QStringLiteral("ui/dark"), dark_);
    settings.setValue(QStringLiteral("window/splitV"), vertSplit_->saveState());
    settings.setValue(QStringLiteral("window/splitH"), configSplit_->saveState());
    settings.setValue(QStringLiteral("drawer/docked"), drawer_->docked());
    settings.setValue(QStringLiteral("drawer/page"), drawer_->currentIndex());
    if (drawer_->docked())
        settings.setValue(QStringLiteral("window/splitMain"), mainSplit_->saveState());
    for (MotorPage *page : motorPages_)
        page->stopAll();  // while the port is still open, so the motors get their stop frames
    stopAllPeriodic();
    port_.reset();
    QMainWindow::closeEvent(event);
}

void MainWindow::setupDrawer() {
    drawer_ = new Drawer(this);
    auto *dm = new DmPage(this, this);
    auto *dji = new DjiPage(this, this);
    auto *ht = new HtPage(this, this);
    for (MotorPage *page : {static_cast<MotorPage *>(dm), static_cast<MotorPage *>(dji), static_cast<MotorPage *>(ht)}) {
        drawer_->addPage(page);
        motorPages_.push_back(page);
        connect(page, &MotorPage::status, this, [this](const QString &text, bool error) { setMessage(text, error); });
    }
    connect(drawer_, &Drawer::dockRequested, this, &MainWindow::setDrawerDocked);
    // Keep the closed tab strip from covering the content underneath it while floating.
    if (QLayout *root = scroll_->widget()->layout()) {
        baseRootMargins_ = root->contentsMargins();
        QMargins m = baseRootMargins_;
        m.setRight(m.right() + drawer_->stripWidth());
        root->setContentsMargins(m);
    }
    drawer_->relayout();
}

void MainWindow::setDrawerDocked(bool docked) {
    if (docked == drawer_->docked())
        return;
    if (QLayout *root = scroll_->widget()->layout()) {
        QMargins m = baseRootMargins_;
        if (!docked)
            m.setRight(m.right() + drawer_->stripWidth());
        root->setContentsMargins(m);
    }
    if (docked) {
        drawer_->setDocked(true);
        mainSplit_->addWidget(drawer_);
        drawer_->show();
        if (mainSplit_->sizes().value(1, 0) == 0) {
            const int total = std::max(width(), 200);
            mainSplit_->setSizes({total * 55 / 100, total * 45 / 100});
        }
    } else {
        if (drawer_->parentWidget() != this)
            drawer_->setParent(this);
        drawer_->setDocked(false);
        drawer_->show();
        drawer_->raise();
    }
    layoutForWidth();
}

// Sends one data frame the way the Send panel does: it is logged in the table and counted for the
// bus load. Motor pages use the bit rates and mode chosen on the channel cards.
bool MainWindow::sendFrame(int channel, quint32 id, bool extended, const QByteArray &data, QString *error) {
    if (!port_) {
        if (error)
            *error = QStringLiteral("请先连接串口");
        return false;
    }
    try {
        port_->send(channel, id, extended, data);
    } catch (const Error &e) {
        if (error)
            *error = e.text();
        return false;
    }
    recordFrame(channel, id, extended, true, reinterpret_cast<const quint8 *>(data.constData()),
                static_cast<int>(data.size()));
    ++tx_;
    return true;
}

int MainWindow::channelMode(int channel) const { return ch_[static_cast<size_t>(channel - 1)].mode->currentIndex(); }

void MainWindow::resizeEvent(QResizeEvent *event) {
    QMainWindow::resizeEvent(event);
    if (drawer_)
        drawer_->relayout();
    layoutForWidth();
}

// ---- construction of the individual cards ------------------------------------------------

QWidget *MainWindow::buildHeader() {
    auto *w = new QWidget(this);
    auto *l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(fontMetrics().height() / 2);
    l->addWidget(makeLabel(QStringLiteral("USB2FDCAN"), "title", w));
    for (const char *text : {"双通道", "64 字节"}) {
        QLabel *pill = makeLabel(QString::fromUtf8(text), "pill", w);
        pill->setProperty("compact", true);
        l->addWidget(pill);
    }
    l->addStretch(1);
    themeButton_ = new QPushButton(w);
    themeButton_->setToolTip(QStringLiteral("切换深色/浅色主题"));
    connect(themeButton_, &QPushButton::clicked, this, [this] { setDark(!dark_); });
    l->addWidget(themeButton_);
    setDark(dark_);
    return w;
}

QWidget *MainWindow::buildConnection() {
    QVBoxLayout *cl;
    QFrame *card = makeCard(cl, this);
    auto *row = new QHBoxLayout;
    row->setSpacing(fontMetrics().height() / 2);
    portBox_ = new QComboBox(card);
    portBox_->setEditable(true);
    portBox_->setMinimumContentsLength(24);
    portBox_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    portBox_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *refresh = new QPushButton(QStringLiteral("刷新"), card);
    connect(refresh, &QPushButton::clicked, this, &MainWindow::refreshPorts);
    connectButton_ = new QPushButton(QStringLiteral("连接串口"), card);
    setButtonKind(connectButton_, "primary");
    connect(connectButton_, &QPushButton::clicked, this, &MainWindow::togglePort);
    statePill_ = makeLabel(QString(), "pill", card);
    configToggle_ = new QToolButton(card);
    configToggle_->setCheckable(true);
    configToggle_->setChecked(true);
    configToggle_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    configToggle_->setText(QStringLiteral("通道配置 ▾"));
    row->addWidget(portBox_, 1);
    row->addWidget(refresh);
    row->addWidget(connectButton_);
    row->addWidget(statePill_);
    row->addWidget(configToggle_);
    cl->addLayout(row);
    return card;
}

QWidget *MainWindow::buildConfig() {
    const int h = fontMetrics().height();
    configSplit_ = new QSplitter(Qt::Horizontal, this);
    configSplit_->setChildrenCollapsible(false);
    configSplit_->setHandleWidth(h * 3 / 4);
    const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    const int cellWidth = QFontMetrics(mono).horizontalAdvance(QStringLiteral("00")) + h * 3 / 4 + 2;
    const QRegularExpression hexPair(QStringLiteral("[0-9A-Fa-f\\s]*"));

    for (int i = 0; i < 2; ++i) {
        ChannelUi &ui = ch_[i];
        ui.number = i + 1;
        QVBoxLayout *cl;
        QFrame *card = makeCard(cl, configSplit_);

        // Configuration header and fields.
        auto *head = new QHBoxLayout;
        head->setSpacing(h / 2);
        head->addWidget(makeLabel(QStringLiteral("FDCAN 通道 %1").arg(ui.number), "section", card));
        head->addStretch(1);
        ui.summary = makeLabel(QString(), "pill", card);
        ui.read = new QPushButton(QStringLiteral("读取配置"), card);
        ui.apply = new QPushButton(QStringLiteral("配置通道"), card);
        setButtonKind(ui.apply, "primary");
        head->addWidget(ui.summary);
        head->addWidget(ui.read);
        head->addWidget(ui.apply);
        cl->addLayout(head);

        ui.configBody = new QWidget(card);
        auto *fields = new QHBoxLayout(ui.configBody);
        fields->setContentsMargins(0, 0, 0, 0);
        fields->setSpacing(h / 2);
        ui.mode = new QComboBox(ui.configBody);
        for (const char *m : kModes)
            ui.mode->addItem(QString::fromUtf8(m));
        ui.mode->setCurrentIndex(2);  // FD + BRS: what the DM demo and the HT notes use
        ui.nominal = new QComboBox(ui.configBody);
        ui.rate = new QComboBox(ui.configBody);
        for (int sp = 0; sp < kSpeedCount; ++sp) {
            if (sp < 2)
                ui.nominal->addItem(QString::fromUtf8(kSpeeds[sp]));
            ui.rate->addItem(QString::fromUtf8(kSpeeds[sp]));
        }
        ui.nominal->setCurrentIndex(1);  // 1 Mbit/s arbitration
        ui.rate->setCurrentIndex(4);     // 5 Mbit/s data phase
        fields->addWidget(field(QStringLiteral("模式"), ui.mode), 1);
        fields->addWidget(field(QStringLiteral("仲裁段速率"), ui.nominal), 1);
        fields->addWidget(field(QStringLiteral("数据段速率"), ui.rate), 1);
        cl->addWidget(ui.configBody);

        auto *sep = new QFrame(card);
        sep->setObjectName(QStringLiteral("sep"));
        sep->setFixedHeight(1);
        cl->addWidget(sep);

        // Send header and fields.
        auto *sendHead = new QHBoxLayout;
        sendHead->setSpacing(h / 2);
        sendHead->addWidget(makeLabel(QStringLiteral("发送 CAN%1").arg(ui.number), "section", card));
        sendHead->addStretch(1);
        ui.send = new QPushButton(QStringLiteral("发送数据"), card);
        setButtonKind(ui.send, "primary");
        ui.periodic = new QPushButton(QStringLiteral("开始定时"), card);
        sendHead->addWidget(ui.send);
        sendHead->addWidget(ui.periodic);
        cl->addLayout(sendHead);

        ui.id = new QLineEdit(QStringLiteral("6E0"), card);
        ui.id->setFont(mono);
        ui.id->setMaxLength(8);
        ui.id->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[0-9A-Fa-f]{0,8}")), ui.id));
        ui.format = new QComboBox(card);
        ui.format->addItems({QStringLiteral("标准帧"), QStringLiteral("扩展帧")});
        ui.dlc = new QComboBox(card);
        for (int n : kSizes)
            ui.dlc->addItem(QStringLiteral("%1 字节").arg(n));
        ui.dlc->setCurrentIndex(sizeIndex(4));
        ui.interval = new QSpinBox(card);
        ui.interval->setRange(1, 60000);
        ui.interval->setValue(100);
        ui.interval->setSuffix(QStringLiteral(" ms"));
        ui.interval->setButtonSymbols(QAbstractSpinBox::NoButtons);
        auto *sendFields = new QHBoxLayout;
        sendFields->setSpacing(h / 2);
        sendFields->addWidget(field(QStringLiteral("CAN ID (hex)"), ui.id), 3);
        sendFields->addWidget(field(QStringLiteral("帧类型"), ui.format), 2);
        sendFields->addWidget(field(QStringLiteral("数据长度"), ui.dlc), 2);
        sendFields->addWidget(field(QStringLiteral("发送间隔"), ui.interval), 2);
        cl->addLayout(sendFields);

        // One editable cell per payload byte; only the first DLC cells are visible.
        cl->addWidget(makeLabel(QStringLiteral("数据字节 (hex)"), "muted", card));
        ui.gridHost = new QWidget(card);
        ui.gridHost->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        ui.gridHost->setProperty("channel", ui.number);
        ui.gridHost->installEventFilter(this);
        ui.grid = new QGridLayout(ui.gridHost);
        ui.grid->setContentsMargins(0, 0, 0, 0);
        ui.grid->setSpacing(h / 3);
        static const char *const initial[] = {"0D", "A9", "00", "FF"};
        for (int b = 0; b < 64; ++b) {
            auto *cell = new QLineEdit(ui.gridHost);
            cell->setProperty("cell", true);
            cell->setProperty("channel", ui.number);
            cell->setProperty("index", b);
            cell->setFont(mono);
            cell->setAlignment(Qt::AlignCenter);
            cell->setPlaceholderText(QStringLiteral("00"));
            cell->setFixedWidth(cellWidth);
            cell->setValidator(new QRegularExpressionValidator(hexPair, cell));
            cell->installEventFilter(this);
            if (b < 4)
                cell->setText(QString::fromLatin1(initial[b]));
            connect(cell, &QLineEdit::textEdited, this, [this, &ui, b] { onCellEdited(ui, b); });
            connect(cell, &QLineEdit::editingFinished, this, [cell] {
                if (cell->text().size() == 1)
                    cell->setText(QLatin1Char('0') + cell->text().toUpper());
            });
            ui.cells.push_back(cell);
        }
        ui.cellWidth = cellWidth;
        cl->addWidget(ui.gridHost);
        cl->addStretch(1);

        ui.timer = new QTimer(this);
        configSplit_->addWidget(card);
        configSplit_->setStretchFactor(i, 1);
        connect(ui.mode, &QComboBox::currentIndexChanged, this, [this, &ui] { syncRate(ui); });
        connect(ui.nominal, &QComboBox::currentIndexChanged, this, [this, &ui] { syncRate(ui); });
        connect(ui.rate, &QComboBox::currentIndexChanged, this, [this, &ui] { updateSummary(ui); });
        connect(ui.read, &QPushButton::clicked, this, [this, &ui] { readConfig(ui); });
        connect(ui.apply, &QPushButton::clicked, this, [this, &ui] { applyConfig(ui); });
        connect(ui.id, &QLineEdit::textChanged, this, [this, &ui] { validateSend(ui); });
        connect(ui.format, &QComboBox::currentIndexChanged, this, [this, &ui] { validateSend(ui); });
        connect(ui.dlc, &QComboBox::currentIndexChanged, this, [this, &ui] { showCells(ui); });
        connect(ui.send, &QPushButton::clicked, this, [this, &ui] { sendOnce(ui); });
        connect(ui.periodic, &QPushButton::clicked, this, [this, &ui] { togglePeriodic(ui); });
        connect(ui.timer, &QTimer::timeout, this, [this, &ui] { sendOnce(ui); });
        layoutCells(ui);
        syncRate(ui);
        showCells(ui);
    }
    connect(configToggle_, &QToolButton::toggled, this, [this](bool open) {
        configToggle_->setText(open ? QStringLiteral("通道配置 ▾") : QStringLiteral("通道配置 ▸"));
        for (ChannelUi &c : ch_)
            c.configBody->setVisible(open);
    });
    return configSplit_;
}

QWidget *MainWindow::buildBus() {
    QVBoxLayout *cl;
    QFrame *card = makeCard(cl, this);

    auto *head = new QHBoxLayout;
    head->setSpacing(fontMetrics().height() / 2);
    head->addWidget(makeLabel(QStringLiteral("总线数据"), "section", card));
    head->addSpacing(fontMetrics().height());
    head->addWidget(makeLabel(QStringLiteral("占用率"), "muted", card));
    for (size_t i = 0; i < 2; ++i) {
        head->addWidget(makeLabel(QStringLiteral("CAN%1").arg(i + 1), "muted", card));
        loadBar_[i] = new LoadBar(card);
        loadText_[i] = new QLabel(QStringLiteral("—"), card);
        loadText_[i]->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        loadText_[i]->setMinimumWidth(fontMetrics().horizontalAdvance(QStringLiteral("100.0%")));
        head->addWidget(loadBar_[i], 0, Qt::AlignVCenter);
        head->addWidget(loadText_[i]);
        head->addSpacing(fontMetrics().height() / 2);
    }
    head->addStretch(1);
    latestButton_ = new QPushButton(QStringLiteral("↓ 最新"), card);
    latestButton_->hide();
    connect(latestButton_, &QPushButton::clicked, this, [this] {
        follow_ = true;
        scrollToLatest();
    });
    pauseButton_ = new QPushButton(QStringLiteral("暂停"), card);
    pauseButton_->setCheckable(true);
    connect(pauseButton_, &QPushButton::toggled, this, [this](bool paused) {
        model_->setPaused(paused);
        pauseButton_->setText(paused ? QStringLiteral("继续") : QStringLiteral("暂停"));
        setButtonKind(pauseButton_, paused ? "primary" : "");
        if (!paused)
            flush();
    });
    auto *clear = new QPushButton(QStringLiteral("清空"), card);
    connect(clear, &QPushButton::clicked, this, [this] {
        model_->clear();
        rx_ = tx_ = crc_ = 0;
        updateDetail();
        updateStats();
    });
    head->addWidget(latestButton_);
    head->addWidget(pauseButton_);
    head->addWidget(clear);
    cl->addLayout(head);

    table_ = new BusTable(card);
    table_->setModel(model_);
    table_->setMinimumHeight(table_->fontMetrics().height() * 3 / 2 * 8);
    connect(table_, &BusTable::zoomRequested, this, &MainWindow::zoom);
    connect(table_->selectionModel(), &QItemSelectionModel::currentRowChanged, this, &MainWindow::updateDetail);
    connect(table_->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        follow_ = table_->atBottom();
        latestButton_->setVisible(!follow_);
    });

    cl->addWidget(table_, 1);
    cl->addWidget(buildDetail());
    return card;
}

QWidget *MainWindow::buildDetail() {
    detail_ = new QPlainTextEdit(this);
    detail_->setReadOnly(true);
    detail_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    detail_->setLineWrapMode(QPlainTextEdit::NoWrap);
    detail_->hide();  // shown when a frame is selected
    detail_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    fitDetail();
    detail_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return detail_;
}

// Sizes the detail pane to its text: one line when empty, up to header + 4 rows for a 64-byte frame.
void MainWindow::fitDetail() {
    const int lines = qBound(1, detail_->document()->blockCount(), 6);
    const int line = detail_->fontMetrics().lineSpacing();
    const int frame = detail_->frameWidth() * 2 + 2 * static_cast<int>(detail_->document()->documentMargin()) +
                      detail_->fontMetrics().height() * 4 / 5;  // 0.4em padding top and bottom from the style sheet
    detail_->setFixedHeight(line * lines + frame);
}

void MainWindow::setDark(bool dark) {
    dark_ = dark;
    applyTheme(dark);
    themeButton_->setText(dark ? QStringLiteral("☀ 浅色") : QStringLiteral("☾ 深色"));
    if (table_)
        table_->viewport()->update();
}

// ---- connection --------------------------------------------------------------------------

void MainWindow::refreshPorts() {
    const QString current = portBox_->currentText();
    portBox_->clear();
    QStringList preferred, others;
#ifdef _WIN32
    for (const QSerialPortInfo &info : QSerialPortInfo::availablePorts()) {
        const bool isSoulde = info.description().contains(QStringLiteral("SOULDE"), Qt::CaseInsensitive) ||
                              info.manufacturer().contains(QStringLiteral("SOULDE"), Qt::CaseInsensitive) ||
                              info.serialNumber().contains(QStringLiteral("SOULDE"), Qt::CaseInsensitive);
        (isSoulde ? preferred : others) << info.portName();
    }
    portBox_->addItems(preferred + others);
    if (portBox_->count() == 0)
        portBox_->addItem(QStringLiteral("COM1"));
#else
    const QDir dir(QStringLiteral("/dev/serial/by-id"));
    QStringList found;
    for (const QString &name : dir.entryList(QDir::Files | QDir::System | QDir::NoDotAndDotDot, QDir::Name))
        found << dir.filePath(name);
    for (const QString &p : found)
        (p.contains(QStringLiteral("SOULDE")) ? preferred : others) << p;
    portBox_->addItems(preferred + others);
    if (portBox_->count() == 0)
        portBox_->addItem(QStringLiteral("/dev/ttyACM0"));
#endif
    if (!current.isEmpty() && portBox_->findText(current) >= 0)
        portBox_->setCurrentText(current);
}

void MainWindow::togglePort() {
    if (port_)
        disconnectPort(QStringLiteral("已断开"));
    else
        connectPort();
}

void MainWindow::connectPort() {
    try {
        port_ = std::make_unique<Port>(portBox_->currentText().trimmed());
    } catch (const Error &e) {
        setMessage(e.text(), true);
        return;
    }
    connect(port_.get(), &Port::received, this, &MainWindow::onReceived);
    connect(port_.get(), &Port::failed, this, &MainWindow::onFailed);
    rx_ = tx_ = crc_ = 0;
    pendingQuery_ = 0;
    model_->clear();
    model_->start();
    loadClock_.restart();
    for (LoadMeter &meter : loads_)
        meter.reset();
    for (ChannelUi &ui : ch_) {
        ui.applied = false;
        updateSummary(ui);
    }
    setConnected(true);
    setMessage(QStringLiteral("已连接"));
    for (MotorPage *page : motorPages_)
        page->onConnectionChanged(true);
    updateStats();
}

void MainWindow::disconnectPort(const QString &message) {
    for (MotorPage *page : motorPages_)
        page->stopAll();
    stopAllPeriodic();
    port_.reset();
    pendingQuery_ = 0;
    queryTimer_.stop();
    setConnected(false);
    setMessage(message);
    for (MotorPage *page : motorPages_)
        page->onConnectionChanged(false);
}

void MainWindow::onFailed(const QString &reason) {
    // Called from inside the port's own signal; destroy it after control returns to the event loop.
    QTimer::singleShot(0, this, [this, reason] {
        if (port_)
            disconnectPort(reason);
        setMessage(reason, true);
    });
}

void MainWindow::setConnected(bool connected) {
    connectButton_->setText(connected ? QStringLiteral("断开串口") : QStringLiteral("连接串口"));
    setButtonKind(connectButton_, connected ? "danger" : "primary");
    portBox_->setEnabled(!connected);
    statePill_->setText(connected ? QStringLiteral("● 已连接") : QStringLiteral("● 未连接"));
    setProp(statePill_, "state", connected ? "ok" : "");
    for (ChannelUi &ui : ch_) {
        ui.read->setEnabled(connected);
        ui.apply->setEnabled(connected);
        validateSend(ui);
    }
}

void MainWindow::setMessage(const QString &text, bool error) {
    message_->setText(text);
    setProp(message_, "state", error ? "error" : "");
}

// ---- receiving ---------------------------------------------------------------------------

void MainWindow::onReceived(const QList<QByteArray> &bodies, int crcErrors) {
    for (int i = 0; i < crcErrors; ++i)
        model_->addCrcError();
    crc_ += static_cast<quint64>(crcErrors);
    for (const QByteArray &body : bodies) {
        const auto *b = reinterpret_cast<const quint8 *>(body.constData());
        switch (b[0]) {
        case 0xa9: {
            const quint32 id = b[2] | (b[3] << 8) | (b[4] << 16) | (static_cast<quint32>(b[5]) << 24);
            recordFrame(b[1], id, b[6] != 0, false, b + 8, static_cast<int>(body.size()) - 8);
            const QByteArray payload = QByteArray::fromRawData(body.constData() + 8, body.size() - 8);
            const double time = nowSeconds();
            for (MotorPage *page : motorPages_)
                page->onFrame(b[1], id, b[6] != 0, payload, time);
            ++rx_;
            break;
        }
        case 0xab:
            setMessage(QStringLiteral("CAN%1 配置应答 0x%2")
                           .arg(b[1])
                           .arg(QStringLiteral("%1").arg(b[2], 2, 16, QLatin1Char('0')).toUpper()));
            break;
        case 0xa7:
            if (pendingQuery_) {
                ChannelUi &ui = ch_[pendingQuery_ - 1];
                pendingQuery_ = 0;
                queryTimer_.stop();
                // Firmware returns the same raw mode after Classic and FD writes, so the mode
                // selector keeps the user's choice; only the two rates are filled in.
                const int rate = b[2], nominal = b[3];
                const QSignalBlocker blockMode(ui.mode), blockNominal(ui.nominal), blockRate(ui.rate);
                if (nominal >= 0 && nominal < ui.nominal->count())
                    ui.nominal->setCurrentIndex(nominal);
                if (rate >= 0 && rate < ui.rate->count())
                    ui.rate->setCurrentIndex(rate);
                ui.applied = true;
                syncRate(ui);
                setMessage(QStringLiteral("CAN%1 回读：仲裁 %2，数据 %3，模式原值 %4")
                               .arg(ui.number)
                               .arg(QString::fromUtf8(nominal < kSpeedCount ? kSpeeds[nominal] : "?"),
                                    QString::fromUtf8(rate < kSpeedCount ? kSpeeds[rate] : "?"))
                               .arg(b[1]));
            }
            break;
        case 0xa5:
            setMessage(QStringLiteral("固件 %1.%2").arg(b[1]).arg(b[2]));
            statePill_->setText(QStringLiteral("● 已连接 · 固件 %1.%2").arg(b[1]).arg(b[2]));
            break;
        }
    }
}

// Logs the frame and adds the time it keeps the bus busy to that channel's load. The frame format
// and bit rates come from the channel settings; the serial protocol does not say whether a frame
// was classic or FD, so in the FD modes every frame is counted as an FD frame.
void MainWindow::recordFrame(int channel, quint32 id, bool extended, bool tx, const quint8 *data, int length) {
    model_->addFrame(channel, id, extended, tx, data, length);
    const ChannelUi &ui = ch_[static_cast<size_t>(channel - 1)];
    const int mode = ui.mode->currentIndex();
    const int nominal = kSpeedBps[ui.nominal->currentIndex()];
    const int dataRate = mode == 2 ? kSpeedBps[ui.rate->currentIndex()] : nominal;
    const FrameFormat format = mode == 0 ? FrameFormat::Classic : mode == 1 ? FrameFormat::Fd : FrameFormat::FdBrs;
    loads_[static_cast<size_t>(channel - 1)].add(loadClock_.nsecsElapsed(),
                                                 frameSeconds(format, nominal, dataRate, id, extended, data, length));
}

void MainWindow::updateLoad() {
    const quint64 now = loadClockNs();
    for (size_t i = 0; i < 2; ++i) {
        const double load = loads_[i].load(now);
        const ChannelUi &ui = ch_[i];
        if (!port_ && load == 0) {
            loadBar_[i]->setValue(0);
            loadText_[i]->setText(QStringLiteral("—"));
            loadBar_[i]->setToolTip(QStringLiteral("未连接"));
            continue;
        }
        const double pct = qMin(load, 1.0) * 100;
        loadBar_[i]->setValue(load);
        loadText_[i]->setText(QStringLiteral("%1%").arg(pct, 0, 'f', pct < 10 ? 1 : 0));
        const int mode = ui.mode->currentIndex();
        QString setting = QString::fromUtf8(kModesShort[mode]) + QLatin1Char(' ') +
                          QString::fromUtf8(kSpeedsShort[ui.nominal->currentIndex()]);
        if (mode == 2)
            setting += QLatin1Char('/') + QString::fromUtf8(kSpeedsShort[ui.rate->currentIndex()]);
        const QString tip = QStringLiteral("CAN%1 总线占用率，最近 50 ms\n%2 帧/秒\n按 %3 估算（含填充位、ACK 和帧间隔）")
                                .arg(i + 1)
                                .arg(loads_[i].framesPerSecond(now), 0, 'f', 0)
                                .arg(setting);
        if (loadBar_[i]->toolTip() != tip)
            loadBar_[i]->setToolTip(tip);
    }
}

void MainWindow::flush() {
    model_->flush();
    updateLoad();
    if (follow_ && !model_->paused() && !table_->atBottom())
        scrollToLatest();
    updateStats();
}

void MainWindow::scrollToLatest() {
    table_->scrollToBottom();
    latestButton_->hide();
}

void MainWindow::updateStats() {
    counts_->setText(QStringLiteral("RX %L1   TX %L2   CRC 错误 %L3   缓冲 %L4/%L5")
                         .arg(rx_)
                         .arg(tx_)
                         .arg(crc_)
                         .arg(model_->stored())
                         .arg(model_->capacity()));
}

void MainWindow::updateDetail() {
    const Record *r = model_->recordAt(table_->currentIndex().row());
    detail_->setVisible(r != nullptr);
    if (!r) {
        detail_->clear();
        return;
    }
    if (r->flags & FlagCrcError) {
        detail_->setPlainText(QStringLiteral("CRC 错误：转换器数据校验失败，已丢弃一个字节后重新同步。"));
        fitDetail();
        return;
    }
    QString text = QStringLiteral("CAN%1 %2 %3 0x%4 DLC %5\n")
                       .arg(r->channel)
                       .arg((r->flags & FlagTx) ? QStringLiteral("TX") : QStringLiteral("RX"),
                            (r->flags & FlagExtended) ? QStringLiteral("扩展帧") : QStringLiteral("标准帧"))
                       .arg(QStringLiteral("%1").arg(r->id, (r->flags & FlagExtended) ? 8 : 3, 16, QLatin1Char('0')).toUpper())
                       .arg(r->length);
    for (int off = 0; off < r->length; off += 16) {
        text += QStringLiteral("%1: ").arg(off, 2, 16, QLatin1Char('0')).toUpper();
        QString ascii;
        for (int i = 0; i < 16; ++i) {
            if (off + i < r->length) {
                const quint8 c = r->data[off + i];
                text += QStringLiteral("%1 ").arg(c, 2, 16, QLatin1Char('0')).toUpper();
                ascii += (c >= 0x20 && c < 0x7f) ? QChar(c) : QLatin1Char('.');
            } else {
                text += QStringLiteral("   ");
            }
            if (i == 7)
                text += QLatin1Char(' ');
        }
        text += QStringLiteral(" |%1|\n").arg(ascii);
    }
    detail_->setPlainText(text.trimmed());
    fitDetail();
}

// ---- configuration -----------------------------------------------------------------------

void MainWindow::syncRate(ChannelUi &ui) {
    limitDlc(ui);
    const bool brs = ui.mode->currentIndex() == 2;
    ui.rate->setEnabled(brs);
    if (!brs) {
        const QSignalBlocker block(ui.rate);
        ui.rate->setCurrentIndex(ui.nominal->currentIndex());
    }
    updateSummary(ui);
}

void MainWindow::updateSummary(ChannelUi &ui) {
    const int mode = ui.mode->currentIndex();
    QString text;
    if (!ui.applied) {
        text += QStringLiteral("未应用");
    } else {
        text += QString::fromUtf8(kModesShort[mode]) + QStringLiteral("  仲裁 ") +
                QString::fromUtf8(kSpeedsShort[ui.nominal->currentIndex()]);
        if (mode == 2)
            text += QStringLiteral("  数据 ") + QString::fromUtf8(kSpeedsShort[ui.rate->currentIndex()]);
    }
    ui.summary->setText(QStringLiteral("● ") + text);
    setProp(ui.summary, "state", ui.applied ? "ok" : "");
}

void MainWindow::applyConfig(ChannelUi &ui) {
    if (!port_)
        return;
    const int mode = ui.mode->currentIndex();
    const int nominal = ui.nominal->currentIndex();
    try {
        port_->configure(ui.number, mode, nominal, mode == 2 ? ui.rate->currentIndex() : nominal);
    } catch (const Error &e) {
        setMessage(e.text(), true);
        return;
    }
    ui.applied = true;
    updateSummary(ui);
    setMessage(QStringLiteral("CAN%1 配置已下发").arg(ui.number));
    if (ch_[0].applied && ch_[1].applied)
        configToggle_->setChecked(false);
}

void MainWindow::readConfig(ChannelUi &ui) {
    if (!port_)
        return;
    if (pendingQuery_) {
        setMessage(QStringLiteral("请等待上一条读取配置应答"), true);
        return;
    }
    try {
        port_->readConfig(ui.number);
    } catch (const Error &e) {
        setMessage(e.text(), true);
        return;
    }
    pendingQuery_ = ui.number;
    queryTimer_.start();
}

// ---- sending -----------------------------------------------------------------------------

// Classic CAN carries at most 8 bytes, so the longer lengths are greyed out in that mode.
void MainWindow::limitDlc(ChannelUi &ui) {
    const bool classic = ui.mode->currentIndex() == 0;
    if (auto *m = qobject_cast<QStandardItemModel *>(ui.dlc->model())) {
        for (size_t i = 0; i < kSizes.size(); ++i)
            m->item(static_cast<int>(i))->setEnabled(!classic || kSizes[i] <= 8);
    }
    if (classic && kSizes[static_cast<size_t>(ui.dlc->currentIndex())] > 8)
        ui.dlc->setCurrentIndex(sizeIndex(8));
}

void MainWindow::showCells(ChannelUi &ui) {
    const int n = kSizes[static_cast<size_t>(ui.dlc->currentIndex())];
    for (int i = 0; i < static_cast<int>(ui.cells.size()); ++i)
        ui.cells[static_cast<size_t>(i)]->setVisible(i < n);
    ui.gridHost->setVisible(n > 0);
    ui.gridHost->updateGeometry();
}

// 16 cells per row when the card is wide enough, otherwise 8.
void MainWindow::layoutCells(ChannelUi &ui) {
    const int spacing = ui.grid->spacing();
    const int fit = (ui.gridHost->width() + spacing) / (ui.cellWidth + spacing);
    const int cols = fit >= 16 ? 16 : 8;
    if (cols == ui.cols)
        return;
    ui.cols = cols;
    for (QLineEdit *c : ui.cells)
        ui.grid->removeWidget(c);
    for (int i = 0; i < static_cast<int>(ui.cells.size()); ++i)
        ui.grid->addWidget(ui.cells[static_cast<size_t>(i)], i / cols, i % cols);
    ui.grid->setColumnStretch(cols, 1);
    ui.gridHost->updateGeometry();
}

void MainWindow::focusCell(ChannelUi &ui, int index) {
    QLineEdit *c = ui.cells[static_cast<size_t>(index)];
    c->setFocus();
    c->selectAll();
}

// Keeps a cell to hex digits, jumps to the next cell after two digits, and spreads a pasted
// run such as "0D A9 00 FF" across the following cells.
void MainWindow::onCellEdited(ChannelUi &ui, int index) {
    QLineEdit *cell = ui.cells[static_cast<size_t>(index)];
    QString hex;
    for (QChar c : cell->text())
        if (c.isDigit() || (c.toLower() >= QLatin1Char('a') && c.toLower() <= QLatin1Char('f')))
            hex += c.toUpper();
    const int n = kSizes[static_cast<size_t>(ui.dlc->currentIndex())];
    const auto setText = [](QLineEdit *e, const QString &t) {
        const QSignalBlocker block(e);
        e->setText(t);
    };
    if (hex.size() <= 2) {
        if (cell->text() != hex)
            setText(cell, hex);
        if (hex.size() == 2 && index + 1 < n)
            focusCell(ui, index + 1);
        return;
    }
    int i = index, pos = 0;
    for (; i < n && pos < hex.size(); ++i, pos += 2)
        setText(ui.cells[static_cast<size_t>(i)], hex.mid(pos, 2));
    focusCell(ui, qMin(i, n - 1));
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event) {
    if (watched == scroll_ && event->type() == QEvent::Resize) {
        layoutForWidth();
        return QMainWindow::eventFilter(watched, event);
    }
    auto *w = qobject_cast<QWidget *>(watched);
    if (w && event->type() == QEvent::Resize && w->property("channel").isValid() && !w->property("cell").isValid()) {
        layoutCells(ch_[static_cast<size_t>(w->property("channel").toInt() - 1)]);
    } else if (w && event->type() == QEvent::KeyPress && w->property("cell").toBool()) {
        auto *key = static_cast<QKeyEvent *>(event);
        auto *edit = static_cast<QLineEdit *>(w);
        const int index = w->property("index").toInt();
        if (key->key() == Qt::Key_Backspace && edit->text().isEmpty() && index > 0) {
            focusCell(ch_[static_cast<size_t>(w->property("channel").toInt() - 1)], index - 1);
            return true;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

bool MainWindow::parseSend(ChannelUi &ui, quint32 &id, bool &extended, QByteArray &data) {
    extended = ui.format->currentIndex() == 1;
    bool ok = false;
    id = ui.id->text().toUInt(&ok, 16);
    const bool idOk = ok && id <= (extended ? 0x1fffffffu : 0x7ffu);
    setProp(ui.id, "invalid", !idOk);
    const int n = kSizes[static_cast<size_t>(ui.dlc->currentIndex())];
    data.clear();
    for (int i = 0; i < n; ++i) {
        const QString t = ui.cells[static_cast<size_t>(i)]->text();
        data.append(static_cast<char>(t.isEmpty() ? 0 : t.toUInt(nullptr, 16)));
    }
    return idOk;
}

void MainWindow::validateSend(ChannelUi &ui) {
    quint32 id;
    bool ext;
    QByteArray data;
    const bool valid = parseSend(ui, id, ext, data);
    ui.send->setEnabled(valid && port_);
    ui.periodic->setEnabled(ui.timer->isActive() || (valid && port_));
}

bool MainWindow::sendOnce(ChannelUi &ui) {
    quint32 id;
    bool ext;
    QByteArray data;
    if (!port_ || !parseSend(ui, id, ext, data))
        return false;
    try {
        port_->send(ui.number, id, ext, data);
    } catch (const Error &e) {
        stopPeriodic(ui);
        setMessage(e.text(), true);
        return false;
    }
    recordFrame(ui.number, id, ext, true, reinterpret_cast<const quint8 *>(data.constData()),
                static_cast<int>(data.size()));
    ++tx_;
    return true;
}

void MainWindow::togglePeriodic(ChannelUi &ui) {
    if (ui.timer->isActive()) {
        stopPeriodic(ui);
        return;
    }
    if (!sendOnce(ui))
        return;
    ui.timer->start(ui.interval->value());
    ui.periodic->setText(QStringLiteral("停止定时"));
    setButtonKind(ui.periodic, "danger");
    ui.interval->setEnabled(false);
}

void MainWindow::stopPeriodic(ChannelUi &ui) {
    ui.timer->stop();
    ui.periodic->setText(QStringLiteral("开始定时"));
    setButtonKind(ui.periodic, "");
    ui.interval->setEnabled(true);
    validateSend(ui);
}

void MainWindow::stopAllPeriodic() {
    for (ChannelUi &ui : ch_)
        stopPeriodic(ui);
}

// ---- view --------------------------------------------------------------------------------

void MainWindow::zoom(int direction) {
    table_->setPointSize(table_->pointSize() + direction);
    if (follow_)
        scrollToLatest();
}

void MainWindow::layoutForWidth() {
    // Stack the two channel editors once they no longer fit side by side.
    int needed = configSplit_->handleWidth();
    for (int i = 0; i < configSplit_->count(); ++i)
        needed += configSplit_->widget(i)->minimumSizeHint().width();
    const int margins = fontMetrics().height() * 2 + scroll_->verticalScrollBar()->width();
    const int avail = (drawer_ && drawer_->docked())
                          ? (scroll_->isVisible() && scroll_->width() > 120 ? scroll_->width() : width() - drawer_->width())
                          : width();
    const bool stack = avail - margins < needed;
    if (stack == configStacked_)
        return;
    configStacked_ = stack;
    configSplit_->setOrientation(stack ? Qt::Vertical : Qt::Horizontal);
}

}  // namespace dingcan
