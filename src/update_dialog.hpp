#pragma once

#include "updater.hpp"

#include <windows.h>

#include <filesystem>
#include <string>

namespace mercy {

enum class UpdateDialogOutcome {
    Later,
    SkipVersion,
    Updated,
};

// Displays the frameless Monochrome OLED update dialog showing version transition,
// scrollable release notes, inline download/verify/install progress, and action buttons.
UpdateDialogOutcome show_update_dialog(HWND parent,
                                       const std::string& current_version,
                                       const ReleaseInfo& info,
                                       const std::filesystem::path& app_dir);

}  // namespace mercy
