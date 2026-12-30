#pragma once

#include <windows.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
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

    static std::vector<std::string> enumerate_loopback_devices();

    bool start(const std::string& device_name = {});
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
    void capture_loop(std::string target_device);
    void push_mono_samples(const float* samples, size_t count);
    void sleep_interruptible(int total_ms) const;

    std::atomic<bool> running_{false};
    std::atomic<bool> available_{false};
    std::atomic<int> sample_rate_{48000};
    std::atomic<int64_t> last_audio_tick_ms_{0};
    HANDLE stop_event_ = nullptr;
    std::mutex lifecycle_mutex_;
    std::thread thread_;
    std::string device_name_;

    mutable std::mutex buf_mutex_;
    std::array<float, kRingSize> ring_{};
    size_t write_pos_ = 0;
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
    void ensure_kps_band_plan(int n_bars);
    void compute_rfft_power(const float* input_1024);
    void apply_physics(std::vector<float>& target,
                       float smoothing,
                       bool monstercat,
                       std::vector<float>& out_bars,
                       std::vector<float>& out_peaks);

    // Precomputed 1024-pt Hann window, Radix-2 Cooley-Tukey tables, & power LUTs
    std::array<float, kFftSize> hann_window_{};
    std::array<int, kFftSize> bit_rev_{};
    std::array<float, kFftSize / 2> twiddle_re_{};
    std::array<float, kFftSize / 2> twiddle_im_{};
    std::array<float, 128> fall_pow_lut_{};
    std::array<float, 257> gamma_lut_{};

    // Scratch buffers
    std::array<float, kFftSize> fft_re_{};
    std::array<float, kFftSize> fft_im_{};
    std::array<float, kFftSize / 2 + 1> mag_sq_{};
    std::vector<float> raw_bands_;
    std::vector<float> mc_scratch_;

    // Cached logarithmic band plans
    int plan_n_bars_ = 0;
    int plan_sample_rate_ = 0;
    std::vector<BandPlanItem> band_plan_;
    int kps_plan_n_bars_ = 0;
    std::vector<std::pair<int, int>> kps_band_plan_;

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
