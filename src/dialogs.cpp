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

// ============================================================================
// Lightweight Confirm & Text Input Modals (Monochrome OLED)
// ============================================================================

struct ConfirmDialogState final : public FramelessDialogBase {
    static constexpr int kW = 380;
    static constexpr int kH = 184;
    static constexpr int kMarginX = 20;
    static constexpr int kMarginY = 16;
    static constexpr int kHeaderDragH = 44;

    std::wstring title;
    std::wstring message;
    bool destructive = false;
    bool accepted = false;

    RECT rc_title{};
    RECT rc_close{};
    RECT rc_msg{};
    int footer_div_y = 0;
    RECT rc_btn_cancel{};
    RECT rc_btn_confirm{};

    ConfirmDialogState(std::wstring t, std::wstring m, bool is_destructive)
        : title(std::move(t)), message(std::move(m)), destructive(is_destructive) {
        rc_close = {kW - kMarginX - 28, kMarginY, kW - kMarginX, kMarginY + 28};
        rc_title = {kMarginX, kMarginY, static_cast<int>(rc_close.left) - 10, kMarginY + 28};

        const int btn_h = 32;
        const int btn_w = 88;
        const int gap = 8;
        const int footer_y = kH - kMarginY - btn_h;
        footer_div_y = footer_y - 12;

        rc_msg = {kMarginX, kMarginY + 40, kW - kMarginX, footer_div_y - 12};
        rc_btn_confirm = {kW - kMarginX - btn_w, footer_y, kW - kMarginX, footer_y + btn_h};
        rc_btn_cancel = {static_cast<int>(rc_btn_confirm.left) - gap - btn_w, footer_y,
                         static_cast<int>(rc_btn_confirm.left) - gap, footer_y + btn_h};
    }

    int header_drag_height() const override { return kHeaderDragH; }

    void on_close_requested() override {
        accepted = false;
        done = true;
    }

    bool on_key_down(HWND, UINT msg, WPARAM wParam, LPARAM) override {
        if (msg == WM_KEYDOWN) {
            if (wParam == VK_ESCAPE) {
                accepted = false;
                done = true;
                return true;
            }
            if (wParam == VK_RETURN) {
                accepted = true;
                done = true;
                return true;
            }
        }
        return false;
    }

    void on_click(HWND, int id) override {
        if (id == 0 || id == 1) {
            accepted = false;
            done = true;
        } else if (id == 2) {
            accepted = true;
            done = true;
        }
    }

    int hit_test(int x, int y) const override {
        if (pt_in_rect(x, y, rc_close)) return 0;
        if (pt_in_rect(x, y, rc_btn_cancel)) return 1;
        if (pt_in_rect(x, y, rc_btn_confirm)) return 2;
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

            draw_text(g, fc, title, rc_title, 15.0f, true, gdip(kTextPrimary));
            draw_close_button(g, rc_close, hover_id == 0, close_pressed);

            if (!message.empty() && fc) {
                Gdiplus::SolidBrush msg_brush(gdip(kTextSecondary));
                Gdiplus::Font* font = fc->get(13.0f, false);
                Gdiplus::StringFormat* fmt = fc->get_format(
                    Gdiplus::StringAlignmentNear,
                    Gdiplus::StringAlignmentNear,
                    Gdiplus::StringTrimmingWord,
                    0);
                Gdiplus::RectF rf = to_rectf(rc_msg);
                g.DrawString(message.c_str(), static_cast<INT>(message.size()), font, rf, fmt, &msg_brush);
            }

            Gdiplus::Pen div_pen(gdip(kBorderCard), 1.0f);
            g.DrawLine(&div_pen, kMarginX, footer_div_y, kW - kMarginX, footer_div_y);

            draw_secondary_button(g, fc, rc_btn_cancel, I18n::w("cancel"), 8.0f,
                                  hover_id == 1, pressed_id == 1 && hover_id == 1, false, 12.5f);
            if (destructive) {
                draw_danger_button(g, fc, rc_btn_confirm, I18n::w("confirm"), 8.0f,
                                   hover_id == 2, pressed_id == 2 && hover_id == 2, false, 12.5f);
            } else {
                draw_primary_button(g, fc, rc_btn_confirm, I18n::w("confirm"), 8.0f,
                                    hover_id == 2, pressed_id == 2 && hover_id == 2, 12.5f);
            }
        }

