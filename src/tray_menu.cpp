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

    const bool zh = (cfg.language != "en_US");
    auto add_item = [menu](UINT id, const wchar_t* text, bool checked = false) {
        UINT flags = MF_STRING | (checked ? MF_CHECKED : MF_UNCHECKED);
        AppendMenuW(menu, flags, id, text);
    };

    add_item(kCmdOpenEditor, zh ? L"打开编辑器" : L"Open Editor");
    add_item(kCmdToggleVisible,
             zh ? (overlay_visible ? L"隐藏浮窗" : L"显示浮窗")
                : (overlay_visible ? L"Hide Overlay" : L"Show Overlay"));
    add_item(kCmdToggleLock, zh ? L"锁定浮窗穿透" : L"Lock Overlay Click-Through",
             cfg.display.click_through);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    add_item(kCmdToggleRain, zh ? L"启用键雨" : L"Enable Rain Effect", cfg.rain.enabled);
    add_item(kCmdToggleRainDir,
             zh ? (cfg.rain.direction == "down" ? L"键雨方向：向下" : L"键雨方向：向上")
                : (cfg.rain.direction == "down" ? L"Rain Direction: Down" : L"Rain Direction: Up"));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    add_item(kCmdResetCounters, zh ? L"计数清零" : L"Reset Counters");
    add_item(kCmdReloadConfig, zh ? L"重新加载配置" : L"Reload Config");
    add_item(kCmdOpenConfigDir, zh ? L"打开配置目录" : L"Open Config Folder");
    add_item(kCmdCheckUpdate, I18n::w("tray_check_update").c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    add_item(kCmdExit, zh ? L"退出" : L"Exit");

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
