#include "app_config.hpp"
#include "audio_spectrum.hpp"
#include "editor_window.hpp"
#include "i18n.hpp"
#include "input_hook.hpp"
#include "logger.hpp"
#include "overlay_window.hpp"
#include "tray_menu.hpp"

#include <windows.h>
#include <shellapi.h>

#include <cstdio>
#include <cstring>
#include <fstream>

namespace {

std::filesystem::path g_crash_base_dir;

LONG WINAPI unhandled_exception_handler(EXCEPTION_POINTERS* ep) {
    DWORD code = (ep && ep->ExceptionRecord) ? ep->ExceptionRecord->ExceptionCode : 0;
    uintptr_t addr = (ep && ep->ExceptionRecord)
                         ? reinterpret_cast<uintptr_t>(ep->ExceptionRecord->ExceptionAddress)
                         : 0;
    uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    uintptr_t offset = (addr >= base) ? (addr - base) : addr;

    char buf[256]{};
    std::snprintf(buf, sizeof(buf),
                  "Unhandled exception 0x%08lX at offset 0x%llX",
                  static_cast<unsigned long>(code),
                  static_cast<unsigned long long>(offset));
    mercy::log_error("crash", buf);
    try {
        std::ofstream out(g_crash_base_dir / "crash.txt", std::ios::binary | std::ios::app);
        if (out) out << buf << "\n";
    } catch (...) {
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR lpCmdLine, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\MercyKPS_Native_SingleInstance_v2");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND existing = FindWindowW(L"MercyKPS_NativeEditor", nullptr)) {
            ShowWindow(existing, SW_RESTORE);
            SetForegroundWindow(existing);
        }
        CloseHandle(mutex);
        return 0;
    }

    const auto base_dir = mercy::get_exe_dir();
    g_crash_base_dir = base_dir;
    SetUnhandledExceptionFilter(unhandled_exception_handler);
    mercy::init_logger(base_dir);
    mercy::log_info("app", "Starting MercyKPS Native C++20 v" MERCYKPS_VERSION_STR);

    mercy::AppConfig cfg = mercy::load_app_config(base_dir);
    mercy::I18n::set_language(cfg.language);

    mercy::OverlayWindow overlay(base_dir, cfg);
    mercy::TrayMenu tray;
    mercy::InputHook hook;
    mercy::EditorWindow editor(base_dir, cfg, overlay, hook);

    auto on_tray_cmd = [&](UINT cmd_id) {
        if (cmd_id == 0) {
            tray.show_context_menu(overlay.hwnd(), overlay.is_visible(), cfg);
            return;
        }
        switch (cmd_id) {
            case mercy::kCmdOpenEditor:
                editor.show_and_focus();
                break;
            case mercy::kCmdToggleVisible:
                overlay.show_overlay(!overlay.is_visible());
                break;
            case mercy::kCmdToggleLock:
                overlay.set_click_through(!overlay.is_click_through());
                break;
            case mercy::kCmdToggleRain:
                cfg.rain.enabled = !cfg.rain.enabled;
                mercy::save_app_config_state(base_dir, cfg);
                break;
            case mercy::kCmdToggleRainDir:
                cfg.rain.direction = (cfg.rain.direction == "down") ? "up" : "down";
                mercy::save_app_config_state(base_dir, cfg);
                break;
            case mercy::kCmdResetCounters:
                overlay.reset_counters();
                break;
            case mercy::kCmdReloadConfig:
                overlay.reload_config();
                break;
            case mercy::kCmdOpenConfigDir:
                ShellExecuteW(nullptr, L"open", base_dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                break;
            case mercy::kCmdExit:
                mercy::log_info("app", "Shutting down MercyKPS Native");
                editor.set_force_close(true);
                editor.destroy();
                mercy::save_app_config_state(base_dir, cfg);
                mercy::save_profile_counters(base_dir, cfg);
                PostQuitMessage(0);
                break;
            default:
                break;
        }
    };

    if (!overlay.create(hInstance, on_tray_cmd)) {
        mercy::log_error("app", "Failed to create overlay window");
        mercy::shutdown_logger();
        if (mutex) CloseHandle(mutex);
        return 1;
    }

    if (!editor.create(hInstance)) {
        mercy::log_error("app", "Failed to create editor window");
    }

    tray.create(overlay.hwnd(), hInstance, mercy::OverlayWindow::WM_TRAYICON);

    if (cfg.enable_listener) {
        hook.start([&](const std::string& code, bool pressed) {
            overlay.on_input(code, pressed);
        });
    }

    const bool silent = (lpCmdLine && wcsstr(lpCmdLine, L"--silent") != nullptr);
    if (!silent) {
        editor.show_and_focus();
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    hook.stop();
    mercy::AudioCaptureNative::instance().stop();
    tray.destroy();
    editor.set_force_close(true);
    editor.destroy();
    overlay.destroy();
    mercy::save_app_config_state(base_dir, cfg);
    mercy::save_profile_counters(base_dir, cfg);
    mercy::log_info("app", "MercyKPS Native exited cleanly");
    mercy::shutdown_logger();

    if (mutex) CloseHandle(mutex);
    return static_cast<int>(msg.wParam);
}
