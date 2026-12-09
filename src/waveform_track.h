#pragma once
#include <QString>
#include <algorithm>
#include <cmath>
#include <vector>

namespace dingcan {

// Fixed-size ring of (time, value) samples for one series in one lane. Time never goes backwards,
// so a logical index can be binary searched. Memory is allocated on the first sample.
class Track {
public:
    static constexpr size_t kCapacity = 60000;

    void push(double t, float v) {
        if (t_.empty()) {
            t_.resize(kCapacity);
            v_.resize(kCapacity);
        }
        size_t slot;
        if (count_ == kCapacity) {
            slot = head_;
            head_ = (head_ + 1) % kCapacity;
        } else {
            slot = (head_ + count_) % kCapacity;
            ++count_;
        }
        t_[slot] = t;
        v_[slot] = v;
    }
    void clear() { head_ = count_ = 0; }
    size_t size() const { return count_; }
    double time(size_t i) const { return t_[(head_ + i) % kCapacity]; }
    float value(size_t i) const { return v_[(head_ + i) % kCapacity]; }

    // First logical index whose time is >= t.
    size_t lowerBound(double t) const {
        size_t lo = 0, hi = count_;
        while (lo < hi) {
            const size_t mid = (lo + hi) / 2;
            if (time(mid) < t)
                lo = mid + 1;
            else
                hi = mid;
        }
        return lo;
    }

private:
    std::vector<double> t_;
    std::vector<float> v_;
    size_t head_ = 0, count_ = 0;
};

// Round axis limits outward to a 1/2/5 step so tick labels stay stable while the data moves.
struct NiceScale {
    double lo = 0, hi = 1, step = 0.25;
};

inline double niceStep(double raw) {
    if (!(raw > 0))
        return 1;
    const double mag = std::pow(10.0, std::floor(std::log10(raw)));
    const double n = raw / mag;
    return (n <= 1 ? 1 : n <= 2 ? 2 : n <= 5 ? 5 : 10) * mag;
}

inline NiceScale niceScale(double lo, double hi, int ticks) {
    if (hi - lo < 1e-9) {
        const double pad = std::max(0.5, std::abs(lo) * 0.1);
        lo -= pad;
        hi += pad;
    } else {
        const double pad = (hi - lo) * 0.06;
        lo -= pad;
        hi += pad;
    }
    NiceScale s;
    s.step = niceStep((hi - lo) / ticks);
    s.lo = std::floor(lo / s.step) * s.step;
    s.hi = std::ceil(hi / s.step) * s.step;
    return s;
}

inline QString tickText(double v, double step) {
    const int decimals = step >= 1 ? 0 : std::min(6, static_cast<int>(std::ceil(-std::log10(step))));
    if (std::abs(v) < step * 1e-6)
        v = 0;
    return QString::number(v, 'f', decimals);
}

}  // namespace dingcan
