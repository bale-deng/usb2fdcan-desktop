#include "bustable.h"

#include <QApplication>
#include <QFontDatabase>
#include <QHeaderView>
#include <QPainter>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QWheelEvent>
#include <algorithm>

#include "framemodel.h"

namespace dingcan {
namespace {

int stripWidth(const QFontMetrics &fm) { return std::max(3, fm.height() / 4); }

// Draws a colored strip at the left edge of the channel cell: CAN1 blue, CAN2 orange.
class ChannelDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        QStyleOptionViewItem o = option;
        initStyleOption(&o, index);
        const QString text = o.text;
        o.text.clear();
        const QWidget *w = option.widget;
        (w ? w->style() : QApplication::style())->drawControl(QStyle::CE_ItemViewItem, &o, p, w);
        const int strip = stripWidth(option.fontMetrics);
        const int channel = index.data(Qt::UserRole).toInt();
        if (channel == 1 || channel == 2)
            p->fillRect(QRect(option.rect.left(), option.rect.top(), strip, option.rect.height()),
                        channel == 1 ? QColor(0x3b, 0x82, 0xf6) : QColor(0xf5, 0x9e, 0x0b));
        const bool selected = option.state & QStyle::State_Selected;
        p->setPen(selected ? o.palette.highlightedText().color() : o.palette.text().color());
        p->setFont(option.font);
        p->drawText(option.rect, Qt::AlignCenter, text);
    }
};

}  // namespace

BusTable::BusTable(QWidget *parent) : QTableView(parent) {
    setSelectionBehavior(SelectRows);
    setSelectionMode(SingleSelection);
    setEditTriggers(NoEditTriggers);
    setAlternatingRowColors(true);
    setShowGrid(false);
    setWordWrap(false);
    setTextElideMode(Qt::ElideRight);
    setVerticalScrollMode(ScrollPerPixel);
    verticalHeader()->hide();
    verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    horizontalHeader()->setFont(QApplication::font());
    horizontalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    horizontalHeader()->setStretchLastSection(true);
    horizontalHeader()->setHighlightSections(false);
    horizontalHeader()->setDefaultAlignment(Qt::AlignCenter);
    setItemDelegateForColumn(FrameModel::Channel, new ChannelDelegate(this));
    setPointSize(QFontDatabase::systemFont(QFontDatabase::FixedFont).pointSizeF());
}

void BusTable::setPointSize(double points) {
    points_ = std::clamp(points, 8.0, 20.0);
    QFont f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    f.setPointSizeF(points_);
    setFont(f);
    horizontalHeader()->setFont(QApplication::font());
    verticalHeader()->setDefaultSectionSize(fontMetrics().height() * 3 / 2);
    horizontalHeader()->setFixedHeight(fontMetrics().height() * 7 / 4);
    layoutColumns();
}

bool BusTable::atBottom() const {
    const QScrollBar *sb = verticalScrollBar();
    return sb->value() >= sb->maximum() - 2;
}

void BusTable::wheelEvent(QWheelEvent *event) {
    if (event->modifiers() & Qt::ControlModifier) {
        const int dy = event->angleDelta().y();
        if (dy != 0)
            emit zoomRequested(dy > 0 ? 1 : -1);
        event->accept();
        return;
    }
    QTableView::wheelEvent(event);
}

void BusTable::resizeEvent(QResizeEvent *event) {
    QTableView::resizeEvent(event);
    layoutColumns();
}

void BusTable::layoutColumns() {
    if (!model())
        return;
    const QFontMetrics fm(font());
    const QFontMetrics hm(horizontalHeader()->font());
    const int pad = fm.horizontalAdvance(QLatin1Char('M'));
    // Share extra space with metadata columns on wide displays.
    const int extraSpace = std::max(0, viewport()->width() - fm.horizontalAdvance(QLatin1Char('0')) * 110);
    const auto width = [&](int col, const QString &sample, int extra = 0) {
        const QString header = model()->headerData(col, Qt::Horizontal).toString();
        const int w = std::max(fm.horizontalAdvance(sample) + extra, hm.horizontalAdvance(header)) + pad + extraSpace / 12;
        horizontalHeader()->resizeSection(col, w);
        return w;
    };
    int fixed = 0;
    fixed += width(FrameModel::Seq, QStringLiteral("0000000000"));
    fixed += width(FrameModel::Time, QStringLiteral("00000.000000"));
    const int delta = width(FrameModel::Delta, QStringLiteral("0000.000"));
    fixed += width(FrameModel::Channel, QStringLiteral(" CAN1"), stripWidth(fm));
    fixed += width(FrameModel::Direction, QStringLiteral("↓ RX"));
    fixed += width(FrameModel::Id, QStringLiteral("0x00000000"));
    fixed += width(FrameModel::Dlc, QStringLiteral("00"));
    // On a narrow window drop the delta column first so the data column keeps its room.
    const bool showDelta = viewport()->width() >= fixed + delta + fm.horizontalAdvance(QLatin1Char('0')) * 26;
    setColumnHidden(FrameModel::Delta, !showDelta);
}

}  // namespace dingcan
