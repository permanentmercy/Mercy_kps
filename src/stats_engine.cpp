#include "stats_engine.hpp"

namespace mercy {

StatsEngine::StatsEngine() : ring_(256) {}

void StatsEngine::record_press() {
    const auto now = Clock::now();
    prune(now);
    if (count_ == ring_.size()) {
        const size_t old_cap = ring_.size();
        const size_t new_cap = old_cap > 0 ? old_cap * 2 : 256;
        std::vector<Clock::time_point> grown(new_cap);
        for (size_t i = 0; i < count_; ++i) {
            grown[i] = ring_[(head_ + i) % old_cap];
        }
        ring_ = std::move(grown);
        head_ = 0;
    }
    ring_[(head_ + count_) % ring_.size()] = now;
    ++count_;
    const int cur = static_cast<int>(count_);
    if (cur > peak_kps_) peak_kps_ = cur;
}

void StatsEngine::reset_peak() {
    peak_kps_ = 0;
}

void StatsEngine::prune(Clock::time_point now) {
    const auto cutoff = now - std::chrono::seconds(1);
    const size_t cap = ring_.size();
    while (count_ > 0 && ring_[head_] < cutoff) {
        head_ = (head_ + 1) % cap;
        --count_;
    }
    if (count_ == 0) {
        head_ = 0;
    }
}

int StatsEngine::current_kps() {
    prune(Clock::now());
    return static_cast<int>(count_);
}

int StatsEngine::peak_kps() {
    const int cur = current_kps();
    if (cur > peak_kps_) peak_kps_ = cur;
    return peak_kps_;
}

int StatsEngine::current_bpm() {
    return current_kps() * 15;
}

void StatsEngine::snapshot(int& out_kps, int& out_peak, int& out_bpm) {
    prune(Clock::now());
    const int cur = static_cast<int>(count_);
    if (cur > peak_kps_) peak_kps_ = cur;
    out_kps = cur;
    out_peak = peak_kps_;
    out_bpm = cur * 15;
}

}  // namespace mercy
