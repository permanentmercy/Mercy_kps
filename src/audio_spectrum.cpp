#include "audio_spectrum.hpp"
#include "logger.hpp"

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <propsys.h>
#include <initguid.h>
#include <functiondiscoverykeys_devpkey.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <sstream>
#include <string>

namespace mercy {
namespace {

constexpr float kPi = 3.14159265358979323846f;

constexpr GUID kSubtypeIeeeFloat = {
    0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};

constexpr GUID kSubtypePcm = {
    0x00000001, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};

template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    ~ComPtr() { reset(); }

    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;

    T* get() const { return ptr_; }
    T* operator->() const { return ptr_; }
    explicit operator bool() const { return ptr_ != nullptr; }

    T** put() {
        reset();
        return &ptr_;
    }

    void reset() {
        if (ptr_) {
            ptr_->Release();
            ptr_ = nullptr;
        }
    }

private:
    T* ptr_ = nullptr;
};

std::string hr_hex(HRESULT hr) {
    std::ostringstream oss;
    oss << "0x" << std::hex << std::uppercase << static_cast<unsigned long>(hr);
    return oss.str();
}

std::string wide_to_utf8(const wchar_t* wstr) {
    if (!wstr || !*wstr) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) return {};
    std::string out(static_cast<size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr, -1, out.data(), len, nullptr, nullptr);
    return out;
}

std::string get_device_friendly_name(IMMDevice* device) {
    if (!device) return {};
    ComPtr<IPropertyStore> props;
    if (FAILED(device->OpenPropertyStore(STGM_READ, props.put())) || !props) {
        return {};
    }
    PROPVARIANT var;
    PropVariantInit(&var);
    std::string name;
    if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &var))) {
        if (var.vt == VT_LPWSTR && var.pwszVal) {
            name = wide_to_utf8(var.pwszVal);
        }
        PropVariantClear(&var);
    }
    return name;
}

enum class SampleFormat {
    Unknown,
    Float32,
    Int16,
    Int32,
};

SampleFormat detect_sample_format(const WAVEFORMATEX* wf) {
    if (!wf) return SampleFormat::Unknown;
    if (wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT && wf->wBitsPerSample == 32) {
        return SampleFormat::Float32;
    }
    if (wf->wFormatTag == WAVE_FORMAT_PCM) {
        if (wf->wBitsPerSample == 16) return SampleFormat::Int16;
        if (wf->wBitsPerSample == 32) return SampleFormat::Int32;
    }
    if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
        wf->cbSize >= (sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX))) {
        const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wf);
        if (std::memcmp(&ext->SubFormat, &kSubtypeIeeeFloat, sizeof(GUID)) == 0 &&
            wf->wBitsPerSample == 32) {
            return SampleFormat::Float32;
        }
        if (std::memcmp(&ext->SubFormat, &kSubtypePcm, sizeof(GUID)) == 0) {
            if (wf->wBitsPerSample == 16) return SampleFormat::Int16;
            if (wf->wBitsPerSample == 32) return SampleFormat::Int32;
        }
    }
    return SampleFormat::Unknown;
}

}  // namespace

// ============================================================================
// AudioCaptureNative
// ============================================================================

AudioCaptureNative& AudioCaptureNative::instance() {
    static AudioCaptureNative inst;
    return inst;
}

AudioCaptureNative::AudioCaptureNative() = default;

AudioCaptureNative::~AudioCaptureNative() {
    stop();
}

std::vector<std::string> AudioCaptureNative::enumerate_loopback_devices() {
    std::vector<std::string> devices;
    const HRESULT com_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool com_owned = SUCCEEDED(com_hr);
    if (FAILED(com_hr) && com_hr != RPC_E_CHANGED_MODE) {
        log_error("audio", "enumerate_loopback_devices CoInitializeEx failed: " + hr_hex(com_hr));
        return devices;
    }

    {
        ComPtr<IMMDeviceEnumerator> enumerator;
        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                      __uuidof(IMMDeviceEnumerator),
                                      reinterpret_cast<void**>(enumerator.put()));
        if (SUCCEEDED(hr) && enumerator) {
            ComPtr<IMMDeviceCollection> collection;
            hr = enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, collection.put());
            if (SUCCEEDED(hr) && collection) {
                UINT count = 0;
                if (SUCCEEDED(collection->GetCount(&count))) {
                    devices.reserve(count);
                    for (UINT i = 0; i < count; ++i) {
                        ComPtr<IMMDevice> dev;
                        if (SUCCEEDED(collection->Item(i, dev.put())) && dev) {
                            std::string name = get_device_friendly_name(dev.get());
                            if (!name.empty()) {
                                devices.push_back(std::move(name));
                            }
                        }
                    }
                }
            }
        }
    }

    if (com_owned) {
        CoUninitialize();
    }

    std::sort(devices.begin(), devices.end());
    return devices;
}

