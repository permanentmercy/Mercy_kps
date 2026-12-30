#include "toast.hpp"

#include "theme.hpp"
#include "ui_primitives.hpp"

#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>

namespace mercy {
namespace {

using namespace mercy::theme;
using namespace mercy::ui;

constexpr const wchar_t* kToastClassName = L"MercyKPS_ToastWindow";
constexpr UINT_PTR kTimerHold = 1;
constexpr UINT_PTR kTimerFade = 2;
constexpr BYTE kMaxAlpha = 246;
constexpr BYTE kFadeStep = 18;
constexpr UINT kFadeIntervalMs = 16;

HWND g_active_toast = nullptr;

struct ToastState {
    GdipScope gdip_scope;
    std::wstring message;
    int width = 0;
    int height = 0;
    int duration_ms = 1800;
    BYTE alpha = kMaxAlpha;

    HDC mem_dc = nullptr;
    HBITMAP dib_bmp = nullptr;
    HGDIOBJ old_bmp = nullptr;

    ~ToastState() {
        release_surface();
    }

    void release_surface() {
        if (mem_dc) {
            if (old_bmp) {
                SelectObject(mem_dc, old_bmp);
                old_bmp = nullptr;
            }
            if (dib_bmp) {
                DeleteObject(dib_bmp);
                dib_bmp = nullptr;
            }
            DeleteDC(mem_dc);
            mem_dc = nullptr;
        }
    }

    bool render_surface() {
        release_surface();
        if (width <= 0 || height <= 0) return false;

        HDC screen_dc = GetDC(nullptr);
        if (!screen_dc) return false;

        mem_dc = CreateCompatibleDC(screen_dc);
        if (!mem_dc) {
            ReleaseDC(nullptr, screen_dc);
            return false;
        }

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = width;
        bmi.bmiHeader.biHeight = -height;  // top-down 32-bit DIB
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        void* bits = nullptr;
        dib_bmp = CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        ReleaseDC(nullptr, screen_dc);
        if (!dib_bmp || !bits) {
            release_surface();
            return false;
        }

        old_bmp = SelectObject(mem_dc, dib_bmp);

        Gdiplus::Graphics g(mem_dc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));

        const RECT full_rc{0, 0, width, height};
        fill_round_rect(g, full_rc, 8.0f, gdip(kBgElevated, 255));
        stroke_round_rect(g, full_rc, 8.0f, gdip(kBorderStrong, 255), 1.0f);

        const RECT text_rc{16, 0, width - 16, height};
        draw_text(g, message, text_rc, 13.0f, false, gdip(kTextPrimary, 255),
                  Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
        return true;
    }

