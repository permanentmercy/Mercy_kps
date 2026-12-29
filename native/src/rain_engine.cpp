#include "rain_engine.hpp"

#include "input_hook.hpp"

#include <algorithm>

namespace mercy {

void RainEngine::on_key_press(const AppConfig& cfg, const std::string& key_code) {
    if (!cfg.rain.enabled) return;

    const bool is_down = (cfg.rain.direction == "down");
    for (const auto& key : cfg.keys) {
        if (key.key_type != "normal") continue;
        if (!key_code_matches(key.key_code, key_code)) continue;

        bool already_growing = false;
        for (const auto& b : bars_) {
            if (b.key_id == key.id && b.growing) {
                already_growing = true;
                break;
            }
        }
        if (already_growing) continue;

        RectI r = compute_key_display_rect(key, cfg.display.grid_size, cfg.display.key_spacing);
        RainBar bar;
        bar.key_id = key.id;
        bar.key_code = key.key_code;
        bar.cx = static_cast<float>(r.x + r.w / 2);
        bar.width = static_cast<float>(std::max(1, r.w + key.rain_thickness));
        bar.anchor_y = static_cast<float>(is_down ? (r.y + key.rain_offset_y) : (r.y + r.h + key.rain_offset_y));
        bar.height = 0.0f;
        bar.color = cfg.rain.color_link ? key.rain_color : ColorRGBA{255, 255, 255, 160};
        bar.corner_radius = key.corner_radius;
        bar.border_width = key.border_width;
        bar.rain_layer = key.rain_layer;
        bar.down = is_down;
        bar.growing = true;
        bar.opacity = 1.0f;
        bars_.push_back(std::move(bar));
    }
}

void RainEngine::on_key_release(const std::string& key_code) {
    for (auto& bar : bars_) {
        if (bar.growing && key_code_matches(bar.key_code, key_code)) {
            bar.growing = false;
        }
    }
}

bool RainEngine::tick(const RainConfig& rain_cfg, int canvas_height) {
    if (bars_.empty()) return false;

    const float max_h = static_cast<float>(std::max(400, canvas_height + 200));
    std::vector<RainBar> alive;
    alive.reserve(bars_.size());

    for (auto& bar : bars_) {
        if (bar.growing) {
            bar.height = std::min(max_h, bar.height + rain_cfg.grow_speed);
            alive.push_back(bar);
        } else {
            bool offscreen = false;
            if (bar.down) {
                bar.anchor_y += rain_cfg.speed_up;
                offscreen = bar.anchor_y > static_cast<float>(canvas_height);
            } else {
                bar.anchor_y -= rain_cfg.speed_up;
                offscreen = bar.anchor_y < 0.0f;
            }
            if (rain_cfg.fade_enabled) {
                bar.opacity = std::max(0.0f, bar.opacity - rain_cfg.fade_speed);
            } else {
                bar.opacity = 1.0f;
            }
            if (!((rain_cfg.fade_enabled && bar.opacity <= 0.0f) || offscreen)) {
                alive.push_back(bar);
            }
        }
    }

    bars_ = std::move(alive);
    return true;
}

void RainEngine::clear() { bars_.clear(); }

}  // namespace mercy
