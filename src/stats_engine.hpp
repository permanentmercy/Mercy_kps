#pragma once

#include <chrono>
#include <cstddef>
#include <vector>

namespace mercy {

class StatsEngine {
public:
    using Clock = std::chrono::steady_clock;

    StatsEngine();

    void record_press();
    void reset_peak();
    int current_kps();
    int peak_kps();
    int current_bpm();
    void snapshot(int& out_kps, int& out_peak, int& out_bpm);

private:
    void prune(Clock::time_point now);

    std::vector<Clock::time_point> ring_;
    size_t head_ = 0;
    size_t count_ = 0;
    int peak_kps_ = 0;
};

}  // namespace mercy