    void update_layered(HWND hwnd) {
        if (!mem_dc || !hwnd) return;
        POINT pt_src{0, 0};
        SIZE sz{width, height};
        BLENDFUNCTION bf{};
        bf.BlendOp = AC_SRC_OVER;
        bf.BlendFlags = 0;
        bf.SourceConstantAlpha = alpha;
        bf.AlphaFormat = AC_SRC_ALPHA;
        UpdateLayeredWindow(hwnd, nullptr, nullptr, &sz, mem_dc, &pt_src, 0, &bf, ULW_ALPHA);
    }
};

SIZE measure_toast(const std::wstring& message) {
    GdipScope gdip_scope;
    HDC screen_dc = GetDC(nullptr);
    int w = 180;
    int h = 38;
    if (screen_dc) {
        Gdiplus::Graphics g(screen_dc);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        Gdiplus::FontFamily family(kUiFontName);
        Gdiplus::Font font(&family, 13.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::StringFormat fmt;
        fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        Gdiplus::RectF layout(0.0f, 0.0f, 520.0f, 64.0f);
        Gdiplus::RectF bounds;
        if (g.MeasureString(message.c_str(), static_cast<INT>(message.size()),
                            &font, layout, &fmt, &bounds) == Gdiplus::Ok) {
            w = static_cast<int>(std::ceil(bounds.Width)) + 36;
            h = static_cast<int>(std::ceil(bounds.Height)) + 18;
        }
        ReleaseDC(nullptr, screen_dc);
    }
    w = std::clamp(w, 120, 560);
    h = std::clamp(h, 36, 64);
    return SIZE{w, h};
}

POINT compute_toast_position(HWND parent, int w, int h) {
    RECT pr{};
    if (parent && IsWindow(parent) && GetWindowRect(parent, &pr)) {
        int x = pr.left + ((pr.right - pr.left) - w) / 2;
        int y = pr.bottom - h - 24;
        HMONITOR mon = MonitorFromRect(&pr, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        if (GetMonitorInfoW(mon, &mi)) {
            x = std::clamp(x, static_cast<int>(mi.rcWork.left) + 8,
                           static_cast<int>(mi.rcWork.right) - w - 8);
            y = std::clamp(y, static_cast<int>(mi.rcWork.top) + 8,
                           static_cast<int>(mi.rcWork.bottom) - h - 8);
        }
        return POINT{x, y};
    }

    RECT work{};
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) {
        work.left = 0;
        work.top = 0;
        work.right = GetSystemMetrics(SM_CXSCREEN);
        work.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    int x = work.left + ((work.right - work.left) - w) / 2;
    int y = work.bottom - h - 48;
    return POINT{x, y};
}

LRESULT CALLBACK toast_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* state = reinterpret_cast<ToastState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (!state) return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_TIMER:
            if (wParam == kTimerHold) {
                KillTimer(hwnd, kTimerHold);
                SetTimer(hwnd, kTimerFade, kFadeIntervalMs, nullptr);
                return 0;
            }
            if (wParam == kTimerFade) {
                if (state->alpha <= kFadeStep) {
                    KillTimer(hwnd, kTimerFade);
                    DestroyWindow(hwnd);
                } else {
                    state->alpha = static_cast<BYTE>(state->alpha - kFadeStep);
                    state->update_layered(hwnd);
                }
                return 0;
            }
            break;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_DESTROY:
            KillTimer(hwnd, kTimerHold);
            KillTimer(hwnd, kTimerFade);
            if (g_active_toast == hwnd) {
                g_active_toast = nullptr;
            }
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            delete state;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ensure_toast_class() {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    if (GetClassInfoExW(hInst, kToastClassName, &wc)) return;
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = toast_wnd_proc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kToastClassName;
    RegisterClassExW(&wc);
}

}  // namespace

void show_toast(HWND parent, const std::wstring& message, int duration_ms) {
    if (message.empty()) return;

    if (g_active_toast && IsWindow(g_active_toast)) {
        DestroyWindow(g_active_toast);
        g_active_toast = nullptr;
    }

    ensure_toast_class();

    const SIZE sz = measure_toast(message);
    const POINT pos = compute_toast_position(parent, sz.cx, sz.cy);

    auto state = std::make_unique<ToastState>();
    state->message = message;
    state->width = sz.cx;
    state->height = sz.cy;
    state->duration_ms = std::max(300, duration_ms);
    state->alpha = kMaxAlpha;

    if (!state->render_surface()) {
        return;
    }

    constexpr DWORD kExStyle = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW |
                               WS_EX_NOACTIVATE | WS_EX_TRANSPARENT;
    ToastState* raw_state = state.release();
    HWND hwnd = CreateWindowExW(
        kExStyle,
        kToastClassName,
        L"",
        WS_POPUP,
        pos.x, pos.y, sz.cx, sz.cy,
        nullptr,
        nullptr,
        GetModuleHandleW(nullptr),
        raw_state);
    if (!hwnd) {
        delete raw_state;
        return;
    }

    g_active_toast = hwnd;
    raw_state->update_layered(hwnd);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    SetTimer(hwnd, kTimerHold, static_cast<UINT>(raw_state->duration_ms), nullptr);
}

}  // namespace mercy
