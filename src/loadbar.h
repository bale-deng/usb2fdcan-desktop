#pragma once
#include <QWidget>

namespace dingcan {

// Horizontal meter whose fill reveals a fixed green, orange, red gradient: the further the bar
// is filled, the hotter the colour at its tip.
class LoadBar : public QWidget {
public:
    explicit LoadBar(QWidget *parent = nullptr);
    void setValue(double fraction);  // 0..1, larger values are clamped
    double value() const { return value_; }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    double value_ = 0;
};

}  // namespace dingcan
