#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#include "app_config.hpp"
#include "audio_spectrum.hpp"
#include "i18n.hpp"
#include "input_hook.hpp"
#include "logger.hpp"
#include "process_monitor.hpp"
#include "rain_engine.hpp"
#include "stats_engine.hpp"
#include "updater.hpp"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

struct TestFailure : std::runtime_error {
    using std::runtime_error::runtime_error;
};

#define ASSERT_TRUE(cond)                                                                         \
    do {                                                                                          \
        if (!(cond)) {                                                                            \
            std::ostringstream _oss;                                                              \
            _oss << "ASSERT_TRUE failed at line " << __LINE__ << ": " << #cond;                   \
            throw TestFailure(_oss.str());                                                        \
        }                                                                                         \
    } while (false)

#define ASSERT_FALSE(cond) ASSERT_TRUE(!(cond))

#define ASSERT_EQ(actual, expected)                                                               \
    do {                                                                                          \
        const auto& _a = (actual);                                                                \
        const auto& _e = (expected);                                                              \
        if (!(_a == _e)) {                                                                        \
            std::ostringstream _oss;                                                              \
            _oss << "ASSERT_EQ failed at line " << __LINE__ << ": " << #actual << " != "          \
                 << #expected;                                                                    \
            throw TestFailure(_oss.str());                                                        \
        }                                                                                         \
    } while (false)

#define ASSERT_NEAR(actual, expected, eps)                                                        \
    do {                                                                                          \
        const double _a = static_cast<double>(actual);                                            \
        const double _e = static_cast<double>(expected);                                          \
        if (std::fabs(_a - _e) > static_cast<double>(eps)) {                                      \
            std::ostringstream _oss;                                                              \
            _oss << "ASSERT_NEAR failed at line " << __LINE__ << ": " << _a << " vs " << _e;      \
            throw TestFailure(_oss.str());                                                        \
        }                                                                                         \
    } while (false)

class ScopedTempDir {
public:
    explicit ScopedTempDir(const std::string& tag) {
        auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
        auto name = "mercy_kps_test_" + tag + "_" + std::to_string(GetCurrentProcessId()) + "_" +
                    std::to_string(tick);
        path_ = std::filesystem::temp_directory_path() / name;
        std::filesystem::create_directories(path_);
    }

    ~ScopedTempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }

    ScopedTempDir(const ScopedTempDir&) = delete;
    ScopedTempDir& operator=(const ScopedTempDir&) = delete;

    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

