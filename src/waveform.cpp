#include "waveform.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <limits>

namespace dingcan {
namespace {

// Categorical palette, validated for both surfaces (see the dataviz skill's palette reference).
const char *const kLight[8] = {"#257de0", "#f47230", "#00b894", "#f2a600", "#ee7fac", "#008a17", "#6a4ce2", "#ec4647"};
const char *const kDark[8] = {"#338ced", "#e76624", "#00a888", "#d28e05", "#e24d8b", "#0aac23", "#9887ef", "#eb6263"};

}  // namespace

WaveformView::WaveformView(Clock clock, QWidget *parent) : QWidget(parent), clock_(std::move(clock)) {
    redraw_.setSingleShot(true);
    redraw_.setInterval(33);
    connect(&redraw_, &QTimer::timeout, this, [this] { if (isVisible() && !paused_) update(); });
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

bool WaveformView::dark() const { return palette().color(QPalette::Window).lightness() < 128; }

QColor WaveformView::seriesColor(int slot) const { return QColor((dark() ? kDark : kLight)[slot % 8]); }

QSize WaveformView::sizeHint() const { return {fontMetrics().height() * 40, fontMetrics().height() * 22}; }
QSize WaveformView::minimumSizeHint() const { return {fontMetrics().height() * 16, fontMetrics().height() * 10}; }

void WaveformView::setLanes(const QList<Lane> &lanes) {
    lanes_ = lanes;
    for (Series &s : series_)
        s.tracks.resize(static_cast<size_t>(lanes_.size()));
    update();
}

void WaveformView::setLaneVisible(int lane, bool visible) {
    if (lane >= 0 && lane < lanes_.size()) {
        lanes_[lane].visible = visible;
        update();
    }
}

int WaveformView::addSeries(const QString &name, int colorSlot) {
    Series s;
    s.id = nextId_++;
    s.slot = colorSlot;
    s.name = name;
    s.tracks.resize(static_cast<size_t>(lanes_.size()));
    series_.push_back(std::move(s));
    update();
    return series_.back().id;
}

WaveformView::Series *WaveformView::find(int id) {
    for (Series &s : series_)
        if (s.id == id)
            return &s;
    return nullptr;
}

void WaveformView::removeSeries(int id) {
    series_.erase(std::remove_if(series_.begin(), series_.end(), [id](const Series &s) { return s.id == id; }),
                  series_.end());
    update();
}

void WaveformView::renameSeries(int id, const QString &name) {
    if (Series *s = find(id)) {
        s->name = name;
        update();
    }
}

void WaveformView::append(int series, int lane, double time, double value) {
    Series *s = find(series);
    if (s && lane >= 0 && lane < static_cast<int>(s->tracks.size()) && std::isfinite(value)) {
        s->tracks[static_cast<size_t>(lane)].push(time, static_cast<float>(value));
        if (isVisible() && !paused_ && !redraw_.isActive())
            redraw_.start();
    }
}

void WaveformView::clear() {
    for (Series &s : series_)
        for (Track &t : s.tracks)
            t.clear();
    update();
}

void WaveformView::setPaused(bool paused) {
    if (paused == paused_)
        return;
    if (paused)
        pausedAt_ = clock_();
    paused_ = paused;
    update();
}

void WaveformView::setWindowSeconds(double seconds) {
    window_ = seconds;
    update();
}

int WaveformView::visibleLanes() const {
    int n = 0;
    for (const Lane &l : lanes_)
        n += l.visible;
    return n;
}

void WaveformView::mouseMoveEvent(QMouseEvent *event) {
    hover_ = event->pos();
    update();
}

void WaveformView::leaveEvent(QEvent *) {
    hover_ = {-1, -1};
    update();
}

// Legend: a short line key then the name, wrapped over as many rows as needed.
int WaveformView::legendHeight(const QFontMetrics &fm) const {
    if (series_.size() < 2)
        return 0;
    const int key = fm.height(), gap = fm.height();
    int x = 0, rows = 1;
    for (const Series &s : series_) {
        const int w = key + fm.horizontalAdvance(s.name) + gap;
        if (x + w > width() - fm.height() * 2 && x > 0) {
            x = 0;
            ++rows;
        }
        x += w;
    }
    return rows * (fm.height() + fm.height() / 4) + fm.height() / 2;
}

void WaveformView::drawLegend(QPainter &p, const QFontMetrics &fm, int width) const {
    if (series_.size() < 2)
        return;  // one series needs no legend; the page already says which motor it is
    const int key = fm.height(), gap = fm.height(), row = fm.height() + fm.height() / 4;
    int x = 0, y = 0;
    for (const Series &s : series_) {
        const int w = key + fm.horizontalAdvance(s.name) + gap;
        if (x + w > width && x > 0) {
            x = 0;
            y += row;
        }
        const int mid = y + fm.height() / 2;
        p.setPen(QPen(seriesColor(s.slot), 2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(x, mid, x + key * 3 / 4, mid);
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(QRect(x + key, y, w, fm.height()), Qt::AlignVCenter | Qt::AlignLeft, s.name);
        x += w;
    }
}

// One point per pixel column keeps a 60 000 sample track cheap: min and max of the column are
// drawn so a narrow spike is never lost.
QPolygonF WaveformView::polyline(const Track &track, const QRectF &r, double t0, double t1,
                                 double &minValue, double &maxValue) const {
    QPolygonF poly;
    const size_t first = track.lowerBound(t0);
    const size_t begin = first > 0 ? first - 1 : 0;  // one sample before the window so the line enters from the edge
    const double sx = r.width() / (t1 - t0);
    const auto px = [&](double t) { return r.left() + (t - t0) * sx; };
    int column = std::numeric_limits<int>::min();
    double lo = 0, hi = 0, last = 0;
    const auto flush = [&] {
        if (column == std::numeric_limits<int>::min())
            return;
        const double x = r.left() + column + 0.5;
        if (lo == hi) {
            poly << QPointF(x, lo);
        } else if (last >= (lo + hi) / 2) {
            poly << QPointF(x, lo) << QPointF(x, hi);
        } else {
            poly << QPointF(x, hi) << QPointF(x, lo);
        }
    };
    for (size_t i = begin; i < track.size(); ++i) {
        const double t = track.time(i), v = track.value(i);
        if (t > t1)
            break;
        if (i >= first) {
            minValue = std::min(minValue, v);
            maxValue = std::max(maxValue, v);
        }
        const int c = static_cast<int>(std::floor(px(t) - r.left()));
        if (c != column) {
            flush();
            column = c;
            lo = hi = v;
        } else {
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
        last = v;
    }
    flush();
    return poly;
}

WaveformView::Geometry WaveformView::layout(const QFontMetrics &fm) const {
    Geometry g;
    const int left = fm.horizontalAdvance(QStringLiteral("-0000.00")) + fm.height() / 2;
    const int bottom = fm.height() * 2;  // room for the time axis
    const int legend = legendHeight(fm);
    const int n = std::max(1, visibleLanes());
    const double gapY = fm.height() * 1.6;  // room for the next lane's title
    const double titleRoom = fm.height() * 1.3;
    const QRectF area(left, legend + titleRoom, width() - left - fm.height(),
                      height() - legend - titleRoom - bottom);
    const double laneH = (area.height() - gapY * (n - 1)) / n;
    g.plot = area;
    g.t1 = now();
    g.t0 = g.t1 - window_;
    double y = area.top();
    for (const Lane &lane : lanes_) {
        if (!lane.visible) {
            g.lane.emplace_back();
            continue;
        }
        g.lane.emplace_back(area.left(), y, area.width(), std::max(laneH, 20.0));
        y += laneH + gapY;
    }
    return g;
}

void WaveformView::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QFontMetrics fm(font());
    const QColor muted = palette().color(QPalette::PlaceholderText);
    const QColor grid = dark() ? QColor("#303030") : QColor("#e7e7e7");
    const Geometry g = layout(fm);

    drawLegend(p, fm, width() - fm.height() * 2);
    int lastVisible = -1;
    for (int i = 0; i < lanes_.size(); ++i)
        if (lanes_[i].visible)
            lastVisible = i;
    if (lastVisible < 0) {
        p.setPen(muted);
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("没有选中的波形"));
        return;
    }
    for (int i = 0; i < lanes_.size(); ++i)
        if (lanes_[i].visible)
            drawLane(p, i, g.lane[static_cast<size_t>(i)], g.t0, g.t1, i == lastVisible, muted, grid);
    drawTooltip(p, g, fm);
}

void WaveformView::drawLane(QPainter &p, int lane, const QRectF &r, double t0, double t1, bool bottom,
                            const QColor &muted, const QColor &grid) const {
    const QFontMetrics fm(font());
    double lo = std::numeric_limits<double>::max(), hi = std::numeric_limits<double>::lowest();
    std::vector<QPolygonF> lines;
    lines.reserve(series_.size());
    for (const Series &series : series_)
        lines.push_back(polyline(series.tracks[static_cast<size_t>(lane)], r, t0, t1, lo, hi));
    const bool any = lo <= hi;
    const NiceScale y = niceScale(any ? lo : 0, any ? hi : 1, 4);

    p.setPen(QPen(grid, 1));
    for (double v = y.lo; v <= y.hi + y.step * 0.01; v += y.step) {
        const double py = r.bottom() - (v - y.lo) / (y.hi - y.lo) * r.height();
        p.drawLine(QPointF(r.left(), py), QPointF(r.right(), py));
        p.setPen(muted);
        p.drawText(QRectF(0, py - fm.height() / 2, r.left() - fm.height() / 4, fm.height()),
                   Qt::AlignRight | Qt::AlignVCenter, tickText(v, y.step));
        p.setPen(QPen(grid, 1));
    }
    const double step = window_ <= 12 ? 1 : window_ <= 40 ? 5 : 10;
    for (double t = std::ceil(std::max(t0, 0.0) / step) * step; t <= t1; t += step) {
        const double px = r.left() + (t - t0) / (t1 - t0) * r.width();
        p.setPen(QPen(grid, 1));
        p.drawLine(QPointF(px, r.top()), QPointF(px, r.bottom()));
        if (bottom) {
            p.setPen(muted);
            p.drawText(QRectF(px - 30, r.bottom() + fm.height() / 4, 60, fm.height()), Qt::AlignCenter,
                       QStringLiteral("%1 s").arg(t, 0, 'f', 0));
        }
    }
    p.setPen(muted);
    p.drawText(QRectF(r.left(), r.top() - fm.height() * 1.15, r.width(), fm.height()), Qt::AlignLeft | Qt::AlignVCenter,
               lanes_[lane].unit.isEmpty() ? lanes_[lane].title : lanes_[lane].title + QStringLiteral(" (") + lanes_[lane].unit + QLatin1Char(')'));

    p.save();
    p.setClipRect(r.adjusted(0, -2, 0, 2));
    const double sy = r.height() / (y.hi - y.lo);
    for (size_t i = 0; i < lines.size(); ++i) {
        QPolygonF &line = lines[i];
        for (QPointF &point : line)
            point.setY(r.bottom() - (point.y() - y.lo) * sy);
        if (line.size() < 2)
            continue;
        // Dense traces already contain the min/max envelope of each pixel column.
        // A cosmetic single-pixel pen uses Qt's fast raster line path.
        const bool dense = line.size() >= r.width();
        p.setRenderHint(QPainter::Antialiasing, !dense);
        p.setPen(QPen(seriesColor(series_[i].slot), dense ? 0 : 2));
        p.drawPolyline(line);
    }
    p.restore();
}

// Crosshair snapped to the nearest sample time; lists every series' value at that time.
void WaveformView::drawTooltip(QPainter &p, const Geometry &g, const QFontMetrics &fm) const {
    if (hover_.x() < g.plot.left() || hover_.x() > g.plot.right() || hover_.y() < g.plot.top() ||
        hover_.y() > g.plot.bottom())
        return;
    int lane = -1;
    for (int i = 0; i < lanes_.size(); ++i)
        if (lanes_[i].visible && g.lane[static_cast<size_t>(i)].adjusted(0, -fm.height(), 0, fm.height() / 2).contains(hover_))
            lane = i;
    if (lane < 0)
        return;
    const double t = g.t0 + (hover_.x() - g.plot.left()) / g.plot.width() * (g.t1 - g.t0);
    QStringList lines;
    QList<QColor> colors;
    double snapped = t;
    double bestDist = 1e9;
    for (const Series &s : series_) {
        const Track &tr = s.tracks[static_cast<size_t>(lane)];
        if (tr.size() == 0)
            continue;
        const size_t i = std::min(tr.lowerBound(t), tr.size() - 1);
        const size_t j = i > 0 && std::abs(tr.time(i - 1) - t) < std::abs(tr.time(i) - t) ? i - 1 : i;
        if (std::abs(tr.time(j) - t) < bestDist) {
            bestDist = std::abs(tr.time(j) - t);
            snapped = tr.time(j);
        }
        lines << QStringLiteral("%1  %2").arg(tr.value(j), 0, 'f', 3).arg(s.name);
        colors << seriesColor(s.slot);
    }
    if (lines.isEmpty())
        return;
    const double x = g.plot.left() + (snapped - g.t0) / (g.t1 - g.t0) * g.plot.width();
    p.setPen(QPen(palette().color(QPalette::PlaceholderText), 1));
    p.drawLine(QPointF(x, g.plot.top()), QPointF(x, g.plot.bottom()));
    int w = 0;
    for (const QString &l : lines)
        w = std::max(w, fm.horizontalAdvance(l));
    const int pad = fm.height() / 2, key = fm.height();
    const QRectF box(0, 0, w + key + pad * 2, lines.size() * fm.height() + pad * 2);
    QPointF at(hover_.x() + 14, hover_.y() + 14);
    if (at.x() + box.width() > width())
        at.setX(hover_.x() - 14 - box.width());
    if (at.y() + box.height() > height())
        at.setY(height() - box.height());
    p.setPen(QPen(palette().color(QPalette::Mid), 1));
    p.setBrush(palette().color(QPalette::ToolTipBase));
    p.drawRoundedRect(box.translated(at), 6, 6);
    for (int i = 0; i < lines.size(); ++i) {
        const double ty = at.y() + pad + i * fm.height();
        p.setPen(QPen(colors[i], 2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(at.x() + pad, ty + fm.height() / 2), QPointF(at.x() + pad + key * 3 / 4, ty + fm.height() / 2));
        p.setPen(palette().color(QPalette::ToolTipText));
        p.drawText(QRectF(at.x() + pad + key, ty, w + key, fm.height()), Qt::AlignVCenter, lines[i]);
    }
}

}  // namespace dingcan
