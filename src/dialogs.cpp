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

void draw_primary_button(Gdiplus::Graphics& g, FontCache* font_cache, const RECT& rc,
                         std::wstring_view label, float radius, bool hovered, bool pressed,
                         float font_size = 12.5f) {
    const COLORREF bg = pressed ? kAccentPressed : (hovered ? kAccentHover : kAccent);
    fill_round_rect(g, rc, radius, gdip(bg));
    draw_text(g, font_cache, label, rc, font_size, true, gdip(kAccentFg), Gdiplus::StringAlignmentCenter);
}

void draw_secondary_button(Gdiplus::Graphics& g, FontCache* font_cache, const RECT& rc,
                           std::wstring_view label, float radius, bool hovered, bool pressed,
                           bool disabled = false, float font_size = 12.5f) {
    if (disabled) {
        fill_round_rect(g, rc, radius, gdip(kBgElevated));
        stroke_round_rect(g, rc, radius, gdip(kBorderSubtle));
        draw_text(g, font_cache, label, rc, font_size, false, gdip(kTextSubtle), Gdiplus::StringAlignmentCenter);
        return;
    }
    const COLORREF bg = pressed ? kBgPressed : (hovered ? kBgHover : kBgControl);
    const COLORREF bd = pressed ? kBorderStrong : (hovered ? kBorderHover : kBorderDefault);
    fill_round_rect(g, rc, radius, gdip(bg));
    stroke_round_rect(g, rc, radius, gdip(bd));
    draw_text(g, font_cache, label, rc, font_size, false, gdip(kTextPrimary), Gdiplus::StringAlignmentCenter);
}

void draw_danger_button(Gdiplus::Graphics& g, FontCache* font_cache, const RECT& rc,
                        std::wstring_view label, float radius, bool hovered, bool pressed,
                        bool disabled = false, float font_size = 12.5f) {
    if (disabled) {
        fill_round_rect(g, rc, radius, gdip(kBgElevated));
        stroke_round_rect(g, rc, radius, gdip(kBorderSubtle));
        draw_text(g, font_cache, label, rc, font_size, false, gdip(kTextSubtle), Gdiplus::StringAlignmentCenter);
        return;
    }
    const COLORREF bg = pressed ? kDangerBgPressed : (hovered ? kDangerBgHover : kDangerBg);
    const COLORREF bd = (hovered || pressed) ? kDanger : kDangerBorder;
    const COLORREF fg = pressed ? kDangerFg : (hovered ? kDangerFgHover : kDangerFg);
    fill_round_rect(g, rc, radius, gdip(bg));
    stroke_round_rect(g, rc, radius, gdip(bd));
    draw_text(g, font_cache, label, rc, font_size, false, gdip(fg), Gdiplus::StringAlignmentCenter);
}

void draw_segmented_button(Gdiplus::Graphics& g, FontCache* font_cache, const RECT& rc,
                           std::wstring_view label, bool checked, bool hovered, bool pressed,
                           float font_size = 12.0f) {
    if (checked) {
        const COLORREF bg = pressed ? kAccentPressed : (hovered ? kAccentHover : kAccent);
        fill_round_rect(g, rc, 6.0f, gdip(bg));
        draw_text(g, font_cache, label, rc, font_size, true, gdip(kAccentFg), Gdiplus::StringAlignmentCenter);
    } else {
        const COLORREF bg = pressed ? kBgPressed : (hovered ? kBgHover : kBgControl);
        const COLORREF bd = pressed ? kBorderStrong : (hovered ? kBorderHover : kBorderDefault);
        fill_round_rect(g, rc, 6.0f, gdip(bg));
        stroke_round_rect(g, rc, 6.0f, gdip(bd));
        draw_text(g, font_cache, label, rc, font_size, false, gdip(kTextPrimary), Gdiplus::StringAlignmentCenter);
    }
}

