#pragma once

#include <chrono>
#include <deque>

namespace mercy {

class StatsEngine {
public:
    using Clock = std::chrono::steady_clock;

    void record_press();
    void reset_peak();
    int current_kps();
    int peak_kps();
    int current_bpm();
    void snapshot(int& out_kps, int& out_peak, int& out_bpm);

private:
    void prune(Clock::time_point now);

    std::deque<Clock::time_point> timestamps_;
    int peak_kps_ = 0;
};

}  // namespace mercy