bool AudioCaptureNative::start(const std::string& device_name) {
    bool need_restart = false;
    {
        std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
        if (running_.load(std::memory_order_acquire)) {
            if (!device_name.empty() && device_name != device_name_) {
                need_restart = true;
            } else {
                return true;
            }
        }
    }
    if (need_restart) {
        stop();
    }

    std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
    if (running_.load(std::memory_order_acquire)) {
        return true;
    }
    if (thread_.joinable()) {
        thread_.join();
    }

    device_name_ = device_name;

    if (stop_event_) {
        ResetEvent(stop_event_);
    } else {
        stop_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    }

    running_.store(true, std::memory_order_release);
    available_.store(false, std::memory_order_release);
    last_audio_tick_ms_.store(0, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(buf_mutex_);
        ring_.fill(0.0f);
        write_pos_ = 0;
    }

    thread_ = std::thread(&AudioCaptureNative::capture_loop, this);
    return true;
}

void AudioCaptureNative::stop() {
    std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
    running_.store(false, std::memory_order_release);
    if (stop_event_) {
        SetEvent(stop_event_);
    }
    if (thread_.joinable()) {
        thread_.join();
    }
    if (stop_event_) {
        CloseHandle(stop_event_);
        stop_event_ = nullptr;
    }
    available_.store(false, std::memory_order_release);
    last_audio_tick_ms_.store(0, std::memory_order_release);
}

bool AudioCaptureNative::is_active_audio() const {
    if (!available_.load(std::memory_order_acquire)) {
        return false;
    }
    const int64_t last_ms = last_audio_tick_ms_.load(std::memory_order_acquire);
    if (last_ms == 0) {
        return false;
    }
    const int64_t now_ms = static_cast<int64_t>(GetTickCount64());
    return (now_ms - last_ms) <= kSilenceTimeoutMs;
}

bool AudioCaptureNative::get_pcm_frame(std::vector<float>& out_pcm, int& out_sample_rate) const {
    out_sample_rate = sample_rate_.load(std::memory_order_acquire);
    if (!available_.load(std::memory_order_acquire)) {
        return false;
    }
    const int64_t last_ms = last_audio_tick_ms_.load(std::memory_order_acquire);
    if (last_ms == 0) {
        return false;
    }
    const int64_t now_ms = static_cast<int64_t>(GetTickCount64());
    if ((now_ms - last_ms) > kSilenceTimeoutMs) {
        return false;
    }

    std::lock_guard<std::mutex> lock(buf_mutex_);
    out_pcm.resize(kRingSize);
    if (write_pos_ == 0) {
        std::copy(ring_.begin(), ring_.end(), out_pcm.begin());
    } else {
        const size_t tail = kRingSize - write_pos_;
        std::copy(ring_.begin() + static_cast<std::ptrdiff_t>(write_pos_), ring_.end(), out_pcm.begin());
        std::copy(ring_.begin(), ring_.begin() + static_cast<std::ptrdiff_t>(write_pos_),
                  out_pcm.begin() + static_cast<std::ptrdiff_t>(tail));
    }
    return true;
}

std::vector<float> AudioCaptureNative::get_pcm_frame(int* out_sample_rate) const {
    std::vector<float> pcm;
    int sr = sample_rate_.load(std::memory_order_acquire);
    if (!get_pcm_frame(pcm, sr)) {
        pcm.clear();
    }
    if (out_sample_rate) {
        *out_sample_rate = sr;
    }
    return pcm;
}

void AudioCaptureNative::push_mono_samples(const float* samples, size_t count) {
    if (!samples || count == 0) return;

    {
        std::lock_guard<std::mutex> lock(buf_mutex_);
        if (count >= kRingSize) {
            const float* src = samples + (count - kRingSize);
            std::copy(src, src + kRingSize, ring_.begin());
            write_pos_ = 0;
        } else {
            const size_t first = std::min(count, kRingSize - write_pos_);
            std::copy(samples, samples + first, ring_.begin() + static_cast<std::ptrdiff_t>(write_pos_));
            const size_t rem = count - first;
            if (rem > 0) {
                std::copy(samples + first, samples + count, ring_.begin());
            }
            write_pos_ = (write_pos_ + count) % kRingSize;
        }
    }
    last_audio_tick_ms_.store(static_cast<int64_t>(GetTickCount64()), std::memory_order_release);
}

