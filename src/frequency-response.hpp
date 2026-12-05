#pragma once

#include <span>
#include <vector>

namespace hot_sfx {

struct FrequencyPoint {
    double hz;
    double db;
};

enum class Interpolation {
    linear_hz,
    linear_log_hz,
    pchip_log_hz,
};

class FrequencyResponse {
  public:
    FrequencyResponse(std::span<const FrequencyPoint> points, Interpolation method);
    double decibels(double hz) const;

  private:
    struct Point {
        double x;
        double db;
        double slope = 0.0;
    };

    Interpolation method_;
    double first_hz_;
    double last_hz_;
    std::vector<Point> points_;
};

} // namespace hot_sfx
