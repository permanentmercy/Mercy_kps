#include "ui_primitives.hpp"

#include "theme.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cmath>

namespace mercy::ui {

using namespace mercy::theme;

GdipScope::GdipScope() {
    Gdiplus::GdiplusStartupInput in;
    Gdiplus::GdiplusStartup(&token, &in, nullptr);
}

GdipScope::~GdipScope() {
    if (token) Gdiplus::GdiplusShutdown(token);
}

FontCache::FontCache(const wchar_t* family_name)
    : family(std::make_unique<Gdiplus::FontFamily>(family_name)) {}

Gdiplus::Font* FontCache::get(float size_px, bool bold) {
    const int key = static_cast<int>(std::lround(size_px * 10.0f)) * 2 + (bold ? 1 : 0);
    auto it = fonts.find(key);
    if (it != fonts.end()) return it->second.get();
    if (fonts.size() >= 128) {
        fonts.clear();
    }
    auto font = std::make_unique<Gdiplus::Font>(
        family.get(), size_px,
        bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular,
        Gdiplus::UnitPixel);
    Gdiplus::Font* ptr = font.get();
    fonts.emplace(key, std::move(font));
    return ptr;
}

Gdiplus::StringFormat* FontCache::get_format(Gdiplus::StringAlignment h_align,
                                             Gdiplus::StringAlignment v_align,
                                             Gdiplus::StringTrimming trimming,
                                             INT flags) {
    const uint64_t key =
        (static_cast<uint64_t>(static_cast<uint32_t>(flags)) << 16) |
        (static_cast<uint64_t>(static_cast<uint32_t>(trimming)) << 8) |
        (static_cast<uint64_t>(static_cast<uint32_t>(h_align)) << 4) |
        static_cast<uint64_t>(static_cast<uint32_t>(v_align));
    auto it = formats.find(key);
    if (it != formats.end()) return it->second.get();
    auto fmt = std::make_unique<Gdiplus::StringFormat>();
    fmt->SetAlignment(h_align);
    fmt->SetLineAlignment(v_align);
    fmt->SetTrimming(trimming);
    fmt->SetFormatFlags(flags);
    Gdiplus::StringFormat* ptr = fmt.get();
    formats.emplace(key, std::move(fmt));
    return ptr;
}

bool pt_in_rect(int x, int y, const RECT& r) {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

bool rects_intersect(const RECT& a, const RECT& b) {
    return a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top;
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
    Gdiplus::SolidBrush brush(fill);
    if (radius <= 0.5f) {
        g.FillRectangle(&brush, to_rectf(rc));
        return;
    }
    Gdiplus::GraphicsPath path;
    add_round_rect(path, to_rectf(rc), radius);
    g.FillPath(&brush, &path);
}

void stroke_round_rect(Gdiplus::Graphics& g,
                       const RECT& rc,
                       float radius,
                       Gdiplus::Color stroke,
                       float width) {
    Gdiplus::RectF rf = to_rectf(rc);
    rf.X += 0.5f;
    rf.Y += 0.5f;
    rf.Width = std::max(0.0f, rf.Width - 1.0f);
    rf.Height = std::max(0.0f, rf.Height - 1.0f);
    Gdiplus::Pen pen(stroke, width);
    if (radius <= 0.5f) {
        g.DrawRectangle(&pen, rf.X, rf.Y, rf.Width, rf.Height);
        return;
    }
    Gdiplus::GraphicsPath path;
    add_round_rect(path, rf, radius);
    g.DrawPath(&pen, &path);
}

void draw_text(Gdiplus::Graphics& g,
               FontCache* font_cache,
               std::wstring_view text,
               const RECT& rc,
               float size_px,
               bool bold,
               Gdiplus::Color color,
               Gdiplus::StringAlignment h_align,
               Gdiplus::StringAlignment v_align) {
    if (text.empty()) return;
    Gdiplus::SolidBrush brush(color);
    Gdiplus::RectF rf = to_rectf(rc);
    const INT len = static_cast<INT>(text.size());
    if (font_cache) {
        Gdiplus::Font* font = font_cache->get(size_px, bold);
        Gdiplus::StringFormat* fmt = font_cache->get_format(h_align, v_align);
        g.DrawString(text.data(), len, font, rf, fmt, &brush);
    } else {
        Gdiplus::StringFormat fmt;
        fmt.SetAlignment(h_align);
        fmt.SetLineAlignment(v_align);
        fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        Gdiplus::FontFamily family(kUiFontName);
        Gdiplus::Font font(&family, size_px,
                           bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular,
                           Gdiplus::UnitPixel);
        g.DrawString(text.data(), len, &font, rf, &fmt, &brush);
    }
}

void draw_text(Gdiplus::Graphics& g,
               std::wstring_view text,
               const RECT& rc,
               float size_px,
               bool bold,
               Gdiplus::Color color,
               Gdiplus::StringAlignment h_align,
               Gdiplus::StringAlignment v_align) {
    draw_text(g, nullptr, text, rc, size_px, bold, color, h_align, v_align);
}

void draw_primary_button(Gdiplus::Graphics& g,
                         FontCache* font_cache,
                         const RECT& rc,
                         std::wstring_view label,
                         float radius,
                         bool hovered,
                         bool pressed,
                         float font_size,
                         bool disabled) {
    if (disabled) {
        fill_round_rect(g, rc, radius, gdip(kBgElevated));
        stroke_round_rect(g, rc, radius, gdip(kBorderSubtle));
        draw_text(g, font_cache, label, rc, font_size, true, gdip(kTextSubtle),
                  Gdiplus::StringAlignmentCenter);
        return;
    }
    const COLORREF bg = pressed ? kAccentPressed : (hovered ? kAccentHover : kAccent);
    fill_round_rect(g, rc, radius, gdip(bg));
    draw_text(g, font_cache, label, rc, font_size, true, gdip(kAccentFg),
              Gdiplus::StringAlignmentCenter);
}

void draw_secondary_button(Gdiplus::Graphics& g,
                           FontCache* font_cache,
                           const RECT& rc,
                           std::wstring_view label,
                           float radius,
                           bool hovered,
                           bool pressed,
                           bool disabled,
                           float font_size) {
    if (disabled) {
        fill_round_rect(g, rc, radius, gdip(kBgElevated));
        stroke_round_rect(g, rc, radius, gdip(kBorderSubtle));
        draw_text(g, font_cache, label, rc, font_size, false, gdip(kTextSubtle),
                  Gdiplus::StringAlignmentCenter);
        return;
    }
    const COLORREF bg = pressed ? kBgPressed : (hovered ? kBgHover : kBgControl);
    const COLORREF bd = pressed ? kBorderStrong : (hovered ? kBorderHover : kBorderDefault);
    fill_round_rect(g, rc, radius, gdip(bg));
    stroke_round_rect(g, rc, radius, gdip(bd));
    draw_text(g, font_cache, label, rc, font_size, false, gdip(kTextPrimary),
              Gdiplus::StringAlignmentCenter);
}

void draw_danger_button(Gdiplus::Graphics& g,
                        FontCache* font_cache,
                        const RECT& rc,
                        std::wstring_view label,
                        float radius,
                        bool hovered,
                        bool pressed,
                        bool disabled,
                        float font_size) {
    if (disabled) {
        fill_round_rect(g, rc, radius, gdip(kBgElevated));
        stroke_round_rect(g, rc, radius, gdip(kBorderSubtle));
        draw_text(g, font_cache, label, rc, font_size, false, gdip(kTextSubtle),
                  Gdiplus::StringAlignmentCenter);
        return;
    }
    const COLORREF bg = pressed ? kDangerBgPressed : (hovered ? kDangerBgHover : kDangerBg);
    const COLORREF bd = (hovered || pressed) ? kDanger : kDangerBorder;
    const COLORREF fg = pressed ? kDangerFg : (hovered ? kDangerFgHover : kDangerFg);
    fill_round_rect(g, rc, radius, gdip(bg));
    stroke_round_rect(g, rc, radius, gdip(bd));
    draw_text(g, font_cache, label, rc, font_size, false, gdip(fg),
              Gdiplus::StringAlignmentCenter);
}

void draw_segmented_button(Gdiplus::Graphics& g,
                           FontCache* font_cache,
                           const RECT& rc,
                           std::wstring_view label,
                           bool checked,
                           bool hovered,
                           bool pressed,
                           float font_size) {
    if (checked) {
        const COLORREF bg = pressed ? kAccentPressed : (hovered ? kAccentHover : kAccent);
        fill_round_rect(g, rc, 6.0f, gdip(bg));
        draw_text(g, font_cache, label, rc, font_size, true, gdip(kAccentFg),
                  Gdiplus::StringAlignmentCenter);
    } else {
        const COLORREF bg = pressed ? kBgPressed : (hovered ? kBgHover : kBgControl);
        const COLORREF bd = pressed ? kBorderStrong : (hovered ? kBorderHover : kBorderDefault);
        fill_round_rect(g, rc, 6.0f, gdip(bg));
        stroke_round_rect(g, rc, 6.0f, gdip(bd));
        draw_text(g, font_cache, label, rc, font_size, false, gdip(kTextPrimary),
                  Gdiplus::StringAlignmentCenter);
    }
}

void draw_tile_button(Gdiplus::Graphics& g,
                      FontCache* font_cache,
                      const RECT& rc,
                      std::wstring_view label,
                      float radius,
                      bool hovered,
                      bool pressed,
                      float font_size) {
    const COLORREF bg = pressed ? kBgPressed : (hovered ? kBgHover : kBgControl);
    const COLORREF bd = (hovered || pressed) ? kBorderFocus : kBorderDefault;
    const COLORREF fg = (hovered || pressed) ? kTextPrimary : kTextSecondary;
    fill_round_rect(g, rc, radius, gdip(bg));
    stroke_round_rect(g, rc, radius, gdip(bd));
    draw_text(g, font_cache, label, rc, font_size, false, gdip(fg),
              Gdiplus::StringAlignmentCenter);
}

void draw_close_button(Gdiplus::Graphics& g, const RECT& rc, bool hovered, bool pressed) {
    if (pressed) {
        fill_round_rect(g, rc, 6.0f, gdip(kClosePressed));
    } else if (hovered) {
        fill_round_rect(g, rc, 6.0f, gdip(kCloseHover));
    }
    const float cx = static_cast<float>(rc.left + rc.right) * 0.5f;
    const float cy = static_cast<float>(rc.top + rc.bottom) * 0.5f;
    const float half = 4.5f;
    Gdiplus::Pen pen(gdip((hovered || pressed) ? kTextPrimary : kTextMuted), 1.5f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    g.DrawLine(&pen, cx - half, cy - half, cx + half, cy + half);
    g.DrawLine(&pen, cx + half, cy - half, cx - half, cy + half);
}

void draw_checkbox(Gdiplus::Graphics& g, const RECT& box, bool checked, bool hovered) {
    if (checked) {
        fill_round_rect(g, box, 5.0f, gdip(kAccent));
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
        fill_round_rect(g, box, 5.0f, gdip(hovered ? kBgHover : kBgControl));
        stroke_round_rect(g, box, 5.0f, gdip(hovered ? kBorderHover : kBorderStrong));
    }
}

POINT center_on_parent(HWND parent, int w, int h) {
    RECT pr{};
    if (parent && IsWindow(parent) && GetWindowRect(parent, &pr)) {
        int x = pr.left + (pr.right - pr.left - w) / 2;
        int y = pr.top + (pr.bottom - pr.top - h) / 2;
        HMONITOR mon = MonitorFromRect(&pr, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        if (GetMonitorInfoW(mon, &mi)) {
            x = std::clamp(x, static_cast<int>(mi.rcWork.left), static_cast<int>(mi.rcWork.right) - w);
            y = std::clamp(y, static_cast<int>(mi.rcWork.top), static_cast<int>(mi.rcWork.bottom) - h);
        }
        return {x, y};
    }
    int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
    int y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
    HMONITOR mon = MonitorFromPoint(POINT{x, y}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{sizeof(mi)};
    if (GetMonitorInfoW(mon, &mi)) {
        x = std::clamp(x, static_cast<int>(mi.rcWork.left), static_cast<int>(mi.rcWork.right) - w);
        y = std::clamp(y, static_cast<int>(mi.rcWork.top), static_cast<int>(mi.rcWork.bottom) - h);
    }
    return {x, y};
}

FramelessDialogBase::~FramelessDialogBase() {
    release_backbuffer();
}

HDC FramelessDialogBase::ensure_backbuffer(HDC hdc, int w, int h) {
    if (w <= 0 || h <= 0) return nullptr;
    if (back_dc_ && back_bmp_ && back_w_ == w && back_h_ == h) return back_dc_;
    release_backbuffer();
    back_dc_ = CreateCompatibleDC(hdc);
    back_bmp_ = CreateCompatibleBitmap(hdc, w, h);
    if (back_dc_ && back_bmp_) {
        back_old_bmp_ = SelectObject(back_dc_, back_bmp_);
        back_w_ = w;
        back_h_ = h;
    } else {
        release_backbuffer();
    }
    return back_dc_;
}

void FramelessDialogBase::release_backbuffer() {
    if (back_dc_) {
        if (back_old_bmp_) {
            SelectObject(back_dc_, back_old_bmp_);
            back_old_bmp_ = nullptr;
        }
        if (back_bmp_) {
            DeleteObject(back_bmp_);
            back_bmp_ = nullptr;
        }
        DeleteDC(back_dc_);
        back_dc_ = nullptr;
    }
    back_w_ = 0;
    back_h_ = 0;
}

void FramelessDialogBase::ensure_class(const wchar_t* cls_name, bool dbl_clicks) {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    if (GetClassInfoExW(hInst, cls_name, &wc)) return;
    wc.cbSize = sizeof(wc);
    wc.style = dbl_clicks ? CS_DBLCLKS : 0;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = cls_name;
    RegisterClassExW(&wc);
}

LRESULT CALLBACK FramelessDialogBase::wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = get_window_user_data<FramelessDialogBase>(hwnd);
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        set_window_user_data(hwnd, reinterpret_cast<FramelessDialogBase*>(cs->lpCreateParams));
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
            self->on_destroy(hwnd);
            self->done = true;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool FramelessDialogBase::show_modal(HWND parent,
                                     const wchar_t* cls_name,
                                     int w,
                                     int h,
                                     bool dbl_clicks) {
    return show_modal(parent, cls_name, CW_USEDEFAULT, CW_USEDEFAULT, w, h, dbl_clicks);
}

bool FramelessDialogBase::show_modal(HWND parent,
                                     const wchar_t* cls_name,
                                     int x,
                                     int y,
                                     int w,
                                     int h,
                                     bool dbl_clicks) {
    GdipScope gdip_scope;
    font_cache_ = std::make_unique<FontCache>(kUiFontName);
    struct DialogResourceGuard {
        FramelessDialogBase* self;
        ~DialogResourceGuard() {
            self->release_backbuffer();
            self->font_cache_.reset();
        }
    } res_guard{this};

    ensure_class(cls_name, dbl_clicks);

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

}  // namespace mercy::ui