void AudioCaptureNative::sleep_interruptible(int total_ms) const {
    if (total_ms <= 0 || !running_.load(std::memory_order_acquire)) return;
    if (stop_event_) {
        WaitForSingleObject(stop_event_, static_cast<DWORD>(total_ms));
        return;
    }
    int slept = 0;
    while (running_.load(std::memory_order_acquire) && slept < total_ms) {
        const int step = std::min(50, total_ms - slept);
        Sleep(static_cast<DWORD>(step));
        slept += step;
    }
}

void AudioCaptureNative::capture_loop() {
    HRESULT com_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool com_owned = SUCCEEDED(com_hr);
    if (FAILED(com_hr) && com_hr != RPC_E_CHANGED_MODE) {
        log_error("audio", "CoInitializeEx failed: " + hr_hex(com_hr));
        running_.store(false, std::memory_order_release);
        return;
    }

    std::string target_device;
    {
        std::lock_guard<std::mutex> lock(lifecycle_mutex_);
        target_device = device_name_;
    }

    int reconnect_delay_ms = 1500;
    std::vector<float> mono_scratch;
    mono_scratch.reserve(2048);

    while (running_.load(std::memory_order_acquire)) {
        ComPtr<IMMDeviceEnumerator> enumerator;
        ComPtr<IMMDevice> device;
        ComPtr<IAudioClient> audio_client;
        ComPtr<IAudioCaptureClient> capture_client;
        WAVEFORMATEX* mix_format = nullptr;

        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                      __uuidof(IMMDeviceEnumerator),
                                      reinterpret_cast<void**>(enumerator.put()));
        if (FAILED(hr)) {
            log_error("audio", "CoCreateInstance(MMDeviceEnumerator) failed: " + hr_hex(hr));
            sleep_interruptible(reconnect_delay_ms);
            reconnect_delay_ms = std::min(5000, reconnect_delay_ms + 1000);
            continue;
        }

        if (!target_device.empty()) {
            ComPtr<IMMDeviceCollection> collection;
            hr = enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, collection.put());
            if (SUCCEEDED(hr) && collection) {
                UINT count = 0;
                if (SUCCEEDED(collection->GetCount(&count))) {
                    for (UINT i = 0; i < count; ++i) {
                        ComPtr<IMMDevice> candidate;
                        if (SUCCEEDED(collection->Item(i, candidate.put())) && candidate) {
                            if (get_device_friendly_name(candidate.get()) == target_device) {
                                hr = collection->Item(i, device.put());
                                break;
                            }
                        }
                    }
                }
            }
            if (!device) {
                log_warn("audio", "Requested loopback device not found (" + target_device +
                                      "); falling back to default endpoint");
            }
        }

        if (!device) {
            hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, device.put());
            if (FAILED(hr)) {
                log_warn("audio", "GetDefaultAudioEndpoint(eRender, eConsole) failed: " + hr_hex(hr));
                sleep_interruptible(reconnect_delay_ms);
                reconnect_delay_ms = std::min(5000, reconnect_delay_ms + 1000);
                continue;
            }
        }

        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                              reinterpret_cast<void**>(audio_client.put()));
        if (FAILED(hr)) {
            log_error("audio", "IMMDevice::Activate(IAudioClient) failed: " + hr_hex(hr));
            sleep_interruptible(reconnect_delay_ms);
            reconnect_delay_ms = std::min(5000, reconnect_delay_ms + 1000);
            continue;
        }

        hr = audio_client->GetMixFormat(&mix_format);
        if (FAILED(hr) || !mix_format) {
            log_error("audio", "IAudioClient::GetMixFormat failed: " + hr_hex(hr));
            if (mix_format) CoTaskMemFree(mix_format);
            sleep_interruptible(reconnect_delay_ms);
            reconnect_delay_ms = std::min(5000, reconnect_delay_ms + 1000);
            continue;
        }

        const SampleFormat fmt = detect_sample_format(mix_format);
        const int channels = static_cast<int>(mix_format->nChannels);
        const int sr = static_cast<int>(mix_format->nSamplesPerSec);

        if (fmt == SampleFormat::Unknown || channels <= 0) {
            log_error("audio", "Unsupported WASAPI mix format: tag=" +
                                   std::to_string(mix_format->wFormatTag) +
                                   ", bits=" + std::to_string(mix_format->wBitsPerSample) +
                                   ", channels=" + std::to_string(channels));
            CoTaskMemFree(mix_format);
            sleep_interruptible(reconnect_delay_ms);
            reconnect_delay_ms = std::min(5000, reconnect_delay_ms + 1000);
            continue;
        }

        // 100 ms buffer duration in 100-nanosecond units
        constexpr REFERENCE_TIME kBufferDuration = 1000000;
        hr = audio_client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
                                      kBufferDuration, 0, mix_format, nullptr);
        CoTaskMemFree(mix_format);
        mix_format = nullptr;

        if (FAILED(hr)) {
            log_error("audio", "IAudioClient::Initialize(LOOPBACK) failed: " + hr_hex(hr));
            sleep_interruptible(reconnect_delay_ms);
            reconnect_delay_ms = std::min(5000, reconnect_delay_ms + 1000);
            continue;
        }

        hr = audio_client->GetService(__uuidof(IAudioCaptureClient),
                                      reinterpret_cast<void**>(capture_client.put()));
        if (FAILED(hr)) {
            log_error("audio", "IAudioClient::GetService(IAudioCaptureClient) failed: " + hr_hex(hr));
            sleep_interruptible(reconnect_delay_ms);
            reconnect_delay_ms = std::min(5000, reconnect_delay_ms + 1000);
            continue;
        }

        hr = audio_client->Start();
        if (FAILED(hr)) {
            log_error("audio", "IAudioClient::Start failed: " + hr_hex(hr));
            sleep_interruptible(reconnect_delay_ms);
            reconnect_delay_ms = std::min(5000, reconnect_delay_ms + 1000);
            continue;
        }

        sample_rate_.store(sr > 0 ? sr : 48000, std::memory_order_release);
        available_.store(true, std::memory_order_release);
        reconnect_delay_ms = 1500;
        log_info("audio", "WASAPI loopback started: rate=" + std::to_string(sr) +
                              "Hz, channels=" + std::to_string(channels));

        int64_t last_packet_audio_ms = static_cast<int64_t>(GetTickCount64());
        while (running_.load(std::memory_order_acquire)) {
            UINT32 packet_frames = 0;
            hr = capture_client->GetNextPacketSize(&packet_frames);
            if (FAILED(hr)) {
                log_warn("audio", "GetNextPacketSize failed (" + hr_hex(hr) + "); reconnecting");
                break;
            }

            if (packet_frames == 0) {
                const int64_t now_ms = static_cast<int64_t>(GetTickCount64());
                const DWORD delay_ms = (now_ms - last_packet_audio_ms > kSilenceTimeoutMs) ? 25u : 5u;
                if (stop_event_) {
                    if (WaitForSingleObject(stop_event_, delay_ms) == WAIT_OBJECT_0) {
                        break;
                    }
                } else {
                    Sleep(delay_ms);
                }
                continue;
            }

            bool stream_broken = false;
            while (packet_frames > 0 && running_.load(std::memory_order_acquire)) {
                BYTE* data = nullptr;
                UINT32 num_frames = 0;
                DWORD flags = 0;
                hr = capture_client->GetBuffer(&data, &num_frames, &flags, nullptr, nullptr);
                if (FAILED(hr)) {
                    log_warn("audio", "GetBuffer failed (" + hr_hex(hr) + "); reconnecting");
                    stream_broken = true;
                    break;
                }

                if (num_frames > 0 && data != nullptr && (flags & AUDCLNT_BUFFERFLAGS_SILENT) == 0) {
                    mono_scratch.resize(num_frames);
                    const float inv_ch = 1.0f / static_cast<float>(channels);

                    if (fmt == SampleFormat::Float32) {
                        const auto* fdata = reinterpret_cast<const float*>(data);
                        float* dst = mono_scratch.data();
                        if (channels == 2) {
                            for (UINT32 f = 0; f < num_frames; ++f) {
                                const size_t base = static_cast<size_t>(f) * 2u;
                                dst[f] = 0.5f * (fdata[base] + fdata[base + 1u]);
                            }
                        } else if (channels == 1) {
                            std::memcpy(dst, fdata, static_cast<size_t>(num_frames) * sizeof(float));
                        } else {
                            for (UINT32 f = 0; f < num_frames; ++f) {
                                float sum = 0.0f;
                                const size_t base = static_cast<size_t>(f) * static_cast<size_t>(channels);
                                for (int c = 0; c < channels; ++c) {
                                    sum += fdata[base + static_cast<size_t>(c)];
                                }
                                dst[f] = sum * inv_ch;
                            }
                        }
                    } else if (fmt == SampleFormat::Int16) {
                        const auto* sdata = reinterpret_cast<const int16_t*>(data);
                        constexpr float kInvI16 = 1.0f / 32768.0f;
                        for (UINT32 f = 0; f < num_frames; ++f) {
                            float sum = 0.0f;
                            const size_t base = static_cast<size_t>(f) * static_cast<size_t>(channels);
                            for (int c = 0; c < channels; ++c) {
                                sum += static_cast<float>(sdata[base + static_cast<size_t>(c)]) * kInvI16;
                            }
                            mono_scratch[f] = sum * inv_ch;
                        }
                    } else if (fmt == SampleFormat::Int32) {
                        const auto* idata = reinterpret_cast<const int32_t*>(data);
                        constexpr float kInvI32 = 1.0f / 2147483648.0f;
                        for (UINT32 f = 0; f < num_frames; ++f) {
                            float sum = 0.0f;
                            const size_t base = static_cast<size_t>(f) * static_cast<size_t>(channels);
                            for (int c = 0; c < channels; ++c) {
                                sum += static_cast<float>(idata[base + static_cast<size_t>(c)]) * kInvI32;
                            }
                            mono_scratch[f] = sum * inv_ch;
                        }
                    }

                    push_mono_samples(mono_scratch.data(), mono_scratch.size());
                    last_packet_audio_ms = static_cast<int64_t>(GetTickCount64());
                }

                hr = capture_client->ReleaseBuffer(num_frames);
                if (FAILED(hr)) {
                    log_warn("audio", "ReleaseBuffer failed (" + hr_hex(hr) + "); reconnecting");
                    stream_broken = true;
                    break;
                }

                hr = capture_client->GetNextPacketSize(&packet_frames);
                if (FAILED(hr)) {
                    log_warn("audio", "GetNextPacketSize failed (" + hr_hex(hr) + "); reconnecting");
                    stream_broken = true;
                    break;
                }
            }

            if (stream_broken) {
                break;
            }
        }

        available_.store(false, std::memory_order_release);
        if (audio_client) {
            audio_client->Stop();
        }

        if (running_.load(std::memory_order_acquire)) {
            sleep_interruptible(reconnect_delay_ms);
            reconnect_delay_ms = std::min(5000, reconnect_delay_ms + 1000);
        }
    }

    if (com_owned) {
        CoUninitialize();
    }
}

