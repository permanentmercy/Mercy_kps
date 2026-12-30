#pragma once

#include "app_config.hpp"

#include <windows.h>
#include <shellapi.h>

#include <string>

namespace mercy {

enum TrayCmd : UINT {
    kCmdOpenEditor = 1000,
    kCmdToggleVisible = 1001,
    kCmdToggleLock = 1002,
    kCmdToggleRain = 1003,
    kCmdToggleRainDir = 1004,
    kCmdResetCounters = 1005,
    kCmdReloadConfig = 1006,
    kCmdOpenConfigDir = 1007,
    kCmdExit = 1008,
    kCmdCheckUpdate = 1009,
    kCmdTaskbarCreated = 1010,
};

class TrayMenu {
public:
    TrayMenu() = default;
    ~TrayMenu();

    bool create(HWND owner, HINSTANCE hInstance, UINT callback_msg);
    void destroy();
    void recreate_icon();
    void show_context_menu(HWND owner, bool overlay_visible, const AppConfig& cfg);
    void show_balloon(const std::wstring& title, const std::wstring& message);

private:
    NOTIFYICONDATAW nid_{};
    bool added_ = false;
};

}  // namespace mercy
