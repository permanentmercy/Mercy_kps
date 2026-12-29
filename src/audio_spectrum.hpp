#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <mutex>
#include <thread>
#include <vector>

namespace mercy {

class AudioCaptureNative {
public:
    static constexpr size_t kRingSize = 1024;
    static constexpr int kSilenceTimeoutMs = 150;

    static AudioCaptureNative& instance();

    AudioCaptureNative();
    ~AudioCaptureNative();

    AudioCaptureNative(const AudioCaptureNative&) = delete;
    AudioCaptureNative& operator=(const AudioCaptureNative&) = delete;

    void start();
    void stop();

    bool is_running() const { return running_.load(std::memory_order_acquire); }
    bool is_available() const { return available_.load(std::memory_order_acquire); }
    bool is_active_audio() const;
    int sample_rate() const { return sample_rate_.load(std::memory_order_acquire); }

    // Copies the linearized 1024-sample mono float32 ring buffer into out_pcm.
    // Returns false if capture is unavailable or silent beyond kSilenceTimeoutMs.
    bool get_pcm_frame(std::vector<float>& out_pcm, int& out_sample_rate) const;
    std::vector<float> get_pcm_frame(int* out_sample_rate = nullptr) const;

private:
    void capture_loop();
    void push_mono_samples(const float* samples, size_t count);
    void sleep_interruptible(int total_ms) const;

    std::atomic<bool> running_{false};
    std::atomic<bool> available_{false};
    std::atomic<int> sample_rate_{48000};
    std::mutex lifecycle_mutex_;
    std::thread thread_;

    mutable std::mutex buf_mutex_;
    std::array<float, kRingSize> ring_{};
    size_t write_pos_ = 0;
    bool has_audio_ = false;
    std::chrono::steady_clock::time_point last_audio_time_{};
};

class SpectrumEngineNative {
public:
    static constexpr int kFftSize = 1024;
    static constexpr float kLowerCutoffHz = 50.0f;
    static constexpr float kUpperCutoffHz = 14000.0f;
    static constexpr float kNoiseFloor = 1.5e-4f;
    static constexpr int kPeakHoldFrames = 12;

    SpectrumEngineNative();

    void process_audio(const std::vector<float>& pcm,
                       int sample_rate,
                       int n_bars,
                       float smoothing,
                       bool monstercat,
                       std::vector<float>& out_bars,
                       std::vector<float>& out_peaks);

    void process_kps(const std::vector<double>& recent_ages_sec,
                     int n_bars,
                     float smoothing,
                     bool monstercat,
                     std::vector<float>& out_bars,
                     std::vector<float>& out_peaks);

private:
    struct BandPlanItem {
        bool is_subbin = false;
        int idx0 = 1;
        int idx1 = 2;
        float frac = 0.0f;
        float eq_gain = 1.0f;
    };

    void init_fft_tables();
    void ensure_state(int n_bars);
    void ensure_band_plan(int n_bars, int sample_rate);
    void compute_rfft_magnitude(const float* input_1024);
    void apply_physics(std::vector<float>& target,
                       float smoothing,
                       bool monstercat,
                       std::vector<float>& out_bars,
                       std::vector<float>& out_peaks);

    // Precomputed 1024-pt Hann window & Radix-2 Cooley-Tukey tables
    std::array<float, kFftSize> hann_window_{};
    std::array<int, kFftSize> bit_rev_{};
    std::array<float, kFftSize / 2> twiddle_re_{};
    std::array<float, kFftSize / 2> twiddle_im_{};

    // Scratch buffers
    std::array<float, kFftSize> fft_re_{};
    std::array<float, kFftSize> fft_im_{};
    std::array<float, kFftSize / 2 + 1> mag_{};
    std::vector<float> raw_bands_;
    std::vector<float> mc_scratch_;

    // Cached logarithmic band plan
    int plan_n_bars_ = 0;
    int plan_sample_rate_ = 0;
    std::vector<BandPlanItem> band_plan_;

    // CAVA autosens AGC & bar physics state
    float sens_ = 12.0f;
    std::vector<float> bars_;
    std::vector<float> prev_peaks_;
    std::vector<int> fall_frames_;

    // Peak-hold cap physics state
    std::vector<float> cap_heights_;
    std::vector<int> cap_hold_;
    std::vector<float> cap_vel_;
};

}  // namespace mercy