// ============================================================================
// SpectrumEngineNative
// ============================================================================

SpectrumEngineNative::SpectrumEngineNative() {
    init_fft_tables();
}

void SpectrumEngineNative::init_fft_tables() {
    // 1024-point Hann window
    for (int i = 0; i < kFftSize; ++i) {
        hann_window_[static_cast<size_t>(i)] =
            0.5f - 0.5f * std::cos(2.0f * kPi * static_cast<float>(i) / static_cast<float>(kFftSize - 1));
    }

    // Bit-reversal table for 1024 (10 bits)
    constexpr int kBits = 10;
    for (int i = 0; i < kFftSize; ++i) {
        int rev = 0;
        int x = i;
        for (int b = 0; b < kBits; ++b) {
            rev = (rev << 1) | (x & 1);
            x >>= 1;
        }
        bit_rev_[static_cast<size_t>(i)] = rev;
    }

    // Twiddle factors W_N^k = exp(-2*pi*i*k/N) for k in [0, N/2)
    for (int k = 0; k < kFftSize / 2; ++k) {
        const float angle = -2.0f * kPi * static_cast<float>(k) / static_cast<float>(kFftSize);
        twiddle_re_[static_cast<size_t>(k)] = std::cos(angle);
        twiddle_im_[static_cast<size_t>(k)] = std::sin(angle);
    }

    // Gravity falloff LUT: pow(f, 1.65)
    for (size_t f = 0; f < fall_pow_lut_.size(); ++f) {
        fall_pow_lut_[f] = std::pow(static_cast<float>(f), 1.65f);
    }

    // Perceptual gamma LUT: pow(g, 0.82) on [0, 1]
    for (size_t i = 0; i < gamma_lut_.size(); ++i) {
        const float g = static_cast<float>(i) / static_cast<float>(gamma_lut_.size() - 1);
        gamma_lut_[i] = std::pow(g, 0.82f);
    }
}