void draw_tile_button(Gdiplus::Graphics& g, FontCache* font_cache, const RECT& rc,
                      std::wstring_view label, float radius, bool hovered, bool pressed,
                      float font_size = 12.0f) {
    const COLORREF bg = pressed ? kBgPressed : (hovered ? kBgHover : kBgControl);
    const COLORREF bd = (hovered || pressed) ? kBorderFocus : kBorderDefault;
    const COLORREF fg = (hovered || pressed) ? kTextPrimary : kTextSecondary;
    fill_round_rect(g, rc, radius, gdip(bg));
    stroke_round_rect(g, rc, radius, gdip(bd));
    draw_text(g, font_cache, label, rc, font_size, false, gdip(fg), Gdiplus::StringAlignmentCenter);
}

// ============================================================================
// Extended Frameless Dialog Base (message hook + custom initial position)
// ============================================================================

class ExtendedFramelessDialog : public FramelessDialogBase {
public:
    bool show_modal_ex(HWND parent,
                       const wchar_t* cls_name,
                       int x,
                       int y,
                       int w,
                       int h,
                       bool dbl_clicks = false) {
        GdipScope gdip_scope;
        font_cache_ = std::make_unique<FontCache>(kUiFontName);
        struct DialogResourceGuard {
            ExtendedFramelessDialog* self;
            ~DialogResourceGuard() {
                self->release_backbuffer();
                self->font_cache_.reset();
            }
        } res_guard{this};

        ensure_class_ex(cls_name, dbl_clicks);

        int px = x;
        int py = y;
        if (px == CW_USEDEFAULT || py == CW_USEDEFAULT) {
            POINT pt = center_on_parent(parent, w, h);
            px = static_cast<int>(pt.x);
            py = static_cast<int>(pt.y);
        }

        HWND hwnd = CreateWindowExW(
            0,
            cls_name, L"",
            WS_POPUP | WS_CLIPCHILDREN,
            px, py, w, h,
            parent, nullptr, GetModuleHandleW(nullptr), this);
        if (!hwnd) return false;

        enable_dwm_rounded_corners(hwnd);

        if (parent && IsWindow(parent)) {
            EnableWindow(parent, FALSE);
        }
        ShowWindow(hwnd, SW_SHOW);
        UpdateWindow(hwnd);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);
        on_created(hwnd);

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
        return true;
    }

protected:
    virtual void on_created(HWND) {}
    virtual bool handle_message(HWND, UINT, WPARAM, LPARAM, LRESULT&) { return false; }

