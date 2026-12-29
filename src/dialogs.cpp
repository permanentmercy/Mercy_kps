#include "dialogs.hpp"

#include "i18n.hpp"
#include "theme.hpp"

#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "advapi32.lib")

namespace mercy {
namespace {

using namespace mercy::theme;

struct GdipScope {
    ULONG_PTR token = 0;
    GdipScope() {
        Gdiplus::GdiplusStartupInput in;
        Gdiplus::GdiplusStartup(&token, &in, nullptr);
    }
    ~GdipScope() {
        if (token) Gdiplus::GdiplusShutdown(token);
    }
};

constexpr const wchar_t* kUiFontName = L"Segoe UI";

bool pt_in_rect(int x, int y, const RECT& r) {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

Gdiplus::RectF to_rectf(const RECT& r) {
    return Gdiplus::RectF(
        static_cast<Gdiplus::REAL>(r.left),
        static_cast<Gdiplus::REAL>(r.top),
        static_cast<Gdiplus::REAL>(r.right - r.left),
        static_cast<Gdiplus::REAL>(r.bottom - r.top));
}

void add_round_rect(Gdiplus::GraphicsPath& path, Gdiplus::RectF r, Gdiplus::REAL radius) {
    Gdiplus::REAL d = radius * 2.0f;
    if (d > r.Width) d = r.Width;
    if (d > r.Height) d = r.Height;
    if (d <= 0.5f) {
        path.AddRectangle(r);
        return;
    }
    path.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
    path.AddArc(r.X + r.Width - d, r.Y, d, d, 270.0f, 90.0f);
    path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.0f, 90.0f);
    path.AddArc(r.X, r.Y + r.Height - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void fill_round_rect(Gdiplus::Graphics& g, const RECT& rc, float radius, Gdiplus::Color fill) {
    Gdiplus::GraphicsPath path;
    add_round_rect(path, to_rectf(rc), radius);
    Gdiplus::SolidBrush brush(fill);
    g.FillPath(&brush, &path);
}

void stroke_round_rect(Gdiplus::Graphics& g, const RECT& rc, float radius, Gdiplus::Color stroke, float width = 1.0f) {
    Gdiplus::GraphicsPath path;
    Gdiplus::RectF rf = to_rectf(rc);
    rf.X += 0.5f;
    rf.Y += 0.5f;
    rf.Width = std::max(0.0f, rf.Width - 1.0f);
    rf.Height = std::max(0.0f, rf.Height - 1.0f);
    add_round_rect(path, rf, radius);
    Gdiplus::Pen pen(stroke, width);
    g.DrawPath(&pen, &path);
}

void draw_text(Gdiplus::Graphics& g,
               const std::wstring& text,
               const RECT& rc,
               float size_px,
               bool bold,
               Gdiplus::Color color,
               Gdiplus::StringAlignment h_align = Gdiplus::StringAlignmentNear,
               Gdiplus::StringAlignment v_align = Gdiplus::StringAlignmentCenter) {
    Gdiplus::FontFamily family(kUiFontName);
    Gdiplus::Font font(&family, size_px, bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush brush(color);
    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(h_align);
    fmt.SetLineAlignment(v_align);
    fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    Gdiplus::RectF rf = to_rectf(rc);
    g.DrawString(text.c_str(), -1, &font, rf, &fmt, &brush);
}

void draw_close_button(Gdiplus::Graphics& g, const RECT& rc, bool hovered, bool pressed) {
    if (pressed) {
        fill_round_rect(g, rc, 6.0f, gdip(kClosePressed));
    } else if (hovered) {
        fill_round_rect(g, rc, 6.0f, gdip(kCloseHover));
    }
    const float cx = (rc.left + rc.right) * 0.5f;
    const float cy = (rc.top + rc.bottom) * 0.5f;
    const float half = 4.5f;
    Gdiplus::Pen pen(gdip((hovered || pressed) ? kTextPrimary : kTextMuted), 1.5f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    g.DrawLine(&pen, cx - half, cy - half, cx + half, cy + half);
    g.DrawLine(&pen, cx + half, cy - half, cx - half, cy + half);
}

void draw_checkbox(Gdiplus::Graphics& g, const RECT& box, bool checked, bool hovered) {
    if (checked) {
        fill_round_rect(g, box, 4.0f, gdip(kAccent));
        Gdiplus::Pen pen(gdip(kAccentFg), 2.0f);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        const float x = static_cast<float>(box.left);
        const float y = static_cast<float>(box.top);
        const float w = static_cast<float>(box.right - box.left);
        const float h = static_cast<float>(box.bottom - box.top);
        Gdiplus::PointF pts[3] = {
            {x + w * 0.22f, y + h * 0.52f},
            {x + w * 0.43f, y + h * 0.73f},
            {x + w * 0.78f, y + h * 0.28f},
        };
        g.DrawLines(&pen, pts, 3);
    } else {
        fill_round_rect(g, box, 4.0f, gdip(hovered ? kBgHover : kBgControl));
        stroke_round_rect(g, box, 4.0f, gdip(hovered ? kBorderHover : kBorderStrong));
    }
}

POINT center_on_parent(HWND parent, int w, int h) {
    RECT ref{};
    if (parent && IsWindow(parent)) {
        GetWindowRect(parent, &ref);
    } else {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &ref, 0);
    }
    int x = ref.left + ((ref.right - ref.left) - w) / 2;
    int y = ref.top + ((ref.bottom - ref.top) - h) / 2;

    HMONITOR mon = MonitorFromPoint({x + w / 2, y + h / 2}, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(mon, &mi)) {
        x = std::clamp(x, static_cast<int>(mi.rcWork.left), static_cast<int>(mi.rcWork.right) - w);
        y = std::clamp(y, static_cast<int>(mi.rcWork.top), static_cast<int>(mi.rcWork.bottom) - h);
    }
    return {x, y};
}

void run_modal_loop(HWND hwnd, HWND parent, bool& done) {
    if (parent && IsWindow(parent)) {
        EnableWindow(parent, FALSE);
    }
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);

    MSG msg{};
    bool repost_quit = false;
    WPARAM quit_code = 0;
    while (!done && IsWindow(hwnd)) {
        BOOL ret = GetMessageW(&msg, nullptr, 0, 0);
        if (ret == 0) {
            repost_quit = true;
            quit_code = msg.wParam;
            break;
        }
        if (ret < 0) break;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (parent && IsWindow(parent)) {
        EnableWindow(parent, TRUE);
        SetForegroundWindow(parent);
    }
    if (IsWindow(hwnd)) {
        DestroyWindow(hwnd);
    }
    if (repost_quit) {
        PostQuitMessage(static_cast<int>(quit_code));
    }
}

std::pair<std::string, std::string> vk_to_code_and_label(WPARAM wParam, LPARAM lParam) {
    UINT vk = static_cast<UINT>(wParam);
    const UINT scancode = (static_cast<UINT>(lParam) >> 16) & 0xFF;
    const bool extended = ((lParam & (1LL << 24)) != 0);

    if (vk == VK_SHIFT) {
        UINT mapped = MapVirtualKeyW(scancode, MAPVK_VSC_TO_VK_EX);
        if (mapped == VK_RSHIFT) return {"shift_r", "RShift"};
        return {"shift_l", "LShift"};
    }
    if (vk == VK_CONTROL) {
        return extended ? std::make_pair("ctrl_r", "RCtrl") : std::make_pair("ctrl_l", "LCtrl");
    }
    if (vk == VK_MENU) {
        return extended ? std::make_pair("alt_r", "RAlt") : std::make_pair("alt_l", "LAlt");
    }

    if (vk >= 'A' && vk <= 'Z') {
        char upper = static_cast<char>(vk);
        char lower = static_cast<char>(vk - 'A' + 'a');
        return {std::string(1, lower), std::string(1, upper)};
    }
    if (vk >= '0' && vk <= '9') {
        std::string s(1, static_cast<char>(vk));
        return {s, s};
    }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
        int n = static_cast<int>(vk - VK_NUMPAD0);
        return {"num_" + std::to_string(n), "N" + std::to_string(n)};
    }
    if (vk >= VK_F1 && vk <= VK_F12) {
        int n = static_cast<int>(vk - VK_F1 + 1);
        return {"f" + std::to_string(n), "F" + std::to_string(n)};
    }

    switch (vk) {
        case VK_SPACE: return {"space", "SPACE"};
        case VK_RETURN: return {"enter", "ENTER"};
        case VK_BACK: return {"backspace", "BKSP"};
        case VK_TAB: return {"tab", "TAB"};
        case VK_CAPITAL: return {"caps_lock", "CAPS"};
        case VK_LSHIFT: return {"shift_l", "LShift"};
        case VK_RSHIFT: return {"shift_r", "RShift"};
        case VK_LCONTROL: return {"ctrl_l", "LCtrl"};
        case VK_RCONTROL: return {"ctrl_r", "RCtrl"};
        case VK_LMENU: return {"alt_l", "LAlt"};
        case VK_RMENU: return {"alt_r", "RAlt"};
        case VK_UP: return {"up", "UP"};
        case VK_DOWN: return {"down", "DOWN"};
        case VK_LEFT: return {"left", "LEFT"};
        case VK_RIGHT: return {"right", "RIGHT"};
        case VK_PRIOR: return {"page_up", "PGUP"};
        case VK_NEXT: return {"page_down", "PGDN"};
        case VK_INSERT: return {"insert", "INS"};
        case VK_DELETE: return {"delete", "DEL"};
        case VK_HOME: return {"home", "HOME"};
        case VK_END: return {"end", "END"};
        case VK_OEM_1: return {";", ";"};
        case VK_OEM_PLUS: return {"=", "="};
        case VK_OEM_COMMA: return {",", ","};
        case VK_OEM_MINUS: return {"-", "-"};
        case VK_OEM_PERIOD: return {".", "."};
        case VK_OEM_2: return {"/", "/"};
        case VK_OEM_3: return {"`", "`"};
        case VK_OEM_4: return {"[", "["};
        case VK_OEM_5: return {"\\", "\\"};
        case VK_OEM_6: return {"]", "]"};
        case VK_OEM_7: return {"'", "'"};
        default: break;
    }
    return {};
}

// ============================================================================
// 1. Add Key Dialog
// ============================================================================

struct AddKeyDialogState {
    static constexpr int kW = 460;
    static constexpr int kH = 428;
    static constexpr int kHeaderH = 40;

    AddKeyResult result;
    bool done = false;
    int hover_id = -1;  // 0=close, 10..15=special tiles, 20..24=mouse buttons
    int pressed_id = -1;
    bool close_pressed = false;
    bool tracking_mouse = false;

    struct Tile {
        const char* i18n_key;
        const char* key_type;
        const char* display_name;
        RECT rc{};
    };
    struct MouseBtn {
        const char* i18n_key;
        const char* key_code;
        const char* display_name;
        RECT rc{};
    };

    RECT rc_close{};
    RECT rc_prompt{};
    std::array<Tile, 6> tiles{{
        {"kps", "kps", "KPS", {}},
        {"total", "total_clicks", "TOTAL", {}},
        {"active", "active_keys_count", "ACT", {}},
        {"visualizer", "kps_visualizer", "VIZ", {}},
        {"max_kps", "max_kps", "MAX", {}},
        {"bpm", "bpm", "BPM", {}},
    }};
    std::array<MouseBtn, 5> mouse_btns{{
        {"mouse_left", "mouse_left", "LMB", {}},
        {"mouse_right", "mouse_right", "RMB", {}},
        {"mouse_middle", "mouse_middle", "MMB", {}},
        {"mouse_x1", "mouse_x1", "MB4", {}},
        {"mouse_x2", "mouse_x2", "MB5", {}},
    }};

    AddKeyDialogState() {
        rc_close = {kW - 38, 6, kW - 8, 34};
        rc_prompt = {18, kHeaderH + 12, kW - 18, kHeaderH + 106};

        const int tile_top = rc_prompt.bottom + 36;
        const int gap = 10;
        const int tile_w = (kW - 36 - gap * 2) / 3;
        const int tile_h = 54;
        for (int i = 0; i < 6; ++i) {
            int col = i % 3;
            int row = i / 3;
            int x = 18 + col * (tile_w + gap);
            int y = tile_top + row * (tile_h + gap);
            tiles[static_cast<size_t>(i)].rc = {x, y, x + tile_w, y + tile_h};
        }

        const int mouse_top = tile_top + 2 * tile_h + gap + 36;
        const int mgap = 8;
        const int mw = (kW - 36 - mgap * 4) / 5;
        const int mh = 44;
        for (int i = 0; i < 5; ++i) {
            int x = 18 + i * (mw + mgap);
            mouse_btns[static_cast<size_t>(i)].rc = {x, mouse_top, x + mw, mouse_top + mh};
        }
    }

    int hit_test(int x, int y) const {
        if (pt_in_rect(x, y, rc_close)) return 0;
        for (int i = 0; i < 6; ++i) {
            if (pt_in_rect(x, y, tiles[static_cast<size_t>(i)].rc)) return 10 + i;
        }
        for (int i = 0; i < 5; ++i) {
            if (pt_in_rect(x, y, mouse_btns[static_cast<size_t>(i)].rc)) return 20 + i;
        }
        return -1;
    }

    void paint(HWND hwnd) {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, kW, kH);
        HGDIOBJ old = SelectObject(mem, bmp);

        {
            Gdiplus::Graphics g(mem);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            // Background
            Gdiplus::SolidBrush bg(gdip(kBgSurface));
            g.FillRectangle(&bg, 0, 0, kW, kH);

            // Header divider
            Gdiplus::Pen div_pen(gdip(kBorderSubtle), 1.0f);
            g.DrawLine(&div_pen, 0, kHeaderH, kW, kHeaderH);

            // Header title & close
            RECT rc_title{18, 0, kW - 50, kHeaderH};
            draw_text(g, I18n::w("add_key"), rc_title, 13.5f, true, gdip(kTextPrimary));
            draw_close_button(g, rc_close, hover_id == 0, close_pressed);

            // Prompt card
            fill_round_rect(g, rc_prompt, 10.0f, gdip(kBgElevated));
            stroke_round_rect(g, rc_prompt, 10.0f, gdip(kBorderCard));
            RECT rc_p1{rc_prompt.left + 12, rc_prompt.top + 18, rc_prompt.right - 12, rc_prompt.top + 52};
            RECT rc_p2{rc_prompt.left + 12, rc_prompt.top + 54, rc_prompt.right - 12, rc_prompt.bottom - 12};
            draw_text(g, I18n::w("add_key_prompt"), rc_p1, 16.0f, true, gdip(kTextPrimary), Gdiplus::StringAlignmentCenter);
            draw_text(g, I18n::w("add_key_esc"), rc_p2, 12.0f, false, gdip(kTextMuted), Gdiplus::StringAlignmentCenter);

            // Special widgets label & 3x2 tiles
            RECT rc_sp_lbl{18, rc_prompt.bottom + 12, kW - 18, rc_prompt.bottom + 32};
            draw_text(g, I18n::w("add_special"), rc_sp_lbl, 12.0f, false, gdip(kTextMuted));

            for (int i = 0; i < 6; ++i) {
                const auto& t = tiles[static_cast<size_t>(i)];
                const bool hov = (hover_id == 10 + i);
                fill_round_rect(g, t.rc, 8.0f, gdip(hov ? kBgHover : kBgControl));
                stroke_round_rect(g, t.rc, 8.0f, gdip(hov ? kBorderHover : kBorderDefault));
                RECT r_top{t.rc.left + 6, t.rc.top + 8, t.rc.right - 6, t.rc.top + 30};
                RECT r_sub{t.rc.left + 6, t.rc.top + 30, t.rc.right - 6, t.rc.bottom - 6};
                draw_text(g, I18n::utf8_to_wide(t.display_name), r_top, 13.0f, true, gdip(kTextPrimary), Gdiplus::StringAlignmentCenter);
                draw_text(g, I18n::w(t.i18n_key), r_sub, 11.0f, false, gdip(kTextMuted), Gdiplus::StringAlignmentCenter);
            }

            // Mouse buttons label & 5-button row
            RECT rc_ms_lbl{18, tiles[3].rc.bottom + 12, kW - 18, tiles[3].rc.bottom + 32};
            draw_text(g, I18n::w("add_mouse"), rc_ms_lbl, 12.0f, false, gdip(kTextMuted));

            for (int i = 0; i < 5; ++i) {
                const auto& m = mouse_btns[static_cast<size_t>(i)];
                const bool hov = (hover_id == 20 + i);
                fill_round_rect(g, m.rc, 8.0f, gdip(hov ? kBgHover : kBgControl));
                stroke_round_rect(g, m.rc, 8.0f, gdip(hov ? kBorderHover : kBorderDefault));
                RECT r_top{m.rc.left + 4, m.rc.top + 5, m.rc.right - 4, m.rc.top + 23};
                RECT r_sub{m.rc.left + 4, m.rc.top + 23, m.rc.right - 4, m.rc.bottom - 4};
                draw_text(g, I18n::utf8_to_wide(m.display_name), r_top, 12.0f, true, gdip(kTextPrimary), Gdiplus::StringAlignmentCenter);
                draw_text(g, I18n::w(m.i18n_key), r_sub, 10.5f, false, gdip(kTextMuted), Gdiplus::StringAlignmentCenter);
            }

            // Outer border
            RECT rc_all{0, 0, kW, kH};
            stroke_round_rect(g, rc_all, 8.0f, gdip(kBorderCard));
        }

        BitBlt(hdc, 0, 0, kW, kH, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
    }
};

LRESULT CALLBACK add_key_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<AddKeyDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (!st) return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            st->paint(hwnd);
            return 0;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
            if (wParam == VK_ESCAPE) {
                st->result.accepted = false;
                st->done = true;
                return 0;
            }
            auto [code, label] = vk_to_code_and_label(wParam, lParam);
            if (!code.empty()) {
                st->result.accepted = true;
                st->result.key_type = "normal";
                st->result.key_code = std::move(code);
                st->result.display_name = std::move(label);
                st->done = true;
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!st->tracking_mouse) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                st->tracking_mouse = true;
            }
            int id = st->hit_test(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            if (id != st->hover_id) {
                st->hover_id = id;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            st->tracking_mouse = false;
            st->hover_id = -1;
            st->pressed_id = -1;
            st->close_pressed = false;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            int id = st->hit_test(x, y);
            st->pressed_id = id;
            if (id == 0) {
                st->close_pressed = true;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (id < 0 && y < AddKeyDialogState::kHeaderH) {
                ReleaseCapture();
                SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                return 0;
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            int id = st->hit_test(x, y);
            int prev_pressed = st->pressed_id;
            st->pressed_id = -1;
            st->close_pressed = false;
            if (id < 0 || id != prev_pressed) {
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (id == 0) {
                st->result.accepted = false;
                st->done = true;
            } else if (id >= 10 && id < 16) {
                const auto& t = st->tiles[static_cast<size_t>(id - 10)];
                st->result.accepted = true;
                st->result.key_type = t.key_type;
                st->result.key_code.clear();
                st->result.display_name = t.display_name;
                st->done = true;
            } else if (id >= 20 && id < 25) {
                const auto& m = st->mouse_btns[static_cast<size_t>(id - 20)];
                st->result.accepted = true;
                st->result.key_type = "normal";
                st->result.key_code = m.key_code;
                st->result.display_name = m.display_name;
                st->done = true;
            }
            return 0;
        }
        case WM_CLOSE:
            st->result.accepted = false;
            st->done = true;
            return 0;
        case WM_DESTROY:
            st->done = true;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ============================================================================
// 2. Settings Dialog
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

bool write_autostart_registry(bool enabled) {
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

struct SettingsDialogState {
    static constexpr int kW = 460;
    static constexpr int kHeaderH = 40;

    const std::filesystem::path& base_dir;
    AppConfig& cfg;
    std::function<void()> on_changed;

    std::vector<MonitorEntry> monitors;
    bool changed = false;
    bool done = false;
    int hover_id = -1;  // 0=close, 1=zh, 2=en, 3=autostart, 4=close_btn, 100+i=monitor i
    int pressed_id = -1;
    bool close_pressed = false;
    bool tracking_mouse = false;
    int height = 388;

    RECT rc_close{};
    RECT rc_card_lang{};
    RECT rc_btn_zh{};
    RECT rc_btn_en{};
    RECT rc_card_mon{};
    std::vector<RECT> rc_mon_btns;
    RECT rc_card_auto{};
    RECT rc_auto_row{};
    RECT rc_auto_box{};
    RECT rc_btn_close{};

    SettingsDialogState(const std::filesystem::path& bd, AppConfig& c, std::function<void()> cb)
        : base_dir(bd), cfg(c), on_changed(std::move(cb)) {
        monitors = enum_monitors();
        cfg.autostart_enabled = read_autostart_registry();
        layout();
    }

    void layout() {
        rc_close = {kW - 38, 6, kW - 8, 34};

        int y = kHeaderH + 14;
        // Card 1: Language
        rc_card_lang = {18, y, kW - 18, y + 84};
        int bw = (rc_card_lang.right - rc_card_lang.left - 34) / 2;
        rc_btn_zh = {rc_card_lang.left + 12, y + 40, rc_card_lang.left + 12 + bw, y + 72};
        rc_btn_en = {rc_btn_zh.right + 10, y + 40, rc_card_lang.right - 12, y + 72};
        y = rc_card_lang.bottom + 12;

        // Card 2: Monitor selection
        const int mon_count = std::max(1, static_cast<int>(monitors.size()));
        const int cols = std::min(2, mon_count);
        const int rows = (mon_count + cols - 1) / cols;
        const int card_mon_h = 46 + rows * 38 + (rows - 1) * 8 + 10;
        rc_card_mon = {18, y, kW - 18, y + card_mon_h};
        rc_mon_btns.clear();
        const int inner_w = rc_card_mon.right - rc_card_mon.left - 24;
        const int mbw = (inner_w - (cols - 1) * 8) / cols;
        for (int i = 0; i < static_cast<int>(monitors.size()); ++i) {
            int col = i % cols;
            int row = i / cols;
            int bx = rc_card_mon.left + 12 + col * (mbw + 8);
            int by = rc_card_mon.top + 40 + row * 46;
            rc_mon_btns.push_back({bx, by, bx + mbw, by + 38});
        }
        y = rc_card_mon.bottom + 12;

        // Card 3: Autostart
        rc_card_auto = {18, y, kW - 18, y + 54};
        rc_auto_row = {rc_card_auto.left + 12, y + 11, rc_card_auto.right - 12, y + 43};
        rc_auto_box = {rc_auto_row.left, y + 18, rc_auto_row.left + 18, y + 36};
        y = rc_card_auto.bottom + 16;

        // Bottom Close button
        rc_btn_close = {kW - 18 - 96, y, kW - 18, y + 34};
        height = rc_btn_close.bottom + 16;
    }

    int hit_test(int x, int y) const {
        if (pt_in_rect(x, y, rc_close)) return 0;
        if (pt_in_rect(x, y, rc_btn_zh)) return 1;
        if (pt_in_rect(x, y, rc_btn_en)) return 2;
        if (pt_in_rect(x, y, rc_auto_row)) return 3;
        if (pt_in_rect(x, y, rc_btn_close)) return 4;
        for (size_t i = 0; i < rc_mon_btns.size(); ++i) {
            if (pt_in_rect(x, y, rc_mon_btns[i])) return 100 + static_cast<int>(i);
        }
        return -1;
    }

    void paint(HWND hwnd) {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, kW, height);
        HGDIOBJ old = SelectObject(mem, bmp);

        {
            Gdiplus::Graphics g(mem);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            Gdiplus::SolidBrush bg(gdip(kBgSurface));
            g.FillRectangle(&bg, 0, 0, kW, height);

            Gdiplus::Pen div_pen(gdip(kBorderSubtle), 1.0f);
            g.DrawLine(&div_pen, 0, kHeaderH, kW, kHeaderH);

            RECT rc_title{18, 0, kW - 50, kHeaderH};
            draw_text(g, I18n::w("general_settings"), rc_title, 13.5f, true, gdip(kTextPrimary));
            draw_close_button(g, rc_close, hover_id == 0, close_pressed);

            // Card 1: Language
            fill_round_rect(g, rc_card_lang, 10.0f, gdip(kBgElevated));
            stroke_round_rect(g, rc_card_lang, 10.0f, gdip(kBorderCard));
            RECT r_l1{rc_card_lang.left + 12, rc_card_lang.top + 10, rc_card_lang.right - 12, rc_card_lang.top + 32};
            draw_text(g, I18n::w("language"), r_l1, 12.5f, true, gdip(kTextSecondary));

            const bool is_zh = I18n::is_zh();
            fill_round_rect(g, rc_btn_zh, 6.0f, gdip(is_zh ? kAccent : (hover_id == 1 ? kBgHover : kBgControl)));
            if (!is_zh) stroke_round_rect(g, rc_btn_zh, 6.0f, gdip(hover_id == 1 ? kBorderHover : kBorderDefault));
            draw_text(g, L"简体中文", rc_btn_zh, 12.5f, is_zh, gdip(is_zh ? kAccentFg : kTextSecondary), Gdiplus::StringAlignmentCenter);

            fill_round_rect(g, rc_btn_en, 6.0f, gdip(!is_zh ? kAccent : (hover_id == 2 ? kBgHover : kBgControl)));
            if (is_zh) stroke_round_rect(g, rc_btn_en, 6.0f, gdip(hover_id == 2 ? kBorderHover : kBorderDefault));
            draw_text(g, L"English", rc_btn_en, 12.5f, !is_zh, gdip(!is_zh ? kAccentFg : kTextSecondary), Gdiplus::StringAlignmentCenter);

            // Card 2: Monitor
            fill_round_rect(g, rc_card_mon, 10.0f, gdip(kBgElevated));
            stroke_round_rect(g, rc_card_mon, 10.0f, gdip(kBorderCard));
            RECT r_m1{rc_card_mon.left + 12, rc_card_mon.top + 10, rc_card_mon.right - 12, rc_card_mon.top + 32};
            draw_text(g, is_zh ? L"浮窗显示屏幕" : L"Overlay Monitor", r_m1, 12.5f, true, gdip(kTextSecondary));

            for (size_t i = 0; i < monitors.size() && i < rc_mon_btns.size(); ++i) {
                const auto& m = monitors[i];
                const RECT& r = rc_mon_btns[i];
                const bool active = (cfg.display.x >= m.rc_monitor.left && cfg.display.x < m.rc_monitor.right &&
                                     cfg.display.y >= m.rc_monitor.top && cfg.display.y < m.rc_monitor.bottom);
                const bool hov = (hover_id == 100 + static_cast<int>(i));
                fill_round_rect(g, r, 6.0f, gdip(active ? kAccent : (hov ? kBgHover : kBgControl)));
                if (!active) stroke_round_rect(g, r, 6.0f, gdip(hov ? kBorderHover : kBorderDefault));
                int mw = m.rc_monitor.right - m.rc_monitor.left;
                int mh = m.rc_monitor.bottom - m.rc_monitor.top;
                std::wstring label = (is_zh ? L"屏幕 " : L"Monitor ") + std::to_wstring(i + 1) +
                                     L" · " + std::to_wstring(mw) + L"×" + std::to_wstring(mh);
                draw_text(g, label, r, 11.5f, active, gdip(active ? kAccentFg : kTextSecondary), Gdiplus::StringAlignmentCenter);
            }

            // Card 3: Autostart
            fill_round_rect(g, rc_card_auto, 10.0f, gdip(kBgElevated));
            stroke_round_rect(g, rc_card_auto, 10.0f, gdip(kBorderCard));
            draw_checkbox(g, rc_auto_box, cfg.autostart_enabled, hover_id == 3);
            RECT r_auto_txt{rc_auto_box.right + 10, rc_auto_row.top, rc_auto_row.right, rc_auto_row.bottom};
            draw_text(g, I18n::w("autostart"), r_auto_txt, 13.0f, false, gdip(kTextPrimary));

            // Bottom Close Button
            fill_round_rect(g, rc_btn_close, 6.0f, gdip(hover_id == 4 ? kBgHover : kBgControl));
            stroke_round_rect(g, rc_btn_close, 6.0f, gdip(hover_id == 4 ? kBorderHover : kBorderDefault));
            draw_text(g, I18n::w("close"), rc_btn_close, 12.5f, false, gdip(kTextPrimary), Gdiplus::StringAlignmentCenter);

            RECT rc_all{0, 0, kW, height};
            stroke_round_rect(g, rc_all, 8.0f, gdip(kBorderCard));
        }

        BitBlt(hdc, 0, 0, kW, height, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
    }
};

LRESULT CALLBACK settings_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<SettingsDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (!st) return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            st->paint(hwnd);
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                st->done = true;
                return 0;
            }
            return 0;
        case WM_MOUSEMOVE: {
            if (!st->tracking_mouse) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                st->tracking_mouse = true;
            }
            int id = st->hit_test(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            if (id != st->hover_id) {
                st->hover_id = id;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            st->tracking_mouse = false;
            st->hover_id = -1;
            st->pressed_id = -1;
            st->close_pressed = false;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            int id = st->hit_test(x, y);
            st->pressed_id = id;
            if (id == 0) {
                st->close_pressed = true;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (id < 0 && y < SettingsDialogState::kHeaderH) {
                ReleaseCapture();
                SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                return 0;
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            int id = st->hit_test(x, y);
            int prev_pressed = st->pressed_id;
            st->pressed_id = -1;
            st->close_pressed = false;
            if (id < 0 || id != prev_pressed) {
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (id == 0 || id == 4) {
                st->done = true;
            } else if (id == 1 || id == 2) {
                std::string new_lang = (id == 1) ? "zh_CN" : "en_US";
                if (st->cfg.language != new_lang) {
                    st->cfg.language = new_lang;
                    I18n::set_language(new_lang);
                    save_app_config_state(st->base_dir, st->cfg);
                    st->changed = true;
                    if (st->on_changed) st->on_changed();
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            } else if (id == 3) {
                bool next = !st->cfg.autostart_enabled;
                if (write_autostart_registry(next)) {
                    st->cfg.autostart_enabled = next;
                    save_app_config_state(st->base_dir, st->cfg);
                    st->changed = true;
                    if (st->on_changed) st->on_changed();
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            } else if (id >= 100 && static_cast<size_t>(id - 100) < st->monitors.size()) {
                const auto& m = st->monitors[static_cast<size_t>(id - 100)];
                st->cfg.display.x = m.rc_work.left + 80;
                st->cfg.display.y = m.rc_work.top + 80;
                save_app_config_state(st->base_dir, st->cfg);
                st->changed = true;
                if (st->on_changed) st->on_changed();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_CLOSE:
            st->done = true;
            return 0;
        case WM_DESTROY:
            st->done = true;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ============================================================================
// 3. Profile Dialog
// ============================================================================

struct ProfileEntry {
    std::wstring filename;
    std::wstring stem;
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

struct ProfileDialogState {
    static constexpr int kW = 500;
    static constexpr int kH = 440;
    static constexpr int kHeaderH = 40;
    static constexpr int kRowH = 38;

    const std::filesystem::path& base_dir;
    AppConfig& cfg;

    std::vector<ProfileEntry> profiles;
    int selected_idx = 0;
    int scroll_y = 0;
    int hover_id = -1;  // 0=close, 1=apply, 2=new, 3=import, 4=export, 5=delete, 6=close_btn, 1000+i=row i
    int pressed_id = -1;
    bool close_pressed = false;
    bool tracking_mouse = false;
    bool changed = false;
    bool done = false;

    RECT rc_close{};
    RECT rc_list{};
    RECT rc_btn_apply{};
    RECT rc_btn_new{};
    RECT rc_btn_import{};
    RECT rc_btn_export{};
    RECT rc_btn_delete{};
    RECT rc_btn_close{};

    ProfileDialogState(const std::filesystem::path& bd, AppConfig& c)
        : base_dir(bd), cfg(c) {
        rc_close = {kW - 38, 6, kW - 8, 34};
        rc_list = {18, kHeaderH + 14, kW - 18, kH - 108};

        const int row1_y = rc_list.bottom + 14;
        const int row2_y = row1_y + 42;
        const int gap = 8;
        const int bw3 = (kW - 36 - gap * 2) / 3;

        rc_btn_apply = {18, row1_y, 18 + bw3, row1_y + 34};
        rc_btn_new = {rc_btn_apply.right + gap, row1_y, rc_btn_apply.right + gap + bw3, row1_y + 34};
        rc_btn_import = {rc_btn_new.right + gap, row1_y, kW - 18, row1_y + 34};

        rc_btn_export = {18, row2_y, 18 + bw3, row2_y + 34};
        rc_btn_delete = {rc_btn_export.right + gap, row2_y, rc_btn_export.right + gap + bw3, row2_y + 34};
        rc_btn_close = {rc_btn_delete.right + gap, row2_y, kW - 18, row2_y + 34};

        refresh_profiles(std::filesystem::path(I18n::utf8_to_wide(cfg.last_profile)).filename().wstring());
    }

    std::wstring active_filename() const {
        return std::filesystem::path(I18n::utf8_to_wide(cfg.last_profile)).filename().wstring();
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
        int content_h = static_cast<int>(profiles.size()) * kRowH + 8;
        int view_h = rc_list.bottom - rc_list.top;
        int max_scroll = std::max(0, content_h - view_h);
        scroll_y = std::clamp(scroll_y, 0, max_scroll);
    }

    void apply_selected() {
        if (selected_idx < 0 || static_cast<size_t>(selected_idx) >= profiles.size()) return;
        save_profile_counters(base_dir, cfg);
        const auto& p = profiles[static_cast<size_t>(selected_idx)];
        cfg.last_profile = "settings/" + I18n::wide_to_utf8(p.filename);
        save_app_config_state(base_dir, cfg);
        cfg = load_app_config(base_dir);
        changed = true;
        done = true;
    }

    int hit_test(int x, int y) const {
        if (pt_in_rect(x, y, rc_close)) return 0;
        if (pt_in_rect(x, y, rc_btn_apply)) return 1;
        if (pt_in_rect(x, y, rc_btn_new)) return 2;
        if (pt_in_rect(x, y, rc_btn_import)) return 3;
        if (pt_in_rect(x, y, rc_btn_export)) return 4;
        if (pt_in_rect(x, y, rc_btn_delete)) return 5;
        if (pt_in_rect(x, y, rc_btn_close)) return 6;
        if (pt_in_rect(x, y, rc_list)) {
            int rel_y = (y - rc_list.top - 4) + scroll_y;
            if (rel_y >= 0) {
                int idx = rel_y / kRowH;
                if (idx >= 0 && static_cast<size_t>(idx) < profiles.size()) {
                    return 1000 + idx;
                }
            }
        }
        return -1;
    }

    void draw_action_btn(Gdiplus::Graphics& g, const RECT& r, const std::wstring& label,
                         bool primary, bool danger, bool disabled, bool hovered) {
        if (disabled) {
            fill_round_rect(g, r, 6.0f, gdip(kBgElevated));
            stroke_round_rect(g, r, 6.0f, gdip(kBorderSubtle));
            draw_text(g, label, r, 12.5f, false, gdip(kTextSubtle), Gdiplus::StringAlignmentCenter);
            return;
        }
        if (primary) {
            fill_round_rect(g, r, 6.0f, gdip(hovered ? kTextSecondary : kAccent));
            draw_text(g, label, r, 12.5f, true, gdip(kAccentFg), Gdiplus::StringAlignmentCenter);
        } else if (danger) {
            fill_round_rect(g, r, 6.0f, gdip(hovered ? kDangerBgHover : kDangerBg));
            stroke_round_rect(g, r, 6.0f, gdip(hovered ? kDanger : kDangerBorder));
            draw_text(g, label, r, 12.5f, false, gdip(kDangerFg), Gdiplus::StringAlignmentCenter);
        } else {
            fill_round_rect(g, r, 6.0f, gdip(hovered ? kBgHover : kBgControl));
            stroke_round_rect(g, r, 6.0f, gdip(hovered ? kBorderHover : kBorderDefault));
            draw_text(g, label, r, 12.5f, false, gdip(kTextPrimary), Gdiplus::StringAlignmentCenter);
        }
    }

    void paint(HWND hwnd) {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, kW, kH);
        HGDIOBJ old = SelectObject(mem, bmp);

        {
            Gdiplus::Graphics g(mem);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            Gdiplus::SolidBrush bg(gdip(kBgSurface));
            g.FillRectangle(&bg, 0, 0, kW, kH);

            Gdiplus::Pen div_pen(gdip(kBorderSubtle), 1.0f);
            g.DrawLine(&div_pen, 0, kHeaderH, kW, kHeaderH);

            RECT rc_title{18, 0, kW - 50, kHeaderH};
            draw_text(g, I18n::w("profiles"), rc_title, 13.5f, true, gdip(kTextPrimary));
            draw_close_button(g, rc_close, hover_id == 0, close_pressed);

            // List container
            fill_round_rect(g, rc_list, 10.0f, gdip(kBgElevated));
            stroke_round_rect(g, rc_list, 10.0f, gdip(kBorderCard));

            const std::wstring active_fn = active_filename();
            g.SetClip(Gdiplus::Rect(rc_list.left + 2, rc_list.top + 2,
                                    rc_list.right - rc_list.left - 4,
                                    rc_list.bottom - rc_list.top - 4));
            for (size_t i = 0; i < profiles.size(); ++i) {
                int ry = rc_list.top + 4 + static_cast<int>(i) * kRowH - scroll_y;
                if (ry + kRowH < rc_list.top || ry > rc_list.bottom) continue;

                RECT row_rc{rc_list.left + 6, ry + 2, rc_list.right - 6, ry + kRowH - 2};
                const bool is_sel = (static_cast<int>(i) == selected_idx);
                const bool is_hov = (hover_id == 1000 + static_cast<int>(i));
                const bool is_active = (profiles[i].filename == active_fn);

                if (is_sel) {
                    fill_round_rect(g, row_rc, 6.0f, gdip(kBgHover));
                    stroke_round_rect(g, row_rc, 6.0f, gdip(kBorderStrong));
                    RECT bar{row_rc.left + 2, row_rc.top + 7, row_rc.left + 5, row_rc.bottom - 7};
                    fill_round_rect(g, bar, 1.5f, gdip(kAccent));
                } else if (is_hov) {
                    fill_round_rect(g, row_rc, 6.0f, gdip(kBgControl));
                }

                RECT txt_rc{row_rc.left + 14, row_rc.top, row_rc.right - 76, row_rc.bottom};
                draw_text(g, profiles[i].stem, txt_rc, 13.0f, is_sel || is_active,
                          gdip(is_sel ? kTextPrimary : kTextSecondary));

                if (is_active) {
                    RECT badge{row_rc.right - 64, row_rc.top + 7, row_rc.right - 10, row_rc.bottom - 7};
                    fill_round_rect(g, badge, 4.0f, gdip(kAccent));
                    draw_text(g, I18n::is_zh() ? L"当前" : L"Active", badge, 10.5f, true,
                              gdip(kAccentFg), Gdiplus::StringAlignmentCenter);
                }
            }
            g.ResetClip();

            // Action buttons
            const bool has_sel = (selected_idx >= 0 && static_cast<size_t>(selected_idx) < profiles.size());
            const bool can_del = has_sel && profiles.size() > 1;
            draw_action_btn(g, rc_btn_apply, I18n::w("apply"), true, false, !has_sel, hover_id == 1);
            draw_action_btn(g, rc_btn_new, I18n::w("create_new"), false, false, false, hover_id == 2);
            draw_action_btn(g, rc_btn_import, I18n::w("import_profile"), false, false, false, hover_id == 3);
            draw_action_btn(g, rc_btn_export, I18n::w("export_profile"), false, false, !has_sel, hover_id == 4);
            draw_action_btn(g, rc_btn_delete, I18n::w("delete"), false, true, !can_del, hover_id == 5);
            draw_action_btn(g, rc_btn_close, I18n::w("close"), false, false, false, hover_id == 6);

            RECT rc_all{0, 0, kW, kH};
            stroke_round_rect(g, rc_all, 8.0f, gdip(kBorderCard));
        }

        BitBlt(hdc, 0, 0, kW, kH, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
    }
};

LRESULT CALLBACK profile_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<ProfileDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (!st) return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            st->paint(hwnd);
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                st->done = true;
                return 0;
            }
            if (wParam == VK_RETURN) {
                st->apply_selected();
                return 0;
            }
            return 0;
        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            st->scroll_y -= (delta / WHEEL_DELTA) * ProfileDialogState::kRowH;
            st->clamp_scroll();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!st->tracking_mouse) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                st->tracking_mouse = true;
            }
            int id = st->hit_test(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            if (id != st->hover_id) {
                st->hover_id = id;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            st->tracking_mouse = false;
            st->hover_id = -1;
            st->pressed_id = -1;
            st->close_pressed = false;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_LBUTTONDBLCLK: {
            int id = st->hit_test(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            if (id >= 1000) {
                st->selected_idx = id - 1000;
                st->apply_selected();
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            int id = st->hit_test(x, y);
            st->pressed_id = id;
            if (id == 0) {
                st->close_pressed = true;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (id >= 1000) {
                st->selected_idx = id - 1000;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (id < 0 && y < ProfileDialogState::kHeaderH) {
                ReleaseCapture();
                SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                return 0;
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            int id = st->hit_test(x, y);
            int prev_pressed = st->pressed_id;
            st->pressed_id = -1;
            st->close_pressed = false;
            if (id < 0 || id != prev_pressed) {
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (id == 0 || id == 6) {
                st->done = true;
            } else if (id == 1) {
                st->apply_selected();
            } else if (id == 2) {
                std::wstring created = create_new_profile_file(st->base_dir);
                st->refresh_profiles(created);
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (id == 3) {
                wchar_t file_buf[MAX_PATH] = {};
                OPENFILENAMEW ofn{};
                ofn.lStructSize = sizeof(ofn);
                ofn.hwndOwner = hwnd;
                ofn.lpstrFilter = L"JSON Files (*.json)\0*.json\0All Files (*.*)\0*.*\0";
                ofn.lpstrFile = file_buf;
                ofn.nMaxFile = MAX_PATH;
                ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
                if (GetOpenFileNameW(&ofn)) {
                    std::filesystem::path src(file_buf);
                    const auto settings_dir = st->base_dir / L"settings";
                    std::error_code ec;
                    std::filesystem::create_directories(settings_dir, ec);
                    std::filesystem::path dst = settings_dir / src.filename();
                    int suffix = 1;
                    while (std::filesystem::exists(dst)) {
                        dst = settings_dir / (src.stem().wstring() + L"_" + std::to_wstring(suffix++) + L".json");
                    }
                    if (std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec)) {
                        st->refresh_profiles(dst.filename().wstring());
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                }
            } else if (id == 4) {
                if (st->selected_idx >= 0 && static_cast<size_t>(st->selected_idx) < st->profiles.size()) {
                    const auto& src = st->profiles[static_cast<size_t>(st->selected_idx)];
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
                        std::filesystem::copy_file(src.full_path, std::filesystem::path(file_buf),
                                                   std::filesystem::copy_options::overwrite_existing, ec);
                    }
                }
            } else if (id == 5) {
                if (st->profiles.size() > 1 && st->selected_idx >= 0 &&
                    static_cast<size_t>(st->selected_idx) < st->profiles.size()) {
                    const auto target = st->profiles[static_cast<size_t>(st->selected_idx)];
                    const bool was_active = (target.filename == st->active_filename());
                    std::error_code ec;
                    std::filesystem::remove(target.full_path, ec);
                    st->refresh_profiles();
                    if (was_active && !st->profiles.empty()) {
                        st->cfg.last_profile = "settings/" + I18n::wide_to_utf8(st->profiles[0].filename);
                        save_app_config_state(st->base_dir, st->cfg);
                        st->cfg = load_app_config(st->base_dir);
                        st->changed = true;
                    }
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        }
        case WM_CLOSE:
            st->done = true;
            return 0;
        case WM_DESTROY:
            st->done = true;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ensure_dialog_class(const wchar_t* cls_name, WNDPROC proc, bool dbl_clicks = false) {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    if (GetClassInfoExW(hInst, cls_name, &wc)) return;
    wc.cbSize = sizeof(wc);
    wc.style = dbl_clicks ? CS_DBLCLKS : 0;
    wc.lpfnWndProc = proc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = cls_name;
    RegisterClassExW(&wc);
}

}  // namespace

AddKeyResult show_add_key_dialog(HWND parent) {
    GdipScope gdip_scope;
    constexpr const wchar_t* kCls = L"MercyKPS_AddKeyDialog";
    ensure_dialog_class(kCls, add_key_wnd_proc);

    AddKeyDialogState state;
    POINT pt = center_on_parent(parent, AddKeyDialogState::kW, AddKeyDialogState::kH);
    HWND hwnd = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        kCls, L"",
        WS_POPUP | WS_CLIPCHILDREN,
        pt.x, pt.y, AddKeyDialogState::kW, AddKeyDialogState::kH,
        parent, nullptr, GetModuleHandleW(nullptr), &state);
    if (!hwnd) return {};

    enable_dwm_rounded_corners(hwnd);
    run_modal_loop(hwnd, parent, state.done);
    return state.result;
}

bool show_settings_dialog(HWND parent,
                          const std::filesystem::path& base_dir,
                          AppConfig& cfg,
                          std::function<void()> on_changed) {
    GdipScope gdip_scope;
    constexpr const wchar_t* kCls = L"MercyKPS_SettingsDialog";
    ensure_dialog_class(kCls, settings_wnd_proc);

    SettingsDialogState state(base_dir, cfg, std::move(on_changed));
    POINT pt = center_on_parent(parent, SettingsDialogState::kW, state.height);
    HWND hwnd = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        kCls, L"",
        WS_POPUP | WS_CLIPCHILDREN,
        pt.x, pt.y, SettingsDialogState::kW, state.height,
        parent, nullptr, GetModuleHandleW(nullptr), &state);
    if (!hwnd) return false;

    enable_dwm_rounded_corners(hwnd);
    run_modal_loop(hwnd, parent, state.done);
    return state.changed;
}

bool show_profile_dialog(HWND parent,
                         const std::filesystem::path& base_dir,
                         AppConfig& cfg) {
    GdipScope gdip_scope;
    constexpr const wchar_t* kCls = L"MercyKPS_ProfileDialog";
    ensure_dialog_class(kCls, profile_wnd_proc, true);

    ProfileDialogState state(base_dir, cfg);
    POINT pt = center_on_parent(parent, ProfileDialogState::kW, ProfileDialogState::kH);
    HWND hwnd = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        kCls, L"",
        WS_POPUP | WS_CLIPCHILDREN,
        pt.x, pt.y, ProfileDialogState::kW, ProfileDialogState::kH,
        parent, nullptr, GetModuleHandleW(nullptr), &state);
    if (!hwnd) return false;

    enable_dwm_rounded_corners(hwnd);
    run_modal_loop(hwnd, parent, state.done);
    return state.changed;
}

}  // namespace mercy