        BitBlt(hdc, 0, 0, kW, kH, mem, 0, 0, SRCCOPY);
        EndPaint(hwnd, &ps);
    }
};

struct TextInputDialogState final : public FramelessDialogBase {
    static constexpr int kW = 380;
    static constexpr int kH = 180;
    static constexpr int kMarginX = 20;
    static constexpr int kMarginY = 16;
    static constexpr int kHeaderDragH = 44;
    static constexpr int kEditCtrlId = 101;

    std::wstring title;
    std::wstring initial_text;
    std::wstring value;
    bool accepted = false;

    HWND edit_hwnd = nullptr;
    HFONT edit_font = nullptr;
    HBRUSH edit_brush = nullptr;
    WNDPROC orig_edit_proc = nullptr;

    RECT rc_title{};
    RECT rc_close{};
    RECT rc_input_box{};
    int footer_div_y = 0;
    RECT rc_btn_cancel{};
    RECT rc_btn_confirm{};

    TextInputDialogState(std::wstring t, std::wstring init)
        : title(std::move(t)), initial_text(std::move(init)) {
        rc_close = {kW - kMarginX - 28, kMarginY, kW - kMarginX, kMarginY + 28};
        rc_title = {kMarginX, kMarginY, static_cast<int>(rc_close.left) - 10, kMarginY + 28};

        const int input_y = kMarginY + 44;
        rc_input_box = {kMarginX, input_y, kW - kMarginX, input_y + 36};

        const int btn_h = 32;
        const int btn_w = 88;
        const int gap = 8;
        const int footer_y = kH - kMarginY - btn_h;
        footer_div_y = footer_y - 12;

        rc_btn_confirm = {kW - kMarginX - btn_w, footer_y, kW - kMarginX, footer_y + btn_h};
        rc_btn_cancel = {static_cast<int>(rc_btn_confirm.left) - gap - btn_w, footer_y,
                         static_cast<int>(rc_btn_confirm.left) - gap, footer_y + btn_h};
    }

    ~TextInputDialogState() override {
        cleanup_gdi();
    }

    void cleanup_gdi() {
        if (edit_font) {
            DeleteObject(edit_font);
            edit_font = nullptr;
        }
        if (edit_brush) {
            DeleteObject(edit_brush);
            edit_brush = nullptr;
        }
    }

    void accept_and_close() {
        if (edit_hwnd && IsWindow(edit_hwnd)) {
            int len = GetWindowTextLengthW(edit_hwnd);
            if (len > 0) {
                std::wstring buf(static_cast<size_t>(len + 1), L'\0');
                int copied = GetWindowTextW(edit_hwnd, buf.data(), len + 1);
                buf.resize(static_cast<size_t>(std::max(0, copied)));
                value = std::move(buf);
            } else {
                value.clear();
            }
        }
        accepted = true;
        done = true;
    }