private:
    static void ensure_class_ex(const wchar_t* cls_name, bool dbl_clicks) {
        HINSTANCE hInst = GetModuleHandleW(nullptr);
        WNDCLASSEXW wc{};
        if (GetClassInfoExW(hInst, cls_name, &wc)) return;
        wc.cbSize = sizeof(wc);
        wc.style = dbl_clicks ? CS_DBLCLKS : 0;
        wc.lpfnWndProc = wnd_proc_ex;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = cls_name;
        RegisterClassExW(&wc);
    }

    static LRESULT CALLBACK wnd_proc_ex(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        auto* self = reinterpret_cast<ExtendedFramelessDialog*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

        LRESULT custom_res = 0;
        if (self->handle_message(hwnd, msg, wParam, lParam, custom_res)) {
            return custom_res;
        }

        switch (msg) {
            case WM_ERASEBKGND:
                return 1;
            case WM_PAINT:
                self->paint(hwnd);
                return 0;
            case WM_KEYDOWN:
            case WM_SYSKEYDOWN:
                if (self->on_key_down(hwnd, msg, wParam, lParam)) return 0;
                break;
            case WM_MOUSEWHEEL:
                self->on_mouse_wheel(hwnd, GET_WHEEL_DELTA_WPARAM(wParam));
                return 0;
            case WM_MOUSEMOVE: {
                if (!self->tracking_mouse) {
                    TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                    TrackMouseEvent(&tme);
                    self->tracking_mouse = true;
                }
                const int id = self->hit_test(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
                if (id != self->hover_id) {
                    self->hover_id = id;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            case WM_MOUSELEAVE:
                self->tracking_mouse = false;
                self->hover_id = -1;
                self->pressed_id = -1;
                self->close_pressed = false;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            case WM_LBUTTONDBLCLK: {
                const int id = self->hit_test(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
                self->on_double_click(hwnd, id);
                return 0;
            }
            case WM_LBUTTONDOWN: {
                const int x = GET_X_LPARAM(lParam);
                const int y = GET_Y_LPARAM(lParam);
                const int id = self->hit_test(x, y);
                self->pressed_id = id;
                if (id == 0) {
                    self->close_pressed = true;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (self->on_press(hwnd, id) || id >= 0) {
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (y < self->header_drag_height()) {
                    ReleaseCapture();
                    SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                    return 0;
                }
                return 0;
            }
            case WM_LBUTTONUP: {
                const int x = GET_X_LPARAM(lParam);
                const int y = GET_Y_LPARAM(lParam);
                const int id = self->hit_test(x, y);
                const int prev_pressed = self->pressed_id;
                self->pressed_id = -1;
                self->close_pressed = false;
                if (id < 0 || id != prev_pressed) {
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                self->on_click(hwnd, id);
                return 0;
            }
            case WM_CLOSE:
                self->on_close_requested();
                return 0;
            case WM_DESTROY:
                self->done = true;
                return 0;
            default:
                break;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
};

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

bool show_confirm_dialog(HWND parent,
                         const std::wstring& title,
                         const std::wstring& msg,
                         bool destructive = false) {
    ConfirmDialogState state(title, msg, destructive);
    if (!state.show_modal(parent, L"MercyKPS_ConfirmDialog",
                          ConfirmDialogState::kW, ConfirmDialogState::kH)) {
        return false;
    }
    return state.accepted;
}

struct TextInputDialogState final : public ExtendedFramelessDialog {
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

std::optional<std::wstring> show_text_input_dialog(HWND parent,
                                                   const std::wstring& title,
                                                   const std::wstring& initial) {
    TextInputDialogState state(title, initial);
    if (!state.show_modal_ex(parent, L"MercyKPS_TextInputDialog",
                             CW_USEDEFAULT, CW_USEDEFAULT,
                             TextInputDialogState::kW, TextInputDialogState::kH)) {
        return std::nullopt;
    }
    if (!state.accepted) return std::nullopt;
    return state.value;
}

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

struct AddKeyDialogState final : public ExtendedFramelessDialog {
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
        const bool is_zh = I18n::is_zh();
        for (size_t i = 0; i < monitors.size(); ++i) {
            const auto& m = monitors[i];
            const int mw = static_cast<int>(m.rc_monitor.right - m.rc_monitor.left);
            const int mh = static_cast<int>(m.rc_monitor.bottom - m.rc_monitor.top);
            monitor_labels.push_back(
                (is_zh ? L"屏幕 " : L"Monitor ") + std::to_wstring(i + 1) +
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
            draw_segmented_button(g, fc, rc_btn_zh, L"简体中文", is_zh, hover_id == 1, pressed_id == 1 && hover_id == 1, 12.0f);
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

struct ProfileDialogState final : public ExtendedFramelessDialog {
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

AddKeyResult show_add_key_dialog(HWND parent) {
    AddKeyDialogState state;
    if (!state.show_modal_ex(parent, L"MercyKPS_AddKeyDialog",
                             CW_USEDEFAULT, CW_USEDEFAULT,
                             AddKeyDialogState::kW, AddKeyDialogState::kH)) {
        return {};
    }
    return state.result;
}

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
    if (!state.show_modal_ex(parent, L"MercyKPS_ProfileDialog",
                             init_x, init_y, state.cur_w, state.cur_h, true)) {
        return false;
    }
    return state.changed;
}

}  // namespace mercy
