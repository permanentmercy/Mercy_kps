#include "rain_engine.hpp"

#include "input_hook.hpp"

#include <algorithm>

namespace mercy {

void RainEngine::on_key_press(const AppConfig& cfg, std::string_view key_code) {
    if (!cfg.rain.enabled) return;

    const bool is_down = (cfg.rain.direction == "down");
    for (const auto& key : cfg.keys) {
        if (key.key_type != "normal") continue;
        if (!key_code_matches(key.key_code, key_code)) continue;

        const std::string& match_id = key.id.empty() ? key.key_code : key.id;
        bool already_growing = false;
        for (const auto& b : bars_) {
            const std::string& b_id = b.key_id.empty() ? b.key_code : b.key_id;
            if (b.growing && b_id == match_id) {
                already_growing = true;
                break;
            }
        }
        if (already_growing) continue;

        RectI r = compute_key_display_rect(key, cfg.display.grid_size, cfg.display.key_spacing);
        RainBar bar;
        bar.key_id = key.id;
        bar.key_code = key.key_code;
        bar.cx = static_cast<float>(r.x) + static_cast<float>(r.w) * 0.5f;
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

void RainEngine::on_key_release(std::string_view key_code) {
    for (auto& bar : bars_) {
        if (bar.growing && key_code_matches(bar.key_code, key_code)) {
            bar.growing = false;
        }
    }
}

bool RainEngine::tick(const RainConfig& rain_cfg, int canvas_height) {
    if (bars_.empty()) return false;

    const float max_h = static_cast<float>(std::max(400, canvas_height + 200));
    const float speed_up = std::max(0.1f, rain_cfg.speed_up);
    const float grow_speed = std::max(0.0f, rain_cfg.grow_speed);
    const float fade_speed = std::max(0.0f, rain_cfg.fade_speed);

    bool changed = false;
    size_t write_idx = 0;
    for (size_t i = 0; i < bars_.size(); ++i) {
        auto& bar = bars_[i];
        bool keep = true;
        if (bar.growing) {
            const float next_h = std::min(max_h, bar.height + grow_speed);
            if (next_h != bar.height) {
                bar.height = next_h;
                changed = true;
            }
        } else {
            bool offscreen = false;
            const float prev_y = bar.anchor_y;
            if (bar.down) {
                bar.anchor_y += speed_up;
                offscreen = bar.anchor_y > static_cast<float>(canvas_height);
            } else {
                bar.anchor_y -= speed_up;
                offscreen = bar.anchor_y < 0.0f;
            }
            if (bar.anchor_y != prev_y) {
                changed = true;
            }
            const float prev_opacity = bar.opacity;
            if (rain_cfg.fade_enabled) {
                bar.opacity = std::max(0.0f, bar.opacity - fade_speed);
            } else {
                bar.opacity = 1.0f;
            }
            if (bar.opacity != prev_opacity) {
                changed = true;
            }
            if ((rain_cfg.fade_enabled && bar.opacity <= 0.0f) || offscreen) {
                keep = false;
                changed = true;
            }
        }
        if (keep) {
            if (write_idx != i) {
                bars_[write_idx] = std::move(bar);
            }
            ++write_idx;
        }
    }

    if (write_idx != bars_.size()) {
        bars_.resize(write_idx);
        changed = true;
    }
    return changed;
}

void RainEngine::clear() { bars_.clear(); }

}  // namespace mercy
