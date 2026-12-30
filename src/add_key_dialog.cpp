#include "dialogs.hpp"

#include "i18n.hpp"
#include "theme.hpp"
#include "toast.hpp"
#include "ui_primitives.hpp"

#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mercy {
namespace {

using namespace mercy::theme;
using namespace mercy::ui;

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

struct AddKeyDialogState final : public FramelessDialogBase {
    static constexpr int kW = 440;
    static constexpr int kH = 392;
    static constexpr int kMarginX = 20;
    static constexpr int kMarginTop = 16;
    static constexpr int kHeaderDragH = 48;

    AddKeyResult result;
    // hover_id: 0=close, 10..15=special tiles, 20..24=mouse buttons

    bool handle_message(HWND, UINT msg, WPARAM wParam, LPARAM, LRESULT& out) override {
        if (msg == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE) {
            done = true;
            out = 0;
            return true;
        }
        return false;
    }

    int header_drag_height() const override { return kHeaderDragH; }
    void on_close_requested() override {
        result.accepted = false;
        done = true;
    }
    bool on_key_down(HWND, UINT, WPARAM wParam, LPARAM lParam) override {
        if (wParam == VK_ESCAPE) {
            on_close_requested();
            return true;
        }
        auto [code, label] = vk_to_code_and_label(wParam, lParam);
        if (!code.empty()) {
            result.accepted = true;
            result.key_type = "normal";
            result.key_code = std::move(code);
            result.display_name = std::move(label);
            done = true;
        }
        return true;
    }
    void on_click(HWND, int id) override {
        if (id == 0) {
            on_close_requested();
        } else if (id >= 10 && id < 16) {
            const auto& t = tiles[static_cast<size_t>(id - 10)];
            result.accepted = true;
            result.key_type = t.key_type;
            result.key_code.clear();
            result.display_name = t.display_name;
            done = true;
        } else if (id >= 20 && id < 25) {
            const auto& m = mouse_btns[static_cast<size_t>(id - 20)];
            result.accepted = true;
            result.key_type = "normal";
            result.key_code = m.key_code;
            result.display_name = m.display_name;
            done = true;
        }
    }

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
    int div1_y = 0;
    int div2_y = 0;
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
        rc_close = {kW - kMarginX - 28, kMarginTop, kW - kMarginX, kMarginTop + 28};

        div1_y = 108;

        // 2-col x 3-row special key tile grid (8px gap)
        const int content_w = kW - kMarginX * 2;
        const int tile_top = 150;
        const int gap = 8;
        const int tile_w = (content_w - gap) / 2;
        const int tile_h = 38;
        for (int i = 0; i < 6; ++i) {
            int col = i % 2;
            int row = i / 2;
            int x = kMarginX + col * (tile_w + gap);
            int y = tile_top + row * (tile_h + gap);
            int right = (col == 1) ? (kW - kMarginX) : (x + tile_w);
            tiles[static_cast<size_t>(i)].rc = {x, y, right, y + tile_h};
        }

        div2_y = tile_top + 3 * tile_h + 2 * gap + 16;

        // 5 compact mouse tile buttons (6px gap)
        const int mouse_top = div2_y + 42;
        const int mgap = 6;
        const int mw = (content_w - mgap * 4) / 5;
        const int mh = 34;
        for (int i = 0; i < 5; ++i) {
            int x = kMarginX + i * (mw + mgap);
            int right = (i == 4) ? (kW - kMarginX) : (x + mw);
            mouse_btns[static_cast<size_t>(i)].rc = {x, mouse_top, right, mouse_top + mh};
        }
    }

    int hit_test(int x, int y) const override {
        if (pt_in_rect(x, y, rc_close)) return 0;
        for (int i = 0; i < 6; ++i) {
            if (pt_in_rect(x, y, tiles[static_cast<size_t>(i)].rc)) return 10 + i;
        }
        for (int i = 0; i < 5; ++i) {
            if (pt_in_rect(x, y, mouse_btns[static_cast<size_t>(i)].rc)) return 20 + i;
        }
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

            // Background
            Gdiplus::SolidBrush bg(gdip(kBgSurface));
            g.FillRectangle(&bg, 0, 0, kW, kH);

            // Top-right close button only (no header title or header divider)
            draw_close_button(g, rc_close, hover_id == 0, close_pressed);

            // Prompt directly on #111114
            RECT rc_p1{kMarginX, 46, kW - kMarginX, 72};
            RECT rc_p2{kMarginX, 74, kW - kMarginX, 92};
            draw_text(g, fc, I18n::w("add_key_prompt"), rc_p1, 15.0f, true, gdip(kTextPrimary), Gdiplus::StringAlignmentCenter);
            draw_text(g, fc, I18n::w("add_key_esc"), rc_p2, 11.0f, false, gdip(kTextDim), Gdiplus::StringAlignmentCenter);

            // Divider 1
            Gdiplus::Pen div_pen(gdip(kBorderCard), 1.0f);
            g.DrawLine(&div_pen, kMarginX, div1_y, kW - kMarginX, div1_y);

            // Special widgets label & 2x3 tiles
            RECT rc_sp_lbl{kMarginX, div1_y + 14, kW - kMarginX, div1_y + 32};
            draw_text(g, fc, I18n::w("add_special"), rc_sp_lbl, 12.0f, false, gdip(kTextMuted), Gdiplus::StringAlignmentCenter);

            for (int i = 0; i < 6; ++i) {
                const auto& t = tiles[static_cast<size_t>(i)];
                const int tid = 10 + i;
                const bool hov = (hover_id == tid);
                const bool prs = (pressed_id == tid && hov);
                draw_tile_button(g, fc, t.rc, I18n::w(t.i18n_key), 8.0f, hov, prs, 12.0f);
            }

            // Divider 2
            g.DrawLine(&div_pen, kMarginX, div2_y, kW - kMarginX, div2_y);

            // Mouse buttons label & 5-button row
            RECT rc_ms_lbl{kMarginX, div2_y + 14, kW - kMarginX, div2_y + 32};
            draw_text(g, fc, I18n::w("add_mouse"), rc_ms_lbl, 12.0f, false, gdip(kTextMuted), Gdiplus::StringAlignmentCenter);

            for (int i = 0; i < 5; ++i) {
                const auto& m = mouse_btns[static_cast<size_t>(i)];
                const int mid = 20 + i;
                const bool hov = (hover_id == mid);
                const bool prs = (pressed_id == mid && hov);
                draw_tile_button(g, fc, m.rc, I18n::w(m.i18n_key), 6.0f, hov, prs, 12.0f);
            }
        }

        BitBlt(hdc, 0, 0, kW, kH, mem, 0, 0, SRCCOPY);
        EndPaint(hwnd, &ps);
    }
};

}  // namespace

AddKeyResult show_add_key_dialog(HWND parent) {
    AddKeyDialogState state;
    if (!state.show_modal(parent, L"MercyKPS_AddKeyDialog",
                          CW_USEDEFAULT, CW_USEDEFAULT,
                          AddKeyDialogState::kW, AddKeyDialogState::kH)) {
        return {};
    }
    return state.result;
}

}  // namespace mercy
