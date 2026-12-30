#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace mercy {

struct ColorRGBA {
    uint8_t r = 255;
    uint8_t g = 255;
    uint8_t b = 255;
    uint8_t a = 255;
};

struct KeyItem {
    std::string id;
    std::string key_type = "normal";  // normal, kps, max_kps, bpm, total_clicks, active_keys_count
    std::string key_code;
    std::string display_name;
    std::string nickname;

    int x = 0;
    int y = 0;
    int width = 60;
    int height = 60;

    ColorRGBA bg_color{240, 240, 245, 60};
    bool has_pressed_bg = false;
    ColorRGBA pressed_bg_color{255, 255, 255, 180};
    ColorRGBA border_color{255, 255, 255, 255};
    ColorRGBA text_color{255, 255, 255, 220};
    ColorRGBA rain_color{255, 255, 255, 160};

    int border_width = 2;
    int corner_radius = 10;
    int font_size = 16;
    bool font_bold = true;
    float press_scale = 0.92f;
    bool simulate_press = true;

    bool show_counter = false;
    int counter = 0;
    int counter_size = 14;
    int counter_offset_x = 0;
    int counter_offset_y = 20;
    bool counter_autofit = true;
    int text_offset_y = 0;

    int rain_offset_y = 0;
    int rain_thickness = 0;
    int key_layer = 0;
    int rain_layer = 0;

    std::string viz_source = "kps";   // "kps" or "audio"
    std::string viz_style = "bars";   // "bars", "wave", "led"
    int viz_bar_count = 16;
    int viz_max_height = 80;
    int viz_bar_gap = 2;
    int viz_smoothing = 60;
    bool viz_mirror = false;
    bool viz_show_peaks = true;
    bool viz_monstercat = true;
    bool viz_show_name = true;
    std::string viz_device_name;
    ColorRGBA viz_color_start{108, 99, 255, 220};
    ColorRGBA viz_color_end{255, 80, 120, 220};
};

struct DisplayConfig {
    int monitor = 0;
    int x = 100;
    int y = 100;
    int width = 1000;
    int height = 600;
    bool grid_visible = true;
    int grid_size = 2;
    int editor_key_size = 60;
    int key_spacing = 0;
    int text_offset_y = 0;
    int counter_offset_y = 20;
    bool click_through = false;
    ColorRGBA background_color{0, 0, 0, 0};
};

struct ControlWindowConfig {
    int x = -1;
    int y = -1;
    int width = 1040;
    int height = 660;
    bool maximized = false;
    int sidebar_width = 260;
    int picker_x = -1;
    int picker_y = -1;
    int profile_x = -1;
    int profile_y = -1;
    int profile_w = 420;
    int profile_h = 520;
};

struct RainConfig {
    bool enabled = true;
    std::string direction = "up";  // "up" or "down"
    float speed_up = 6.0f;
    float grow_speed = 6.0f;
    float fade_speed = 0.018f;
    bool fade_enabled = true;
    bool color_link = true;
};

struct AppConfig {
    std::string language = "zh_CN";
    bool enable_listener = true;
    bool autostart_enabled = false;
    bool associated_startup_enabled = false;
    std::vector<std::string> associated_app_paths;
    bool check_updates_on_startup = true;
    std::string ignored_update_version;
    std::string last_profile = "settings/default.json";
    DisplayConfig display;
    ControlWindowConfig control_window;
    RainConfig rain;
    std::vector<KeyItem> keys;
};

struct RectI {
    int x = 0;
    int y = 0;
    int w = 60;
    int h = 60;
};

std::filesystem::path get_exe_dir();
AppConfig load_app_config(const std::filesystem::path& base_dir);
bool save_app_config_state(const std::filesystem::path& base_dir, const AppConfig& cfg);
bool save_profile_counters(const std::filesystem::path& base_dir, const AppConfig& cfg);
bool validate_profile_json_file(const std::filesystem::path& path);

RectI compute_key_display_rect(const KeyItem& key, int grid_size, int key_spacing);
void compute_overlay_size(const AppConfig& cfg, int& out_w, int& out_h);
ColorRGBA resolve_pressed_bg(const KeyItem& key);

}  // namespace mercy
