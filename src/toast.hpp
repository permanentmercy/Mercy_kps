#pragma once

#include <windows.h>

#include <string>

namespace mercy {

// Displays a lightweight, non-activating Monochrome OLED toast notification
// near the bottom-center of `parent` (or the primary work area when `parent` is null).
// Replaces any currently active toast and auto-dismisses with a smooth fade-out.
void show_toast(HWND parent, const std::wstring& message, int duration_ms = 1800);

}  // namespace mercy
