#pragma once

#include "app_config.hpp"
#include "audio_spectrum.hpp"
#include "rain_engine.hpp"
#include "stats_engine.hpp"

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <chrono>
#include <climits>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace mercy {

struct VizSlot {
    SpectrumEngineNative engine;
    std::vector<float> bars;
    std::vector<float> peaks;
};

struct KeyVisualState {
    bool pressed = false;
    float scale = 1.0f;
    float anim_start_scale = 1.0f;
    float anim_target_scale = 1.0f;
    std::chrono::steady_clock::time_point anim_start_time{};
    bool animating = false;
    int last_stat_val = 0;
    std::chrono::steady_clock::time_point sim_press_until{};
    bool sim_pressed = false;
    std::wstring label_wide;
    int cached_val = INT_MIN;
    std::wstring cached_val_wide;
    int cached_fit_size = 0;
    std::unique_ptr<VizSlot> viz;
};

class OverlayWindow {
public:
    using TrayCommandCallback = std::function<void(UINT cmd_id)>;

    OverlayWindow(const std::filesystem::path& base_dir, AppConfig& cfg);
    ~OverlayWindow();

    bool create(HINSTANCE hInstance, TrayCommandCallback tray_cb);
    void destroy();
    HWND hwnd() const { return hwnd_; }

    void show_overlay(bool visible);
    bool is_visible() const;
    void set_visibility_callback(std::function<void(bool)> cb) { visibility_cb_ = std::move(cb); }
    void set_click_through(bool enabled, bool persist = true);
    bool is_click_through() const { return cfg_.display.click_through; }

    void on_input(std::string_view key_code, bool pressed);
    void reload_config();
    void sync_config_in_memory();
    void reset_counters();
    void clear_rain();
    void render();

    static constexpr UINT WM_TRAYICON = WM_APP + 10;

private:
    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handle_message(UINT msg, WPARAM wParam, LPARAM lParam);

    enum class TimerMode { Stopped, Active16ms, AudioIdle100ms };

    void sync_visual_states();
    void update_window_size();
    void clamp_position_to_virtual_screen(int w, int h);
    void on_timer_tick();
    void set_timer_mode(TimerMode mode);
    bool ensure_surface(int w, int h);
    void release_surface();
    Gdiplus::Font* get_font(int size, bool bold);

    std::filesystem::path base_dir_;
    AppConfig& cfg_;
    StatsEngine stats_;
    RainEngine rain_;
    std::vector<float> pcm_scratch_;
    std::vector<double> viz_ages_;
    std::vector<float> viz_draw_bars_;
    std::vector<float> viz_draw_peaks_;
    std::vector<Gdiplus::PointF> wave_pts_;
    std::deque<std::chrono::steady_clock::time_point> viz_click_times_;
    std::vector<KeyVisualState> key_states_;
    std::string audio_device_name_;

    HWND owner_hwnd_ = nullptr;
    HWND hwnd_ = nullptr;
    TrayCommandCallback tray_cb_;
    std::function<void(bool)> visibility_cb_;
    ULONG_PTR gdip_token_ = 0;
    UINT wm_taskbar_created_ = 0;

    HDC mem_dc_ = nullptr;
    HBITMAP dib_ = nullptr;
    void* dib_bits_ = nullptr;
    HGDIOBJ old_bmp_ = nullptr;
    std::unique_ptr<Gdiplus::Bitmap> surface_bmp_;
    std::unique_ptr<Gdiplus::Graphics> surface_gfx_;
    int cached_w_ = 0;
    int cached_h_ = 0;
    int win_w_ = 400;
    int win_h_ = 240;

    std::unique_ptr<Gdiplus::FontFamily> font_family_;
    std::unique_ptr<Gdiplus::StringFormat> text_fmt_;
    std::unordered_map<uint32_t, std::unique_ptr<Gdiplus::Font>> font_cache_;

    bool has_audio_visualizer_ = false;
    bool has_kps_visualizer_ = false;
    bool has_stats_key_ = false;
    TimerMode timer_mode_ = TimerMode::Stopped;

    bool dragging_ = false;
    POINT drag_start_screen_{};
    POINT win_start_pos_{};
    bool dirty_ = true;
    int last_kps_ = -1;
    int cached_kps_ = 0;
    int cached_peak_kps_ = 0;
    int cached_bpm_ = 0;
    bool stats_snapshot_fresh_ = false;
};

}  // namespace mercy
