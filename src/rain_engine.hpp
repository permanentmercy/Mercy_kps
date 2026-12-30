#pragma once

#include "app_config.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace mercy {

struct RainBar {
    std::string key_id;
    std::string key_code;
    float cx = 0.0f;
    float width = 40.0f;
    float anchor_y = 0.0f;
    float height = 0.0f;
    ColorRGBA color{255, 255, 255, 160};
    int corner_radius = 8;
    int border_width = 2;
    int rain_layer = 0;
    bool down = false;
    bool growing = true;
    float opacity = 1.0f;
};

class RainEngine {
public:
    void on_key_press(const AppConfig& cfg, std::string_view key_code);
    void on_key_release(std::string_view key_code);
    bool tick(const RainConfig& rain_cfg, int canvas_height);
    void clear();
    bool has_bars() const { return !bars_.empty(); }
    const std::vector<RainBar>& bars() const { return bars_; }

private:
    std::vector<RainBar> bars_;
};

}  // namespace mercy
