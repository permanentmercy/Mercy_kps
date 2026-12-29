#include "stats_engine.hpp"

#include <algorithm>
#include <cmath>

namespace mercy {

void StatsEngine::record_press() {
    auto now = Clock::now();
    timestamps_.push_back(now);
    prune(now);
    int cur = static_cast<int>(timestamps_.size());
    if (cur > peak_kps_) peak_kps_ = cur;
}

void StatsEngine::reset_peak() {
    peak_kps_ = 0;
    timestamps_.clear();
}

void StatsEngine::prune(Clock::time_point now) {
    const auto cutoff = now - std::chrono::seconds(1);
    while (!timestamps_.empty() && timestamps_.front() < cutoff) {
        timestamps_.pop_front();
    }
}

int StatsEngine::current_kps() {
    prune(Clock::now());
    return static_cast<int>(timestamps_.size());
}

int StatsEngine::peak_kps() {
    int cur = current_kps();
    if (cur > peak_kps_) peak_kps_ = cur;
    return peak_kps_;
}

int StatsEngine::current_bpm() {
    return current_kps() * 15;
}

}  // namespace mercy