void SpectrumEngineNative::ensure_state(int n_bars) {
    const size_t n = static_cast<size_t>(n_bars);
    if (bars_.size() != n) {
        bars_.assign(n, 0.0f);
        prev_peaks_.assign(n, 0.0f);
        fall_frames_.assign(n, 0);
        cap_heights_.assign(n, 0.0f);
        cap_hold_.assign(n, 0);
        cap_vel_.assign(n, 0.0f);
    }
}

void SpectrumEngineNative::ensure_band_plan(int n_bars, int sample_rate) {
    if (plan_n_bars_ == n_bars && plan_sample_rate_ == sample_rate && !band_plan_.empty()) {
        return;
    }

    plan_n_bars_ = n_bars;
    plan_sample_rate_ = sample_rate;
    band_plan_.clear();
    band_plan_.reserve(static_cast<size_t>(n_bars));

    const float f_min = kLowerCutoffHz;
    const float f_max = std::min(kUpperCutoffHz, static_cast<float>(sample_rate) * 0.46f);
    const float ratio = (f_max > f_min) ? (f_max / f_min) : 2.0f;
    const float bin_hz = static_cast<float>(sample_rate) / static_cast<float>(kFftSize);
    constexpr int kMaxIdx = kFftSize / 2;

    for (int i = 0; i < n_bars; ++i) {
        const float f_lo = f_min * std::pow(ratio, static_cast<float>(i) / static_cast<float>(n_bars));
        const float f_hi = f_min * std::pow(ratio, static_cast<float>(i + 1) / static_cast<float>(n_bars));
        const float f_mid = std::sqrt(f_lo * f_hi);

        BandPlanItem item;
        // Pink-noise + perceptual treble compensation (CAVA eq curve)
        item.eq_gain = std::pow(f_mid / 120.0f, 0.42f) * 0.85f;

        const float lo_f = f_lo / bin_hz;
        const float hi_f = f_hi / bin_hz;
        if (hi_f - lo_f < 1.0f) {
            const float mid_f = 0.5f * (lo_f + hi_f);
            item.is_subbin = true;
            item.idx0 = std::clamp(static_cast<int>(mid_f), 1, kMaxIdx - 1);
            item.frac = std::clamp(mid_f - static_cast<float>(item.idx0), 0.0f, 1.0f);
        } else {
            item.is_subbin = false;
            item.idx0 = std::clamp(static_cast<int>(std::floor(lo_f)), 1, kMaxIdx);
            item.idx1 = std::clamp(static_cast<int>(std::ceil(hi_f)), item.idx0 + 1, kMaxIdx + 1);
        }
        band_plan_.push_back(item);
    }
}

