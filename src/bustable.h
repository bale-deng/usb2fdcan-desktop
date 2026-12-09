#pragma once
#include <QTableView>

namespace dingcan {

// Table of bus frames. Row height, column widths and the strip width all derive from the font,
// so the table scales with the system font size and with Ctrl+wheel zoom.
class BusTable : public QTableView {
    Q_OBJECT
public:
    explicit BusTable(QWidget *parent = nullptr);
    void setPointSize(double points);
    double pointSize() const { return points_; }
    bool atBottom() const;

signals:
    void zoomRequested(int direction);

protected:
    void wheelEvent(QWheelEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void layoutColumns();
    double points_ = 10;
};

}  // namespace dingcan
