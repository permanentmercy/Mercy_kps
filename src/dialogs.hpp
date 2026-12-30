#pragma once

#include "app_config.hpp"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <string>

namespace mercy {

struct AddKeyResult {
    bool accepted = false;
    std::string key_type = "normal";
    std::string key_code;
    std::string display_name;
};

AddKeyResult show_add_key_dialog(HWND parent);

bool show_settings_dialog(HWND parent,
                          const std::filesystem::path& base_dir,
                          AppConfig& cfg,
                          std::function<void()> on_changed,
                          std::function<void()> on_check_updates = {});

bool show_profile_dialog(HWND parent,
                         const std::filesystem::path& base_dir,
                         AppConfig& cfg);

}  // namespace mercy