void SpectrumEngineNative::ensure_kps_band_plan(int n_bars) {
    if (kps_plan_n_bars_ == n_bars && !kps_band_plan_.empty()) {
        return;
    }

    kps_plan_n_bars_ = n_bars;
    kps_band_plan_.clear();
    kps_band_plan_.reserve(static_cast<size_t>(n_bars));

    constexpr int kUsableBins = 96;
    for (int i = 0; i < n_bars; ++i) {
        const float f0 = std::pow(static_cast<float>(i) / static_cast<float>(n_bars), 1.3f) *
                         static_cast<float>(kUsableBins);
        const float f1 = std::pow(static_cast<float>(i + 1) / static_cast<float>(n_bars), 1.3f) *
                         static_cast<float>(kUsableBins);
        const int lo = std::clamp(static_cast<int>(f0), 0, kUsableBins - 1);
        const int hi = std::clamp(std::max(lo + 1, static_cast<int>(f1)), lo + 1, kUsableBins);
        kps_band_plan_.emplace_back(lo, hi);
    }
}

void SpectrumEngineNative::compute_rfft_power(const float* input_1024) {
    // Apply Hann window + bit-reversal permutation (sanitizing non-finite samples)
    for (int i = 0; i < kFftSize; ++i) {
        const int r = bit_rev_[static_cast<size_t>(i)];
        const float raw = input_1024[static_cast<size_t>(r)];
        const float sample = std::isfinite(raw) ? raw : 0.0f;
        fft_re_[static_cast<size_t>(i)] = sample * hann_window_[static_cast<size_t>(r)];
        fft_im_[static_cast<size_t>(i)] = 0.0f;
    }

    // Iterative Radix-2 Cooley-Tukey FFT
    for (int size = 2; size <= kFftSize; size <<= 1) {
        const int half = size >> 1;
        const int stride = kFftSize / size;
        for (int start = 0; start < kFftSize; start += size) {
            for (int k = 0; k < half; ++k) {
                const int tw = k * stride;
                const float wr = twiddle_re_[static_cast<size_t>(tw)];
                const float wi = twiddle_im_[static_cast<size_t>(tw)];
                const int i = start + k;
                const int j = i + half;

                const float tr = fft_re_[static_cast<size_t>(j)] * wr - fft_im_[static_cast<size_t>(j)] * wi;
                const float ti = fft_re_[static_cast<size_t>(j)] * wi + fft_im_[static_cast<size_t>(j)] * wr;

                fft_re_[static_cast<size_t>(j)] = fft_re_[static_cast<size_t>(i)] - tr;
                fft_im_[static_cast<size_t>(j)] = fft_im_[static_cast<size_t>(i)] - ti;
                fft_re_[static_cast<size_t>(i)] += tr;
                fft_im_[static_cast<size_t>(i)] += ti;
            }
        }
    }

    for (int i = 0; i <= kFftSize / 2; ++i) {
        const float re = fft_re_[static_cast<size_t>(i)];
        const float im = fft_im_[static_cast<size_t>(i)];
        mag_sq_[static_cast<size_t>(i)] = re * re + im * im;
    }
}

