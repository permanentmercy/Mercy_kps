#include "dialogs.hpp"

#include "i18n.hpp"
#include "theme.hpp"
#include "toast.hpp"
#include "ui_primitives.hpp"

#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mercy {
namespace {

using namespace mercy::theme;
using namespace mercy::ui;

// ============================================================================
// 2. Settings Dialog (Scrollable 3-Card Layout)
// ============================================================================

struct MonitorEntry {
    RECT rc_monitor{};
    RECT rc_work{};
    bool primary = false;
};

BOOL CALLBACK monitor_enum_proc(HMONITOR hMon, HDC, LPRECT, LPARAM lParam) {
    auto* list = reinterpret_cast<std::vector<MonitorEntry>*>(lParam);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(hMon, &mi)) {
        MonitorEntry e;
        e.rc_monitor = mi.rcMonitor;
        e.rc_work = mi.rcWork;
        e.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        list->push_back(e);
    }
    return TRUE;
}

std::vector<MonitorEntry> enum_monitors() {
    std::vector<MonitorEntry> out;
    EnumDisplayMonitors(nullptr, nullptr, monitor_enum_proc, reinterpret_cast<LPARAM>(&out));
    std::stable_sort(out.begin(), out.end(), [](const MonitorEntry& a, const MonitorEntry& b) {
        if (a.primary != b.primary) return a.primary;
        if (a.rc_monitor.left != b.rc_monitor.left) return a.rc_monitor.left < b.rc_monitor.left;
        return a.rc_monitor.top < b.rc_monitor.top;
    });
    return out;
}

bool read_autostart_registry() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                      0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD cb = 0;
    bool exists = (RegQueryValueExW(hKey, L"MercyKPS", nullptr, &type, nullptr, &cb) == ERROR_SUCCESS);
    RegCloseKey(hKey);
    return exists;
}

bool write_autostart_registry(bool enabled, bool silent = false) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                      0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    bool ok = false;
    if (enabled) {
        wchar_t exe_path[MAX_PATH] = {};
        DWORD len = GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            std::wstring val = L"\"" + std::wstring(exe_path) + L"\"";
            if (silent) {
                val += L" --silent";
            }
            DWORD cb = static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t));
            ok = (RegSetValueExW(hKey, L"MercyKPS", 0, REG_SZ,
                                 reinterpret_cast<const BYTE*>(val.c_str()), cb) == ERROR_SUCCESS);
        }
    } else {
        LONG r = RegDeleteValueW(hKey, L"MercyKPS");
        ok = (r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND);
    }
    RegCloseKey(hKey);
    return ok;
}

std::wstring to_lower_wide(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return s;
}

struct SettingsDialogState final : public FramelessDialogBase {
    static constexpr int kW = 560;
    static constexpr int kH = 580;
    static constexpr int kMarginX = 22;
    static constexpr int kMarginY = 18;
    static constexpr int kHeaderDragH = 52;
    static constexpr int kAppListPad = 5;
    static constexpr int kAppItemH = 26;
    static constexpr int kAppItemGap = 3;
    static constexpr int kAppRowStride = kAppItemH + kAppItemGap;

    const std::filesystem::path& base_dir;
    AppConfig& cfg;
    std::function<void()> on_changed;
    std::function<void()> on_check_updates;

    std::vector<MonitorEntry> monitors;
    std::vector<std::wstring> monitor_labels;
    std::wstring version_text;
    bool changed = false;

    int scroll_y = 0;
    int max_scroll = 0;
    int app_scroll_y = 0;
    int selected_app_idx = -1;
    mutable int last_mouse_x = -1;
    mutable int last_mouse_y = -1;

    // hover_id:
    // 0=close, 1=zh, 2=en, 3=autostart, 4=close_btn,
    // 5=enable_associated, 6=add_app, 7=remove_app,
    // 8=check_updates_startup, 9=check_updates_now,
    // 100+i=monitor i, 200+i=associated app i