bool color_eq(const mercy::ColorRGBA& a, const mercy::ColorRGBA& b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

void test_app_config_defaults_and_roundtrip() {
    ScopedTempDir tmp("config");

    // 1. Empty directory creates default keys and persists setting.json + profile
    mercy::AppConfig initial = mercy::load_app_config(tmp.path());
    ASSERT_EQ(initial.keys.size(), static_cast<size_t>(5));
    ASSERT_EQ(initial.keys[0].key_code, std::string("z"));
    ASSERT_EQ(initial.keys[0].display_name, std::string("Z"));
    ASSERT_TRUE(initial.keys[0].show_counter);
    ASSERT_EQ(initial.keys[4].key_type, std::string("kps"));
    ASSERT_TRUE(std::filesystem::exists(tmp.path() / "setting.json"));
    ASSERT_TRUE(std::filesystem::exists(tmp.path() / "settings" / "default.json"));

    // 2. Modify fields and round-trip through save + reload
    initial.language = "en_US";
    initial.enable_listener = false;
    initial.display.x = 240;
    initial.display.y = 180;
    initial.display.width = 1280;
    initial.display.height = 720;
    initial.display.grid_size = 4;
    initial.display.key_spacing = 6;
    initial.display.click_through = true;
    initial.display.background_color = {12, 34, 56, 78};

    initial.rain.enabled = true;
    initial.rain.direction = "down";
    initial.rain.speed_up = 8.5f;
    initial.rain.grow_speed = 7.25f;
    initial.rain.fade_speed = 0.025f;
    initial.rain.fade_enabled = false;
    initial.rain.color_link = false;

    initial.keys[0].has_pressed_bg = true;
    initial.keys[0].pressed_bg_color = {10, 200, 150, 240};
    initial.keys[0].counter = 1337;
    initial.keys[1].counter = 42;

    mercy::KeyItem viz;
    viz.id = "key_viz_01";
    viz.key_type = "visualizer";
    viz.display_name = "VIZ";
    viz.x = 10;
    viz.y = 2;
    viz.width = 180;
    viz.height = 60;
    viz.rain_color = {80, 180, 255, 220};
    viz.viz_source = "audio";
    viz.viz_style = "led";
    viz.viz_bar_count = 24;
    viz.viz_max_height = 110;
    viz.viz_bar_gap = 4;
    viz.viz_smoothing = 75;
    viz.viz_mirror = true;
    viz.viz_show_peaks = false;
    viz.viz_show_name = false;
    viz.viz_color_start = {30, 140, 250, 210};
    viz.viz_color_end = {250, 120, 40, 230};
    initial.keys.push_back(viz);

    ASSERT_TRUE(mercy::save_app_config_state(tmp.path(), initial));
    ASSERT_TRUE(mercy::save_profile_counters(tmp.path(), initial));

    mercy::AppConfig reloaded = mercy::load_app_config(tmp.path());
    ASSERT_EQ(reloaded.language, std::string("en_US"));
    ASSERT_FALSE(reloaded.enable_listener);
    ASSERT_EQ(reloaded.display.x, 240);
    ASSERT_EQ(reloaded.display.y, 180);
    ASSERT_EQ(reloaded.display.width, 1280);
    ASSERT_EQ(reloaded.display.height, 720);
    ASSERT_EQ(reloaded.display.grid_size, 4);
    ASSERT_EQ(reloaded.display.key_spacing, 6);
    ASSERT_TRUE(reloaded.display.click_through);
    ASSERT_TRUE(color_eq(reloaded.display.background_color, {12, 34, 56, 78}));

    ASSERT_TRUE(reloaded.rain.enabled);
    ASSERT_EQ(reloaded.rain.direction, std::string("down"));
    ASSERT_NEAR(reloaded.rain.speed_up, 8.5f, 1e-4);
    ASSERT_NEAR(reloaded.rain.grow_speed, 7.25f, 1e-4);
    ASSERT_NEAR(reloaded.rain.fade_speed, 0.025f, 1e-4);
    ASSERT_FALSE(reloaded.rain.fade_enabled);
    ASSERT_FALSE(reloaded.rain.color_link);

    ASSERT_EQ(reloaded.keys.size(), static_cast<size_t>(6));
    ASSERT_TRUE(reloaded.keys[0].has_pressed_bg);
    ASSERT_TRUE(color_eq(reloaded.keys[0].pressed_bg_color, {10, 200, 150, 240}));
    ASSERT_EQ(reloaded.keys[0].counter, 1337);
    ASSERT_EQ(reloaded.keys[1].counter, 42);

    const auto& loaded_viz = reloaded.keys[5];
    ASSERT_EQ(loaded_viz.id, std::string("key_viz_01"));
    ASSERT_EQ(loaded_viz.key_type, std::string("visualizer"));
    ASSERT_EQ(loaded_viz.width, 180);
    ASSERT_EQ(loaded_viz.height, 60);
    ASSERT_TRUE(color_eq(loaded_viz.rain_color, {80, 180, 255, 220}));
    ASSERT_EQ(loaded_viz.viz_source, std::string("audio"));
    ASSERT_EQ(loaded_viz.viz_style, std::string("led"));
    ASSERT_EQ(loaded_viz.viz_bar_count, 24);
    ASSERT_EQ(loaded_viz.viz_max_height, 110);
    ASSERT_EQ(loaded_viz.viz_bar_gap, 4);
    ASSERT_EQ(loaded_viz.viz_smoothing, 75);
    ASSERT_TRUE(loaded_viz.viz_mirror);
    ASSERT_FALSE(loaded_viz.viz_show_peaks);
    ASSERT_FALSE(loaded_viz.viz_show_name);
    ASSERT_TRUE(color_eq(loaded_viz.viz_color_start, {30, 140, 250, 210}));
    ASSERT_TRUE(color_eq(loaded_viz.viz_color_end, {250, 120, 40, 230}));
}

void test_layout_and_overlay_size() {
    mercy::KeyItem k;
    k.x = 4;
    k.y = 6;
    k.width = 60;
    k.height = 60;

    // Grid mode without spacing: cell = 60 / 2 = 30
    mercy::RectI r_grid = mercy::compute_key_display_rect(k, 2, 0);
    ASSERT_EQ(r_grid.x, 120);
    ASSERT_EQ(r_grid.y, 180);
    ASSERT_EQ(r_grid.w, 60);
    ASSERT_EQ(r_grid.h, 60);

    // Grid mode with key spacing = 10: x = 120 + (120/60)*10 = 140, y = 180 + (180/60)*10 = 210
    mercy::RectI r_grid_sp = mercy::compute_key_display_rect(k, 2, 10);
    ASSERT_EQ(r_grid_sp.x, 140);
    ASSERT_EQ(r_grid_sp.y, 210);

    // Free mode (grid_size == 0)
    mercy::KeyItem free_key;
    free_key.x = 120;
    free_key.y = 60;
    free_key.width = 4;   // clamped to 8
    free_key.height = 0;  // clamped to 8

    mercy::RectI r_free = mercy::compute_key_display_rect(free_key, 0, 0);
    ASSERT_EQ(r_free.x, 120);
    ASSERT_EQ(r_free.y, 60);
    ASSERT_EQ(r_free.w, 8);
    ASSERT_EQ(r_free.h, 8);

    mercy::RectI r_free_sp = mercy::compute_key_display_rect(free_key, 0, 6);
    ASSERT_EQ(r_free_sp.x, 132);
    ASSERT_EQ(r_free_sp.y, 66);

    // Overlay size expands for distant keys
    mercy::AppConfig cfg;
    cfg.display.width = 400;
    cfg.display.height = 300;
    cfg.display.editor_key_size = 60;
    cfg.display.grid_size = 0;
    cfg.display.key_spacing = 0;

    int w = 0;
    int h = 0;
    mercy::compute_overlay_size(cfg, w, h);
    ASSERT_EQ(w, 400);
    ASSERT_EQ(h, 300);

    mercy::KeyItem far_key;
    far_key.x = 900;
    far_key.y = 500;
    far_key.width = 80;
    far_key.height = 70;
    cfg.keys.push_back(far_key);

    mercy::compute_overlay_size(cfg, w, h);
    ASSERT_EQ(w, 900 + 80 + 40);
    ASSERT_EQ(h, 500 + 70 + 40);
}

void test_resolve_pressed_bg() {
    // Explicit pressed background color
    mercy::KeyItem explicit_key;
    explicit_key.bg_color = {10, 10, 10, 100};
    explicit_key.has_pressed_bg = true;
    explicit_key.pressed_bg_color = {99, 88, 77, 233};
    mercy::ColorRGBA res_explicit = mercy::resolve_pressed_bg(explicit_key);
    ASSERT_TRUE(color_eq(res_explicit, {99, 88, 77, 233}));

    // Pure black brightens
    mercy::KeyItem black_key;
    black_key.has_pressed_bg = false;
    black_key.bg_color = {0, 0, 0, 60};
    mercy::ColorRGBA res_black = mercy::resolve_pressed_bg(black_key);
    ASSERT_TRUE(res_black.r > black_key.bg_color.r);
    ASSERT_TRUE(res_black.g > black_key.bg_color.g);
    ASSERT_TRUE(res_black.b > black_key.bg_color.b);
    ASSERT_EQ(res_black.r, static_cast<uint8_t>(45));
    ASSERT_EQ(res_black.a, static_cast<uint8_t>(180));

    // Pure white darkens
    mercy::KeyItem white_key;
    white_key.has_pressed_bg = false;
    white_key.bg_color = {255, 255, 255, 220};
    mercy::ColorRGBA res_white = mercy::resolve_pressed_bg(white_key);
    ASSERT_TRUE(res_white.r < white_key.bg_color.r);
    ASSERT_TRUE(res_white.g < white_key.bg_color.g);
    ASSERT_TRUE(res_white.b < white_key.bg_color.b);
    ASSERT_EQ(res_white.r, static_cast<uint8_t>(210));
    ASSERT_EQ(res_white.a, static_cast<uint8_t>(220));
}

void test_key_code_matches() {
    // Exact matches and non-matches
    ASSERT_TRUE(mercy::key_code_matches("z", "z"));
    ASSERT_TRUE(mercy::key_code_matches("space", "space"));
    ASSERT_FALSE(mercy::key_code_matches("z", "x"));
    ASSERT_FALSE(mercy::key_code_matches("", ""));
    ASSERT_FALSE(mercy::key_code_matches("z", ""));
    ASSERT_FALSE(mercy::key_code_matches("", "z"));

    // Modifier aliases
    ASSERT_TRUE(mercy::key_code_matches("ctrl", "ctrl"));
    ASSERT_TRUE(mercy::key_code_matches("ctrl", "ctrl_l"));
    ASSERT_TRUE(mercy::key_code_matches("ctrl", "ctrl_r"));
    ASSERT_FALSE(mercy::key_code_matches("ctrl", "shift_l"));
    ASSERT_FALSE(mercy::key_code_matches("ctrl_l", "ctrl"));

    ASSERT_TRUE(mercy::key_code_matches("shift", "shift"));
    ASSERT_TRUE(mercy::key_code_matches("shift", "shift_l"));
    ASSERT_TRUE(mercy::key_code_matches("shift", "shift_r"));
    ASSERT_FALSE(mercy::key_code_matches("shift", "alt_l"));

    ASSERT_TRUE(mercy::key_code_matches("alt", "alt"));
    ASSERT_TRUE(mercy::key_code_matches("alt", "alt_l"));
    ASSERT_TRUE(mercy::key_code_matches("alt", "alt_r"));
    ASSERT_TRUE(mercy::key_code_matches("alt", "alt_gr"));
    ASSERT_FALSE(mercy::key_code_matches("alt", "ctrl_r"));

    // Mouse codes
    const std::vector<std::string> mouse_codes = {
        "mouse_left", "mouse_right", "mouse_middle", "mouse_x1", "mouse_x2"};
    for (size_t i = 0; i < mouse_codes.size(); ++i) {
        for (size_t j = 0; j < mouse_codes.size(); ++j) {
            ASSERT_EQ(mercy::key_code_matches(mouse_codes[i], mouse_codes[j]), i == j);
        }
    }
}

void test_stats_engine() {
    mercy::StatsEngine stats;
    int kps = -1;
    int peak = -1;
    int bpm = -1;
    stats.snapshot(kps, peak, bpm);
    ASSERT_EQ(kps, 0);
    ASSERT_EQ(peak, 0);
    ASSERT_EQ(bpm, 0);
    ASSERT_EQ(stats.current_kps(), 0);
    ASSERT_EQ(stats.peak_kps(), 0);
    ASSERT_EQ(stats.current_bpm(), 0);

    for (int i = 0; i < 4; ++i) {
        stats.record_press();
    }
    stats.snapshot(kps, peak, bpm);
    ASSERT_EQ(kps, 4);
    ASSERT_EQ(peak, 4);
    ASSERT_EQ(bpm, 60);
    ASSERT_EQ(stats.current_kps(), 4);
    ASSERT_EQ(stats.peak_kps(), 4);
    ASSERT_EQ(stats.current_bpm(), 60);

    stats.record_press();
    stats.record_press();
    stats.snapshot(kps, peak, bpm);
    ASSERT_EQ(kps, 6);
    ASSERT_EQ(peak, 6);
    ASSERT_EQ(bpm, 90);

    // reset_peak() preserves live KPS window
    stats.reset_peak();
    stats.snapshot(kps, peak, bpm);
    ASSERT_EQ(kps, 6);
    ASSERT_EQ(bpm, 90);
    ASSERT_EQ(peak, 6);
    ASSERT_EQ(stats.current_kps(), 6);
    ASSERT_EQ(stats.current_bpm(), 90);

    stats.record_press();
    stats.record_press();
    stats.snapshot(kps, peak, bpm);
    ASSERT_EQ(kps, 8);
    ASSERT_EQ(peak, 8);
    ASSERT_EQ(bpm, 120);
}

void test_rain_engine() {
    mercy::AppConfig cfg;
    cfg.display.grid_size = 0;
    cfg.display.key_spacing = 0;
    cfg.rain.enabled = true;
    cfg.rain.direction = "up";
    cfg.rain.grow_speed = 10.0f;
    cfg.rain.speed_up = 15.0f;
    cfg.rain.fade_speed = 0.25f;
    cfg.rain.fade_enabled = true;

    mercy::KeyItem k;
    k.id = "k1";
    k.key_type = "normal";
    k.key_code = "z";
    k.x = 100;
    k.y = 200;
    k.width = 60;
    k.height = 60;
    cfg.keys.push_back(k);

    mercy::RainEngine rain;
    ASSERT_FALSE(rain.has_bars());

    // Upward rain: grow while pressed, then move upward & fade out on release
    rain.on_key_press(cfg, "z");
    rain.on_key_press(cfg, "z");  // duplicate press while growing should not spawn a second bar
    ASSERT_EQ(rain.bars().size(), static_cast<size_t>(1));
    ASSERT_FALSE(rain.bars()[0].down);
    ASSERT_TRUE(rain.bars()[0].growing);
    const float initial_up_anchor = rain.bars()[0].anchor_y;

    ASSERT_TRUE(rain.tick(cfg.rain, 400));
    ASSERT_TRUE(rain.tick(cfg.rain, 400));
    ASSERT_NEAR(rain.bars()[0].height, 20.0f, 1e-4);
    ASSERT_NEAR(rain.bars()[0].anchor_y, initial_up_anchor, 1e-4);

    rain.on_key_release("z");
    ASSERT_FALSE(rain.bars()[0].growing);

    ASSERT_TRUE(rain.tick(cfg.rain, 400));
    ASSERT_EQ(rain.bars().size(), static_cast<size_t>(1));
    ASSERT_NEAR(rain.bars()[0].anchor_y, initial_up_anchor - 15.0f, 1e-4);
    ASSERT_NEAR(rain.bars()[0].opacity, 0.75f, 1e-4);

    // Three more ticks drop opacity to 0.0 -> bar removed
    for (int i = 0; i < 4 && rain.has_bars(); ++i) {
        rain.tick(cfg.rain, 400);
    }
    ASSERT_FALSE(rain.has_bars());

    // Downward rain: grow, release, move downward until offscreen
    cfg.rain.direction = "down";
    cfg.rain.fade_enabled = false;
    cfg.rain.speed_up = 50.0f;
    rain.on_key_press(cfg, "z");
    ASSERT_EQ(rain.bars().size(), static_cast<size_t>(1));
    ASSERT_TRUE(rain.bars()[0].down);
    const float initial_down_anchor = rain.bars()[0].anchor_y;

    rain.tick(cfg.rain, 300);
    ASSERT_NEAR(rain.bars()[0].height, 10.0f, 1e-4);

    rain.on_key_release("z");
    rain.tick(cfg.rain, 300);
    ASSERT_EQ(rain.bars().size(), static_cast<size_t>(1));
    ASSERT_NEAR(rain.bars()[0].anchor_y, initial_down_anchor + 50.0f, 1e-4);
    ASSERT_NEAR(rain.bars()[0].opacity, 1.0f, 1e-4);

    for (int i = 0; i < 10 && rain.has_bars(); ++i) {
        rain.tick(cfg.rain, 300);
    }
    ASSERT_FALSE(rain.has_bars());

    // clear() immediately removes active bars
    rain.on_key_press(cfg, "z");
    ASSERT_TRUE(rain.has_bars());
    rain.clear();
    ASSERT_FALSE(rain.has_bars());

    // Disabled rain ignores key presses
    cfg.rain.enabled = false;
    rain.on_key_press(cfg, "z");
    ASSERT_FALSE(rain.has_bars());
}

void test_i18n() {
    mercy::I18n::set_language("zh_CN");
    ASSERT_EQ(mercy::I18n::language(), std::string("zh_CN"));
    ASSERT_TRUE(mercy::I18n::is_zh());
    ASSERT_EQ(mercy::I18n::w("settings"), std::wstring(L"\u8BBE\u7F6E"));
    ASSERT_EQ(mercy::I18n::w("rain_up"), std::wstring(L"\u5411\u4E0A"));

    mercy::I18n::set_language("en_US");
    ASSERT_EQ(mercy::I18n::language(), std::string("en_US"));
    ASSERT_FALSE(mercy::I18n::is_zh());
    ASSERT_EQ(mercy::I18n::w("settings"), std::wstring(L"Settings"));
    ASSERT_EQ(mercy::I18n::w("rain_up"), std::wstring(L"Upward"));

    // Unknown key falls back to wide version of key name
    ASSERT_EQ(mercy::I18n::w("missing_key_xyz"), std::wstring(L"missing_key_xyz"));

    // nullptr key returns empty safely
    ASSERT_TRUE(mercy::I18n::w(nullptr).empty());

    // UTF-8 <-> UTF-16 roundtrip (ASCII, CJK, empty)
    const std::wstring original = L"\u6309\u952E\u7EDF\u8BA1 MercyKPS 2.4 \u9891\u8C31";
    const std::string utf8 = mercy::I18n::wide_to_utf8(original);
    ASSERT_FALSE(utf8.empty());
    ASSERT_EQ(mercy::I18n::utf8_to_wide(utf8), original);

    const std::string ascii = "MercyKPS_Native_Test_123";
    ASSERT_EQ(mercy::I18n::wide_to_utf8(mercy::I18n::utf8_to_wide(ascii)), ascii);
    ASSERT_TRUE(mercy::I18n::utf8_to_wide("").empty());
    ASSERT_TRUE(mercy::I18n::wide_to_utf8(L"").empty());

    // Verify recently centralized keys exist in both zh_CN and en_US and differ where expected
    const char* required_keys[] = {
        "tray_bg_running", "tray_open_editor", "tray_hide_overlay", "tray_show_overlay",
        "tray_lock_overlay", "tray_enable_rain", "tray_rain_dir_down", "tray_rain_dir_up",
        "tray_reset_counters", "tray_reload_config", "tray_open_config_dir", "tray_exit",
        "monitor_prefix", "lang_zh_cn", "format_painter_hint", "update_now",
    };
    for (const char* key : required_keys) {
        mercy::I18n::set_language("zh_CN");
        const std::wstring zh = mercy::I18n::w(key);
        ASSERT_FALSE(zh.empty());
        ASSERT_FALSE(zh == mercy::I18n::utf8_to_wide(key));

        mercy::I18n::set_language("en_US");
        const std::wstring en = mercy::I18n::w(key);
        ASSERT_FALSE(en.empty());
        ASSERT_FALSE(en == mercy::I18n::utf8_to_wide(key));

        if (std::string(key) != "lang_zh_cn") {
            ASSERT_FALSE(zh == en);
        }
    }

    // Restore default
    mercy::I18n::set_language("zh_CN");
}

void test_logger() {
    ScopedTempDir tmp("logger");

    mercy::init_logger(tmp.path());
    mercy::log_info("unit_test", "hello logger 123");
    mercy::log_warn("unit_test", "warning payload");
    mercy::shutdown_logger();

    const auto log_path = tmp.path() / "logs" / "mercy_kps.log";
    ASSERT_TRUE(std::filesystem::exists(log_path));

    std::ifstream ifs(log_path, std::ios::binary);
    ASSERT_TRUE(ifs.good());
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string content = oss.str();

    ASSERT_TRUE(content.find(" | INFO     | mercy_kps.unit_test | hello logger 123") !=
                std::string::npos);
    ASSERT_TRUE(content.find(" | WARNING  | mercy_kps.unit_test | warning payload") !=
                std::string::npos);
}

void test_spectrum_engine() {
    mercy::SpectrumEngineNative engine;
    constexpr int kN = mercy::SpectrumEngineNative::kFftSize;
    constexpr int kSampleRate = 48000;
    constexpr double kPi = 3.14159265358979323846;

    // 1. 1024-pt 440 Hz sine wave produces finite normalized bars in [0, 1]
    std::vector<float> sine_pcm(static_cast<size_t>(kN), 0.0f);
    for (int i = 0; i < kN; ++i) {
        sine_pcm[static_cast<size_t>(i)] =
            static_cast<float>(0.6 * std::sin(2.0 * kPi * 440.0 * static_cast<double>(i) / kSampleRate));
    }

    std::vector<float> bars;
    std::vector<float> peaks;
    for (int frame = 0; frame < 6; ++frame) {
        engine.process_audio(sine_pcm, kSampleRate, 16, 0.5f, true, bars, peaks);
    }
    ASSERT_EQ(bars.size(), static_cast<size_t>(16));
    ASSERT_EQ(peaks.size(), static_cast<size_t>(16));

    float max_sine_bar = 0.0f;
    for (size_t i = 0; i < bars.size(); ++i) {
        ASSERT_TRUE(std::isfinite(bars[i]));
        ASSERT_TRUE(std::isfinite(peaks[i]));
        ASSERT_TRUE(bars[i] >= 0.0f && bars[i] <= 1.0f);
        ASSERT_TRUE(peaks[i] >= 0.0f && peaks[i] <= 1.0f);
        if (bars[i] > max_sine_bar) max_sine_bar = bars[i];
    }
    ASSERT_TRUE(max_sine_bar > 0.05f);

    // 2. NaN / Inf samples must NOT poison bars or peak caps
    std::vector<float> poisoned_pcm = sine_pcm;
    poisoned_pcm[0] = std::numeric_limits<float>::quiet_NaN();
    poisoned_pcm[17] = std::numeric_limits<float>::infinity();
    poisoned_pcm[512] = -std::numeric_limits<float>::infinity();
    engine.process_audio(poisoned_pcm, kSampleRate, 16, 0.5f, true, bars, peaks);
    ASSERT_EQ(bars.size(), static_cast<size_t>(16));
    ASSERT_EQ(peaks.size(), static_cast<size_t>(16));
    for (size_t i = 0; i < bars.size(); ++i) {
        ASSERT_TRUE(std::isfinite(bars[i]));
        ASSERT_TRUE(std::isfinite(peaks[i]));
        ASSERT_TRUE(bars[i] >= 0.0f && bars[i] <= 1.0f);
        ASSERT_TRUE(peaks[i] >= 0.0f && peaks[i] <= 1.0f);
    }

    // 3. Silence decays cleanly
    std::vector<float> silence(static_cast<size_t>(kN), 0.0f);
    for (int frame = 0; frame < 60; ++frame) {
        engine.process_audio(silence, kSampleRate, 16, 0.5f, true, bars, peaks);
    }
    float max_silent_bar = 0.0f;
    for (size_t i = 0; i < bars.size(); ++i) {
        ASSERT_TRUE(std::isfinite(bars[i]));
        ASSERT_TRUE(std::isfinite(peaks[i]));
        if (bars[i] > max_silent_bar) max_silent_bar = bars[i];
    }
    ASSERT_TRUE(max_silent_bar < max_sine_bar);
    ASSERT_TRUE(max_silent_bar < 0.05f);

    // 4. process_kps responds to recent click ages and clamps n_bars <= 256
    mercy::SpectrumEngineNative kps_engine;
    const std::vector<double> ages = {0.02, 0.08, 0.16, 0.28};
    kps_engine.process_kps(ages, 24, 0.4f, true, bars, peaks);
    ASSERT_EQ(bars.size(), static_cast<size_t>(24));
    ASSERT_EQ(peaks.size(), static_cast<size_t>(24));
    float max_kps_bar = 0.0f;
    for (size_t i = 0; i < bars.size(); ++i) {
        ASSERT_TRUE(std::isfinite(bars[i]));
        ASSERT_TRUE(std::isfinite(peaks[i]));
        ASSERT_TRUE(bars[i] >= 0.0f && bars[i] <= 1.0f);
        if (bars[i] > max_kps_bar) max_kps_bar = bars[i];
    }
    ASSERT_TRUE(max_kps_bar > 0.05f);

    kps_engine.process_kps(ages, 512, 0.4f, false, bars, peaks);
    ASSERT_EQ(bars.size(), static_cast<size_t>(256));
    ASSERT_EQ(peaks.size(), static_cast<size_t>(256));
}

void test_app_config_edge_cases() {
    // 1. UTF-16 surrogate pair decoding (\uD83D\uDE00 -> UTF-8 U+1F600)
    {
        ScopedTempDir tmp("config_surrogate");
        std::filesystem::create_directories(tmp.path() / "settings");
        {
            std::ofstream ofs(tmp.path() / "setting.json", std::ios::binary);
            ofs << "{\"last_profile\":\"settings/default.json\"}";
        }
        {
            std::ofstream ofs(tmp.path() / "settings" / "default.json", std::ios::binary);
            ofs << "{\"keys\":[{\"id\":\"k1\",\"key_type\":\"normal\",\"key_code\":\"z\","
                   "\"display_name\":\"\\uD83D\\uDE00\"}]}";
        }
        mercy::AppConfig cfg = mercy::load_app_config(tmp.path());
        ASSERT_EQ(cfg.keys.size(), static_cast<size_t>(1));
        ASSERT_EQ(cfg.keys[0].display_name, std::string("\xF0\x9F\x98\x80"));
    }

    // 2. Control-char escaping round-trip
    {
        ScopedTempDir tmp("config_ctrl");
        mercy::AppConfig cfg = mercy::load_app_config(tmp.path());
        const std::string tricky = "A\tB\nC\rD\"E\\F\x01G";
        cfg.keys[0].display_name = tricky;
        cfg.keys[0].nickname = tricky;
        ASSERT_TRUE(mercy::save_profile_counters(tmp.path(), cfg));

        mercy::AppConfig reloaded = mercy::load_app_config(tmp.path());
        ASSERT_EQ(reloaded.keys[0].display_name, tricky);
        ASSERT_EQ(reloaded.keys[0].nickname, tricky);
    }

    // 3. Malformed JSON must NOT overwrite existing profile file
    {
        ScopedTempDir tmp("config_malformed");
        std::filesystem::create_directories(tmp.path() / "settings");
        {
            std::ofstream ofs(tmp.path() / "setting.json", std::ios::binary);
            ofs << "{\"last_profile\":\"settings/default.json\"}";
        }
        const std::string broken = "{ \"keys\": [ malformed_json";
        const auto profile_path = tmp.path() / "settings" / "default.json";
        {
            std::ofstream ofs(profile_path, std::ios::binary);
            ofs << broken;
        }
        (void)mercy::load_app_config(tmp.path());

        std::ifstream ifs(profile_path, std::ios::binary);
        std::ostringstream oss;
        oss << ifs.rdbuf();
        ASSERT_EQ(oss.str(), broken);
    }

    // 4. Explicit empty "keys": [] stays empty
    {
        ScopedTempDir tmp("config_empty_keys");
        std::filesystem::create_directories(tmp.path() / "settings");
        {
            std::ofstream ofs(tmp.path() / "setting.json", std::ios::binary);
            ofs << "{\"last_profile\":\"settings/default.json\"}";
        }
        {
            std::ofstream ofs(tmp.path() / "settings" / "default.json", std::ios::binary);
            ofs << "{\"keys\":[]}";
        }
        mercy::AppConfig cfg = mercy::load_app_config(tmp.path());
        ASSERT_TRUE(cfg.keys.empty());
    }
}

void test_control_window_geometry_roundtrip() {
    ScopedTempDir tmp("control_window_geom");

    // 1. Default values on fresh directory
    mercy::AppConfig cfg = mercy::load_app_config(tmp.path());
    ASSERT_EQ(cfg.control_window.x, -1);
    ASSERT_EQ(cfg.control_window.y, -1);
    ASSERT_EQ(cfg.control_window.width, 1040);
    ASSERT_EQ(cfg.control_window.height, 660);
    ASSERT_FALSE(cfg.control_window.maximized);
    ASSERT_EQ(cfg.control_window.picker_x, -1);
    ASSERT_EQ(cfg.control_window.picker_y, -1);

    // 2. Round-trip persistence of all control_window and picker fields
    cfg.control_window.x = 120;
    cfg.control_window.y = 85;
    cfg.control_window.width = 1280;
    cfg.control_window.height = 760;
    cfg.control_window.maximized = true;
    cfg.control_window.picker_x = 340;
    cfg.control_window.picker_y = 215;
    ASSERT_TRUE(mercy::save_app_config_state(tmp.path(), cfg));

    mercy::AppConfig reloaded = mercy::load_app_config(tmp.path());
    ASSERT_EQ(reloaded.control_window.x, 120);
    ASSERT_EQ(reloaded.control_window.y, 85);
    ASSERT_EQ(reloaded.control_window.width, 1280);
    ASSERT_EQ(reloaded.control_window.height, 760);
    ASSERT_TRUE(reloaded.control_window.maximized);
    ASSERT_EQ(reloaded.control_window.picker_x, 340);
    ASSERT_EQ(reloaded.control_window.picker_y, 215);

    // 3. Width / height below minimums clamp safely to 760 x 520
    cfg.control_window.width = 320;
    cfg.control_window.height = 240;
    cfg.control_window.maximized = false;
    ASSERT_TRUE(mercy::save_app_config_state(tmp.path(), cfg));

    mercy::AppConfig clamped = mercy::load_app_config(tmp.path());
    ASSERT_EQ(clamped.control_window.width, 760);
    ASSERT_EQ(clamped.control_window.height, 520);
    ASSERT_FALSE(clamped.control_window.maximized);
}

void test_rain_engine_edge_cases() {
    mercy::AppConfig cfg;
    cfg.display.grid_size = 0;
    cfg.display.key_spacing = 0;
    cfg.rain.enabled = true;
    cfg.rain.direction = "up";
    cfg.rain.grow_speed = 8.0f;
    cfg.rain.speed_up = 10.0f;
    cfg.rain.fade_speed = 0.5f;
    cfg.rain.fade_enabled = true;
    cfg.rain.color_link = false;

    auto make_key = [](const std::string& id, const std::string& code, int x) {
        mercy::KeyItem k;
        k.id = id;
        k.key_type = "normal";
        k.key_code = code;
        k.x = x;
        k.y = 200;
        k.width = 60;
        k.height = 60;
        k.rain_color = {10, 20, 30, 200};
        return k;
    };
    cfg.keys.push_back(make_key("k1", "z", 20));
    cfg.keys.push_back(make_key("k2", "x", 90));
    cfg.keys.push_back(make_key("k3", "c", 160));

    mercy::RainEngine rain;
    rain.on_key_press(cfg, "z");
    rain.on_key_press(cfg, "x");
    rain.on_key_press(cfg, "c");
    ASSERT_EQ(rain.bars().size(), static_cast<size_t>(3));

    // color_link = false uses fallback {255, 255, 255, 160}
    ASSERT_TRUE(color_eq(rain.bars()[0].color, {255, 255, 255, 160}));

    // In-place compaction on expire: expire middle bar "x" while "z" and "c" keep growing
    rain.on_key_release("x");
    rain.tick(cfg.rain, 400);
    rain.tick(cfg.rain, 400);
    ASSERT_EQ(rain.bars().size(), static_cast<size_t>(2));
    ASSERT_EQ(rain.bars()[0].key_id, std::string("k1"));
    ASSERT_EQ(rain.bars()[1].key_id, std::string("k3"));

    // Non-negative speed clamping: negative config values must not shrink height or invert motion
    mercy::RainConfig neg_cfg = cfg.rain;
    neg_cfg.grow_speed = -12.0f;
    neg_cfg.speed_up = -15.0f;
    neg_cfg.fade_speed = -0.5f;
    const float height_before = rain.bars()[0].height;
    rain.on_key_release("c");
    const float anchor_before = rain.bars()[1].anchor_y;
    rain.tick(neg_cfg, 400);
    ASSERT_TRUE(rain.bars()[0].height >= height_before);
    ASSERT_TRUE(rain.bars()[1].anchor_y <= anchor_before);
    ASSERT_TRUE(rain.bars()[1].opacity >= 0.0f && rain.bars()[1].opacity <= 1.0f);
}

void test_app_config_p0_p3_fields() {
    ScopedTempDir tmp("config_p0_p3");

    mercy::AppConfig cfg = mercy::load_app_config(tmp.path());

    // KeyItem P0-P3 fields
    ASSERT_FALSE(cfg.keys.empty());
    cfg.keys[0].simulate_press = false;
    cfg.keys[0].counter_autofit = false;
    cfg.keys[0].viz_monstercat = false;
    cfg.keys[0].viz_device_name = "Headphones (USB Audio)";

    // DisplayConfig P0-P3 fields
    cfg.display.monitor = 1;
    cfg.display.text_offset_y = -6;
    cfg.display.counter_offset_y = 28;

    // ControlWindowConfig P0-P3 fields
    cfg.control_window.sidebar_width = 310;
    cfg.control_window.profile_x = 150;
    cfg.control_window.profile_y = 95;
    cfg.control_window.profile_w = 480;
    cfg.control_window.profile_h = 560;

    // AppConfig P0-P3 fields
    cfg.associated_startup_enabled = true;
    cfg.associated_app_paths = {"osu!.exe", "Games/MuseDash/MuseDash.exe"};
    cfg.check_updates_on_startup = false;
    cfg.ignored_update_version = "3.2.0";

    ASSERT_TRUE(mercy::save_app_config_state(tmp.path(), cfg));
    ASSERT_TRUE(mercy::save_profile_counters(tmp.path(), cfg));

    mercy::AppConfig reloaded = mercy::load_app_config(tmp.path());
    ASSERT_FALSE(reloaded.keys.empty());
    ASSERT_FALSE(reloaded.keys[0].simulate_press);
    ASSERT_FALSE(reloaded.keys[0].counter_autofit);
    ASSERT_FALSE(reloaded.keys[0].viz_monstercat);
    ASSERT_EQ(reloaded.keys[0].viz_device_name, std::string("Headphones (USB Audio)"));

    ASSERT_EQ(reloaded.display.monitor, 1);
    ASSERT_EQ(reloaded.display.text_offset_y, -6);
    ASSERT_EQ(reloaded.display.counter_offset_y, 28);

    ASSERT_EQ(reloaded.control_window.sidebar_width, 310);
    ASSERT_EQ(reloaded.control_window.profile_x, 150);
    ASSERT_EQ(reloaded.control_window.profile_y, 95);
    ASSERT_EQ(reloaded.control_window.profile_w, 480);
    ASSERT_EQ(reloaded.control_window.profile_h, 560);

    ASSERT_TRUE(reloaded.associated_startup_enabled);
    ASSERT_EQ(reloaded.associated_app_paths.size(), static_cast<size_t>(2));
    ASSERT_EQ(reloaded.associated_app_paths[0], std::string("osu!.exe"));
    ASSERT_EQ(reloaded.associated_app_paths[1], std::string("Games/MuseDash/MuseDash.exe"));
    ASSERT_FALSE(reloaded.check_updates_on_startup);
    ASSERT_EQ(reloaded.ignored_update_version, std::string("3.2.0"));

    // validate_profile_json_file: valid vs invalid
    const auto valid_path = tmp.path() / "settings" / "default.json";
    ASSERT_TRUE(mercy::validate_profile_json_file(valid_path));

    const auto missing_path = tmp.path() / "settings" / "does_not_exist.json";
    ASSERT_FALSE(mercy::validate_profile_json_file(missing_path));

    const auto broken_path = tmp.path() / "settings" / "broken.json";
    {
        std::ofstream ofs(broken_path, std::ios::binary);
        ofs << "{ \"keys\": [ broken";
    }
    ASSERT_FALSE(mercy::validate_profile_json_file(broken_path));

    const auto no_keys_path = tmp.path() / "settings" / "no_keys.json";
    {
        std::ofstream ofs(no_keys_path, std::ios::binary);
        ofs << "{\"display\":{\"width\":800}}";
    }
    ASSERT_FALSE(mercy::validate_profile_json_file(no_keys_path));
}

void test_updater_logic() {
    // SemVer comparison
    ASSERT_TRUE(mercy::compare_semver("3.0.1", "3.0.0") > 0);
    ASSERT_TRUE(mercy::compare_semver("3.0.0", "3.0.1") < 0);
    ASSERT_TRUE(mercy::compare_semver("3.0.0", "3.0.0-rc.1") > 0);
    ASSERT_TRUE(mercy::compare_semver("3.0.0-rc.1", "3.0.0") < 0);
    ASSERT_EQ(mercy::compare_semver("v3.1.0", "3.1.0"), 0);

    // SHA256SUMS.txt parsing
    const std::string sums =
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  other.zip\n"
        "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD *MercyKPS-v3.1.0-win64.zip\n";
    std::string parsed_hex;
    ASSERT_TRUE(mercy::parse_sha256_for_file(sums, "MercyKPS-v3.1.0-win64.zip", parsed_hex));
    ASSERT_EQ(parsed_hex,
              std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    ASSERT_FALSE(mercy::parse_sha256_for_file(sums, "missing.zip", parsed_hex));

    // compute_file_sha256_hex on "abc"
    ScopedTempDir tmp("updater_sha256");
    const auto abc_path = tmp.path() / "abc.bin";
    {
        std::ofstream ofs(abc_path, std::ios::binary);
        ofs.write("abc", 3);
    }
    const std::string actual_hex = mercy::compute_file_sha256_hex(abc_path);
    ASSERT_EQ(actual_hex,
              std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
}

void test_process_monitor() {
    wchar_t exe_buf[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
    ASSERT_TRUE(len > 0 && len < MAX_PATH);
    const std::string current_exe_name =
        mercy::I18n::wide_to_utf8(std::filesystem::path(exe_buf).filename().wstring());
    ASSERT_FALSE(current_exe_name.empty());

    mercy::ProcessMonitor pm;
    int callback_count = 0;
    bool callback_last_state = false;
    pm.set_callback([&](bool running) {
        ++callback_count;
        callback_last_state = running;
    });

    pm.configure(true, {current_exe_name});
    ASSERT_TRUE(pm.is_active());
    ASSERT_TRUE(pm.poll_once());
    ASSERT_TRUE(pm.is_target_running());
    ASSERT_EQ(callback_count, 1);
    ASSERT_TRUE(callback_last_state);

    pm.configure(false, {current_exe_name});
    ASSERT_FALSE(pm.is_active());
}

void test_audio_capture_start_stop() {
    mercy::AudioCaptureNative cap;
    for (int i = 0; i < 10; ++i) {
        ASSERT_TRUE(cap.start("nonexistent-device-for-test"));
        cap.stop();
        ASSERT_FALSE(cap.is_running());
    }
}

}  // namespace

int main() {
    struct TestCase {
        const char* name;
        std::function<void()> fn;
    };

    const std::vector<TestCase> tests = {
        {"app_config_defaults_and_roundtrip", test_app_config_defaults_and_roundtrip},
        {"app_config_edge_cases", test_app_config_edge_cases},
        {"control_window_geometry_roundtrip", test_control_window_geometry_roundtrip},
        {"layout_and_overlay_size", test_layout_and_overlay_size},
        {"resolve_pressed_bg", test_resolve_pressed_bg},
        {"key_code_matches", test_key_code_matches},
        {"stats_engine", test_stats_engine},
        {"rain_engine", test_rain_engine},
        {"rain_engine_edge_cases", test_rain_engine_edge_cases},
        {"spectrum_engine", test_spectrum_engine},
        {"i18n", test_i18n},
        {"logger", test_logger},
        {"app_config_p0_p3_fields", test_app_config_p0_p3_fields},
        {"updater_logic", test_updater_logic},
        {"process_monitor", test_process_monitor},
        {"audio_capture_start_stop", test_audio_capture_start_stop},
    };

    int failed = 0;
    for (const auto& tc : tests) {
        try {
            tc.fn();
            std::cout << "[PASS] " << tc.name << "\n";
        } catch (const std::exception& ex) {
            ++failed;
            std::cerr << "[FAIL] " << tc.name << ": " << ex.what() << "\n";
        } catch (...) {
            ++failed;
            std::cerr << "[FAIL] " << tc.name << ": unknown exception\n";
        }
    }

    std::cout << "Summary: " << (tests.size() - static_cast<size_t>(failed)) << "/" << tests.size()
              << " passed.\n";
    return failed == 0 ? 0 : 1;
}