void SpectrumEngineNative::process_audio(const std::vector<float>& pcm,
                                         int sample_rate,
                                         int n_bars,
                                         float smoothing,
                                         bool monstercat,
                                         std::vector<float>& out_bars,
                                         std::vector<float>& out_peaks) {
    n_bars = std::clamp(n_bars, 4, 256);
    ensure_state(n_bars);

    raw_bands_.assign(static_cast<size_t>(n_bars), 0.0f);

    if (pcm.size() >= 64 && sample_rate > 0) {
        ensure_band_plan(n_bars, sample_rate);

        // Use tail directly if >= kFftSize, otherwise zero-pad front into a stack frame
        if (pcm.size() >= static_cast<size_t>(kFftSize)) {
            compute_rfft_power(pcm.data() + (pcm.size() - static_cast<size_t>(kFftSize)));
        } else {
            std::array<float, kFftSize> frame{};
            const size_t pad = static_cast<size_t>(kFftSize) - pcm.size();
            std::copy(pcm.begin(), pcm.end(), frame.begin() + static_cast<std::ptrdiff_t>(pad));
            compute_rfft_power(frame.data());
        }

        // Logarithmic band extraction with deferred sqrt and EQ gain
        constexpr float kScale = 2.0f / static_cast<float>(kFftSize);
        float frame_max = 0.0f;
        for (int i = 0; i < n_bars; ++i) {
            const auto& bp = band_plan_[static_cast<size_t>(i)];
            float power = 0.0f;
            if (bp.is_subbin) {
                power = mag_sq_[static_cast<size_t>(bp.idx0)] * (1.0f - bp.frac) +
                        mag_sq_[static_cast<size_t>(bp.idx0 + 1)] * bp.frac;
            } else {
                float sum_sq = 0.0f;
                const int count = std::max(1, bp.idx1 - bp.idx0);
                for (int b = bp.idx0; b < bp.idx1; ++b) {
                    sum_sq += mag_sq_[static_cast<size_t>(b)];
                }
                power = sum_sq / static_cast<float>(count);
            }
            float val = std::sqrt(std::max(0.0f, power)) * kScale * bp.eq_gain;
            if (!std::isfinite(val)) val = 0.0f;
            raw_bands_[static_cast<size_t>(i)] = val;
            if (val > frame_max) frame_max = val;
        }

        // CAVA Auto-Sensitivity (AGC) with noise floor gate + LUT gamma curve
        if (frame_max > kNoiseFloor) {
            const float scaled_max = frame_max * sens_;
            if (scaled_max > 1.05f) {
                sens_ *= 0.94f;
            } else if (scaled_max < 0.78f) {
                sens_ = std::min(85.0f, sens_ * 1.012f);
            }
            sens_ = std::max(1.5f, sens_);

            for (float& v : raw_bands_) {
                const float g = v * sens_ - 0.015f;
                if (g <= 0.0f) {
                    v = 0.0f;
                } else if (g >= 1.0f) {
                    v = 1.0f;
                } else {
                    const float pos = g * 256.0f;
                    const size_t idx = static_cast<size_t>(pos);
                    if (idx >= 256u) {
                        v = 1.0f;
                    } else {
                        const float frac = pos - static_cast<float>(idx);
                        v = gamma_lut_[idx] + (gamma_lut_[idx + 1u] - gamma_lut_[idx]) * frac;
                    }
                }
            }
        } else {
            std::fill(raw_bands_.begin(), raw_bands_.end(), 0.0f);
        }
    }

    apply_physics(raw_bands_, smoothing, monstercat, out_bars, out_peaks);
}

