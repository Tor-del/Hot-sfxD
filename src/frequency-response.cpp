#include "frequency-response.hpp"

#include <algorithm>
#include <cmath>

namespace hot_sfx {

FrequencyResponse::FrequencyResponse(std::span<const FrequencyPoint> points, Interpolation method)
    : method_(method), first_hz_(points.front().hz), last_hz_(points.back().hz) {
    points_.reserve(points.size());
    for (const auto &point : points)
        points_.push_back({method == Interpolation::linear_hz ? point.hz : std::log(point.hz), point.db});

    if (method != Interpolation::pchip_log_hz)
        return;

    for (std::size_t i = 1; i + 1 < points_.size(); ++i) {
        const auto &left = points_[i - 1];
        auto &center = points_[i];
        const auto &right = points_[i + 1];
        const double left_width = center.x - left.x;
        const double right_width = right.x - center.x;
        const double left_slope = (center.db - left.db) / left_width;
        const double right_slope = (right.db - center.db) / right_width;
        if (left_slope == 0.0 || right_slope == 0.0 || std::signbit(left_slope) != std::signbit(right_slope))
            continue;
        const double left_weight = 2.0 * right_width + left_width;
        const double right_weight = right_width + 2.0 * left_width;
        center.slope = (left_weight + right_weight) / (left_weight / left_slope + right_weight / right_slope);
    }
}

double FrequencyResponse::decibels(double hz) const {
    if (hz <= first_hz_)
        return points_.front().db;
    if (hz >= last_hz_)
        return points_.back().db;

    const double x = method_ == Interpolation::linear_hz ? hz : std::log(hz);
    const auto upper = std::upper_bound(points_.begin(), points_.end(), x,
                                        [](double value, const Point &point) { return value < point.x; });
    if (upper == points_.end())
        return points_.back().db;
    const auto &left = upper[-1];
    const auto &right = *upper;
    const double width = right.x - left.x;
    const double t = (x - left.x) / width;
    if (method_ != Interpolation::pchip_log_hz)
        return std::lerp(left.db, right.db, t);

    const double left_factor = 1.0 - t;
    return left_factor * left_factor * ((1.0 + 2.0 * t) * left.db + t * width * left.slope) +
           t * t * ((3.0 - 2.0 * t) * right.db - left_factor * width * right.slope);
}

} // namespace hot_sfx
