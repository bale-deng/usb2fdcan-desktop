#pragma once
#include <QList>
#include <QPointF>
#include <QTimer>
#include <QWidget>
#include <functional>
#include <vector>

#include "waveform_track.h"

namespace dingcan {

// Live strip chart. One lane per quantity (each with its own y axis, all sharing the time axis),
// one line per motor in every lane. Lines keep their colour for as long as the motor exists.
class WaveformView : public QWidget {
    Q_OBJECT
public:
    struct Lane {
        QString title, unit;
        bool visible = true;
    };
    using Clock = std::function<double()>;

    explicit WaveformView(Clock clock, QWidget *parent = nullptr);

    void setLanes(const QList<Lane> &lanes);
    int laneCount() const { return static_cast<int>(lanes_.size()); }
    void setLaneVisible(int lane, bool visible);

    int addSeries(const QString &name, int colorSlot);  // returns the series id
    void removeSeries(int id);
    void renameSeries(int id, const QString &name);
    void append(int series, int lane, double time, double value);
    void clear();

    void setPaused(bool paused);
    bool paused() const { return paused_; }
    void setWindowSeconds(double seconds);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    // Time 0 is the first visible instant: before the connection opened there is nothing to show.

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    struct Series {
        int id = 0, slot = 0;
        QString name;
        std::vector<Track> tracks;  // one per lane
    };
    struct Geometry {
        QRectF plot;                // x range shared by all lanes
        std::vector<QRectF> lane;   // one rect per visible lane, empty rect for hidden ones
        double t0 = 0, t1 = 1;
    };

    Series *find(int id);
    int visibleLanes() const;
    Geometry layout(const QFontMetrics &fm) const;
    int legendHeight(const QFontMetrics &fm) const;
    void drawLegend(QPainter &p, const QFontMetrics &fm, int width) const;
    void drawLane(QPainter &p, int lane, const QRectF &r, double t0, double t1, bool bottom, const QColor &ink,
                  const QColor &grid) const;
    void drawTooltip(QPainter &p, const Geometry &g, const QFontMetrics &fm) const;
    QPolygonF polyline(const Track &track, const QRectF &r, double t0, double t1, double &minValue, double &maxValue) const;
    QColor seriesColor(int slot) const;
    bool dark() const;
    double now() const { return paused_ ? pausedAt_ : clock_(); }

    QTimer redraw_;
    Clock clock_;
    QList<Lane> lanes_;
    std::vector<Series> series_;
    int nextId_ = 1;
    double window_ = 10.0;
    bool paused_ = false;
    double pausedAt_ = 0;
    QPoint hover_{-1, -1};
};

}  // namespace dingcan