    // Fixed header & footer
    RECT rc_title{};
    RECT rc_close{};
    int viewport_top = 0;
    int viewport_bottom = 0;
    int footer_div_y = 0;
    RECT rc_footer_ver{};
    RECT rc_btn_close{};

    // Card 1: General (in content coords)
    RECT rc_sec1_lbl{};
    RECT rc_card1{};
    RECT rc_lang_lbl{};
    RECT rc_btn_zh{};
    RECT rc_btn_en{};
    int card1_div1_y = 0;
    RECT rc_mon_lbl{};
    std::vector<RECT> rc_mon_btns;
    int card1_div2_y = 0;
    RECT rc_auto_row{};
    RECT rc_auto_box{};

    // Card 2: Associated Startup (in content coords)
    RECT rc_sec2_lbl{};
    RECT rc_card2{};
    RECT rc_assoc_row{};
    RECT rc_assoc_box{};
    int card2_div1_y = 0;
    RECT rc_app_list{};
    RECT rc_btn_add_app{};
    RECT rc_btn_remove_app{};

    // Card 3: Software Updates (in content coords)
    RECT rc_sec3_lbl{};
    RECT rc_card3{};
    RECT rc_upd_row{};
    RECT rc_upd_box{};
    int card3_div1_y = 0;
    RECT rc_upd_ver_lbl{};
    RECT rc_btn_check_upd{};

    int content_bottom = 0;

    SettingsDialogState(const std::filesystem::path& bd,
                        AppConfig& c,
                        std::function<void()> cb,
                        std::function<void()> check_upd_cb)
        : base_dir(bd),
          cfg(c),
          on_changed(std::move(cb)),
          on_check_updates(std::move(check_upd_cb)) {
        monitors = enum_monitors();
        version_text = L"v" + I18n::utf8_to_wide(MERCYKPS_VERSION_STR);
        rebuild_monitor_labels();
        cfg.autostart_enabled = read_autostart_registry();
        if (!cfg.associated_app_paths.empty()) {
            selected_app_idx = 0;
        }
        layout();
    }

    void rebuild_monitor_labels() {
        monitor_labels.clear();
        monitor_labels.reserve(monitors.size());
        for (size_t i = 0; i < monitors.size(); ++i) {
            const auto& m = monitors[i];
            const int mw = static_cast<int>(m.rc_monitor.right - m.rc_monitor.left);
            const int mh = static_cast<int>(m.rc_monitor.bottom - m.rc_monitor.top);
            monitor_labels.push_back(
                I18n::w("monitor_prefix") + std::to_wstring(i + 1) +
                L" · " + std::to_wstring(mw) + L"×" + std::to_wstring(mh));
        }
    }

