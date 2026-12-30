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
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mercy {
namespace {

using namespace mercy::theme;
using namespace mercy::ui;

std::wstring sanitize_profile_stem(std::wstring raw) {
    auto is_invalid = [](wchar_t ch) {
        if (ch < 0x20) return true;
        switch (ch) {
            case L'<':
            case L'>':
            case L':':
            case L'"':
            case L'/':
            case L'\\':
            case L'|':
            case L'?':
            case L'*':
                return true;
            default:
                return false;
        }
    };
    raw.erase(std::remove_if(raw.begin(), raw.end(), is_invalid), raw.end());

    while (!raw.empty() && (std::iswspace(raw.front()) || raw.front() == L'.')) {
        raw.erase(raw.begin());
    }
    while (!raw.empty() && (std::iswspace(raw.back()) || raw.back() == L'.')) {
        raw.pop_back();
    }

    if (raw.size() >= 5) {
        std::wstring tail = raw.substr(raw.size() - 5);
        std::transform(tail.begin(), tail.end(), tail.begin(),
                       [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        if (tail == L".json") {
            raw.resize(raw.size() - 5);
            while (!raw.empty() && (std::iswspace(raw.back()) || raw.back() == L'.')) {
                raw.pop_back();
            }
        }
    }
    return raw;
}

// ============================================================================
// 3. Profile Dialog (Resizable, Context Menu, Confirm Delete, Rename, Toasts)
// ============================================================================

struct ProfileEntry {
    std::wstring filename;
    std::wstring stem;
    std::wstring active_label;
    std::filesystem::path full_path;
};

std::vector<ProfileEntry> scan_profiles(const std::filesystem::path& base_dir) {
    std::vector<ProfileEntry> out;
    const auto settings_dir = base_dir / L"settings";
    std::error_code ec;
    std::filesystem::create_directories(settings_dir, ec);
    for (const auto& entry : std::filesystem::directory_iterator(settings_dir, ec)) {
        if (!entry.is_regular_file()) continue;
        if (entry.path().extension() == L".json") {
            ProfileEntry p;
            p.filename = entry.path().filename().wstring();
            p.stem = entry.path().stem().wstring();
            p.active_label = L"\x25CF  " + p.stem;
            p.full_path = entry.path();
            out.push_back(std::move(p));
        }
    }
    std::sort(out.begin(), out.end(), [](const ProfileEntry& a, const ProfileEntry& b) {
        return a.filename < b.filename;
    });
    return out;
}

std::wstring create_new_profile_file(const std::filesystem::path& base_dir) {
    const auto settings_dir = base_dir / L"settings";
    std::error_code ec;
    std::filesystem::create_directories(settings_dir, ec);
    int idx = 1;
    std::filesystem::path target;
    while (true) {
        target = settings_dir / (L"profile_" + std::to_wstring(idx) + L".json");
        if (!std::filesystem::exists(target)) break;
        ++idx;
    }
    std::ofstream ofs(target, std::ios::binary | std::ios::trunc);
    if (ofs) {
        ofs << "{\n"
            << "  \"version\": 2,\n"
            << "  \"keys\": [\n"
            << "    {\"id\": \"key_001\", \"key_type\": \"normal\", \"key_code\": \"z\", \"display_name\": \"Z\", \"x\": 0, \"y\": 6, \"display_width\": 60, \"display_height\": 60, \"show_counter\": true},\n"
            << "    {\"id\": \"key_002\", \"key_type\": \"normal\", \"key_code\": \"x\", \"display_name\": \"X\", \"x\": 2, \"y\": 6, \"display_width\": 60, \"display_height\": 60, \"show_counter\": true},\n"
            << "    {\"id\": \"key_003\", \"key_type\": \"normal\", \"key_code\": \"c\", \"display_name\": \"C\", \"x\": 4, \"y\": 6, \"display_width\": 60, \"display_height\": 60, \"show_counter\": true},\n"
            << "    {\"id\": \"key_004\", \"key_type\": \"normal\", \"key_code\": \"v\", \"display_name\": \"V\", \"x\": 6, \"y\": 6, \"display_width\": 60, \"display_height\": 60, \"show_counter\": true},\n"
            << "    {\"id\": \"key_005\", \"key_type\": \"kps\", \"key_code\": \"\", \"display_name\": \"KPS\", \"x\": 8, \"y\": 6, \"display_width\": 60, \"display_height\": 60}\n"
            << "  ]\n"
            << "}\n";
    }
    return target.filename().wstring();
}

struct ProfileDialogState final : public FramelessDialogBase {
    static constexpr int kDefaultW = 420;
    static constexpr int kDefaultH = 520;
    static constexpr int kMinW = 320;
    static constexpr int kMinH = 400;
    static constexpr int kResizeBorder = 8;
    static constexpr int kMarginX = 20;
    static constexpr int kMarginTop = 16;
    static constexpr int kMarginBottom = 18;
    static constexpr int kHeaderDragH = 52;
    static constexpr int kListPad = 6;
    static constexpr int kItemH = 40;
    static constexpr int kItemGap = 5;
    static constexpr int kRowStride = kItemH + kItemGap;

    enum CtxCmd : UINT {
        kCtxApply = 1,
        kCtxRename = 2,
        kCtxExport = 3,
        kCtxDelete = 4,
        kCtxNew = 5,
        kCtxImport = 6,
    };

    const std::filesystem::path& base_dir;
    AppConfig& cfg;

    int cur_w = kDefaultW;
    int cur_h = kDefaultH;
    std::vector<ProfileEntry> profiles;
    std::wstring active_filename_;
    int selected_idx = 0;
    int scroll_y = 0;
    // hover_id: 0=close, 1=apply, 2=new, 3=import, 4=export, 5=delete, 6=close_btn, 1000+i=row i
    bool changed = false;

    RECT rc_title{};
    RECT rc_close{};
    RECT rc_list{};
    RECT rc_btn_new{};
    RECT rc_btn_apply{};
    RECT rc_btn_delete{};
    int footer_div_y = 0;
    RECT rc_btn_import{};
    RECT rc_btn_export{};
    RECT rc_btn_close{};

    ProfileDialogState(const std::filesystem::path& bd, AppConfig& c)
        : base_dir(bd), cfg(c) {
        cur_w = std::max(kMinW, cfg.control_window.profile_w > 0 ? cfg.control_window.profile_w : kDefaultW);
        cur_h = std::max(kMinH, cfg.control_window.profile_h > 0 ? cfg.control_window.profile_h : kDefaultH);
        recompute_layout();
        update_active_filename();
        refresh_profiles(active_filename_);
    }

    void recompute_layout() {
        rc_close = {cur_w - kMarginX - 28, kMarginTop, cur_w - kMarginX, kMarginTop + 28};
        rc_title = {kMarginX, kMarginTop, static_cast<int>(rc_close.left) - 10, kMarginTop + 28};

        const int footer_h = 34;
        const int footer_y = cur_h - kMarginBottom - footer_h;
        footer_div_y = footer_y - 12;

        const int toolbar_h = 34;
        const int toolbar_y = footer_div_y - 12 - toolbar_h;

        rc_list = {kMarginX, kMarginTop + 28 + 14, cur_w - kMarginX, toolbar_y - 12};

        // Action toolbar: New / Apply / Delete
        const int content_w = std::max(1, cur_w - kMarginX * 2);
        const int gap = 8;
        const int bw3 = std::max(40, (content_w - gap * 2) / 3);
        rc_btn_new = {kMarginX, toolbar_y, kMarginX + bw3, toolbar_y + toolbar_h};
        rc_btn_apply = {static_cast<int>(rc_btn_new.right) + gap, toolbar_y,
                        static_cast<int>(rc_btn_new.right) + gap + bw3, toolbar_y + toolbar_h};
        rc_btn_delete = {static_cast<int>(rc_btn_apply.right) + gap, toolbar_y,
                         cur_w - kMarginX, toolbar_y + toolbar_h};

        // Single-row footer: Import + Export on left, primary white Close on right
        const int close_w = std::min(90, std::max(64, content_w / 3));
        const int io_w = std::min(88, std::max(56, (content_w - close_w - gap * 2) / 2));
        rc_btn_import = {kMarginX, footer_y, kMarginX + io_w, footer_y + footer_h};
        rc_btn_export = {static_cast<int>(rc_btn_import.right) + gap, footer_y,
                         static_cast<int>(rc_btn_import.right) + gap + io_w, footer_y + footer_h};
        rc_btn_close = {cur_w - kMarginX - close_w, footer_y, cur_w - kMarginX, footer_y + footer_h};
    }

    bool handle_message(HWND hwnd, UINT msg, WPARAM, LPARAM lParam, LRESULT& out) override {
        switch (msg) {
            case WM_GETMINMAXINFO: {
                auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
                mmi->ptMinTrackSize.x = kMinW;
                mmi->ptMinTrackSize.y = kMinH;
                out = 0;
                return true;
            }
            case WM_NCHITTEST: {
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(hwnd, &pt);
                const bool left = static_cast<int>(pt.x) < kResizeBorder;
                const bool right = static_cast<int>(pt.x) >= cur_w - kResizeBorder;
                const bool top = static_cast<int>(pt.y) < kResizeBorder;
                const bool bottom = static_cast<int>(pt.y) >= cur_h - kResizeBorder;
                if (top && left) { out = HTTOPLEFT; return true; }
                if (top && right) { out = HTTOPRIGHT; return true; }
                if (bottom && left) { out = HTBOTTOMLEFT; return true; }
                if (bottom && right) { out = HTBOTTOMRIGHT; return true; }
                if (left) { out = HTLEFT; return true; }
                if (right) { out = HTRIGHT; return true; }
                if (top) { out = HTTOP; return true; }
                if (bottom) { out = HTBOTTOM; return true; }
                out = HTCLIENT;
                return true;
            }
            case WM_SIZE: {
                const int nw = static_cast<int>(LOWORD(lParam));
                const int nh = static_cast<int>(HIWORD(lParam));
                if (nw > 0 && nh > 0) {
                    cur_w = nw;
                    cur_h = nh;
                    recompute_layout();
                    clamp_scroll();
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                out = 0;
                return true;
            }
            case WM_EXITSIZEMOVE: {
                RECT wr{};
                if (GetWindowRect(hwnd, &wr)) {
                    cfg.control_window.profile_x = static_cast<int>(wr.left);
                    cfg.control_window.profile_y = static_cast<int>(wr.top);
                    cfg.control_window.profile_w = static_cast<int>(wr.right - wr.left);
                    cfg.control_window.profile_h = static_cast<int>(wr.bottom - wr.top);
                    save_app_config_state(base_dir, cfg);
                }
                out = 0;
                return true;
            }
            case WM_RBUTTONUP: {
                const int x = GET_X_LPARAM(lParam);
                const int y = GET_Y_LPARAM(lParam);
                show_context_menu(hwnd, x, y);
                out = 0;
                return true;
            }
            default:
                break;
        }
        return false;
    }

    int header_drag_height() const override { return kHeaderDragH; }

    bool on_key_down(HWND hwnd, UINT msg, WPARAM wParam, LPARAM) override {
        if (msg != WM_KEYDOWN) return false;
        if (wParam == VK_ESCAPE) {
            done = true;
            return true;
        }
        if (wParam == VK_RETURN) {
            apply_selected();
            return true;
        }
        if (wParam == VK_DELETE || wParam == VK_BACK) {
            delete_selected(hwnd);
            return true;
        }
        if (wParam == VK_F2) {
            rename_selected(hwnd);
            return true;
        }
        return false;
    }

    void on_mouse_wheel(HWND hwnd, int delta) override {
        scroll_y -= (delta / WHEEL_DELTA) * kRowStride;
        clamp_scroll();
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void on_double_click(HWND, int id) override {
        if (id >= 1000) {
            selected_idx = id - 1000;
            apply_selected();
        }
    }

    bool on_press(HWND, int id) override {
        if (id >= 1000) {
            selected_idx = id - 1000;
            return true;
        }
        return false;
    }

    void create_new_profile(HWND hwnd) {
        std::wstring created = create_new_profile_file(base_dir);
        refresh_profiles(created);
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void import_profile(HWND hwnd) {
        wchar_t file_buf[MAX_PATH] = {};
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd;
        ofn.lpstrFilter = L"JSON Files (*.json)\0*.json\0All Files (*.*)\0*.*\0";
        ofn.lpstrFile = file_buf;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (!GetOpenFileNameW(&ofn)) return;

        std::filesystem::path src(file_buf);
        if (!validate_profile_json_file(src)) {
            show_toast(hwnd, I18n::w("import_invalid"));
            return;
        }

        const auto settings_dir = base_dir / L"settings";
        std::error_code ec;
        std::filesystem::create_directories(settings_dir, ec);
        std::filesystem::path dst = settings_dir / src.filename();
        int suffix = 1;
        while (std::filesystem::exists(dst, ec)) {
            dst = settings_dir / (src.stem().wstring() + L"_" + std::to_wstring(suffix++) + L".json");
        }
        if (std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec) && !ec) {
            refresh_profiles(dst.filename().wstring());
            InvalidateRect(hwnd, nullptr, FALSE);
            show_toast(hwnd, I18n::w("import_success"));
        } else {
            show_toast(hwnd, I18n::w("import_invalid"));
        }
    }

    void export_selected(HWND hwnd) {
        if (selected_idx < 0 || static_cast<size_t>(selected_idx) >= profiles.size()) return;
        const auto& src = profiles[static_cast<size_t>(selected_idx)];
        wchar_t file_buf[MAX_PATH] = {};
        wcsncpy_s(file_buf, src.filename.c_str(), _TRUNCATE);
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd;
        ofn.lpstrFilter = L"JSON Files (*.json)\0*.json\0All Files (*.*)\0*.*\0";
        ofn.lpstrDefExt = L"json";
        ofn.lpstrFile = file_buf;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
        if (GetSaveFileNameW(&ofn)) {
            std::error_code ec;
            if (std::filesystem::copy_file(src.full_path, std::filesystem::path(file_buf),
                                           std::filesystem::copy_options::overwrite_existing, ec) && !ec) {
                show_toast(hwnd, I18n::w("export_success"));
            }
        }
    }

    void rename_selected(HWND hwnd) {
        if (selected_idx < 0 || static_cast<size_t>(selected_idx) >= profiles.size()) return;
        const auto target = profiles[static_cast<size_t>(selected_idx)];
        auto input = show_text_input_dialog(hwnd, I18n::w("rename_profile"), target.stem);
        if (!input.has_value()) return;

        const std::wstring stem = sanitize_profile_stem(*input);
        if (stem.empty()) return;

        const std::wstring new_filename = stem + L".json";
        if (new_filename == target.filename) return;

        const auto new_path = (base_dir / L"settings") / new_filename;
        std::error_code ec;
        if (std::filesystem::exists(new_path, ec)) {
            std::error_code eq_ec;
            if (!std::filesystem::equivalent(target.full_path, new_path, eq_ec)) {
                return;
            }
        }

        const bool was_active = (target.filename == active_filename_);
        std::filesystem::rename(target.full_path, new_path, ec);
        if (ec) return;

        if (was_active) {
            cfg.last_profile = "settings/" + I18n::wide_to_utf8(new_filename);
            save_app_config_state(base_dir, cfg);
            update_active_filename();
            changed = true;
        }
        refresh_profiles(new_filename);
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void delete_selected(HWND hwnd) {
        if (selected_idx < 0 || static_cast<size_t>(selected_idx) >= profiles.size()) return;
        if (profiles.size() <= 1) {
            show_toast(hwnd, I18n::w("cannot_delete_last"));
            return;
        }
        if (!show_confirm_dialog(hwnd, I18n::w("confirm_delete_title"),
                                 I18n::w("confirm_delete_msg"), true)) {
            return;
        }
        const auto target = profiles[static_cast<size_t>(selected_idx)];
        const bool was_active = (target.filename == active_filename_);
        std::error_code ec;
        std::filesystem::remove(target.full_path, ec);
        refresh_profiles();
        if (was_active && !profiles.empty()) {
            cfg.last_profile = "settings/" + I18n::wide_to_utf8(profiles[0].filename);
            save_app_config_state(base_dir, cfg);
            cfg = load_app_config(base_dir);
            update_active_filename();
            changed = true;
        }
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void show_context_menu(HWND hwnd, int x, int y) {
        const int id = hit_test(x, y);
        HMENU menu = CreatePopupMenu();
        if (!menu) return;

        if (id >= 1000 && static_cast<size_t>(id - 1000) < profiles.size()) {
            selected_idx = id - 1000;
            InvalidateRect(hwnd, nullptr, FALSE);
            AppendMenuW(menu, MF_STRING, kCtxApply, I18n::w("apply").c_str());
            AppendMenuW(menu, MF_STRING, kCtxRename, I18n::w("rename").c_str());
            AppendMenuW(menu, MF_STRING, kCtxExport, I18n::w("export_profile").c_str());
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, kCtxDelete, I18n::w("delete").c_str());
        } else if (pt_in_rect(x, y, rc_list)) {
            AppendMenuW(menu, MF_STRING, kCtxNew, I18n::w("create_new").c_str());
            AppendMenuW(menu, MF_STRING, kCtxImport, I18n::w("import_profile").c_str());
        } else {
            DestroyMenu(menu);
            return;
        }

        POINT scr{x, y};
        ClientToScreen(hwnd, &scr);
        const UINT cmd = static_cast<UINT>(TrackPopupMenu(
            menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
            scr.x, scr.y, 0, hwnd, nullptr));
        DestroyMenu(menu);

        switch (cmd) {
            case kCtxApply: apply_selected(); break;
            case kCtxRename: rename_selected(hwnd); break;
            case kCtxExport: export_selected(hwnd); break;
            case kCtxDelete: delete_selected(hwnd); break;
            case kCtxNew: create_new_profile(hwnd); break;
            case kCtxImport: import_profile(hwnd); break;
            default: break;
        }
    }

    void on_click(HWND hwnd, int id) override {
        if (id == 0 || id == 6) {
            done = true;
        } else if (id == 1) {
            apply_selected();
        } else if (id == 2) {
            create_new_profile(hwnd);
        } else if (id == 3) {
            import_profile(hwnd);
        } else if (id == 4) {
            export_selected(hwnd);
        } else if (id == 5) {
            delete_selected(hwnd);
        }
    }

    void update_active_filename() {
        active_filename_ = std::filesystem::path(I18n::utf8_to_wide(cfg.last_profile)).filename().wstring();
    }

    void refresh_profiles(const std::wstring& select_name = L"") {
        profiles = scan_profiles(base_dir);
        selected_idx = 0;
        if (!select_name.empty()) {
            for (size_t i = 0; i < profiles.size(); ++i) {
                if (profiles[i].filename == select_name) {
                    selected_idx = static_cast<int>(i);
                    break;
                }
            }
        }
        clamp_scroll();
    }

    void clamp_scroll() {
        const int count = static_cast<int>(profiles.size());
        const int items_h = (count > 0) ? (count * kItemH + (count - 1) * kItemGap) : 0;
        const int content_h = items_h + kListPad * 2;
        const int view_h = static_cast<int>(rc_list.bottom - rc_list.top);
        const int max_scroll = std::max(0, content_h - view_h);
        scroll_y = std::clamp(scroll_y, 0, max_scroll);
    }

    void apply_selected() {
        if (selected_idx < 0 || static_cast<size_t>(selected_idx) >= profiles.size()) return;
        save_profile_counters(base_dir, cfg);
        const auto& p = profiles[static_cast<size_t>(selected_idx)];
        cfg.last_profile = "settings/" + I18n::wide_to_utf8(p.filename);
        save_app_config_state(base_dir, cfg);
        cfg = load_app_config(base_dir);
        update_active_filename();
        changed = true;
        done = true;
    }

    int hit_test(int x, int y) const override {
        if (pt_in_rect(x, y, rc_close)) return 0;
        if (pt_in_rect(x, y, rc_btn_apply)) return 1;
        if (pt_in_rect(x, y, rc_btn_new)) return 2;
        if (pt_in_rect(x, y, rc_btn_import)) return 3;
        if (pt_in_rect(x, y, rc_btn_export)) return 4;
        if (pt_in_rect(x, y, rc_btn_delete)) return 5;
        if (pt_in_rect(x, y, rc_btn_close)) return 6;
        if (pt_in_rect(x, y, rc_list)) {
            int rel_y = (y - static_cast<int>(rc_list.top) - kListPad) + scroll_y;
            if (rel_y >= 0) {
                int idx = rel_y / kRowStride;
                int offset = rel_y % kRowStride;
                if (offset < kItemH && idx >= 0 && static_cast<size_t>(idx) < profiles.size()) {
                    return 1000 + idx;
                }
            }
        }
        return -1;
    }

    void paint(HWND hwnd) override {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        HDC mem = ensure_backbuffer(hdc, cur_w, cur_h);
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
            g.FillRectangle(&bg, 0, 0, cur_w, cur_h);

            // Header (no divider line)
            draw_text(g, fc, I18n::w("profiles"), rc_title, 15.0f, true, gdip(kTextPrimary));
            draw_close_button(g, rc_close, hover_id == 0, close_pressed);

            // List container (#09090B bg, 1px #1E1E22 border, 10px radius, 6px padding)
            fill_round_rect(g, rc_list, 10.0f, gdip(kBgBase));
            stroke_round_rect(g, rc_list, 10.0f, gdip(kBorderSubtle));

            g.SetClip(Gdiplus::Rect(static_cast<int>(rc_list.left) + 2,
                                    static_cast<int>(rc_list.top) + 2,
                                    static_cast<int>(rc_list.right - rc_list.left) - 4,
                                    static_cast<int>(rc_list.bottom - rc_list.top) - 4));
            for (size_t i = 0; i < profiles.size(); ++i) {
                int ry = static_cast<int>(rc_list.top) + kListPad + static_cast<int>(i) * kRowStride - scroll_y;
                if (ry + kItemH < static_cast<int>(rc_list.top) || ry > static_cast<int>(rc_list.bottom)) continue;

                RECT row_rc{static_cast<int>(rc_list.left) + kListPad, ry,
                            static_cast<int>(rc_list.right) - kListPad, ry + kItemH};
                const bool is_sel = (static_cast<int>(i) == selected_idx);
                const bool is_hov = (hover_id == 1000 + static_cast<int>(i));
                const bool is_active = (profiles[i].filename == active_filename_);

                COLORREF item_bg = kBgSurface;
                COLORREF item_bd = kBorderSubtle;
                COLORREF item_fg = kTextMuted;
                if (is_sel) {
                    item_bg = kBgHover;
                    item_bd = kBorderFocus;
                    item_fg = kTextPrimary;
                } else if (is_hov) {
                    item_bg = kBgControl;
                    item_bd = kBorderStrong;
                    item_fg = kTextPrimary;
                }
                fill_round_rect(g, row_rc, 8.0f, gdip(item_bg));
                stroke_round_rect(g, row_rc, 8.0f, gdip(item_bd));

                RECT txt_rc{static_cast<int>(row_rc.left) + 12, row_rc.top,
                            static_cast<int>(row_rc.right) - 12, row_rc.bottom};
                const std::wstring_view display = is_active ? std::wstring_view(profiles[i].active_label)
                                                            : std::wstring_view(profiles[i].stem);
                draw_text(g, fc, display, txt_rc, 13.0f, is_active, gdip(item_fg));
            }
            g.ResetClip();

            // Action toolbar: New / Apply / Delete (8.0f radius)
            const bool has_sel = (selected_idx >= 0 && static_cast<size_t>(selected_idx) < profiles.size());
            const bool can_del = has_sel && profiles.size() > 1;
            draw_secondary_button(g, fc, rc_btn_new, I18n::w("create_new"), 8.0f,
                                  hover_id == 2, pressed_id == 2 && hover_id == 2, false, 12.5f);
            draw_secondary_button(g, fc, rc_btn_apply, I18n::w("apply"), 8.0f,
                                  hover_id == 1, pressed_id == 1 && hover_id == 1, !has_sel, 12.5f);
            draw_danger_button(g, fc, rc_btn_delete, I18n::w("delete"), 8.0f,
                               hover_id == 5, pressed_id == 5 && hover_id == 5, !can_del, 12.5f);

            // Footer divider
            Gdiplus::Pen footer_div(gdip(kBorderCard), 1.0f);
            g.DrawLine(&footer_div, kMarginX, footer_div_y, cur_w - kMarginX, footer_div_y);

            // Single-row footer: Import + Export (6.0f radius) left, primary white Close (8.0f radius) right
            draw_secondary_button(g, fc, rc_btn_import, I18n::w("import_profile"), 6.0f,
                                  hover_id == 3, pressed_id == 3 && hover_id == 3, false, 12.0f);
            draw_secondary_button(g, fc, rc_btn_export, I18n::w("export_profile"), 6.0f,
                                  hover_id == 4, pressed_id == 4 && hover_id == 4, !has_sel, 12.0f);
            draw_primary_button(g, fc, rc_btn_close, I18n::w("close"), 8.0f,
                                hover_id == 6, pressed_id == 6 && hover_id == 6, 12.5f);
        }

        BitBlt(hdc, 0, 0, cur_w, cur_h, mem, 0, 0, SRCCOPY);
        EndPaint(hwnd, &ps);
    }
};

}  // namespace

bool show_profile_dialog(HWND parent,
                         const std::filesystem::path& base_dir,
                         AppConfig& cfg) {
    ProfileDialogState state(base_dir, cfg);
    int init_x = CW_USEDEFAULT;
    int init_y = CW_USEDEFAULT;
    if (cfg.control_window.profile_x != -1 && cfg.control_window.profile_y != -1) {
        POINT saved_pt{cfg.control_window.profile_x, cfg.control_window.profile_y};
        HMONITOR mon = MonitorFromPoint(saved_pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        if (GetMonitorInfoW(mon, &mi)) {
            const int work_w = static_cast<int>(mi.rcWork.right - mi.rcWork.left);
            const int work_h = static_cast<int>(mi.rcWork.bottom - mi.rcWork.top);
            if (state.cur_w > work_w) state.cur_w = std::max(ProfileDialogState::kMinW, work_w);
            if (state.cur_h > work_h) state.cur_h = std::max(ProfileDialogState::kMinH, work_h);
            state.recompute_layout();
            const int min_x = static_cast<int>(mi.rcWork.left);
            const int max_x = std::max(min_x, static_cast<int>(mi.rcWork.right) - state.cur_w);
            const int min_y = static_cast<int>(mi.rcWork.top);
            const int max_y = std::max(min_y, static_cast<int>(mi.rcWork.bottom) - state.cur_h);
            init_x = std::clamp(cfg.control_window.profile_x, min_x, max_x);
            init_y = std::clamp(cfg.control_window.profile_y, min_y, max_y);
        } else {
            init_x = cfg.control_window.profile_x;
            init_y = cfg.control_window.profile_y;
        }
    }
    if (!state.show_modal(parent, L"MercyKPS_ProfileDialog",
                          init_x, init_y, state.cur_w, state.cur_h, true)) {
        return false;
    }
    return state.changed;
}

}  // namespace mercy
