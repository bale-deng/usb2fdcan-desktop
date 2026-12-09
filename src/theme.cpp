#include "theme.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QStandardPaths>
#include <QMap>
#include <QPalette>
#include <QStyleFactory>

namespace dingcan {
namespace {

using Tokens = QMap<QString, QString>;

Tokens darkTokens() {
    return {{"bg", "#0c0c0e"},       {"card", "#1a1a1d"},      {"inset", "#121214"},    {"border", "#34343a"},
            {"text", "#ececf0"},     {"muted", "#8795ad"},     {"btn", "#2b2b30"},      {"btnHover", "#37373d"},
            {"primary", "#2b7de9"},  {"primaryHover", "#4590f2"}, {"primaryDis", "#1f3552"}, {"primaryDisText", "#6f86a8"},
            {"danger", "#f2555a"},   {"dangerBg", "#34191c"},  {"dangerHover", "#472024"}, {"ok", "#3ecf6e"},
            {"okBg", "#14301f"},     {"pill", "#26262b"},      {"rowAlt", "#17171a"},   {"select", "#25508f"}};
}

Tokens lightTokens() {
    return {{"bg", "#f2f3f6"},       {"card", "#ffffff"},      {"inset", "#fafbfc"},    {"border", "#dadde4"},
            {"text", "#1b1e25"},     {"muted", "#667085"},     {"btn", "#eceef3"},      {"btnHover", "#e1e4eb"},
            {"primary", "#2563eb"},  {"primaryHover", "#1d4fd8"}, {"primaryDis", "#b9cdf7"}, {"primaryDisText", "#ffffff"},
            {"danger", "#d92d3a"},   {"dangerBg", "#fde8ea"},  {"dangerHover", "#fbd3d7"}, {"ok", "#15803d"},
            {"okBg", "#dcf5e5"},     {"pill", "#eceef3"},      {"rowAlt", "#f6f7fa"},   {"select", "#2563eb"}};
}

// Draws the combo box chevron once per color into the cache directory; style sheets can only
// reference images by path.
QString arrowImage(const QColor &color) {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (dir.isEmpty() || !QDir().mkpath(dir))
        return {};
    const QString path = dir + QStringLiteral("/chevron-") + color.name().mid(1) + QStringLiteral(".png");
    if (!QFileInfo::exists(path)) {
        QImage img(48, 48, QImage::Format_ARGB32);
        img.fill(Qt::transparent);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(color, 5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF{{12, 18}, {24, 30}, {36, 18}});
        p.end();
        img.save(path);
    }
    return path;
}

const char *const kSheet = R"(
QMainWindow, QWidget#root, QDialog { background: @bg@; }
QWidget { color: @text@; }
QLabel { background: transparent; }

QFrame#card { background: @card@; border: 1px solid @border@; border-radius: 0.9em; }
QFrame#subcard { background: @inset@; border: 1px solid @border@; border-radius: 0.7em; }
QGroupBox { background: @card@; border: 1px solid @border@; border-radius: 0.8em; margin-top: 1.1em; padding: 0.8em; font-weight: 600; }
QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; left: 0.8em; padding: 0 0.4em; color: @muted@; }
QCheckBox { spacing: 0.45em; }
QCheckBox::indicator { width: 1.05em; height: 1.05em; border-radius: 0.3em; border: 1px solid @border@; background: @inset@; }
QCheckBox::indicator:checked { background: @primary@; border-color: @primary@; }

QLabel[role="muted"] { color: @muted@; }
QLabel[role="title"] { font-size: 1.6em; font-weight: 700; }
QLabel[role="section"] { font-size: 1.15em; font-weight: 700; }
QLabel[role="pill"] { background: @pill@; color: @muted@; border-radius: 0.6em; padding: 0 0.8em; font-weight: 600; }
QLabel[role="pill"][state="ok"] { background: @okBg@; color: @ok@; }
QLabel[role="pill"][state="error"] { background: @dangerBg@; color: @danger@; }
QLabel[role="status"][state="error"] { color: @danger@; }

QPushButton { background: @btn@; color: @text@; border: 1px solid transparent; border-radius: 0.6em; padding: 0 1.1em; font-weight: 600; }
QPushButton:hover { background: @btnHover@; }
QPushButton:disabled { background: @btn@; color: @muted@; }
QPushButton[kind="primary"] { background: @primary@; color: #ffffff; }
QPushButton[kind="primary"]:hover { background: @primaryHover@; }
QPushButton[kind="primary"]:disabled { background: @primaryDis@; color: @primaryDisText@; }
QPushButton[kind="danger"] { background: @dangerBg@; color: @danger@; }
QPushButton[kind="danger"]:hover { background: @dangerHover@; }

QToolButton { background: transparent; border: 1px solid transparent; border-radius: 0.6em; padding: 0 0.8em; font-weight: 600; }
QToolButton:hover { background: @btn@; }

QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QPlainTextEdit {
    background: @inset@; color: @text@; border: 1px solid @border@; border-radius: 0.6em;
    padding: 0 0.7em; selection-background-color: @select@; selection-color: #ffffff; }
QLineEdit[cell="true"] { padding: 0 0.1em; }
QPlainTextEdit { padding: 0.4em 0.7em; }
QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: center right; width: 2em; border: none; }
QComboBox::down-arrow { image: url("@arrow@"); width: 0.9em; height: 0.9em; }
QFrame#sep { background: @border@; border: none; }
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus, QPlainTextEdit:focus { border-color: @primary@; }
QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled { color: @muted@; }
QLineEdit[invalid="true"] { color: @danger@; border-color: @danger@; }
QComboBox QAbstractItemView { background: @card@; border: 1px solid @border@; outline: 0;
    selection-background-color: @select@; selection-color: #ffffff; }

QScrollBar:vertical { background: transparent; width: 0.9em; margin: 0; }
QScrollBar::handle:vertical { background: @border@; border-radius: 0.3em; min-height: 2em; margin: 0.15em; }
QScrollBar::handle:vertical:hover { background: @muted@; }
QScrollBar:horizontal { background: transparent; height: 0.9em; margin: 0; }
QScrollBar::handle:horizontal { background: @border@; border-radius: 0.3em; min-width: 2em; margin: 0.15em; }
QScrollBar::handle:horizontal:hover { background: @muted@; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }

QTableView { background: @inset@; alternate-background-color: @rowAlt@; border: 1px solid @border@;
    border-radius: 0.6em; selection-background-color: @select@; selection-color: #ffffff; outline: 0; }
QHeaderView { background: @card@; }
QHeaderView::section { background: @card@; color: @muted@; border: none; border-bottom: 1px solid @border@;
    padding: 0 0.3em; font-weight: 600; }

QFrame#drawer { background: @bg@; border-left: 1px solid @border@; }
QFrame#drawerTabs { background: @card@; border-right: 1px solid @border@; }
QScrollArea { background: transparent; border: none; }
QScrollArea > QWidget > QWidget { background: transparent; }
QStackedWidget#drawerBody, QWidget#transparent { background: transparent; }
QPushButton[kind="tab"] { background: transparent; color: @muted@; border-radius: 0.5em; padding: 0.8em 0; }
QPushButton[kind="tab"]:hover { background: @btn@; color: @text@; }
QPushButton[kind="tab"]:checked { background: @primary@; color: #ffffff; }
QPushButton[kind="ghost"] { background: transparent; padding: 0.25em 0.35em; color: @muted@; border-radius: 0.5em; }
QPushButton[kind="ghost"]:hover { background: @btn@; color: @text@; }
QPushButton[kind="ghost"]:checked { background: @primary@; color: #ffffff; }
QSplitter::handle { background: transparent; }
QSplitter::handle:hover { background: @border@; border-radius: 0.2em; margin: 0.15em; }
QSplitter::handle:pressed { background: @primary@; border-radius: 0.2em; margin: 0.15em; }
QStatusBar { background: transparent; color: @muted@; }
QStatusBar::item { border: none; }
QToolTip { background: @card@; color: @text@; border: 1px solid @border@; padding: 0.3em; }
)";

}  // namespace

void applyTheme(bool dark) {
    const Tokens t = dark ? darkTokens() : lightTokens();
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QPalette p;
    const auto c = [&](const char *key) { return QColor(t.value(QLatin1String(key))); };
    p.setColor(QPalette::Window, c("bg"));
    p.setColor(QPalette::WindowText, c("text"));
    p.setColor(QPalette::Base, c("inset"));
    p.setColor(QPalette::AlternateBase, c("rowAlt"));
    p.setColor(QPalette::Text, c("text"));
    p.setColor(QPalette::Button, c("btn"));
    p.setColor(QPalette::ButtonText, c("text"));
    p.setColor(QPalette::Highlight, c("select"));
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::PlaceholderText, c("muted"));
    p.setColor(QPalette::ToolTipBase, c("card"));
    p.setColor(QPalette::ToolTipText, c("text"));
    p.setColor(QPalette::Disabled, QPalette::Text, c("muted"));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, c("muted"));
    p.setColor(QPalette::Disabled, QPalette::WindowText, c("muted"));
    QApplication::setPalette(p);

    QString sheet = QString::fromUtf8(kSheet);
    sheet.replace(QStringLiteral("@arrow@"), arrowImage(c("muted")));
    for (auto it = t.cbegin(); it != t.cend(); ++it)
        sheet.replace(QLatin1Char('@') + it.key() + QLatin1Char('@'), it.value());
    qApp->setStyleSheet(sheet);
}

}  // namespace dingcan