    void layout() {
        rc_close = {kW - kMarginX - 28, kMarginY, kW - kMarginX, kMarginY + 28};
        rc_title = {kMarginX, kMarginY, static_cast<int>(rc_close.left) - 10, kMarginY + 28};

        viewport_top = kMarginY + 28 + 12;
        const int close_w = 96;
        const int close_h = 34;
        const int footer_y = kH - kMarginY - close_h;
        footer_div_y = footer_y - 12;
        viewport_bottom = footer_div_y - 8;
        rc_btn_close = {kW - kMarginX - close_w, footer_y, kW - kMarginX, footer_y + close_h};
        rc_footer_ver = {kMarginX, footer_y, static_cast<int>(rc_btn_close.left) - 12, footer_y + close_h};

        const int pad_x = 16;
        const int inner_left = kMarginX + pad_x;
        const int inner_right = kW - kMarginX - pad_x;
        const int btn_h = 28;
        const int cb_size = 17;

        int y = viewport_top + 2;

        // ---- Card 1: General ----
        rc_sec1_lbl = {kMarginX, y, kW - kMarginX, y + 18};
        y = static_cast<int>(rc_sec1_lbl.bottom) + 8;
        const int card1_top = y;

        // Row 1: Language (50px)
        const int row1_h = 50;
        const int lang_bw = 84;
        const int lang_gap = 6;
        const int lang_by = y + (row1_h - btn_h) / 2;
        rc_btn_en = {inner_right - lang_bw, lang_by, inner_right, lang_by + btn_h};
        rc_btn_zh = {static_cast<int>(rc_btn_en.left) - lang_gap - lang_bw, lang_by,
                     static_cast<int>(rc_btn_en.left) - lang_gap, lang_by + btn_h};
        rc_lang_lbl = {inner_left, y, static_cast<int>(rc_btn_zh.left) - 12, y + row1_h};
        y += row1_h;

        card1_div1_y = y;

        // Row 2: Overlay Monitor
        const int mon_count = std::max(1, static_cast<int>(monitors.size()));
        const int cols = std::min(2, mon_count);
        const int rows = (mon_count + cols - 1) / cols;
        const int mon_gap = 6;
        const int mon_bw = 160;
        const int row2_pad_y = 11;
        const int row2_h = row2_pad_y * 2 + rows * btn_h + (rows - 1) * mon_gap;

        rc_mon_btns.clear();
        const int mon_grid_w = cols * mon_bw + (cols - 1) * mon_gap;
        const int mon_grid_left = inner_right - mon_grid_w;
        for (int i = 0; i < static_cast<int>(monitors.size()); ++i) {
            int row = i / cols;
            int col = i % cols;
            int items_in_row = std::min(cols, static_cast<int>(monitors.size()) - row * cols);
            int row_w = items_in_row * mon_bw + (items_in_row - 1) * mon_gap;
            int row_left = inner_right - row_w;
            int bx = row_left + col * (mon_bw + mon_gap);
            int by = y + row2_pad_y + row * (btn_h + mon_gap);
            rc_mon_btns.push_back({bx, by, bx + mon_bw, by + btn_h});
        }
        rc_mon_lbl = {inner_left, y, mon_grid_left - 12, y + row2_h};
        y += row2_h;

        card1_div2_y = y;

        // Row 3: Autostart (46px)
        const int row3_h = 46;
        const int auto_cb_y = y + (row3_h - cb_size) / 2;
        rc_auto_row = {inner_left, y + 5, inner_right, y + row3_h - 5};
        rc_auto_box = {inner_left, auto_cb_y, inner_left + cb_size, auto_cb_y + cb_size};
        y += row3_h;

        rc_card1 = {kMarginX, card1_top, kW - kMarginX, y};
        y += 16;

        // ---- Card 2: Associated Startup ----
        rc_sec2_lbl = {kMarginX, y, kW - kMarginX, y + 18};
        y = static_cast<int>(rc_sec2_lbl.bottom) + 8;
        const int card2_top = y;

        // Row 1: Enable associated startup checkbox (46px)
        const int assoc_row_h = 46;
        const int assoc_cb_y = y + (assoc_row_h - cb_size) / 2;
        rc_assoc_row = {inner_left, y + 5, inner_right, y + assoc_row_h - 5};
        rc_assoc_box = {inner_left, assoc_cb_y, inner_left + cb_size, assoc_cb_y + cb_size};
        y += assoc_row_h;

        card2_div1_y = y;
        y += 12;

        // Row 2: Compact #09090B list box (104px tall)
        const int list_h = 104;
        rc_app_list = {inner_left, y, inner_right, y + list_h};
        y += list_h + 10;

        // Row 3: Add App + Remove App buttons
        const int app_btn_h = 30;
        const int app_btn_w = 104;
        const int app_btn_gap = 8;
        rc_btn_add_app = {inner_left, y, inner_left + app_btn_w, y + app_btn_h};
        rc_btn_remove_app = {static_cast<int>(rc_btn_add_app.right) + app_btn_gap, y,
                             static_cast<int>(rc_btn_add_app.right) + app_btn_gap + app_btn_w, y + app_btn_h};
        y += app_btn_h + 12;

        rc_card2 = {kMarginX, card2_top, kW - kMarginX, y};
        y += 16;

        // ---- Card 3: Software Updates ----
        rc_sec3_lbl = {kMarginX, y, kW - kMarginX, y + 18};
        y = static_cast<int>(rc_sec3_lbl.bottom) + 8;
        const int card3_top = y;

        // Row 1: Check updates on startup (46px)
        const int upd_row1_h = 46;
        const int upd_cb_y = y + (upd_row1_h - cb_size) / 2;
        rc_upd_row = {inner_left, y + 5, inner_right, y + upd_row1_h - 5};
        rc_upd_box = {inner_left, upd_cb_y, inner_left + cb_size, upd_cb_y + cb_size};
        y += upd_row1_h;

        card3_div1_y = y;

        // Row 2: Current version + Check Updates Now button (50px)
        const int upd_row2_h = 50;
        const int upd_btn_w = 108;
        const int upd_btn_by = y + (upd_row2_h - btn_h) / 2;
        rc_btn_check_upd = {inner_right - upd_btn_w, upd_btn_by, inner_right, upd_btn_by + btn_h};
        rc_upd_ver_lbl = {inner_left, y, static_cast<int>(rc_btn_check_upd.left) - 12, y + upd_row2_h};
        y += upd_row2_h;

        rc_card3 = {kMarginX, card3_top, kW - kMarginX, y};
        content_bottom = y + 8;

        clamp_scroll();
        clamp_app_scroll();
    }