    static LRESULT CALLBACK edit_subclass_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        auto* self = reinterpret_cast<TextInputDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self || !self->orig_edit_proc) {
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        if (msg == WM_KEYDOWN) {
            if (wParam == VK_RETURN) {
                self->accept_and_close();
                return 0;
            }
            if (wParam == VK_ESCAPE) {
                self->accepted = false;
                self->done = true;
                return 0;
            }
        } else if (msg == WM_CHAR && (wParam == L'\r' || wParam == 27)) {
            return 0;
        }
        return CallWindowProcW(self->orig_edit_proc, hwnd, msg, wParam, lParam);
    }

    void on_created(HWND hwnd) override {
        edit_brush = CreateSolidBrush(kBgBase);
        edit_font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, kUiFontName);
        const int ex = static_cast<int>(rc_input_box.left) + 10;
        const int ey = static_cast<int>(rc_input_box.top) + 8;
        const int ew = static_cast<int>(rc_input_box.right - rc_input_box.left) - 20;
        const int eh = 20;
        edit_hwnd = CreateWindowExW(
            0, L"EDIT", initial_text.c_str(),
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            ex, ey, ew, eh,
            hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditCtrlId)),
            GetModuleHandleW(nullptr), nullptr);
        if (edit_hwnd) {
            if (edit_font) {
                SendMessageW(edit_hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(edit_font), TRUE);
            }
            SetWindowLongPtrW(edit_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
            orig_edit_proc = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrW(edit_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(edit_subclass_proc)));
            SetFocus(edit_hwnd);
            SendMessageW(edit_hwnd, EM_SETSEL, 0, -1);
        }
    }

    bool handle_message(HWND, UINT msg, WPARAM wParam, LPARAM, LRESULT& out) override {
        if (msg == WM_CTLCOLOREDIT) {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, kTextPrimary);
            SetBkColor(hdc, kBgBase);
            out = reinterpret_cast<LRESULT>(edit_brush);
            return true;
        }
        if (msg == WM_DESTROY) {
            if (edit_hwnd && orig_edit_proc && IsWindow(edit_hwnd)) {
                SetWindowLongPtrW(edit_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(orig_edit_proc));
                orig_edit_proc = nullptr;
            }
            edit_hwnd = nullptr;
            cleanup_gdi();
        }
        return false;
    }

    int header_drag_height() const override { return kHeaderDragH; }

    void on_close_requested() override {
        accepted = false;
        done = true;
    }

    bool on_key_down(HWND, UINT msg, WPARAM wParam, LPARAM) override {
        if (msg == WM_KEYDOWN) {
            if (wParam == VK_ESCAPE) {
                accepted = false;
                done = true;
                return true;
            }
            if (wParam == VK_RETURN) {
                accept_and_close();
                return true;
            }
        }
        return false;
    }

    void on_click(HWND, int id) override {
        if (id == 0 || id == 1) {
            accepted = false;
            done = true;
        } else if (id == 2) {
            accept_and_close();
        }
    }

    int hit_test(int x, int y) const override {
        if (pt_in_rect(x, y, rc_close)) return 0;
        if (pt_in_rect(x, y, rc_btn_cancel)) return 1;
        if (pt_in_rect(x, y, rc_btn_confirm)) return 2;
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

            draw_text(g, fc, title, rc_title, 15.0f, true, gdip(kTextPrimary));
            draw_close_button(g, rc_close, hover_id == 0, close_pressed);

            fill_round_rect(g, rc_input_box, 8.0f, gdip(kBgBase));
            stroke_round_rect(g, rc_input_box, 8.0f, gdip(kBorderStrong));

            Gdiplus::Pen div_pen(gdip(kBorderCard), 1.0f);
            g.DrawLine(&div_pen, kMarginX, footer_div_y, kW - kMarginX, footer_div_y);

            draw_secondary_button(g, fc, rc_btn_cancel, I18n::w("cancel"), 8.0f,
                                  hover_id == 1, pressed_id == 1 && hover_id == 1, false, 12.5f);
            draw_primary_button(g, fc, rc_btn_confirm, I18n::w("confirm"), 8.0f,
                                hover_id == 2, pressed_id == 2 && hover_id == 2, 12.5f);
        }

        BitBlt(hdc, 0, 0, kW, kH, mem, 0, 0, SRCCOPY);
        EndPaint(hwnd, &ps);
    }
};

}  // namespace

bool show_confirm_dialog(HWND parent,
                         const std::wstring& title,
                         const std::wstring& msg,
                         bool destructive) {
    ConfirmDialogState state(title, msg, destructive);
    if (!state.show_modal(parent, L"MercyKPS_ConfirmDialog",
                          ConfirmDialogState::kW, ConfirmDialogState::kH)) {
        return false;
    }
    return state.accepted;
}

std::optional<std::wstring> show_text_input_dialog(HWND parent,
                                                   const std::wstring& title,
                                                   const std::wstring& initial) {
    TextInputDialogState state(title, initial);
    if (!state.show_modal(parent, L"MercyKPS_TextInputDialog",
                          CW_USEDEFAULT, CW_USEDEFAULT,
                          TextInputDialogState::kW, TextInputDialogState::kH)) {
        return std::nullopt;
    }
    if (!state.accepted) return std::nullopt;
    return state.value;
}

}  // namespace mercy
