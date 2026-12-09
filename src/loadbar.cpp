#include "loadbar.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

namespace dingcan {

LoadBar::LoadBar(QWidget *parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
}

void LoadBar::setValue(double fraction) {
    fraction = std::clamp(fraction, 0.0, 1.0);
    if (std::abs(fraction - value_) < 0.0005)
        return;
    value_ = fraction;
    update();
}

QSize LoadBar::sizeHint() const {
    const int h = fontMetrics().height();
    return {h * 12, h * 2 / 3};
}

QSize LoadBar::minimumSizeHint() const { return {fontMetrics().height() * 4, fontMetrics().height() * 2 / 3}; }

void LoadBar::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = rect();
    const qreal radius = r.height() / 2;

    QPainterPath track;
    track.addRoundedRect(r, radius, radius);
    p.fillPath(track, palette().color(QPalette::Button));
    if (value_ <= 0)
        return;

    QLinearGradient gradient(r.left(), 0, r.right(), 0);  // spans the whole track, not just the fill
    gradient.setColorAt(0.0, QColor(0x22, 0xc5, 0x5e));
    gradient.setColorAt(0.5, QColor(0xf5, 0x9e, 0x0b));
    gradient.setColorAt(1.0, QColor(0xef, 0x44, 0x44));
    const qreal width = std::max(value_ * r.width(), std::min(r.width(), r.height()));  // keep a round cap
    QPainterPath fill;
    fill.addRoundedRect(QRectF(r.left(), r.top(), width, r.height()), radius, radius);
    p.fillPath(fill, gradient);
}

}  // namespace dingcan