void SpectrumEngineNative::process_kps(const std::vector<double>& recent_ages_sec,
                                       int n_bars,
                                       float smoothing,
                                       bool monstercat,
                                       std::vector<float>& out_bars,
                                       std::vector<float>& out_peaks) {
    n_bars = std::clamp(n_bars, 4, 256);
    ensure_state(n_bars);

    raw_bands_.assign(static_cast<size_t>(n_bars), 0.0f);

    constexpr double kWindowSec = 1.5;
    std::array<float, kFftSize> sig{};
    int recent_count = 0;

    for (double age : recent_ages_sec) {
        if (age >= 0.0 && age <= kWindowSec) {
            const int idx = static_cast<int>((age / kWindowSec) * static_cast<double>(kFftSize - 1));
            if (idx >= 0 && idx < kFftSize) {
                sig[static_cast<size_t>(kFftSize - 1 - idx)] += 1.0f;
                ++recent_count;
            }
        }
    }

    if (recent_count > 0) {
        ensure_kps_band_plan(n_bars);
        compute_rfft_power(sig.data());

        // Usable low-frequency KPS span (~0.67 Hz to ~64 Hz -> ~96 bins over 1.5 s)
        constexpr int kUsableBins = 96;
        constexpr float kScale = 2.0f / static_cast<float>(kFftSize);
        std::array<float, kUsableBins + 1> kps_mag{};
        for (int b = 1; b <= kUsableBins; ++b) {
            kps_mag[static_cast<size_t>(b)] = std::sqrt(mag_sq_[static_cast<size_t>(b)]) * kScale;
        }

        const float kps_scale = std::min(1.0f, static_cast<float>(recent_count) / 14.0f);

        float mx = 0.0f;
        for (int i = 0; i < n_bars; ++i) {
            const auto [lo, hi] = kps_band_plan_[static_cast<size_t>(i)];
            float sum = 0.0f;
            for (int b = lo; b < hi; ++b) {
                sum += kps_mag[static_cast<size_t>(b + 1)];  // skip DC bin 0
            }
            const float val = sum / static_cast<float>(hi - lo);
            raw_bands_[static_cast<size_t>(i)] = val;
            if (val > mx) mx = val;
        }

        if (mx > 1e-6f) {
            for (float& v : raw_bands_) {
                v = std::min(1.0f, (v / mx) * kps_scale);
            }
        } else {
            std::fill(raw_bands_.begin(), raw_bands_.end(), 0.0f);
        }
    }

    apply_physics(raw_bands_, smoothing, monstercat, out_bars, out_peaks);
}

void SpectrumEngineNative::apply_physics(std::vector<float>& target,
                                         float smoothing,
                                         bool monstercat,
                                         std::vector<float>& out_bars,
                                         std::vector<float>& out_peaks) {
    const int n = static_cast<int>(target.size());
    const float s = std::clamp(smoothing, 0.0f, 0.95f);

    // Monstercat lateral spatial smoothing (CAVA cavacore.c style)
    if (monstercat && n > 2) {
        mc_scratch_.resize(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) {
            const float tv = target[static_cast<size_t>(i)];
            mc_scratch_[static_cast<size_t>(i)] = std::isfinite(tv) ? tv : 0.0f;
        }
        constexpr float kDecay = 1.55f;
        const int radius = std::min(4, n);
        for (int i = 0; i < n; ++i) {
            const float v = target[static_cast<size_t>(i)];
            if (!std::isfinite(v) || v <= 0.01f) continue;
            float div = kDecay;
            for (int j = 1; j < radius; ++j) {
                const float spill = v / div;
                if (i - j >= 0 && spill > mc_scratch_[static_cast<size_t>(i - j)]) {
                    mc_scratch_[static_cast<size_t>(i - j)] = spill;
                }
                if (i + j < n && spill > mc_scratch_[static_cast<size_t>(i + j)]) {
                    mc_scratch_[static_cast<size_t>(i + j)] = spill;
                }
                div *= kDecay;
            }
        }
        target.swap(mc_scratch_);
    }

    // Asymmetric attack + CAVA parabolic gravity falloff
    const float gravity = 0.0022f + (1.0f - s) * 0.0055f;
    const float attack_blend = 0.22f + (1.0f - s) * 0.55f;

    for (int i = 0; i < n; ++i) {
        const size_t idx = static_cast<size_t>(i);
        const float t_val = std::isfinite(target[idx]) ? target[idx] : 0.0f;
        float cur = bars_[idx];

        if (t_val >= cur) {
            cur = cur + (t_val - cur) * attack_blend;
            prev_peaks_[idx] = cur;
            fall_frames_[idx] = 0;
        } else {
            fall_frames_[idx] = std::min(fall_frames_[idx] + 1, static_cast<int>(fall_pow_lut_.size()) - 1);
            const float drop = gravity * fall_pow_lut_[static_cast<size_t>(fall_frames_[idx])];
            const float gravity_val = std::max(0.0f, prev_peaks_[idx] - drop);
            cur = std::max(t_val, std::min(cur, gravity_val));
            if (cur <= t_val + 1e-4f) {
                prev_peaks_[idx] = cur;
                fall_frames_[idx] = 0;
            }
        }

        bars_[idx] = std::clamp(cur, 0.0f, 1.0f);

        // Peak-hold cap physics (audioMotion-analyzer style)
        const float bar_v = bars_[idx];
        if (bar_v >= cap_heights_[idx]) {
            cap_heights_[idx] = bar_v;
            cap_hold_[idx] = kPeakHoldFrames;
            cap_vel_[idx] = 0.0f;
        } else {
            if (cap_hold_[idx] > 0) {
                cap_hold_[idx] -= 1;
            } else {
                cap_vel_[idx] += 0.0018f;
                cap_heights_[idx] = std::max(bar_v, cap_heights_[idx] - cap_vel_[idx]);
            }
        }
    }

    out_bars = bars_;
    out_peaks = cap_heights_;
}

}  // namespace mercy
