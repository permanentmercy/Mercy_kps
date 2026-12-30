#pragma once

#include "app_config.hpp"

#include <windows.h>

#include <filesystem>

namespace mercy {

struct ColorPickerResult {
    bool accepted = false;
    ColorRGBA color{};
};

ColorPickerResult show_color_picker_dialog(HWND parent,
                                           const ColorRGBA& initial,
                                           AppConfig& cfg,
                                           const std::filesystem::path& base_dir);

}  // namespace mercy
