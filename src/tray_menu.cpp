#include "tray_menu.hpp"

#include "i18n.hpp"

#include <cwchar>

namespace mercy {

TrayMenu::~TrayMenu() { destroy(); }

bool TrayMenu::create(HWND owner, HINSTANCE hInstance, UINT callback_msg) {
    nid_.cbSize = sizeof(nid_);
    nid_.hWnd = owner;
    nid_.uID = 1;
    nid_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid_.uCallbackMessage = callback_msg;
    nid_.hIcon = LoadIconW(hInstance, L"IDI_APP_ICON");
    if (!nid_.hIcon) nid_.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(nid_.szTip, L"MercyKPS Native");

    added_ = Shell_NotifyIconW(NIM_ADD, &nid_) != FALSE;
    return added_;
}

void TrayMenu::destroy() {
    if (added_) {
        Shell_NotifyIconW(NIM_DELETE, &nid_);
        added_ = false;
    }
}

void TrayMenu::recreate_icon() {
    if (added_) {
        Shell_NotifyIconW(NIM_ADD, &nid_);
    }
}

void TrayMenu::show_context_menu(HWND owner, bool overlay_visible, const AppConfig& cfg) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    I18n::set_language(cfg.language);
    auto add_item = [menu](UINT id, const wchar_t* text, bool checked = false) {
        UINT flags = MF_STRING | (checked ? MF_CHECKED : MF_UNCHECKED);
        AppendMenuW(menu, flags, id, text);
    };

    add_item(kCmdOpenEditor, I18n::w("tray_open_editor").c_str());
    add_item(kCmdToggleVisible,
             I18n::w(overlay_visible ? "tray_hide_overlay" : "tray_show_overlay").c_str());
    add_item(kCmdToggleLock, I18n::w("tray_lock_overlay").c_str(),
             cfg.display.click_through);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    add_item(kCmdToggleRain, I18n::w("tray_enable_rain").c_str(), cfg.rain.enabled);
    add_item(kCmdToggleRainDir,
             I18n::w(cfg.rain.direction == "down" ? "tray_rain_dir_down" : "tray_rain_dir_up").c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    add_item(kCmdResetCounters, I18n::w("tray_reset_counters").c_str());
    add_item(kCmdReloadConfig, I18n::w("tray_reload_config").c_str());
    add_item(kCmdOpenConfigDir, I18n::w("tray_open_config_dir").c_str());
    add_item(kCmdCheckUpdate, I18n::w("tray_check_update").c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    add_item(kCmdExit, I18n::w("tray_exit").c_str());

    POINT pt{};
    GetCursorPos(&pt);

    const LONG_PTR orig_ex = GetWindowLongPtrW(owner, GWL_EXSTYLE);
    const bool had_noactivate = (orig_ex & WS_EX_NOACTIVATE) != 0;
    if (had_noactivate) {
        SetWindowLongPtrW(owner, GWL_EXSTYLE, orig_ex & ~WS_EX_NOACTIVATE);
    }

    SetForegroundWindow(owner);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, owner, nullptr);
    PostMessageW(owner, WM_NULL, 0, 0);

    if (had_noactivate) {
        const LONG_PTR cur_ex = GetWindowLongPtrW(owner, GWL_EXSTYLE);
        SetWindowLongPtrW(owner, GWL_EXSTYLE, cur_ex | WS_EX_NOACTIVATE);
    }

    DestroyMenu(menu);
}

void TrayMenu::show_balloon(const std::wstring& title, const std::wstring& message) {
    if (!added_) return;
    NOTIFYICONDATAW info{};
    info.cbSize = sizeof(info);
    info.hWnd = nid_.hWnd;
    info.uID = nid_.uID;
    info.uFlags = NIF_INFO;
    info.dwInfoFlags = NIIF_INFO;
    wcsncpy_s(info.szInfoTitle, title.c_str(), _TRUNCATE);
    wcsncpy_s(info.szInfo, message.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &info);
}

}  // namespace mercy
