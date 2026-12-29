#pragma once

#include "app_config.hpp"
#include "audio_spectrum.hpp"
#include "rain_engine.hpp"
#include "stats_engine.hpp"

#include <windows.h>

#include <chrono>
#include <deque>
#include <filesystem>
#include <functional>
#include <unordered_map>
#include <vector>

namespace mercy {

struct KeyVisualState {
    bool pressed = false;
    float scale = 1.0f;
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
    void set_click_through(bool enabled);
    bool is_click_through() const { return cfg_.display.click_through; }

    void on_input(const std::string& key_code, bool pressed);
    void reload_config();
    void sync_config_in_memory();
    void reset_counters();
    void render();

    static constexpr UINT WM_TRAYICON = WM_APP + 10;

private:
    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handle_message(UINT msg, WPARAM wParam, LPARAM lParam);

    void sync_visual_states();
    void update_window_size();
    void on_timer_tick();

    std::filesystem::path base_dir_;
    AppConfig& cfg_;
    StatsEngine stats_;
    RainEngine rain_;
    SpectrumEngineNative spectrum_;
    std::vector<float> viz_bars_;
    std::vector<float> viz_peaks_;
    std::vector<float> pcm_scratch_;
    std::deque<std::chrono::steady_clock::time_point> viz_click_times_;
    std::vector<KeyVisualState> key_states_;

    HWND hwnd_ = nullptr;
    TrayCommandCallback tray_cb_;
    ULONG_PTR gdip_token_ = 0;

    bool dragging_ = false;
    POINT drag_start_screen_{};
    POINT win_start_pos_{};
    bool dirty_ = true;
    int last_kps_ = -1;
};

}  // namespace mercy