    void clamp_scroll() {
        max_scroll = std::max(0, content_bottom - viewport_bottom);
        scroll_y = std::clamp(scroll_y, 0, max_scroll);
    }

    int app_list_max_scroll() const {
        const int count = static_cast<int>(cfg.associated_app_paths.size());
        const int items_h = (count > 0) ? (count * kAppItemH + (count - 1) * kAppItemGap) : 0;
        const int total_h = items_h + kAppListPad * 2;
        const int view_h = static_cast<int>(rc_app_list.bottom - rc_app_list.top);
        return std::max(0, total_h - view_h);
    }

    void clamp_app_scroll() {
        app_scroll_y = std::clamp(app_scroll_y, 0, app_list_max_scroll());
    }

    int header_drag_height() const override { return kHeaderDragH; }

    void on_mouse_wheel(HWND hwnd, int delta) override {
        const int cy = last_mouse_y + scroll_y;
        const int app_max = app_list_max_scroll();
        if (last_mouse_y >= viewport_top && last_mouse_y < viewport_bottom &&
            pt_in_rect(last_mouse_x, cy, rc_app_list) && app_max > 0) {
            app_scroll_y -= (delta / WHEEL_DELTA) * kAppRowStride;
            clamp_app_scroll();
        } else {
            scroll_y -= (delta / WHEEL_DELTA) * 40;
            clamp_scroll();
        }
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    bool on_press(HWND, int id) override {
        if (id >= 200) {
            const int idx = id - 200;
            if (idx >= 0 && static_cast<size_t>(idx) < cfg.associated_app_paths.size()) {
                selected_app_idx = idx;
                return true;
            }
        }
        return false;
    }

    void on_click(HWND hwnd, int id) override {
        if (id == 0 || id == 4) {
            done = true;
        } else if (id == 1 || id == 2) {
            std::string new_lang = (id == 1) ? "zh_CN" : "en_US";
            if (cfg.language != new_lang) {
                cfg.language = new_lang;
                I18n::set_language(new_lang);
                rebuild_monitor_labels();
                save_app_config_state(base_dir, cfg);
                changed = true;
                if (on_changed) on_changed();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        } else if (id == 3) {
            bool next = !cfg.autostart_enabled;
            if (write_autostart_registry(next, cfg.associated_startup_enabled)) {
                cfg.autostart_enabled = next;
                save_app_config_state(base_dir, cfg);
                changed = true;
                if (on_changed) on_changed();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        } else if (id == 5) {
            bool next = !cfg.associated_startup_enabled;
            cfg.associated_startup_enabled = next;
            if (cfg.autostart_enabled) {
                write_autostart_registry(true, next);
            }
            save_app_config_state(base_dir, cfg);
            changed = true;
            if (on_changed) on_changed();
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (id == 6) {
            wchar_t file_buf[MAX_PATH] = {};
            OPENFILENAMEW ofn{};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = L"Executable Files (*.exe)\0*.exe\0All Files (*.*)\0*.*\0";
            ofn.lpstrFile = file_buf;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
            if (GetOpenFileNameW(&ofn)) {
                std::wstring norm_w = std::filesystem::path(file_buf).lexically_normal().wstring();
                std::wstring norm_lower = to_lower_wide(norm_w);
                bool duplicate = false;
                for (const auto& existing : cfg.associated_app_paths) {
                    if (to_lower_wide(I18n::utf8_to_wide(existing)) == norm_lower) {
                        duplicate = true;
                        break;
                    }
                }
                if (!duplicate) {
                    cfg.associated_app_paths.push_back(I18n::wide_to_utf8(norm_w));
                    selected_app_idx = static_cast<int>(cfg.associated_app_paths.size()) - 1;
                    clamp_app_scroll();
                    save_app_config_state(base_dir, cfg);
                    changed = true;
                    if (on_changed) on_changed();
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
        } else if (id == 7) {
            if (selected_app_idx >= 0 &&
                static_cast<size_t>(selected_app_idx) < cfg.associated_app_paths.size()) {
                cfg.associated_app_paths.erase(cfg.associated_app_paths.begin() + selected_app_idx);
                if (cfg.associated_app_paths.empty()) {
                    selected_app_idx = -1;
                } else if (selected_app_idx >= static_cast<int>(cfg.associated_app_paths.size())) {
                    selected_app_idx = static_cast<int>(cfg.associated_app_paths.size()) - 1;
                }
                clamp_app_scroll();
                save_app_config_state(base_dir, cfg);
                changed = true;
                if (on_changed) on_changed();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        } else if (id == 8) {
            cfg.check_updates_on_startup = !cfg.check_updates_on_startup;
            save_app_config_state(base_dir, cfg);
            changed = true;
            if (on_changed) on_changed();
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (id == 9) {
            if (on_check_updates) {
                on_check_updates();
            }
        } else if (id >= 100 && id < 200 && static_cast<size_t>(id - 100) < monitors.size()) {
            const int mon_idx = id - 100;
            const auto& m = monitors[static_cast<size_t>(mon_idx)];
            cfg.display.monitor = mon_idx;
            cfg.display.x = static_cast<int>(m.rc_work.left) + 80;
            cfg.display.y = static_cast<int>(m.rc_work.top) + 80;
            save_app_config_state(base_dir, cfg);
            changed = true;
            if (on_changed) on_changed();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }

    int hit_test(int x, int y) const override {
        last_mouse_x = x;
        last_mouse_y = y;

        if (pt_in_rect(x, y, rc_close)) return 0;
        if (pt_in_rect(x, y, rc_btn_close)) return 4;

        if (y < viewport_top || y >= viewport_bottom) return -1;
        const int cy = y + scroll_y;

        if (pt_in_rect(x, cy, rc_btn_zh)) return 1;
        if (pt_in_rect(x, cy, rc_btn_en)) return 2;
        if (pt_in_rect(x, cy, rc_auto_row)) return 3;
        for (size_t i = 0; i < rc_mon_btns.size(); ++i) {
            if (pt_in_rect(x, cy, rc_mon_btns[i])) return 100 + static_cast<int>(i);
        }

        if (pt_in_rect(x, cy, rc_assoc_row)) return 5;
        if (pt_in_rect(x, cy, rc_btn_add_app)) return 6;
        if (pt_in_rect(x, cy, rc_btn_remove_app)) return 7;
        if (pt_in_rect(x, cy, rc_app_list)) {
            int rel_y = (cy - static_cast<int>(rc_app_list.top) - kAppListPad) + app_scroll_y;
            if (rel_y >= 0) {
                int idx = rel_y / kAppRowStride;
                int offset = rel_y % kAppRowStride;
                if (offset < kAppItemH && idx >= 0 &&
                    static_cast<size_t>(idx) < cfg.associated_app_paths.size()) {
                    return 200 + idx;
                }
            }
        }

        if (pt_in_rect(x, cy, rc_upd_row)) return 8;
        if (pt_in_rect(x, cy, rc_btn_check_upd)) return 9;
        return -1;
    }

    void paint(HWND hwnd) override {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        HDC mem = ensure_backbuffer(hdc, kW, kH);
        if (!mem) {
            EndPaint(hwnd, &ps);
            return;
        }
        FontCache* fc = font_cache_.get();

        {
            Gdiplus::Graphics g(mem);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            Gdiplus::SolidBrush bg(gdip(kBgSurface));
            g.FillRectangle(&bg, 0, 0, kW, kH);

            // Fixed Header
            draw_text(g, fc, I18n::w("settings"), rc_title, 15.0f, true, gdip(kTextPrimary));
            draw_close_button(g, rc_close, hover_id == 0, close_pressed);

            // Scrollable Viewport
            const Gdiplus::Rect vp_clip(0, viewport_top, kW, viewport_bottom - viewport_top);
            g.SetClip(vp_clip);
            g.TranslateTransform(0.0f, static_cast<Gdiplus::REAL>(-scroll_y));

            Gdiplus::Pen card_div(gdip(kBorderCard), 1.0f);
            const bool is_zh = I18n::is_zh();

            // ---- Card 1: General ----
            draw_text(g, fc, I18n::w("general_settings"), rc_sec1_lbl, 12.0f, true, gdip(kTextMuted));
            fill_round_rect(g, rc_card1, 10.0f, gdip(kBgElevated));
            stroke_round_rect(g, rc_card1, 10.0f, gdip(kBorderCard));

            draw_text(g, fc, I18n::w("language"), rc_lang_lbl, 13.0f, false, gdip(kTextSecondary));
            draw_segmented_button(g, fc, rc_btn_zh, I18n::w("lang_zh_cn"), is_zh, hover_id == 1, pressed_id == 1 && hover_id == 1, 12.0f);
            draw_segmented_button(g, fc, rc_btn_en, L"English", !is_zh, hover_id == 2, pressed_id == 2 && hover_id == 2, 12.0f);

            g.DrawLine(&card_div, static_cast<int>(rc_card1.left) + 16, card1_div1_y,
                       static_cast<int>(rc_card1.right) - 16, card1_div1_y);

            draw_text(g, fc, I18n::w("overlay_monitor"), rc_mon_lbl, 13.0f, false, gdip(kTextSecondary));
            const bool valid_mon_idx = (cfg.display.monitor >= 0 &&
                                        static_cast<size_t>(cfg.display.monitor) < monitors.size());
            for (size_t i = 0; i < monitors.size() && i < rc_mon_btns.size(); ++i) {
                const auto& m = monitors[i];
                const RECT& r = rc_mon_btns[i];
                const bool active = valid_mon_idx
                                        ? (cfg.display.monitor == static_cast<int>(i))
                                        : (cfg.display.x >= m.rc_monitor.left && cfg.display.x < m.rc_monitor.right &&
                                           cfg.display.y >= m.rc_monitor.top && cfg.display.y < m.rc_monitor.bottom);
                const int mid = 100 + static_cast<int>(i);
                draw_segmented_button(g, fc, r, monitor_labels[i], active,
                                      hover_id == mid, pressed_id == mid && hover_id == mid, 11.5f);
            }

            g.DrawLine(&card_div, static_cast<int>(rc_card1.left) + 16, card1_div2_y,
                       static_cast<int>(rc_card1.right) - 16, card1_div2_y);

            draw_checkbox(g, rc_auto_box, cfg.autostart_enabled, hover_id == 3);
            RECT r_auto_txt{static_cast<int>(rc_auto_box.right) + 8, rc_auto_row.top,
                            rc_auto_row.right, rc_auto_row.bottom};
            draw_text(g, fc, I18n::w("autostart"), r_auto_txt, 13.0f, false, gdip(kTextSecondary));

            // ---- Card 2: Associated Startup ----
            draw_text(g, fc, I18n::w("associated_startup"), rc_sec2_lbl, 12.0f, true, gdip(kTextMuted));
            fill_round_rect(g, rc_card2, 10.0f, gdip(kBgElevated));
            stroke_round_rect(g, rc_card2, 10.0f, gdip(kBorderCard));

            draw_checkbox(g, rc_assoc_box, cfg.associated_startup_enabled, hover_id == 5);
            RECT r_assoc_txt{static_cast<int>(rc_assoc_box.right) + 8, rc_assoc_row.top,
                             rc_assoc_row.right, rc_assoc_row.bottom};
            draw_text(g, fc, I18n::w("enable_associated"), r_assoc_txt, 13.0f, false, gdip(kTextSecondary));

            g.DrawLine(&card_div, static_cast<int>(rc_card2.left) + 16, card2_div1_y,
                       static_cast<int>(rc_card2.right) - 16, card2_div1_y);

            // Compact #09090B list box
            fill_round_rect(g, rc_app_list, 8.0f, gdip(kBgBase));
            stroke_round_rect(g, rc_app_list, 8.0f, gdip(kBorderSubtle));

            if (cfg.associated_app_paths.empty()) {
                draw_text(g, fc, I18n::w("no_linked_apps"), rc_app_list, 12.0f, false,
                          gdip(kTextDim), Gdiplus::StringAlignmentCenter);
            } else {
                const Gdiplus::GraphicsState saved_state = g.Save();
                g.SetClip(Gdiplus::Rect(static_cast<int>(rc_app_list.left) + 2,
                                        static_cast<int>(rc_app_list.top) + 2,
                                        static_cast<int>(rc_app_list.right - rc_app_list.left) - 4,
                                        static_cast<int>(rc_app_list.bottom - rc_app_list.top) - 4),
                          Gdiplus::CombineModeIntersect);
                for (size_t i = 0; i < cfg.associated_app_paths.size(); ++i) {
                    const int ry = static_cast<int>(rc_app_list.top) + kAppListPad +
                                   static_cast<int>(i) * kAppRowStride - app_scroll_y;
                    if (ry + kAppItemH < static_cast<int>(rc_app_list.top) ||
                        ry > static_cast<int>(rc_app_list.bottom)) {
                        continue;
                    }
                    RECT row_rc{static_cast<int>(rc_app_list.left) + kAppListPad, ry,
                                static_cast<int>(rc_app_list.right) - kAppListPad, ry + kAppItemH};
                    const bool is_sel = (static_cast<int>(i) == selected_app_idx);
                    const bool is_hov = (hover_id == 200 + static_cast<int>(i));
                    if (is_sel) {
                        fill_round_rect(g, row_rc, 5.0f, gdip(kBgHover));
                        stroke_round_rect(g, row_rc, 5.0f, gdip(kBorderFocus));
                    } else if (is_hov) {
                        fill_round_rect(g, row_rc, 5.0f, gdip(kBgControl));
                    }
                    std::wstring full_w = I18n::utf8_to_wide(cfg.associated_app_paths[i]);
                    std::wstring base_name = std::filesystem::path(full_w).filename().wstring();
                    if (base_name.empty()) base_name = full_w;
                    RECT txt_rc{static_cast<int>(row_rc.left) + 10, row_rc.top,
                                static_cast<int>(row_rc.right) - 10, row_rc.bottom};
                    draw_text(g, fc, base_name, txt_rc, 12.0f, is_sel,
                              gdip(is_sel ? kTextPrimary : kTextSecondary));
                }
                g.Restore(saved_state);
            }

            const bool has_app_sel = (selected_app_idx >= 0 &&
                                      static_cast<size_t>(selected_app_idx) < cfg.associated_app_paths.size());
            draw_secondary_button(g, fc, rc_btn_add_app, I18n::w("add_app"), 6.0f,
                                  hover_id == 6, pressed_id == 6 && hover_id == 6, false, 12.0f);
            draw_danger_button(g, fc, rc_btn_remove_app, I18n::w("remove_app"), 6.0f,
                               hover_id == 7, pressed_id == 7 && hover_id == 7, !has_app_sel, 12.0f);

            // ---- Card 3: Software Updates ----
            draw_text(g, fc, I18n::w("software_updates"), rc_sec3_lbl, 12.0f, true, gdip(kTextMuted));
            fill_round_rect(g, rc_card3, 10.0f, gdip(kBgElevated));
            stroke_round_rect(g, rc_card3, 10.0f, gdip(kBorderCard));

            draw_checkbox(g, rc_upd_box, cfg.check_updates_on_startup, hover_id == 8);
            RECT r_upd_txt{static_cast<int>(rc_upd_box.right) + 8, rc_upd_row.top,
                           rc_upd_row.right, rc_upd_row.bottom};
            draw_text(g, fc, I18n::w("check_updates_startup"), r_upd_txt, 13.0f, false, gdip(kTextSecondary));

            g.DrawLine(&card_div, static_cast<int>(rc_card3.left) + 16, card3_div1_y,
                       static_cast<int>(rc_card3.right) - 16, card3_div1_y);

            draw_text(g, fc, version_text, rc_upd_ver_lbl, 13.0f, false, gdip(kTextMuted));
            draw_secondary_button(g, fc, rc_btn_check_upd, I18n::w("check_updates_now"), 6.0f,
                                  hover_id == 9, pressed_id == 9 && hover_id == 9, !on_check_updates, 12.0f);

            g.ResetTransform();
            g.ResetClip();

            // Subtle scrollbar thumb when content exceeds viewport
            if (max_scroll > 0) {
                const int vp_h = viewport_bottom - viewport_top;
                const int total_h = content_bottom - viewport_top;
                const int thumb_h = std::max(28, (vp_h * vp_h) / std::max(1, total_h));
                const int track_h = std::max(1, vp_h - thumb_h);
                const int thumb_y = viewport_top + (scroll_y * track_h) / max_scroll;
                RECT rc_thumb{kW - 8, thumb_y, kW - 4, thumb_y + thumb_h};
                fill_round_rect(g, rc_thumb, 2.0f, gdip(kBorderStrong, 180));
            }

            // Fixed Footer
            g.DrawLine(&card_div, kMarginX, footer_div_y, kW - kMarginX, footer_div_y);
            draw_text(g, fc, version_text, rc_footer_ver, 11.0f, false, gdip(kTextSubtle));
            draw_primary_button(g, fc, rc_btn_close, I18n::w("close"), 8.0f,
                                hover_id == 4, pressed_id == 4 && hover_id == 4, 12.5f);
        }

        BitBlt(hdc, 0, 0, kW, kH, mem, 0, 0, SRCCOPY);
        EndPaint(hwnd, &ps);
    }
};

}  // namespace

bool show_settings_dialog(HWND parent,
                          const std::filesystem::path& base_dir,
                          AppConfig& cfg,
                          std::function<void()> on_changed,
                          std::function<void()> on_check_updates) {
    SettingsDialogState state(base_dir, cfg, std::move(on_changed), std::move(on_check_updates));
    if (!state.show_modal(parent, L"MercyKPS_SettingsDialog",
                          SettingsDialogState::kW, SettingsDialogState::kH)) {
        return false;
    }
    return state.changed;
}

}  // namespace mercy
