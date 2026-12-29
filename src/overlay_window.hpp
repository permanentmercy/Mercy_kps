#pragma once

#include "app_config.hpp"
#include "audio_spectrum.hpp"
#include "rain_engine.hpp"
#include "stats_engine.hpp"

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace mercy {

struct KeyVisualState {
    bool pressed = false;
    float scale = 1.0f;
    float anim_start_scale = 1.0f;
    float anim_target_scale = 1.0f;
    std::chrono::steady_clock::time_point anim_start_time{};
    bool animating = false;
    std::wstring label_wide;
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
    void set_click_through(bool enabled, bool persist = true);
    bool is_click_through() const { return cfg_.display.click_through; }

    void on_input(const std::string& key_code, bool pressed);
    void reload_config();
    void sync_config_in_memory();
    void reset_counters();
    void clear_rain();
    void render();

    static constexpr UINT WM_TRAYICON = WM_APP + 10;

private:
    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handle_message(UINT msg, WPARAM wParam, LPARAM lParam);

    void sync_visual_states();
    void update_window_size();
    void clamp_position_to_virtual_screen(int w, int h);
    void on_timer_tick();
    void ensure_timer();
    void stop_timer();
    bool ensure_surface(HDC screen_dc, int w, int h);
    void release_surface();
    Gdiplus::Font* get_font(int size, bool bold);

    std::filesystem::path base_dir_;
    AppConfig& cfg_;
    StatsEngine stats_;
    RainEngine rain_;
    SpectrumEngineNative spectrum_;
    std::vector<float> viz_bars_;
    std::vector<float> viz_peaks_;
    std::vector<float> pcm_scratch_;
    std::vector<double> viz_ages_;
    std::vector<float> viz_draw_bars_;
    std::vector<float> viz_draw_peaks_;
    std::vector<Gdiplus::PointF> wave_pts_;
    std::deque<std::chrono::steady_clock::time_point> viz_click_times_;
    std::vector<KeyVisualState> key_states_;

    HWND hwnd_ = nullptr;
    TrayCommandCallback tray_cb_;
    ULONG_PTR gdip_token_ = 0;
    UINT wm_taskbar_created_ = 0;

    HDC mem_dc_ = nullptr;
    HBITMAP dib_ = nullptr;
    void* dib_bits_ = nullptr;
    HGDIOBJ old_bmp_ = nullptr;
    int cached_w_ = 0;
    int cached_h_ = 0;

    std::unique_ptr<Gdiplus::FontFamily> font_family_;
    std::unordered_map<uint32_t, std::unique_ptr<Gdiplus::Font>> font_cache_;

    bool has_audio_visualizer_ = false;
    bool has_kps_visualizer_ = false;
    bool timer_running_ = false;

    bool dragging_ = false;
    POINT drag_start_screen_{};
    POINT win_start_pos_{};
    bool dirty_ = true;
    int last_kps_ = -1;
};

}  // namespace mercy
