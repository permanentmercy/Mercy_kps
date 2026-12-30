#include "editor_window.hpp"

#include "color_picker_dialog.hpp"
#include "dialogs.hpp"
#include "i18n.hpp"
#include "theme.hpp"
#include "ui_primitives.hpp"

#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <string_view>
#include <unordered_map>

namespace mercy {

namespace {

using namespace mercy::theme;
using namespace mercy::ui;

constexpr const wchar_t* kEditorClass = L"MercyKPS_EditorWindow";

constexpr int kTitleBarH = 44;
constexpr int kSidebarW = 260;
constexpr int kInspectorW = 320;
constexpr int kOuterPadX = 14;
constexpr int kOuterPadTop = 12;
constexpr int kOuterPadBottom = 14;
constexpr int kPaneGap = 12;
constexpr int kInspectorInset = 10;
constexpr int kCanvasPadX = 28;
constexpr int kCanvasPadY = 28;
constexpr int kResizeBorder = 6;

// Control IDs
enum CtrlId : int {
    kCtrlNone = 0,
    // Titlebar
    kCtrlSettings = 10,
    kCtrlProfilePill = 11,
    kCtrlOverlayToggle = 12,
    kCtrlMin = 13,
    kCtrlMax = 14,
    kCtrlClose = 15,

    // Sidebar
    kCtrlListener = 100,
    kCtrlRainEnable = 101,
    kCtrlRainSpeed = 102,
    kCtrlRainFade = 103,
    kCtrlRainUp = 104,
    kCtrlRainDown = 105,
    kCtrlShowGrid = 106,
    kCtrlClickThrough = 107,
    kCtrlGridSize = 108,
    kCtrlKeySpacing = 109,
    kCtrlAddKey = 110,
    kCtrlProfiles = 111,

    // Inspector
    kCtrlInspClose = 200,
    kCtrlColorBg = 201,
    kCtrlColorPressed = 202,
    kCtrlColorRain = 203,
    kCtrlColorBorder = 204,
    kCtrlColorText = 205,
    kCtrlKeyWidth = 206,
    kCtrlKeyHeight = 207,
    kCtrlBorderWidth = 208,
    kCtrlCornerRadius = 209,
    kCtrlFontSize = 210,
    kCtrlShowCounter = 211,
    kCtrlResetCounter = 212,
    kCtrlVizAudio = 213,
    kCtrlVizKps = 214,
    kCtrlVizBars = 215,
    kCtrlVizWave = 216,
    kCtrlVizLed = 217,
    kCtrlVizMirror = 218,
    kCtrlDeleteKey = 219,
};

constexpr int kEditLabelId = 4001;
constexpr int kEditKeyCodeId = 4002;
constexpr UINT_PTR kSaveDebounceTimerId = 1001;
constexpr UINT kCtxEdit = 5001;
constexpr UINT kCtxFormatPainter = 5002;
constexpr UINT kCtxDelete = 5003;

void draw_settings_gear(Gdiplus::Graphics& g, const RECT& rc, Gdiplus::Color stroke) {
    const float cx = (static_cast<float>(rc.left) + static_cast<float>(rc.right)) * 0.5f;
    const float cy = (static_cast<float>(rc.top) + static_cast<float>(rc.bottom)) * 0.5f;
    constexpr float kIconSize = 18.0f;
    constexpr float kScale = kIconSize / 24.0f;

    static const std::array<Gdiplus::PointF, 32> kGearOffsets = []() {
        constexpr float kPi = 3.14159265358979323846f;
        constexpr float r_root = 7.1f * kScale;
        constexpr float r_tip = 9.8f * kScale;
        std::array<Gdiplus::PointF, 32> out{};
        for (int i = 0; i < 8; ++i) {
            const float a = static_cast<float>(i) * (kPi * 0.25f);
            const float angles[4] = {a - 0.25f, a - 0.14f, a + 0.14f, a + 0.25f};
            const float radii[4] = {r_root, r_tip, r_tip, r_root};
            for (int j = 0; j < 4; ++j) {
                out[static_cast<size_t>(i * 4 + j)] = Gdiplus::PointF(
                    std::cos(angles[j]) * radii[j],
                    std::sin(angles[j]) * radii[j]);
            }
        }
        return out;
    }();

    Gdiplus::Pen pen(stroke, 1.8f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);

    // Center circle r=3 in 24x24 viewBox
    const float r_inner = 3.0f * kScale;
    g.DrawEllipse(&pen, cx - r_inner, cy - r_inner, r_inner * 2.0f, r_inner * 2.0f);

    // 8-tooth gear outer contour in 24x24 viewBox
    Gdiplus::PointF pts[32];
    for (size_t i = 0; i < 32; ++i) {
        pts[i].X = cx + kGearOffsets[i].X;
        pts[i].Y = cy + kGearOffsets[i].Y;
    }
    g.DrawPolygon(&pen, pts, 32);
}

void draw_checkbox_row(Gdiplus::Graphics& g, EditorFontCache* font_cache, const RECT& row,
                       const std::wstring& label, bool checked, bool hovered) {
    const int cy = (static_cast<int>(row.top) + static_cast<int>(row.bottom)) / 2;
    RECT box{row.left, cy - 8, row.left + 17, cy + 9};
    if (checked) {
        fill_round_rect(g, box, 5.0f, gdip(kAccent));
        Gdiplus::Pen pen(gdip(kAccentFg), 1.6f);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        Gdiplus::PointF pts[3] = {
            {static_cast<float>(box.left) + 3.8f, static_cast<float>(box.top) + 8.8f},
            {static_cast<float>(box.left) + 7.2f, static_cast<float>(box.top) + 12.2f},
            {static_cast<float>(box.left) + 13.2f, static_cast<float>(box.top) + 4.8f},
        };
        g.DrawLines(&pen, pts, 3);
    } else {
        fill_round_rect(g, box, 5.0f, gdip(kBgBase));
        stroke_round_rect(g, box, 5.0f, gdip(hovered ? kTextMuted : kBorderStrong));
    }
    RECT txt{box.right + 9, row.top, row.right, row.bottom};
    draw_text(g, font_cache, label, txt, 13.0f, false, gdip(kTextSecondary));
}

void draw_slider_row(Gdiplus::Graphics& g, EditorFontCache* font_cache, const RECT& area,
                     const std::wstring& label, int value, int min_v, int max_v, bool hovered, bool active) {
    RECT lbl_rc{area.left, area.top, area.right - 44, area.top + 18};
    RECT val_rc{area.right - 44, area.top, area.right, area.top + 18};
    draw_text(g, font_cache, label, lbl_rc, 12.0f, false, gdip(kTextMuted));
    draw_text(g, font_cache, std::to_wstring(value), val_rc, 12.0f, true, gdip(kTextPrimary), Gdiplus::StringAlignmentFar);

    const int track_y = static_cast<int>(area.top) + 28;
    RECT track{area.left + 8, track_y - 2, area.right - 8, track_y + 2};
    fill_round_rect(g, track, 2.0f, gdip(kBorderDefault));

    float t = (max_v > min_v)
                  ? std::clamp(static_cast<float>(value - min_v) / static_cast<float>(max_v - min_v), 0.0f, 1.0f)
                  : 0.0f;
    const int track_w = std::max(0, static_cast<int>(track.right - track.left));
    const int thumb_x = static_cast<int>(track.left) + static_cast<int>(std::lround(t * static_cast<float>(track_w)));
    if (thumb_x > static_cast<int>(track.left)) {
        RECT fill_rc{track.left, track.top, static_cast<LONG>(thumb_x), track.bottom};
        fill_round_rect(g, fill_rc, 2.0f, gdip(kAccent));
    }

    const float fx = static_cast<float>(thumb_x);
    const float fy = static_cast<float>(track_y);
    if (hovered || active) {
        constexpr float kHaloR = 11.0f;
        Gdiplus::SolidBrush halo_br(Gdiplus::Color(36, 250, 250, 250));
        g.FillEllipse(&halo_br, fx - kHaloR, fy - kHaloR, kHaloR * 2.0f, kHaloR * 2.0f);
    }

    constexpr float kThumbR = 7.0f;
    Gdiplus::SolidBrush thumb_br(gdip(kAccent));
    g.FillEllipse(&thumb_br, fx - kThumbR, fy - kThumbR, kThumbR * 2.0f, kThumbR * 2.0f);
    Gdiplus::Pen thumb_pen(gdip(kBgBase), 1.2f);
    g.DrawEllipse(&thumb_pen, fx - kThumbR, fy - kThumbR, kThumbR * 2.0f, kThumbR * 2.0f);
}

void draw_visualizer_preview(Gdiplus::Graphics& g, const KeyItem& key, const RECT& rc) {
    const int pad = std::max(4, key.border_width + 3);
    const int ix = rc.left + pad;
    const int iy = rc.top + pad;
    const int iw = std::max(8, static_cast<int>(rc.right - rc.left) - pad * 2);
    const int ih = std::max(8, static_cast<int>(rc.bottom - rc.top) - pad * 2);

    const int bars = std::clamp(key.viz_bar_count > 0 ? key.viz_bar_count : 16, 6, 32);
    auto lerp_col = [&](float t) -> Gdiplus::Color {
        const auto& a = key.viz_color_start;
        const auto& b = key.viz_color_end;
        BYTE cr = static_cast<BYTE>(std::clamp(static_cast<int>(a.r + (b.r - a.r) * t), 0, 255));
        BYTE cg = static_cast<BYTE>(std::clamp(static_cast<int>(a.g + (b.g - a.g) * t), 0, 255));
        BYTE cb = static_cast<BYTE>(std::clamp(static_cast<int>(a.b + (b.b - a.b) * t), 0, 255));
        BYTE ca = static_cast<BYTE>(std::clamp(static_cast<int>(a.a + (b.a - a.a) * t), 120, 255));
        return Gdiplus::Color(ca, cr, cg, cb);
    };

    auto sample_height = [&](int i) -> float {
        float u = (bars > 1) ? static_cast<float>(i) / static_cast<float>(bars - 1) : 0.5f;
        if (key.viz_mirror) u = std::abs(u - 0.5f) * 2.0f;
        float v = 0.25f + 0.65f * std::abs(std::sin(u * 4.2f + 0.7f)) * (0.65f + 0.35f * std::cos(u * 7.5f));
        return std::clamp(v, 0.15f, 0.95f);
    };

    if (key.viz_style == "wave") {
        std::vector<Gdiplus::PointF> pts;
        pts.reserve(static_cast<size_t>(bars));
        for (int i = 0; i < bars; ++i) {
            float u = (bars > 1) ? static_cast<float>(i) / static_cast<float>(bars - 1) : 0.5f;
            float px = ix + u * iw;
            float py = iy + ih - sample_height(i) * ih;
            pts.emplace_back(px, py);
        }
        Gdiplus::Pen pen(lerp_col(0.5f), 2.0f);
        if (pts.size() >= 2) {
            g.DrawCurve(&pen, pts.data(), static_cast<INT>(pts.size()));
        }
        return;
    }

    const float gap = 2.0f;
    const float bw = std::max(2.0f, (iw - gap * (bars - 1)) / static_cast<float>(bars));
    for (int i = 0; i < bars; ++i) {
        float t = (bars > 1) ? static_cast<float>(i) / static_cast<float>(bars - 1) : 0.5f;
        float bh = sample_height(i) * ih;
        float bx = ix + i * (bw + gap);
        float by = iy + ih - bh;
        Gdiplus::SolidBrush br(lerp_col(t));
        if (key.viz_style == "led") {
            const float seg_h = 3.0f;
            const float seg_gap = 2.0f;
            for (float sy = iy + ih - seg_h; sy >= by; sy -= (seg_h + seg_gap)) {
                g.FillRectangle(&br, bx, sy, bw, seg_h);
            }
        } else {
            g.FillRectangle(&br, bx, by, bw, bh);
        }
    }
}

void draw_close_x(Gdiplus::Graphics& g, const RECT& rc, bool hovered, bool pressed, float radius = 0.0f) {
    if (pressed) {
        fill_round_rect(g, rc, radius, gdip(kClosePressed));
    } else if (hovered) {
        fill_round_rect(g, rc, radius, gdip(kCloseHover));
    }
    const float cx = (static_cast<float>(rc.left) + static_cast<float>(rc.right)) * 0.5f;
    const float cy = (static_cast<float>(rc.top) + static_cast<float>(rc.bottom)) * 0.5f;
    const float half = 4.5f;
    Gdiplus::Pen pen(gdip(kTextPrimary), 1.5f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    g.DrawLine(&pen, cx - half, cy - half, cx + half, cy + half);
    g.DrawLine(&pen, cx + half, cy - half, cx - half, cy + half);
}

}  // namespace

struct EditorWindow::CheckerBrushCache {
    std::unique_ptr<Gdiplus::Bitmap> bmp;
    std::unique_ptr<Gdiplus::TextureBrush> brush;

    CheckerBrushCache() {
        constexpr int kCell = 5;
        constexpr int kTile = kCell * 2;
        bmp = std::make_unique<Gdiplus::Bitmap>(kTile, kTile, PixelFormat32bppARGB);
        if (bmp && bmp->GetLastStatus() == Gdiplus::Ok) {
            Gdiplus::Graphics tg(bmp.get());
            Gdiplus::SolidBrush c1(gdip(kCheckerLight));
            Gdiplus::SolidBrush c2(gdip(kCheckerDark));
            tg.FillRectangle(&c1, 0, 0, kCell, kCell);
            tg.FillRectangle(&c2, kCell, 0, kCell, kCell);
            tg.FillRectangle(&c2, 0, kCell, kCell, kCell);
            tg.FillRectangle(&c1, kCell, kCell, kCell, kCell);
            brush = std::make_unique<Gdiplus::TextureBrush>(bmp.get(), Gdiplus::WrapModeTile);
        }
    }
};

EditorWindow::EditorWindow(const std::filesystem::path& base_dir,
                           AppConfig& cfg,
                           OverlayWindow& overlay,
                           InputHook& hook)
    : base_dir_(base_dir), cfg_(cfg), overlay_(overlay), hook_(hook) {}

EditorWindow::~EditorWindow() { destroy(); }

bool EditorWindow::create(HINSTANCE hInstance) {
    if (hwnd_) return true;

    Gdiplus::GdiplusStartupInput gdip_in;
    Gdiplus::GdiplusStartup(&gdip_token_, &gdip_in, nullptr);
    font_cache_ = std::make_unique<EditorFontCache>(kUiFontName);

    WNDCLASSEXW wc{};
    if (!GetClassInfoExW(hInstance, kEditorClass, &wc)) {
        wc.cbSize = sizeof(wc);
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = wnd_proc;
        wc.hInstance = hInstance;
        wc.hIcon = LoadIconW(hInstance, L"IDI_APP_ICON");
        wc.hIconSm = wc.hIcon;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kEditorClass;
        RegisterClassExW(&wc);
    }

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int init_w = std::max(760, cfg_.control_window.width);
    const int init_h = std::max(520, cfg_.control_window.height);
    int init_x = static_cast<int>(work.left) + (static_cast<int>(work.right - work.left) - init_w) / 2;
    int init_y = static_cast<int>(work.top) + (static_cast<int>(work.bottom - work.top) - init_h) / 2;
    if (cfg_.control_window.x >= 0 && cfg_.control_window.y >= 0) {
        RECT desired{
            cfg_.control_window.x,
            cfg_.control_window.y,
            cfg_.control_window.x + init_w,
            cfg_.control_window.y + init_h,
        };
        HMONITOR mon = MonitorFromRect(&desired, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) {
            const int min_x = static_cast<int>(mi.rcWork.left);
            const int min_y = static_cast<int>(mi.rcWork.top);
            const int max_x = std::max(min_x, static_cast<int>(mi.rcWork.right) - init_w);
            const int max_y = std::max(min_y, static_cast<int>(mi.rcWork.bottom) - init_h);
            init_x = std::clamp(cfg_.control_window.x, min_x, max_x);
            init_y = std::clamp(cfg_.control_window.y, min_y, max_y);
        } else {
            init_x = cfg_.control_window.x;
            init_y = cfg_.control_window.y;
        }
    }

    hwnd_ = CreateWindowExW(
        WS_EX_APPWINDOW,
        kEditorClass,
        L"MercyKPS",
        WS_POPUP | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_CLIPCHILDREN,
        init_x, init_y, init_w, init_h,
        nullptr, nullptr, hInstance, this);
    if (!hwnd_) return false;

    enable_dwm_rounded_corners(hwnd_);

    edit_font_ = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, kUiFontName);
    edit_bg_brush_ = CreateSolidBrush(kBgBase);

    edit_label_ = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | ES_AUTOHSCROLL,
        0, 0, 100, 24,
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditLabelId)), hInstance, nullptr);
    edit_keycode_ = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | ES_AUTOHSCROLL,
        0, 0, 100, 24,
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditKeyCodeId)), hInstance, nullptr);

    if (edit_label_) SendMessageW(edit_label_, WM_SETFONT, reinterpret_cast<WPARAM>(edit_font_), FALSE);
    if (edit_keycode_) SendMessageW(edit_keycode_, WM_SETFONT, reinterpret_cast<WPARAM>(edit_font_), FALSE);

    update_profile_label();
    recompute_layout();
    return true;
}

void EditorWindow::show_and_focus() {
    if (!hwnd_) return;
    if (first_show_) {
        first_show_ = false;
        ShowWindow(hwnd_, cfg_.control_window.maximized ? SW_SHOWMAXIMIZED : SW_SHOW);
    } else if (IsIconic(hwnd_)) {
        ShowWindow(hwnd_, SW_RESTORE);
    } else {
        ShowWindow(hwnd_, SW_SHOW);
    }
    SetForegroundWindow(hwnd_);
    update_profile_label();
    recompute_layout();
    sync_edit_controls();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void EditorWindow::capture_window_geometry() {
    if (!hwnd_ || !IsWindow(hwnd_)) return;
    WINDOWPLACEMENT wp{};
    wp.length = sizeof(wp);
    if (!GetWindowPlacement(hwnd_, &wp)) return;
    const RECT& nr = wp.rcNormalPosition;
    const int nw = static_cast<int>(nr.right - nr.left);
    const int nh = static_cast<int>(nr.bottom - nr.top);
    if (nw >= 760 && nh >= 520) {
        cfg_.control_window.x = static_cast<int>(nr.left);
        cfg_.control_window.y = static_cast<int>(nr.top);
        cfg_.control_window.width = nw;
        cfg_.control_window.height = nh;
    }
    cfg_.control_window.maximized = (IsZoomed(hwnd_) != FALSE);
}

void EditorWindow::invalidate_ctrl_panel(int ctrl_id) {
    if (!hwnd_ || ctrl_id == kCtrlNone) return;
    if (ctrl_id >= 10 && ctrl_id < 100) {
        InvalidateRect(hwnd_, &rc_titlebar_, FALSE);
    } else if (ctrl_id >= 100 && ctrl_id < 200) {
        InvalidateRect(hwnd_, &rc_sidebar_, FALSE);
    } else if (ctrl_id >= 200 && ctrl_id < 300) {
        InvalidateRect(hwnd_, &rc_inspector_, FALSE);
    } else {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void EditorWindow::update_profile_label() {
    if (cached_profile_path_ == cfg_.last_profile && !cached_profile_label_.empty()) return;
    cached_profile_path_ = cfg_.last_profile;
    std::wstring stem = std::filesystem::path(I18n::utf8_to_wide(cfg_.last_profile)).stem().wstring();
    if (stem.empty()) stem = L"default";
    cached_profile_label_ = L"\u25CF " + stem;
}

void EditorWindow::ensure_backbuffer(HDC hdc, int w, int h) {
    if (back_dc_ && back_bmp_ && back_w_ == w && back_h_ == h) return;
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
}

void EditorWindow::release_backbuffer() {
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

void EditorWindow::destroy() {
    flush_debounced_save();
    if (hwnd_) {
        if (!first_show_) {
            capture_window_geometry();
            save_app_config_state(base_dir_, cfg_);
        }
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    edit_label_ = nullptr;
    edit_keycode_ = nullptr;
    release_backbuffer();
    if (edit_font_) {
        DeleteObject(edit_font_);
        edit_font_ = nullptr;
    }
    if (edit_bg_brush_) {
        DeleteObject(edit_bg_brush_);
        edit_bg_brush_ = nullptr;
    }
    checker_cache_.reset();
    font_cache_.reset();
    if (gdip_token_) {
        Gdiplus::GdiplusShutdown(gdip_token_);
        gdip_token_ = 0;
    }
}

void EditorWindow::set_force_close(bool force) { force_close_ = force; }

LRESULT CALLBACK EditorWindow::wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<EditorWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<EditorWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
        return TRUE;
    }
    if (self) return self->handle_message(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

KeyItem* EditorWindow::primary_selected_key() {
    if (selected_indices_.empty()) return nullptr;
    size_t idx = *selected_indices_.begin();
    if (idx >= cfg_.keys.size()) return nullptr;
    return &cfg_.keys[idx];
}

const KeyItem* EditorWindow::primary_selected_key() const {
    if (selected_indices_.empty()) return nullptr;
    size_t idx = *selected_indices_.begin();
    if (idx >= cfg_.keys.size()) return nullptr;
    return &cfg_.keys[idx];
}

RECT EditorWindow::key_canvas_rect(const KeyItem& key) const {
    RectI r = compute_key_display_rect(key, cfg_.display.grid_size, cfg_.display.key_spacing);
    int left = rc_canvas_.left + kCanvasPadX + r.x;
    int top = rc_canvas_.top + kCanvasPadY + r.y;
    return {left, top, left + r.w, top + r.h};
}

int EditorWindow::hit_test_control(int x, int y) const {
    for (auto it = controls_.rbegin(); it != controls_.rend(); ++it) {
        if (pt_in_rect(x, y, it->rc)) return it->id;
    }
    return kCtrlNone;
}

int EditorWindow::hit_test_canvas_key(int x, int y) const {
    if (!pt_in_rect(x, y, rc_canvas_)) return -1;
    if (is_inspector_visible() && pt_in_rect(x, y, rc_inspector_)) return -1;
    for (int i = static_cast<int>(cfg_.keys.size()) - 1; i >= 0; --i) {
        RECT r = key_canvas_rect(cfg_.keys[static_cast<size_t>(i)]);
        if (pt_in_rect(x, y, r)) return i;
    }
    return -1;
}

void EditorWindow::recompute_layout() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    client_w_ = std::max(1, static_cast<int>(rc.right - rc.left));
    client_h_ = std::max(1, static_cast<int>(rc.bottom - rc.top));

    const bool show_insp = is_inspector_visible();
    const int body_top = kTitleBarH + kOuterPadTop;
    const int body_bottom = std::max(body_top + 1, client_h_ - kOuterPadBottom);
    const int sb_right = kOuterPadX + kSidebarW;
    const int cv_left = sb_right + kPaneGap;
    const int cv_right = std::max(cv_left + 1, client_w_ - kOuterPadX);

    rc_titlebar_ = {0, 0, client_w_, kTitleBarH};
    rc_sidebar_ = {kOuterPadX, body_top, sb_right, body_bottom};
    rc_canvas_ = {cv_left, body_top, cv_right, body_bottom};

    if (show_insp) {
        const int insp_right = std::max(cv_left + 1, cv_right - kInspectorInset);
        const int insp_left = std::max(cv_left + kInspectorInset, insp_right - kInspectorW);
        const int insp_top = body_top + kInspectorInset;
        const int insp_bottom = std::max(insp_top + 1, body_bottom - kInspectorInset);
        rc_inspector_ = {insp_left, insp_top, insp_right, insp_bottom};
    } else {
        rc_inspector_ = {cv_right, body_top, cv_right, body_bottom};
    }

    controls_.clear();
    auto add_ctrl = [&](int id, RECT r) { controls_.push_back({id, r, r}); };
    auto add_clipped_ctrl = [&](int id, RECT r, const RECT& clip) {
        RECT hit{};
        if (IntersectRect(&hit, &r, &clip)) {
            controls_.push_back({id, hit, r});
        }
    };

    // Titlebar controls (44px tall)
    add_ctrl(kCtrlSettings, {0, 0, 48, kTitleBarH});
    add_ctrl(kCtrlProfilePill, {136, 10, 260, 34});

    const int close_l = client_w_ - 46;
    const int max_l = close_l - 46;
    const int min_l = max_l - 46;
    const int ov_r = min_l - 12;
    const int ov_l = ov_r - 112;
    add_ctrl(kCtrlOverlayToggle, {ov_l, 10, ov_r, 34});
    add_ctrl(kCtrlMin, {min_l, 0, max_l, kTitleBarH});
    add_ctrl(kCtrlMax, {max_l, 0, close_l, kTitleBarH});
    add_ctrl(kCtrlClose, {close_l, 0, client_w_, kTitleBarH});

    // Clamp sidebar scroll BEFORE populating sidebar controls
    // Card 1 (46) + 12 + Card 2 (184) + 12 + Card 3 (176) + 12 + AddKey (38) + 10 + Profiles (36) + 4
    sidebar_content_h_ = (46 + 12) + (184 + 12) + (176 + 12) + (38 + 10) + 36 + 4;
    const int sb_view = std::max(1, static_cast<int>(rc_sidebar_.bottom - rc_sidebar_.top));
    sidebar_scroll_ = std::clamp(sidebar_scroll_, 0, std::max(0, sidebar_content_h_ - sb_view));

    // Sidebar controls (scrollable, clipped to rc_sidebar_)
    int sy = static_cast<int>(rc_sidebar_.top) - sidebar_scroll_;
    const int sx = static_cast<int>(rc_sidebar_.left);
    const int sw = static_cast<int>(rc_sidebar_.right - rc_sidebar_.left);

    // General card (h=46)
    add_clipped_ctrl(kCtrlListener, {sx + 12, sy + 9, sx + sw - 12, sy + 37}, rc_sidebar_);
    sy += 46 + 12;

    // Rain card (h=184)
    add_clipped_ctrl(kCtrlRainEnable, {sx + 12, sy + 10, sx + sw - 12, sy + 38}, rc_sidebar_);
    add_clipped_ctrl(kCtrlRainSpeed, {sx + 12, sy + 44, sx + sw - 12, sy + 86}, rc_sidebar_);
    add_clipped_ctrl(kCtrlRainFade, {sx + 12, sy + 90, sx + sw - 12, sy + 118}, rc_sidebar_);
    const int seg_w = (sw - 30) / 2;
    add_clipped_ctrl(kCtrlRainUp, {sx + 12, sy + 144, sx + 12 + seg_w, sy + 172}, rc_sidebar_);
    add_clipped_ctrl(kCtrlRainDown, {sx + 12 + seg_w + 6, sy + 144, sx + sw - 12, sy + 172}, rc_sidebar_);
    sy += 184 + 12;

    // Display card (h=176)
    add_clipped_ctrl(kCtrlShowGrid, {sx + 12, sy + 10, sx + sw - 12, sy + 38}, rc_sidebar_);
    add_clipped_ctrl(kCtrlClickThrough, {sx + 12, sy + 42, sx + sw - 12, sy + 70}, rc_sidebar_);
    add_clipped_ctrl(kCtrlGridSize, {sx + 12, sy + 76, sx + sw - 12, sy + 118}, rc_sidebar_);
    add_clipped_ctrl(kCtrlKeySpacing, {sx + 12, sy + 124, sx + sw - 12, sy + 166}, rc_sidebar_);
    sy += 176 + 12;

    // Action buttons
    add_clipped_ctrl(kCtrlAddKey, {sx, sy, sx + sw, sy + 38}, rc_sidebar_);
    sy += 38 + 10;
    add_clipped_ctrl(kCtrlProfiles, {sx, sy, sx + sw, sy + 36}, rc_sidebar_);

    // Inspector controls (floating card, scrollable body)
    if (show_insp) {
        const KeyItem* pk = primary_selected_key();
        const int ix = static_cast<int>(rc_inspector_.left) + 14;
        const int iw = std::max(1, static_cast<int>(rc_inspector_.right - rc_inspector_.left) - 28);
        const int insp_hdr_bottom = static_cast<int>(rc_inspector_.top) + 42;

        add_ctrl(kCtrlInspClose, {
            rc_inspector_.right - 36,
            rc_inspector_.top + 7,
            rc_inspector_.right - 8,
            rc_inspector_.top + 35,
        });

        const bool show_code = pk && pk->key_type == "normal" && selected_indices_.size() == 1;
        const bool show_viz = pk && pk->key_type == "kps_visualizer";

        // Clamp inspector scroll BEFORE populating inspector controls and positioning edit boxes
        inspector_content_h_ = 10 + 58 + (show_code ? 58 : 0) + 196 + 226 + 78 + (show_viz ? 154 : 0) + 48;
        const int insp_view = std::max(1, static_cast<int>(rc_inspector_.bottom) - insp_hdr_bottom);
        inspector_scroll_ = std::clamp(inspector_scroll_, 0, std::max(0, inspector_content_h_ - insp_view));

        const RECT insp_clip{rc_inspector_.left + 1, insp_hdr_bottom, rc_inspector_.right - 1, rc_inspector_.bottom - 1};
        int iy = insp_hdr_bottom + 10 - inspector_scroll_;

        // Label edit box space (58px)
        RECT rc_lbl_edit{ix, iy + 20, ix + iw, iy + 50};
        iy += 58;

        // KeyCode edit box space (only for single-selected normal keys)
        RECT rc_code_edit{};
        if (show_code) {
            rc_code_edit = {ix, iy + 20, ix + iw, iy + 50};
            iy += 58;
        }

        // Color swatches: 5 full-width 30px-tall rows (label on left, ColorButton on right)
        constexpr int kSwatchLblW = 86;
        constexpr int kSwatchRowH = 30;
        constexpr int kSwatchGap = 8;
        const int btn_x = ix + kSwatchLblW;
        add_clipped_ctrl(kCtrlColorBg, {btn_x, iy, ix + iw, iy + kSwatchRowH}, insp_clip);
        iy += kSwatchRowH + kSwatchGap;
        add_clipped_ctrl(kCtrlColorPressed, {btn_x, iy, ix + iw, iy + kSwatchRowH}, insp_clip);
        iy += kSwatchRowH + kSwatchGap;
        add_clipped_ctrl(kCtrlColorRain, {btn_x, iy, ix + iw, iy + kSwatchRowH}, insp_clip);
        iy += kSwatchRowH + kSwatchGap;
        add_clipped_ctrl(kCtrlColorBorder, {btn_x, iy, ix + iw, iy + kSwatchRowH}, insp_clip);
        iy += kSwatchRowH + kSwatchGap;
        add_clipped_ctrl(kCtrlColorText, {btn_x, iy, ix + iw, iy + kSwatchRowH}, insp_clip);
        iy += kSwatchRowH + kSwatchGap + 6;

        // Sliders
        add_clipped_ctrl(kCtrlKeyWidth, {ix, iy, ix + iw, iy + 42}, insp_clip);
        iy += 44;
        add_clipped_ctrl(kCtrlKeyHeight, {ix, iy, ix + iw, iy + 42}, insp_clip);
        iy += 44;
        add_clipped_ctrl(kCtrlBorderWidth, {ix, iy, ix + iw, iy + 42}, insp_clip);
        iy += 44;
        add_clipped_ctrl(kCtrlCornerRadius, {ix, iy, ix + iw, iy + 42}, insp_clip);
        iy += 44;
        add_clipped_ctrl(kCtrlFontSize, {ix, iy, ix + iw, iy + 42}, insp_clip);
        iy += 50;

        // Counter checkbox & reset button
        add_clipped_ctrl(kCtrlShowCounter, {ix, iy, ix + iw, iy + 28}, insp_clip);
        iy += 34;
        add_clipped_ctrl(kCtrlResetCounter, {ix, iy, ix + iw, iy + 32}, insp_clip);
        iy += 44;

        // Visualizer section
        if (show_viz) {
            iy += 20;  // source label
            const int half_w = (iw - 6) / 2;
            add_clipped_ctrl(kCtrlVizAudio, {ix, iy, ix + half_w, iy + 28}, insp_clip);
            add_clipped_ctrl(kCtrlVizKps, {ix + half_w + 6, iy, ix + iw, iy + 28}, insp_clip);
            iy += 38;

            iy += 20;  // style label
            const int third_w = (iw - 12) / 3;
            add_clipped_ctrl(kCtrlVizBars, {ix, iy, ix + third_w, iy + 28}, insp_clip);
            add_clipped_ctrl(kCtrlVizWave, {ix + third_w + 6, iy, ix + third_w * 2 + 6, iy + 28}, insp_clip);
            add_clipped_ctrl(kCtrlVizLed, {ix + (third_w + 6) * 2, iy, ix + iw, iy + 28}, insp_clip);
            iy += 38;

            add_clipped_ctrl(kCtrlVizMirror, {ix, iy, ix + iw, iy + 28}, insp_clip);
            iy += 38;
        }

        // Delete button
        add_clipped_ctrl(kCtrlDeleteKey, {ix, iy, ix + iw, iy + 34}, insp_clip);

        // Position Win32 EDIT controls if within visible inspector viewport
        if (edit_label_) {
            if (rc_lbl_edit.top >= insp_hdr_bottom + 2 && rc_lbl_edit.bottom <= rc_inspector_.bottom - 8) {
                MoveWindow(edit_label_,
                           static_cast<int>(rc_lbl_edit.left) + 8,
                           static_cast<int>(rc_lbl_edit.top) + 6,
                           std::max(1, static_cast<int>(rc_lbl_edit.right - rc_lbl_edit.left) - 16),
                           std::max(1, static_cast<int>(rc_lbl_edit.bottom - rc_lbl_edit.top) - 12), TRUE);
                ShowWindow(edit_label_, SW_SHOW);
            } else {
                ShowWindow(edit_label_, SW_HIDE);
            }
        }
        if (edit_keycode_) {
            EnableWindow(edit_keycode_, show_code ? TRUE : FALSE);
            if (show_code && rc_code_edit.top >= insp_hdr_bottom + 2 && rc_code_edit.bottom <= rc_inspector_.bottom - 8) {
                MoveWindow(edit_keycode_,
                           static_cast<int>(rc_code_edit.left) + 8,
                           static_cast<int>(rc_code_edit.top) + 6,
                           std::max(1, static_cast<int>(rc_code_edit.right - rc_code_edit.left) - 16),
                           std::max(1, static_cast<int>(rc_code_edit.bottom - rc_code_edit.top) - 12), TRUE);
                ShowWindow(edit_keycode_, SW_SHOW);
            } else {
                ShowWindow(edit_keycode_, SW_HIDE);
            }
        }
    } else {
        if (edit_label_) ShowWindow(edit_label_, SW_HIDE);
        if (edit_keycode_) {
            EnableWindow(edit_keycode_, FALSE);
            ShowWindow(edit_keycode_, SW_HIDE);
        }
    }
}

void EditorWindow::sync_edit_controls() {
    syncing_edits_ = true;
    const KeyItem* pk = primary_selected_key();
    if (pk) {
        if (edit_label_) {
            std::wstring lbl = I18n::utf8_to_wide(!pk->nickname.empty() ? pk->nickname : pk->display_name);
            SetWindowTextW(edit_label_, lbl.c_str());
        }
        if (edit_keycode_) {
            std::wstring kc = I18n::utf8_to_wide(pk->key_code);
            SetWindowTextW(edit_keycode_, kc.c_str());
        }
    }
    syncing_edits_ = false;
}

void EditorWindow::save_and_sync_overlay() {
    if (save_debounce_pending_ && hwnd_) {
        KillTimer(hwnd_, kSaveDebounceTimerId);
    }
    save_debounce_pending_ = false;
    save_app_config_state(base_dir_, cfg_);
    save_profile_counters(base_dir_, cfg_);
    overlay_.sync_config_in_memory();
}

void EditorWindow::schedule_debounced_save() {
    save_debounce_pending_ = true;
    if (hwnd_) {
        SetTimer(hwnd_, kSaveDebounceTimerId, 300, nullptr);
    }
}

void EditorWindow::flush_debounced_save() {
    if (!save_debounce_pending_) return;
    if (hwnd_) {
        KillTimer(hwnd_, kSaveDebounceTimerId);
    }
    save_debounce_pending_ = false;
    save_app_config_state(base_dir_, cfg_);
    save_profile_counters(base_dir_, cfg_);
}

void EditorWindow::sync_listener_hook() {
    if (cfg_.enable_listener) {
        if (!hook_.is_running()) {
            hook_.start([this](std::string_view code, bool pressed) {
                overlay_.on_input(code, pressed);
            });
        }
    } else {
        if (hook_.is_running()) {
            hook_.stop();
        }
    }
}

void EditorWindow::push_undo() {
    undo_stack_.push_back(cfg_.keys);
    if (undo_stack_.size() > 60) {
        undo_stack_.erase(undo_stack_.begin());
    }
    redo_stack_.clear();
}

void EditorWindow::undo() {
    if (undo_stack_.empty()) return;
    redo_stack_.push_back(cfg_.keys);
    cfg_.keys = std::move(undo_stack_.back());
    undo_stack_.pop_back();
    selected_indices_.clear();
    recompute_layout();
    sync_edit_controls();
    save_and_sync_overlay();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void EditorWindow::redo() {
    if (redo_stack_.empty()) return;
    undo_stack_.push_back(cfg_.keys);
    cfg_.keys = std::move(redo_stack_.back());
    redo_stack_.pop_back();
    selected_indices_.clear();
    recompute_layout();
    sync_edit_controls();
    save_and_sync_overlay();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void EditorWindow::copy_selected() {
    clipboard_.clear();
    for (size_t idx : selected_indices_) {
        if (idx < cfg_.keys.size()) {
            clipboard_.push_back(cfg_.keys[idx]);
        }
    }
}

void EditorWindow::paste_clipboard() {
    if (clipboard_.empty()) return;
    push_undo();
    selected_indices_.clear();
    for (auto& item : clipboard_) {
        item.x += 1;
        item.y += 1;
        KeyItem copy = item;
        copy.id = generate_key_id();
        copy.counter = 0;
        cfg_.keys.push_back(std::move(copy));
        selected_indices_.insert(cfg_.keys.size() - 1);
    }
    recompute_layout();
    sync_edit_controls();
    save_and_sync_overlay();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void EditorWindow::delete_selected() {
    if (selected_indices_.empty()) return;
    push_undo();
    std::vector<size_t> to_del(selected_indices_.begin(), selected_indices_.end());
    std::sort(to_del.rbegin(), to_del.rend());
    for (size_t idx : to_del) {
        if (idx < cfg_.keys.size()) {
            cfg_.keys.erase(cfg_.keys.begin() + static_cast<ptrdiff_t>(idx));
        }
    }
    selected_indices_.clear();
    inspector_open_ = false;
    recompute_layout();
    save_and_sync_overlay();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void EditorWindow::nudge_selected(int dx, int dy) {
    if (selected_indices_.empty()) return;
    push_undo();
    for (size_t idx : selected_indices_) {
        if (idx < cfg_.keys.size()) {
            cfg_.keys[idx].x = std::max(0, cfg_.keys[idx].x + dx);
            cfg_.keys[idx].y = std::max(0, cfg_.keys[idx].y + dy);
        }
    }
    save_and_sync_overlay();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

std::string EditorWindow::generate_key_id() const {
    int max_n = 0;
    for (const auto& k : cfg_.keys) {
        if (k.id.rfind("key_", 0) == 0 && k.id.size() > 4) {
            int n = 0;
            const char* begin = k.id.data() + 4;
            const char* end = k.id.data() + k.id.size();
            auto [ptr, ec] = std::from_chars(begin, end, n);
            if (ec == std::errc{} && ptr == end) {
                max_n = std::max(max_n, n);
            }
        }
    }
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "key_%03d", max_n + 1);
    return buf;
}

void EditorWindow::add_key_via_dialog() {
    AddKeyResult res = show_add_key_dialog(hwnd_);
    if (!hwnd_) return;
    if (!res.accepted) return;

    push_undo();
    KeyItem item;
    item.id = generate_key_id();
    item.key_type = res.key_type;
    item.key_code = res.key_code;
    item.display_name = res.display_name;
    if (item.key_type == "kps_visualizer") {
        item.width = 180;
        item.height = 60;
    }

    int max_x = 0;
    int target_y = 6;
    if (!cfg_.keys.empty()) {
        for (const auto& k : cfg_.keys) {
            if (k.x >= max_x) {
                max_x = k.x;
                target_y = k.y;
            }
        }
        item.x = max_x + std::max(1, cfg_.display.grid_size);
        item.y = target_y;
    } else {
        item.x = 0;
        item.y = 6;
    }

    cfg_.keys.push_back(std::move(item));
    selected_indices_.clear();
    selected_indices_.insert(cfg_.keys.size() - 1);
    recompute_layout();
    sync_edit_controls();
    save_and_sync_overlay();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void EditorWindow::apply_format_painter_to(size_t target_idx) {
    if (target_idx >= cfg_.keys.size()) return;
    push_undo();
    auto& dst = cfg_.keys[target_idx];
    const auto& src = format_painter_src_;
    dst.width = src.width;
    dst.height = src.height;
    dst.bg_color = src.bg_color;
    dst.has_pressed_bg = src.has_pressed_bg;
    dst.pressed_bg_color = src.pressed_bg_color;
    dst.border_color = src.border_color;
    dst.text_color = src.text_color;
    dst.rain_color = src.rain_color;
    dst.border_width = src.border_width;
    dst.corner_radius = src.corner_radius;
    dst.font_size = src.font_size;
    dst.font_bold = src.font_bold;
    dst.show_counter = src.show_counter;
    dst.viz_source = src.viz_source;
    dst.viz_style = src.viz_style;
    dst.viz_bar_count = src.viz_bar_count;
    dst.viz_mirror = src.viz_mirror;
    dst.viz_show_peaks = src.viz_show_peaks;
    dst.viz_show_name = src.viz_show_name;
    dst.viz_color_start = src.viz_color_start;
    dst.viz_color_end = src.viz_color_end;
    save_and_sync_overlay();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool EditorWindow::open_color_picker(ColorField field) {
    KeyItem* pk = primary_selected_key();
    if (!pk) return false;

    ColorRGBA initial{};
    switch (field) {
        case ColorField::Bg: initial = pk->bg_color; break;
        case ColorField::Pressed: initial = resolve_pressed_bg(*pk); break;
        case ColorField::Rain: initial = pk->rain_color; break;
        case ColorField::Border: initial = pk->border_color; break;
        case ColorField::Text: initial = pk->text_color; break;
    }

    ColorPickerResult res = show_color_picker_dialog(hwnd_, initial, cfg_, base_dir_);
    if (!hwnd_) return false;
    if (!res.accepted) return false;

    push_undo();
    for (size_t idx : selected_indices_) {
        if (idx >= cfg_.keys.size()) continue;
        auto& k = cfg_.keys[idx];
        ColorRGBA* dst = nullptr;
        switch (field) {
            case ColorField::Bg: dst = &k.bg_color; break;
            case ColorField::Pressed: dst = &k.pressed_bg_color; break;
            case ColorField::Rain: dst = &k.rain_color; break;
            case ColorField::Border: dst = &k.border_color; break;
            case ColorField::Text: dst = &k.text_color; break;
        }
        if (dst) {
            *dst = res.color;
            if (field == ColorField::Pressed) {
                k.has_pressed_bg = true;
            }
        }
    }
    save_and_sync_overlay();
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void EditorWindow::update_slider_from_x(SliderId slider, int x) {
    int left = static_cast<int>(active_slider_track_.left) + 8;
    int right = static_cast<int>(active_slider_track_.right) - 8;
    float t = (right > left) ? std::clamp(static_cast<float>(x - left) / static_cast<float>(right - left), 0.0f, 1.0f) : 0.0f;
    auto map_i = [&](int lo, int hi) { return lo + static_cast<int>(std::lround(t * (hi - lo))); };

    bool changed = false;
    switch (slider) {
        case SliderId::RainSpeed: {
            int v = map_i(1, 30);
            if (static_cast<int>(std::lround(cfg_.rain.speed_up)) == v &&
                static_cast<int>(std::lround(cfg_.rain.grow_speed)) == v) {
                return;
            }
            cfg_.rain.speed_up = static_cast<float>(v);
            cfg_.rain.grow_speed = static_cast<float>(v);
            changed = true;
            break;
        }
        case SliderId::GridSize: {
            int v = map_i(1, 10);
            if (cfg_.display.grid_size == v) return;
            cfg_.display.grid_size = v;
            changed = true;
            break;
        }
        case SliderId::KeySpacing: {
            int v = map_i(-20, 20);
            if (cfg_.display.key_spacing == v) return;
            cfg_.display.key_spacing = v;
            changed = true;
            break;
        }
        case SliderId::KeyWidth: {
            int v = map_i(20, 400);
            for (size_t idx : selected_indices_) {
                if (idx < cfg_.keys.size() && cfg_.keys[idx].width != v) {
                    cfg_.keys[idx].width = v;
                    changed = true;
                }
            }
            break;
        }
        case SliderId::KeyHeight: {
            int v = map_i(20, 400);
            for (size_t idx : selected_indices_) {
                if (idx < cfg_.keys.size() && cfg_.keys[idx].height != v) {
                    cfg_.keys[idx].height = v;
                    changed = true;
                }
            }
            break;
        }
        case SliderId::BorderWidth: {
            int v = map_i(0, 10);
            for (size_t idx : selected_indices_) {
                if (idx < cfg_.keys.size() && cfg_.keys[idx].border_width != v) {
                    cfg_.keys[idx].border_width = v;
                    changed = true;
                }
            }
            break;
        }
        case SliderId::CornerRadius: {
            int v = map_i(0, 30);
            for (size_t idx : selected_indices_) {
                if (idx < cfg_.keys.size() && cfg_.keys[idx].corner_radius != v) {
                    cfg_.keys[idx].corner_radius = v;
                    changed = true;
                }
            }
            break;
        }
        case SliderId::FontSize: {
            int v = map_i(8, 48);
            for (size_t idx : selected_indices_) {
                if (idx < cfg_.keys.size() && cfg_.keys[idx].font_size != v) {
                    cfg_.keys[idx].font_size = v;
                    changed = true;
                }
            }
            break;
        }
        default:
            return;
    }
    if (!changed) return;
    overlay_.sync_config_in_memory();
    switch (slider) {
        case SliderId::RainSpeed:
            InvalidateRect(hwnd_, &rc_sidebar_, FALSE);
            break;
        case SliderId::GridSize:
        case SliderId::KeySpacing:
            InvalidateRect(hwnd_, &rc_sidebar_, FALSE);
            InvalidateRect(hwnd_, &rc_canvas_, FALSE);
            break;
        case SliderId::KeyWidth:
        case SliderId::KeyHeight:
        case SliderId::BorderWidth:
        case SliderId::CornerRadius:
        case SliderId::FontSize:
            InvalidateRect(hwnd_, &rc_canvas_, FALSE);
            break;
        default:
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
    }
}

void EditorWindow::handle_control_click(int id) {
    switch (id) {
        case kCtrlSettings: {
            bool changed = show_settings_dialog(hwnd_, base_dir_, cfg_, [this]() {
                if (!hwnd_) return;
                overlay_.sync_config_in_memory();
                recompute_layout();
                InvalidateRect(hwnd_, nullptr, FALSE);
            });
            if (!hwnd_) return;
            if (changed) {
                recompute_layout();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            break;
        }
        case kCtrlProfilePill:
        case kCtrlProfiles: {
            bool changed = show_profile_dialog(hwnd_, base_dir_, cfg_);
            if (!hwnd_) return;
            if (changed) {
                selected_indices_.clear();
                inspector_open_ = false;
                undo_stack_.clear();
                redo_stack_.clear();
                update_profile_label();
                overlay_.sync_config_in_memory();
                recompute_layout();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            break;
        }
        case kCtrlOverlayToggle:
            overlay_.show_overlay(!overlay_.is_visible());
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kCtrlMin:
            ShowWindow(hwnd_, SW_MINIMIZE);
            break;
        case kCtrlMax:
            ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE);
            break;
        case kCtrlClose:
            PostMessageW(hwnd_, WM_CLOSE, 0, 0);
            break;

        // Sidebar
        case kCtrlListener:
            cfg_.enable_listener = !cfg_.enable_listener;
            sync_listener_hook();
            save_app_config_state(base_dir_, cfg_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kCtrlRainEnable:
            cfg_.rain.enabled = !cfg_.rain.enabled;
            save_and_sync_overlay();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kCtrlRainFade:
            cfg_.rain.fade_enabled = !cfg_.rain.fade_enabled;
            save_and_sync_overlay();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kCtrlRainUp:
            cfg_.rain.direction = "up";
            save_and_sync_overlay();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kCtrlRainDown:
            cfg_.rain.direction = "down";
            save_and_sync_overlay();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kCtrlShowGrid:
            cfg_.display.grid_visible = !cfg_.display.grid_visible;
            save_app_config_state(base_dir_, cfg_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kCtrlClickThrough:
            overlay_.set_click_through(!cfg_.display.click_through);
            save_app_config_state(base_dir_, cfg_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kCtrlAddKey:
            add_key_via_dialog();
            break;

        // Inspector
        case kCtrlInspClose:
            inspector_open_ = false;
            recompute_layout();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kCtrlColorBg:
            open_color_picker(ColorField::Bg);
            break;
        case kCtrlColorPressed:
            open_color_picker(ColorField::Pressed);
            break;
        case kCtrlColorRain:
            open_color_picker(ColorField::Rain);
            break;
        case kCtrlColorBorder:
            open_color_picker(ColorField::Border);
            break;
        case kCtrlColorText:
            open_color_picker(ColorField::Text);
            break;
        case kCtrlShowCounter:
            if (auto* pk = primary_selected_key()) {
                push_undo();
                bool next = !pk->show_counter;
                for (size_t idx : selected_indices_)
                    if (idx < cfg_.keys.size()) cfg_.keys[idx].show_counter = next;
                save_and_sync_overlay();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            break;
        case kCtrlResetCounter:
            if (!selected_indices_.empty()) {
                push_undo();
                for (size_t idx : selected_indices_)
                    if (idx < cfg_.keys.size()) cfg_.keys[idx].counter = 0;
                save_and_sync_overlay();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            break;
        case kCtrlVizAudio:
        case kCtrlVizKps: {
            push_undo();
            std::string src = (id == kCtrlVizAudio) ? "audio" : "kps";
            for (size_t idx : selected_indices_)
                if (idx < cfg_.keys.size()) cfg_.keys[idx].viz_source = src;
            save_and_sync_overlay();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        }
        case kCtrlVizBars:
        case kCtrlVizWave:
        case kCtrlVizLed: {
            push_undo();
            std::string st = (id == kCtrlVizBars) ? "bars" : (id == kCtrlVizWave ? "wave" : "led");
            for (size_t idx : selected_indices_)
                if (idx < cfg_.keys.size()) cfg_.keys[idx].viz_style = st;
            save_and_sync_overlay();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        }
        case kCtrlVizMirror:
            if (auto* pk = primary_selected_key()) {
                push_undo();
                bool next = !pk->viz_mirror;
                for (size_t idx : selected_indices_)
                    if (idx < cfg_.keys.size()) cfg_.keys[idx].viz_mirror = next;
                save_and_sync_overlay();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            break;
        case kCtrlDeleteKey:
            delete_selected();
            break;
        default:
            break;
    }
}

void EditorWindow::paint_titlebar(void* g_ptr) {
    auto& g = *static_cast<Gdiplus::Graphics*>(g_ptr);

    Gdiplus::SolidBrush tb_bg(gdip(kBgBase));
    g.FillRectangle(&tb_bg, static_cast<int>(rc_titlebar_.left), static_cast<int>(rc_titlebar_.top),
                    static_cast<int>(rc_titlebar_.right - rc_titlebar_.left), kTitleBarH);

    Gdiplus::Pen border_pen(gdip(kBorderSubtle), 1.0f);
    g.DrawLine(&border_pen, 0, kTitleBarH - 1, client_w_, kTitleBarH - 1);

    auto find_rc = [&](int id) -> RECT {
        for (const auto& c : controls_)
            if (c.id == id) return c.draw_rc;
        return {};
    };

    // Settings gear button (48x44, 0px radius, crisp vector Lucide gear)
    RECT rc_set = find_rc(kCtrlSettings);
    const bool set_pressed = (pressed_ctrl_ == kCtrlSettings);
    const bool set_hovered = (hover_ctrl_ == kCtrlSettings);
    if (set_pressed) {
        fill_round_rect(g, rc_set, 0.0f, gdip(kBgElevated));
    } else if (set_hovered) {
        fill_round_rect(g, rc_set, 0.0f, gdip(kBgHover));
    }
    const COLORREF gear_col = set_pressed ? kTextSoft : (set_hovered ? kTextPrimary : kTextMuted);
    draw_settings_gear(g, rc_set, gdip(gear_col));

    // Brand title
    RECT rc_brand{54, 0, 134, kTitleBarH};
    draw_text(g, font_cache_.get(), L"MercyKPS", rc_brand, 13.0f, true, gdip(kTextPrimary));

    // Profile pill (24px tall, 12px radius)
    RECT rc_prof = find_rc(kCtrlProfilePill);
    const bool prof_hovered = (hover_ctrl_ == kCtrlProfilePill);
    fill_round_rect(g, rc_prof, 12.0f, gdip(prof_hovered ? kBgHover : kBgElevated));
    stroke_round_rect(g, rc_prof, 12.0f, gdip(kBorderDefault));
    update_profile_label();
    RECT rc_prof_txt{rc_prof.left + 10, rc_prof.top, rc_prof.right - 10, rc_prof.bottom};
    draw_text(g, font_cache_.get(), cached_profile_label_, rc_prof_txt, 12.0f, false,
              gdip(prof_hovered ? kTextPrimary : kTextSoft), Gdiplus::StringAlignmentCenter);

    // Overlay Show/Hide pill (24px tall, 12px radius)
    RECT rc_ov = find_rc(kCtrlOverlayToggle);
    const bool ov_on = overlay_.is_visible();
    const bool ov_hovered = (hover_ctrl_ == kCtrlOverlayToggle);
    const bool ov_pressed = (pressed_ctrl_ == kCtrlOverlayToggle);
    if (ov_on) {
        const COLORREF ov_bg = ov_pressed ? kAccentPressed : (ov_hovered ? kAccentHover : kAccent);
        fill_round_rect(g, rc_ov, 12.0f, gdip(ov_bg));
        draw_text(g, font_cache_.get(), I18n::w("overlay_on"), rc_ov, 12.0f, true,
                  gdip(kAccentFg), Gdiplus::StringAlignmentCenter);
    } else {
        const COLORREF ov_bg = ov_hovered ? kBgHover : kBgElevated;
        fill_round_rect(g, rc_ov, 12.0f, gdip(ov_bg));
        stroke_round_rect(g, rc_ov, 12.0f, gdip(kBorderDefault));
        draw_text(g, font_cache_.get(), I18n::w("overlay_off"), rc_ov, 12.0f, false,
                  gdip(ov_hovered ? kTextPrimary : kTextSoft), Gdiplus::StringAlignmentCenter);
    }

    // Window control buttons (46x44, 0px radius, #FAFAFA 1.5px stroke even at rest)
    Gdiplus::Pen win_pen(gdip(kTextPrimary), 1.5f);
    win_pen.SetStartCap(Gdiplus::LineCapRound);
    win_pen.SetEndCap(Gdiplus::LineCapRound);
    win_pen.SetLineJoin(Gdiplus::LineJoinRound);

    // Min button
    RECT rc_min = find_rc(kCtrlMin);
    if (pressed_ctrl_ == kCtrlMin) {
        fill_round_rect(g, rc_min, 0.0f, gdip(kBgElevated));
    } else if (hover_ctrl_ == kCtrlMin) {
        fill_round_rect(g, rc_min, 0.0f, gdip(kBgHover));
    }
    {
        const float cx = (static_cast<float>(rc_min.left) + static_cast<float>(rc_min.right)) * 0.5f;
        const float cy = (static_cast<float>(rc_min.top) + static_cast<float>(rc_min.bottom)) * 0.5f;
        g.DrawLine(&win_pen, cx - 5.0f, cy, cx + 5.0f, cy);
    }

    // Max / Restore button
    RECT rc_max = find_rc(kCtrlMax);
    if (pressed_ctrl_ == kCtrlMax) {
        fill_round_rect(g, rc_max, 0.0f, gdip(kBgElevated));
    } else if (hover_ctrl_ == kCtrlMax) {
        fill_round_rect(g, rc_max, 0.0f, gdip(kBgHover));
    }
    {
        const float cx = (static_cast<float>(rc_max.left) + static_cast<float>(rc_max.right)) * 0.5f;
        const float cy = (static_cast<float>(rc_max.top) + static_cast<float>(rc_max.bottom)) * 0.5f;
        if (IsZoomed(hwnd_)) {
            // Overlapping double-rect restore icon
            Gdiplus::GraphicsPath front_path;
            add_round_rect(front_path, Gdiplus::RectF(cx - 5.0f, cy - 3.0f, 8.0f, 8.0f), 1.5f);
            g.DrawPath(&win_pen, &front_path);

            Gdiplus::GraphicsPath back_path;
            back_path.AddLine(cx - 2.5f, cy - 3.0f, cx - 2.5f, cy - 5.0f);
            back_path.AddLine(cx - 2.5f, cy - 5.0f, cx + 5.0f, cy - 5.0f);
            back_path.AddLine(cx + 5.0f, cy - 5.0f, cx + 5.0f, cy + 2.5f);
            back_path.AddLine(cx + 5.0f, cy + 2.5f, cx + 3.0f, cy + 2.5f);
            g.DrawPath(&win_pen, &back_path);
        } else {
            // 10x10 rounded rect
            Gdiplus::GraphicsPath max_path;
            add_round_rect(max_path, Gdiplus::RectF(cx - 5.0f, cy - 5.0f, 10.0f, 10.0f), 1.5f);
            g.DrawPath(&win_pen, &max_path);
        }
    }

    // Close button
    RECT rc_close = find_rc(kCtrlClose);
    draw_close_x(g, rc_close, hover_ctrl_ == kCtrlClose, pressed_ctrl_ == kCtrlClose, 0.0f);
}

void EditorWindow::paint_sidebar(void* g_ptr) {
    auto& g = *static_cast<Gdiplus::Graphics*>(g_ptr);

    Gdiplus::GraphicsState sb_state = g.Save();
    g.SetClip(Gdiplus::Rect(static_cast<int>(rc_sidebar_.left), static_cast<int>(rc_sidebar_.top),
                            static_cast<int>(rc_sidebar_.right - rc_sidebar_.left),
                            static_cast<int>(rc_sidebar_.bottom - rc_sidebar_.top)),
              Gdiplus::CombineModeIntersect);

    auto find_rc = [&](int id, RECT& out) -> bool {
        for (const auto& c : controls_) {
            if (c.id == id) {
                out = c.draw_rc;
                return true;
            }
        }
        return false;
    };

    const int sx = static_cast<int>(rc_sidebar_.left);
    const int sw = static_cast<int>(rc_sidebar_.right - rc_sidebar_.left);
    int sy = static_cast<int>(rc_sidebar_.top) - sidebar_scroll_;
    RECT r{};

    // General card (h=46)
    RECT c1{sx, sy, sx + sw, sy + 46};
    fill_round_rect(g, c1, 10.0f, gdip(kBgSurface));
    stroke_round_rect(g, c1, 10.0f, gdip(kBorderCard));
    if (find_rc(kCtrlListener, r)) {
        draw_checkbox_row(g, font_cache_.get(), r, I18n::w("enable_listener"),
                          cfg_.enable_listener, hover_ctrl_ == kCtrlListener);
    }
    sy += 46 + 12;

    // Rain card (h=184)
    RECT c2{sx, sy, sx + sw, sy + 184};
    fill_round_rect(g, c2, 10.0f, gdip(kBgSurface));
    stroke_round_rect(g, c2, 10.0f, gdip(kBorderCard));
    if (find_rc(kCtrlRainEnable, r)) {
        draw_checkbox_row(g, font_cache_.get(), r, I18n::w("enable_rain"),
                          cfg_.rain.enabled, hover_ctrl_ == kCtrlRainEnable);
    }
    if (find_rc(kCtrlRainSpeed, r)) {
        draw_slider_row(g, font_cache_.get(), r, I18n::w("rain_speed"),
                        static_cast<int>(std::lround(cfg_.rain.speed_up)), 1, 30,
                        hover_ctrl_ == kCtrlRainSpeed, active_slider_ == SliderId::RainSpeed);
    }
    if (find_rc(kCtrlRainFade, r)) {
        draw_checkbox_row(g, font_cache_.get(), r, I18n::w("rain_fade"),
                          cfg_.rain.fade_enabled, hover_ctrl_ == kCtrlRainFade);
    }
    RECT dir_lbl{sx + 12, sy + 122, sx + sw - 12, sy + 140};
    draw_text(g, font_cache_.get(), I18n::w("rain_direction"), dir_lbl, 12.0f, false, gdip(kTextMuted));

    const bool dir_up = (cfg_.rain.direction != "down");
    if (find_rc(kCtrlRainUp, r)) {
        const COLORREF bg = dir_up
            ? (pressed_ctrl_ == kCtrlRainUp ? kAccentPressed : (hover_ctrl_ == kCtrlRainUp ? kAccentHover : kAccent))
            : (pressed_ctrl_ == kCtrlRainUp ? kBgPressed : (hover_ctrl_ == kCtrlRainUp ? kBgHover : kBgControl));
        fill_round_rect(g, r, 6.0f, gdip(bg));
        if (!dir_up) stroke_round_rect(g, r, 6.0f, gdip(kBorderDefault));
        draw_text(g, font_cache_.get(), I18n::w("rain_up"), r, 12.0f, dir_up,
                  gdip(dir_up ? kAccentFg : kTextSecondary), Gdiplus::StringAlignmentCenter);
    }
    if (find_rc(kCtrlRainDown, r)) {
        const COLORREF bg = !dir_up
            ? (pressed_ctrl_ == kCtrlRainDown ? kAccentPressed : (hover_ctrl_ == kCtrlRainDown ? kAccentHover : kAccent))
            : (pressed_ctrl_ == kCtrlRainDown ? kBgPressed : (hover_ctrl_ == kCtrlRainDown ? kBgHover : kBgControl));
        fill_round_rect(g, r, 6.0f, gdip(bg));
        if (dir_up) stroke_round_rect(g, r, 6.0f, gdip(kBorderDefault));
        draw_text(g, font_cache_.get(), I18n::w("rain_down"), r, 12.0f, !dir_up,
                  gdip(!dir_up ? kAccentFg : kTextSecondary), Gdiplus::StringAlignmentCenter);
    }
    sy += 184 + 12;

    // Display card (h=176)
    RECT c3{sx, sy, sx + sw, sy + 176};
    fill_round_rect(g, c3, 10.0f, gdip(kBgSurface));
    stroke_round_rect(g, c3, 10.0f, gdip(kBorderCard));
    if (find_rc(kCtrlShowGrid, r)) {
        draw_checkbox_row(g, font_cache_.get(), r, I18n::w("show_grid"),
                          cfg_.display.grid_visible, hover_ctrl_ == kCtrlShowGrid);
    }
    if (find_rc(kCtrlClickThrough, r)) {
        draw_checkbox_row(g, font_cache_.get(), r, I18n::w("lock_overlay"),
                          cfg_.display.click_through, hover_ctrl_ == kCtrlClickThrough);
    }
    if (find_rc(kCtrlGridSize, r)) {
        draw_slider_row(g, font_cache_.get(), r, I18n::w("grid_size"),
                        cfg_.display.grid_size, 1, 10,
                        hover_ctrl_ == kCtrlGridSize, active_slider_ == SliderId::GridSize);
    }
    if (find_rc(kCtrlKeySpacing, r)) {
        draw_slider_row(g, font_cache_.get(), r, I18n::w("key_spacing"),
                        cfg_.display.key_spacing, -20, 20,
                        hover_ctrl_ == kCtrlKeySpacing, active_slider_ == SliderId::KeySpacing);
    }

    // Primary Add Key button (38px tall, 8.0f radius)
    if (find_rc(kCtrlAddKey, r)) {
        const COLORREF bg = (pressed_ctrl_ == kCtrlAddKey)
                                ? kAccentPressed
                                : (hover_ctrl_ == kCtrlAddKey ? kAccentHover : kAccent);
        fill_round_rect(g, r, 8.0f, gdip(bg));
        std::wstring add_txt = I18n::w("add_key");
        if (add_txt.rfind(L"\uFF0B", 0) != 0 && add_txt.rfind(L"+", 0) != 0) {
            add_txt = L"\uFF0B  " + add_txt;
        }
        draw_text(g, font_cache_.get(), add_txt, r, 13.0f, true, gdip(kAccentFg), Gdiplus::StringAlignmentCenter);
    }

    // Profiles button (36px tall, 8.0f radius)
    if (find_rc(kCtrlProfiles, r)) {
        const COLORREF bg = (pressed_ctrl_ == kCtrlProfiles)
                                ? kBgPressed
                                : (hover_ctrl_ == kCtrlProfiles ? kBgHover : kBgControl);
        fill_round_rect(g, r, 8.0f, gdip(bg));
        stroke_round_rect(g, r, 8.0f, gdip(hover_ctrl_ == kCtrlProfiles ? kBorderHover : kBorderDefault));
        draw_text(g, font_cache_.get(), I18n::w("profiles"), r, 12.5f, false, gdip(kTextPrimary), Gdiplus::StringAlignmentCenter);
    }

    g.Restore(sb_state);
}

void EditorWindow::paint_canvas(void* g_ptr) {
    auto& g = *static_cast<Gdiplus::Graphics*>(g_ptr);

    Gdiplus::GraphicsState cv_state = g.Save();
    Gdiplus::GraphicsPath cv_clip;
    add_round_rect(cv_clip, to_rectf(rc_canvas_), 10.0f);
    g.SetClip(&cv_clip, Gdiplus::CombineModeIntersect);

    Gdiplus::SolidBrush cv_bg(gdip(kBgCanvas));
    g.FillRectangle(&cv_bg, static_cast<int>(rc_canvas_.left), static_cast<int>(rc_canvas_.top),
                    static_cast<int>(rc_canvas_.right - rc_canvas_.left),
                    static_cast<int>(rc_canvas_.bottom - rc_canvas_.top));

    // Uniform 1px subtle OLED grid lines
    if (cfg_.display.grid_visible) {
        const int gs = std::max(1, cfg_.display.grid_size);
        const double step = 60.0 / gs;
        Gdiplus::Pen grid_pen(Gdiplus::Color(16, 250, 250, 250), 1.0f);

        const int ox = static_cast<int>(rc_canvas_.left) + kCanvasPadX;
        const int oy = static_cast<int>(rc_canvas_.top) + kCanvasPadY;
        const int max_cols = static_cast<int>((static_cast<int>(rc_canvas_.right) - ox) / step) + 2;
        const int max_rows = static_cast<int>((static_cast<int>(rc_canvas_.bottom) - oy) / step) + 2;

        for (int c = 0; c <= max_cols; ++c) {
            float x = static_cast<float>(ox + c * step);
            g.DrawLine(&grid_pen, x, static_cast<float>(rc_canvas_.top),
                       x, static_cast<float>(rc_canvas_.bottom));
        }
        for (int r = 0; r <= max_rows; ++r) {
            float y = static_cast<float>(oy + r * step);
            g.DrawLine(&grid_pen, static_cast<float>(rc_canvas_.left), y,
                       static_cast<float>(rc_canvas_.right), y);
        }
    }

    // Render keys 1:1
    for (size_t i = 0; i < cfg_.keys.size(); ++i) {
        const auto& k = cfg_.keys[i];
        RECT kr = key_canvas_rect(k);
        const int max_rad = std::max(0, std::min<int>(static_cast<int>(kr.right - kr.left),
                                                      static_cast<int>(kr.bottom - kr.top)) / 2);
        const float rad = static_cast<float>(std::clamp(k.corner_radius, 0, max_rad));

        // Background
        if (k.bg_color.a > 0) {
            Gdiplus::Color bg_col(k.bg_color.a, k.bg_color.r, k.bg_color.g, k.bg_color.b);
            fill_round_rect(g, kr, rad, bg_col);
        } else if (k.key_type == "kps_visualizer") {
            Gdiplus::GraphicsPath guide_path;
            Gdiplus::RectF grf = to_rectf(kr);
            grf.X += 0.5f;
            grf.Y += 0.5f;
            grf.Width = std::max(0.0f, grf.Width - 1.0f);
            grf.Height = std::max(0.0f, grf.Height - 1.0f);
            add_round_rect(guide_path, grf, rad);
            Gdiplus::Pen guide_pen(Gdiplus::Color(50, 250, 250, 250), 1.0f);
            guide_pen.SetDashStyle(Gdiplus::DashStyleDash);
            g.DrawPath(&guide_pen, &guide_path);
        }

        // Border
        if (k.border_width > 0) {
            Gdiplus::Color bd_col(k.border_color.a, k.border_color.r, k.border_color.g, k.border_color.b);
            stroke_round_rect(g, kr, rad, bd_col, static_cast<float>(k.border_width));
        }

        // Content
        if (k.key_type == "kps_visualizer") {
            draw_visualizer_preview(g, k, kr);
        } else {
            std::wstring label = I18n::utf8_to_wide(!k.nickname.empty() ? k.nickname : k.display_name);
            Gdiplus::Color tc(k.text_color.a, k.text_color.r, k.text_color.g, k.text_color.b);
            RECT txt_rc = kr;
            if (k.show_counter) {
                txt_rc.bottom = kr.top + (kr.bottom - kr.top) * 62 / 100;
            }
            draw_text(g, font_cache_.get(), label, txt_rc, static_cast<float>(std::max(8, k.font_size)), k.font_bold,
                      tc, Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);

            if (k.show_counter) {
                RECT cnt_rc{kr.left, kr.top + (kr.bottom - kr.top) * 56 / 100, kr.right, kr.bottom - 3};
                Gdiplus::Color cc(static_cast<BYTE>(std::max(120, static_cast<int>(k.text_color.a) - 40)),
                                  k.text_color.r, k.text_color.g, k.text_color.b);
                draw_text(g, font_cache_.get(), std::to_wstring(k.counter), cnt_rc,
                          static_cast<float>(std::clamp(k.counter_size, 9, 20)), false,
                          cc, Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
            }
        }

        // Inline selection or hover highlight (no detached outer ring)
        const bool selected = selected_indices_.contains(i);
        const bool hovered = (hover_key_idx_ == static_cast<int>(i));
        if (selected) {
            Gdiplus::GraphicsPath sel_path;
            Gdiplus::RectF srf = to_rectf(kr);
            srf.X += 1.5f;
            srf.Y += 1.5f;
            srf.Width = std::max(0.0f, srf.Width - 3.0f);
            srf.Height = std::max(0.0f, srf.Height - 3.0f);
            add_round_rect(sel_path, srf, std::max(0.0f, rad - 1.0f));
            Gdiplus::Pen sel_pen(gdip(kBorderFocus), 3.0f);
            g.DrawPath(&sel_pen, &sel_path);
        } else if (hovered) {
            Gdiplus::GraphicsPath hov_path;
            Gdiplus::RectF hrf = to_rectf(kr);
            hrf.X += 0.75f;
            hrf.Y += 0.75f;
            hrf.Width = std::max(0.0f, hrf.Width - 1.5f);
            hrf.Height = std::max(0.0f, hrf.Height - 1.5f);
            add_round_rect(hov_path, hrf, rad);
            Gdiplus::Pen hov_pen(gdip(format_painter_active_ ? kAccent : kBorderHover), 1.5f);
            g.DrawPath(&hov_pen, &hov_path);
        }
    }

    // Marquee rectangle (1px dashed border + translucent fill)
    if (marquee_active_) {
        RECT mr{
            std::min(marquee_start_.x, marquee_curr_.x),
            std::min(marquee_start_.y, marquee_curr_.y),
            std::max(marquee_start_.x, marquee_curr_.x),
            std::max(marquee_start_.y, marquee_curr_.y),
        };
        Gdiplus::SolidBrush mbr(Gdiplus::Color(22, 250, 250, 250));
        g.FillRectangle(&mbr, static_cast<int>(mr.left), static_cast<int>(mr.top),
                        static_cast<int>(mr.right - mr.left), static_cast<int>(mr.bottom - mr.top));
        Gdiplus::Pen mpen(Gdiplus::Color(180, 250, 250, 250), 1.0f);
        mpen.SetDashStyle(Gdiplus::DashStyleDash);
        g.DrawRectangle(&mpen, static_cast<int>(mr.left), static_cast<int>(mr.top),
                        static_cast<int>(mr.right - mr.left), static_cast<int>(mr.bottom - mr.top));
    }

    // Empty canvas centered hint
    if (cfg_.keys.empty()) {
        draw_text(g, font_cache_.get(), I18n::w("edit_hint"), rc_canvas_, 13.0f, false,
                  gdip(kTextSubtle), Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
    }

    // Format painter active banner at bottom
    if (format_painter_active_) {
        std::wstring hint = I18n::is_zh()
                                ? L"格式刷已激活 · 点击目标按键应用样式 · 按 Esc 退出"
                                : L"Format Painter Active · Click target key · Press Esc to exit";
        RECT banner_rc{rc_canvas_.left + 16, rc_canvas_.bottom - 34, rc_canvas_.right - 16, rc_canvas_.bottom - 8};
        fill_round_rect(g, banner_rc, 8.0f, gdip(kBgFloating, 235));
        stroke_round_rect(g, banner_rc, 8.0f, gdip(kBorderFloating));
        draw_text(g, font_cache_.get(), hint, banner_rc, 11.5f, true,
                  gdip(kAccent), Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
    }

    g.Restore(cv_state);
    stroke_round_rect(g, rc_canvas_, 10.0f, gdip(kBorderCard), 1.0f);
}

void EditorWindow::paint_inspector(void* g_ptr) {
    if (!is_inspector_visible()) return;
    const KeyItem* pk = primary_selected_key();
    if (!pk) return;

    auto& g = *static_cast<Gdiplus::Graphics*>(g_ptr);

    const int insp_x = static_cast<int>(rc_inspector_.left);
    const int insp_y = static_cast<int>(rc_inspector_.top);
    const int insp_w = static_cast<int>(rc_inspector_.right - rc_inspector_.left);
    const int insp_h = static_cast<int>(rc_inspector_.bottom - rc_inspector_.top);
    const int hdr_h = 42;
    const int hdr_bottom = insp_y + hdr_h;

    // Clip to floating rounded card (12.0f radius)
    Gdiplus::GraphicsState insp_state = g.Save();
    Gdiplus::GraphicsPath card_clip;
    add_round_rect(card_clip, to_rectf(rc_inspector_), 12.0f);
    g.SetClip(&card_clip, Gdiplus::CombineModeIntersect);

    // Translucent floating card background (#0E0E11, alpha 242)
    Gdiplus::SolidBrush bg(gdip(kBgFloating, 242));
    g.FillRectangle(&bg, insp_x, insp_y, insp_w, insp_h);

    // Elevated 42px header (#141417) + kBorderCard bottom divider
    Gdiplus::SolidBrush hdr_bg(gdip(kBgElevated));
    g.FillRectangle(&hdr_bg, insp_x, insp_y, insp_w, hdr_h);
    Gdiplus::Pen hdr_div(gdip(kBorderCard), 1.0f);
    g.DrawLine(&hdr_div, insp_x, hdr_bottom - 1, insp_x + insp_w, hdr_bottom - 1);

    auto find_rc = [&](int id, RECT& out) -> bool {
        for (const auto& c : controls_) {
            if (c.id == id) {
                out = c.draw_rc;
                return true;
            }
        }
        return false;
    };

    // Subtle "⋮⋮" grip + bold title + 28x28 close button
    RECT grip_rc{insp_x + 12, insp_y, insp_x + 28, hdr_bottom};
    draw_text(g, font_cache_.get(), L"\u22EE\u22EE", grip_rc, 13.0f, false, gdip(kTextSubtle));

    std::wstring title = I18n::w("prop_title");
    if (selected_indices_.size() > 1) {
        title += L" \u00B7 " + std::to_wstring(selected_indices_.size());
    }
    RECT hdr_rc{insp_x + 30, insp_y, insp_x + insp_w - 44, hdr_bottom};
    draw_text(g, font_cache_.get(), title, hdr_rc, 13.0f, true, gdip(kTextPrimary));

    RECT rc_ic{};
    if (find_rc(kCtrlInspClose, rc_ic)) {
        draw_close_x(g, rc_ic, hover_ctrl_ == kCtrlInspClose, pressed_ctrl_ == kCtrlInspClose, 6.0f);
    }

    // Clip scrollable body inside card below header
    g.SetClip(Gdiplus::Rect(insp_x + 1, hdr_bottom, std::max(0, insp_w - 2), std::max(0, insp_h - hdr_h - 1)),
              Gdiplus::CombineModeIntersect);

    const int ix = insp_x + 14;
    const int iw = std::max(1, insp_w - 28);
    int iy = hdr_bottom + 10 - inspector_scroll_;

    // Label edit chrome (kBgBase, 1px kBorderDefault, 8.0f radius)
    RECT r_llbl{ix, iy, ix + iw, iy + 18};
    draw_text(g, font_cache_.get(), I18n::w("nickname"), r_llbl, 12.0f, false, gdip(kTextMuted));
    RECT r_lbox{ix, iy + 20, ix + iw, iy + 50};
    fill_round_rect(g, r_lbox, 8.0f, gdip(kBgBase));
    stroke_round_rect(g, r_lbox, 8.0f, gdip(kBorderDefault));
    iy += 58;

    // KeyCode edit chrome (only for single-selected normal keys)
    if (pk->key_type == "normal" && selected_indices_.size() == 1) {
        RECT r_klbl{ix, iy, ix + iw, iy + 18};
        draw_text(g, font_cache_.get(), I18n::w("key_code"), r_klbl, 12.0f, false, gdip(kTextMuted));
        RECT r_kbox{ix, iy + 20, ix + iw, iy + 50};
        fill_round_rect(g, r_kbox, 8.0f, gdip(kBgBase));
        stroke_round_rect(g, r_kbox, 8.0f, gdip(kBorderDefault));
        iy += 58;
    }

    // Full-width 30px color swatch rows (label on left + ColorButton on right)
    auto draw_swatch_row = [&](int id, const std::wstring& lbl, const ColorRGBA& col) {
        RECT btn{};
        if (!find_rc(id, btn)) return;
        RECT lbl_rc{ix, btn.top, btn.left - 6, btn.bottom};
        draw_text(g, font_cache_.get(), lbl, lbl_rc, 12.0f, false, gdip(kTextMuted));

        const bool hov = (hover_ctrl_ == id);
        fill_round_rect(g, btn, 8.0f, gdip(kBgBase));

        // Left 32px checkerboard + color fill, clipped to rounded button left area
        Gdiplus::GraphicsState state = g.Save();
        Gdiplus::GraphicsPath btn_clip;
        add_round_rect(btn_clip, to_rectf(btn), 8.0f);
        g.SetClip(&btn_clip, Gdiplus::CombineModeIntersect);
        RECT swatch_rc{btn.left, btn.top, btn.left + 32, btn.bottom};
        g.SetClip(Gdiplus::Rect(static_cast<int>(swatch_rc.left), static_cast<int>(swatch_rc.top),
                                static_cast<int>(swatch_rc.right - swatch_rc.left),
                                static_cast<int>(swatch_rc.bottom - swatch_rc.top)),
                  Gdiplus::CombineModeIntersect);
        if (!checker_cache_) {
            checker_cache_ = std::make_unique<CheckerBrushCache>();
        }
        if (checker_cache_ && checker_cache_->brush) {
            checker_cache_->brush->ResetTransform();
            checker_cache_->brush->TranslateTransform(
                static_cast<Gdiplus::REAL>(swatch_rc.left),
                static_cast<Gdiplus::REAL>(swatch_rc.top));
            g.FillRectangle(checker_cache_->brush.get(),
                            static_cast<int>(swatch_rc.left), static_cast<int>(swatch_rc.top),
                            static_cast<int>(swatch_rc.right - swatch_rc.left),
                            static_cast<int>(swatch_rc.bottom - swatch_rc.top));
        }
        Gdiplus::SolidBrush cbr(Gdiplus::Color(col.a, col.r, col.g, col.b));
        g.FillRectangle(&cbr, static_cast<int>(swatch_rc.left), static_cast<int>(swatch_rc.top),
                        static_cast<int>(swatch_rc.right - swatch_rc.left),
                        static_cast<int>(swatch_rc.bottom - swatch_rc.top));
        g.Restore(state);

        // 1px vertical separator
        Gdiplus::Pen sep_pen(gdip(kBorderDefault), 1.0f);
        g.DrawLine(&sep_pen, static_cast<int>(btn.left) + 32, static_cast<int>(btn.top) + 1,
                   static_cast<int>(btn.left) + 32, static_cast<int>(btn.bottom) - 1);

        // #RRGGBB · NN% readout
        const int pct = static_cast<int>(std::lround(static_cast<double>(col.a) * 100.0 / 255.0));
        wchar_t hex_buf[32]{};
        std::swprintf(hex_buf, 32, L"#%02X%02X%02X \u00B7 %d%%",
                      static_cast<unsigned>(col.r), static_cast<unsigned>(col.g),
                      static_cast<unsigned>(col.b), pct);
        RECT tr{btn.left + 40, btn.top, btn.right - 8, btn.bottom};
        draw_text(g, font_cache_.get(), hex_buf, tr, 11.5f, false, gdip(kTextSecondary));

        stroke_round_rect(g, btn, 8.0f, gdip(hov ? kBorderFocus : kBorderDefault));
    };

    ColorRGBA pressed_preview = resolve_pressed_bg(*pk);
    draw_swatch_row(kCtrlColorBg, I18n::w("bg_color"), pk->bg_color);
    draw_swatch_row(kCtrlColorPressed, I18n::w("pressed_color"), pressed_preview);
    draw_swatch_row(kCtrlColorRain, I18n::w("rain_color"), pk->rain_color);
    draw_swatch_row(kCtrlColorBorder, I18n::w("border_color"), pk->border_color);
    draw_swatch_row(kCtrlColorText, I18n::w("text_color"), pk->text_color);

    // Sliders
    RECT r{};
    if (find_rc(kCtrlKeyWidth, r)) {
        draw_slider_row(g, font_cache_.get(), r, I18n::w("width"), pk->width, 20, 400,
                        hover_ctrl_ == kCtrlKeyWidth, active_slider_ == SliderId::KeyWidth);
    }
    if (find_rc(kCtrlKeyHeight, r)) {
        draw_slider_row(g, font_cache_.get(), r, I18n::w("height"), pk->height, 20, 400,
                        hover_ctrl_ == kCtrlKeyHeight, active_slider_ == SliderId::KeyHeight);
    }
    if (find_rc(kCtrlBorderWidth, r)) {
        draw_slider_row(g, font_cache_.get(), r, I18n::w("border_width"), pk->border_width, 0, 10,
                        hover_ctrl_ == kCtrlBorderWidth, active_slider_ == SliderId::BorderWidth);
    }
    if (find_rc(kCtrlCornerRadius, r)) {
        draw_slider_row(g, font_cache_.get(), r, I18n::w("corner_radius"), pk->corner_radius, 0, 30,
                        hover_ctrl_ == kCtrlCornerRadius, active_slider_ == SliderId::CornerRadius);
    }
    if (find_rc(kCtrlFontSize, r)) {
        draw_slider_row(g, font_cache_.get(), r, I18n::w("font_size"), pk->font_size, 8, 48,
                        hover_ctrl_ == kCtrlFontSize, active_slider_ == SliderId::FontSize);
    }

    // Counter controls
    if (find_rc(kCtrlShowCounter, r)) {
        draw_checkbox_row(g, font_cache_.get(), r, I18n::w("show_counter"),
                          pk->show_counter, hover_ctrl_ == kCtrlShowCounter);
    }
    if (find_rc(kCtrlResetCounter, r)) {
        const COLORREF rc_bg = (pressed_ctrl_ == kCtrlResetCounter)
                                   ? kBgPressed
                                   : (hover_ctrl_ == kCtrlResetCounter ? kBgHover : kBgControl);
        fill_round_rect(g, r, 8.0f, gdip(rc_bg));
        stroke_round_rect(g, r, 8.0f, gdip(hover_ctrl_ == kCtrlResetCounter ? kBorderHover : kBorderDefault));
        draw_text(g, font_cache_.get(), I18n::w("reset_counter"), r, 12.0f, false, gdip(kTextPrimary), Gdiplus::StringAlignmentCenter);
    }

    // Visualizer options
    if (pk->key_type == "kps_visualizer") {
        RECT r_va{}, r_vk{};
        bool has_va = find_rc(kCtrlVizAudio, r_va);
        bool has_vk = find_rc(kCtrlVizKps, r_vk);
        if (has_va || has_vk) {
            const RECT& ref = has_va ? r_va : r_vk;
            RECT r_slbl{ix, ref.top - 20, ix + iw, ref.top - 2};
            draw_text(g, font_cache_.get(), I18n::w("viz_source"), r_slbl, 12.0f, false, gdip(kTextMuted));
        }

        bool is_audio = (pk->viz_source != "kps");
        if (has_va) {
            fill_round_rect(g, r_va, 6.0f, gdip(is_audio ? kAccent : (hover_ctrl_ == kCtrlVizAudio ? kBgHover : kBgControl)));
            if (!is_audio) stroke_round_rect(g, r_va, 6.0f, gdip(kBorderDefault));
            draw_text(g, font_cache_.get(), I18n::w("viz_audio"), r_va, 11.5f, is_audio,
                      gdip(is_audio ? kAccentFg : kTextSecondary), Gdiplus::StringAlignmentCenter);
        }
        if (has_vk) {
            fill_round_rect(g, r_vk, 6.0f, gdip(!is_audio ? kAccent : (hover_ctrl_ == kCtrlVizKps ? kBgHover : kBgControl)));
            if (is_audio) stroke_round_rect(g, r_vk, 6.0f, gdip(kBorderDefault));
            draw_text(g, font_cache_.get(), I18n::w("viz_kps"), r_vk, 11.5f, !is_audio,
                      gdip(!is_audio ? kAccentFg : kTextSecondary), Gdiplus::StringAlignmentCenter);
        }

        RECT r_vb{}, r_vw{}, r_vl{};
        bool has_vb = find_rc(kCtrlVizBars, r_vb);
        bool has_vw = find_rc(kCtrlVizWave, r_vw);
        bool has_vl = find_rc(kCtrlVizLed, r_vl);
        if (has_vb || has_vw || has_vl) {
            const RECT& ref = has_vb ? r_vb : (has_vw ? r_vw : r_vl);
            RECT r_stlbl{ix, ref.top - 20, ix + iw, ref.top - 2};
            draw_text(g, font_cache_.get(), I18n::w("viz_style"), r_stlbl, 12.0f, false, gdip(kTextMuted));
        }

        auto draw_seg = [&](const RECT& sr, int cid, const std::wstring& l, bool act) {
            fill_round_rect(g, sr, 6.0f, gdip(act ? kAccent : (hover_ctrl_ == cid ? kBgHover : kBgControl)));
            if (!act) stroke_round_rect(g, sr, 6.0f, gdip(kBorderDefault));
            draw_text(g, font_cache_.get(), l, sr, 11.0f, act, gdip(act ? kAccentFg : kTextSecondary), Gdiplus::StringAlignmentCenter);
        };
        if (has_vb) draw_seg(r_vb, kCtrlVizBars, I18n::w("viz_bars"), pk->viz_style == "bars" || pk->viz_style.empty());
        if (has_vw) draw_seg(r_vw, kCtrlVizWave, I18n::w("viz_wave"), pk->viz_style == "wave");
        if (has_vl) draw_seg(r_vl, kCtrlVizLed, I18n::w("viz_led"), pk->viz_style == "led");

        if (find_rc(kCtrlVizMirror, r)) {
            draw_checkbox_row(g, font_cache_.get(), r, I18n::w("viz_mirror"),
                              pk->viz_mirror, hover_ctrl_ == kCtrlVizMirror);
        }
    }

    // Delete button (8.0f radius, hover kDangerBgHover + kDangerFgHover, pressed kDangerBgPressed)
    if (find_rc(kCtrlDeleteKey, r)) {
        const bool del_pressed = (pressed_ctrl_ == kCtrlDeleteKey);
        const bool del_hovered = (hover_ctrl_ == kCtrlDeleteKey);
        const COLORREF del_bg = del_pressed ? kDangerBgPressed : (del_hovered ? kDangerBgHover : kDangerBg);
        const COLORREF del_fg = (del_hovered || del_pressed) ? kDangerFgHover : kDangerFg;
        fill_round_rect(g, r, 8.0f, gdip(del_bg));
        stroke_round_rect(g, r, 8.0f, gdip((del_hovered || del_pressed) ? kDanger : kDangerBorder));
        draw_text(g, font_cache_.get(), I18n::w("delete_key"), r, 12.5f, true, gdip(del_fg), Gdiplus::StringAlignmentCenter);
    }

    g.Restore(insp_state);
    stroke_round_rect(g, rc_inspector_, 12.0f, gdip(kBorderFloating), 1.0f);
}

void EditorWindow::paint() {
    if (!hwnd_ || IsIconic(hwnd_) || client_w_ <= 0 || client_h_ <= 0) {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd_, &ps);
        EndPaint(hwnd_, &ps);
        return;
    }

    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd_, &ps);
    ensure_backbuffer(hdc, client_w_, client_h_);
    if (!back_dc_) {
        EndPaint(hwnd_, &ps);
        return;
    }

    const RECT dirty = ps.rcPaint;
    const int dw = static_cast<int>(dirty.right - dirty.left);
    const int dh = static_cast<int>(dirty.bottom - dirty.top);
    if (dw <= 0 || dh <= 0) {
        EndPaint(hwnd_, &ps);
        return;
    }

    {
        Gdiplus::Graphics g(back_dc_);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        const Gdiplus::Rect dirty_clip(static_cast<int>(dirty.left), static_cast<int>(dirty.top), dw, dh);
        g.SetClip(dirty_clip);

        // Background fill clipped to dirty rect
        Gdiplus::SolidBrush base_bg(gdip(kBgBase));
        g.FillRectangle(&base_bg, dirty_clip);

        const bool paint_tb = rects_intersect(dirty, rc_titlebar_);
        const bool paint_sb = rects_intersect(dirty, rc_sidebar_);
        const bool paint_cv = rects_intersect(dirty, rc_canvas_);
        const bool paint_insp = is_inspector_visible() && (paint_cv || rects_intersect(dirty, rc_inspector_));

        if (paint_tb) paint_titlebar(&g);
        if (paint_sb) paint_sidebar(&g);
        if (paint_cv) paint_canvas(&g);
        if (paint_insp) paint_inspector(&g);

        // Subtle 1px outer frame
        Gdiplus::Pen frame_pen(gdip(kBorderCard), 1.0f);
        g.DrawRectangle(&frame_pen, 0, 0, client_w_ - 1, client_h_ - 1);
    }

    BitBlt(hdc,
           static_cast<int>(dirty.left), static_cast<int>(dirty.top),
           dw, dh,
           back_dc_,
           static_cast<int>(dirty.left), static_cast<int>(dirty.top),
           SRCCOPY);
    EndPaint(hwnd_, &ps);
}

LRESULT EditorWindow::handle_message(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT:
            paint();
            return 0;

        case WM_SIZE:
            if (wParam == SIZE_MINIMIZED) return 0;
            recompute_layout();
            if (!first_show_ && IsWindowVisible(hwnd_)) {
                if (wParam == SIZE_MAXIMIZED ||
                    (wParam == SIZE_RESTORED && cfg_.control_window.maximized)) {
                    capture_window_geometry();
                    save_app_config_state(base_dir_, cfg_);
                }
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;

        case WM_EXITSIZEMOVE:
            capture_window_geometry();
            save_app_config_state(base_dir_, cfg_);
            return 0;

        case WM_TIMER:
            if (wParam == kSaveDebounceTimerId) {
                flush_debounced_save();
                return 0;
            }
            break;

        case WM_QUERYENDSESSION:
            return TRUE;

        case WM_ENDSESSION:
            if (wParam) {
                flush_debounced_save();
                if (!first_show_) {
                    capture_window_geometry();
                    save_app_config_state(base_dir_, cfg_);
                }
                force_close_ = true;
                if (hwnd_) DestroyWindow(hwnd_);
            }
            return 0;

        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMinTrackSize.x = 760;
            mmi->ptMinTrackSize.y = 520;
            HMONITOR mon = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(mon, &mi)) {
                mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
                mmi->ptMaxPosition.y = mi.rcWork.top - mi.rcMonitor.top;
                mmi->ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
                mmi->ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
            }
            return 0;
        }

        case WM_NCHITTEST: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(hwnd_, &pt);

            if (!IsZoomed(hwnd_)) {
                const bool left = pt.x < kResizeBorder;
                const bool right = pt.x >= client_w_ - kResizeBorder;
                const bool top = pt.y < kResizeBorder;
                const bool bottom = pt.y >= client_h_ - kResizeBorder;
                if (top && left) return HTTOPLEFT;
                if (top && right) return HTTOPRIGHT;
                if (bottom && left) return HTBOTTOMLEFT;
                if (bottom && right) return HTBOTTOMRIGHT;
                if (left) return HTLEFT;
                if (right) return HTRIGHT;
                if (top) return HTTOP;
                if (bottom) return HTBOTTOM;
            }

            if (pt.y < kTitleBarH && hit_test_control(pt.x, pt.y) == kCtrlNone) {
                return HTCAPTION;
            }
            return HTCLIENT;
        }

        case WM_NCLBUTTONDBLCLK:
            if (wParam == HTCAPTION) {
                ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE);
                return 0;
            }
            break;

        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, kTextPrimary);
            SetBkColor(hdc, kBgBase);
            return reinterpret_cast<LRESULT>(edit_bg_brush_);
        }

        case WM_COMMAND: {
            const int cid = LOWORD(wParam);
            const int code = HIWORD(wParam);
            if (cid == kEditLabelId || cid == kEditKeyCodeId) {
                if (code == EN_SETFOCUS) {
                    edit_undo_pushed_ = false;
                    return 0;
                }
                if (code == EN_KILLFOCUS) {
                    edit_undo_pushed_ = false;
                    flush_debounced_save();
                    return 0;
                }
                if (code == EN_CHANGE && !syncing_edits_ && !selected_indices_.empty()) {
                    if (!edit_undo_pushed_) {
                        push_undo();
                        edit_undo_pushed_ = true;
                    }
                    if (cid == kEditLabelId && edit_label_) {
                        wchar_t buf[128] = {};
                        GetWindowTextW(edit_label_, buf, 128);
                        std::string utf8 = I18n::wide_to_utf8(buf);
                        for (size_t idx : selected_indices_) {
                            if (idx < cfg_.keys.size()) {
                                cfg_.keys[idx].display_name = utf8;
                                cfg_.keys[idx].nickname.clear();
                            }
                        }
                        overlay_.sync_config_in_memory();
                        schedule_debounced_save();
                        InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                    } else if (cid == kEditKeyCodeId && edit_keycode_ && selected_indices_.size() == 1) {
                        wchar_t buf[64] = {};
                        GetWindowTextW(edit_keycode_, buf, 64);
                        std::string utf8 = I18n::wide_to_utf8(buf);
                        std::transform(utf8.begin(), utf8.end(), utf8.begin(),
                                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                        size_t idx = *selected_indices_.begin();
                        if (idx < cfg_.keys.size() && cfg_.keys[idx].key_type == "normal") {
                            cfg_.keys[idx].key_code = utf8;
                        }
                        overlay_.sync_config_in_memory();
                        schedule_debounced_save();
                    }
                    return 0;
                }
            }
            break;
        }

        case WM_MOUSEWHEEL: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(hwnd_, &pt);
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            int step = -(delta / WHEEL_DELTA) * 32;
            if (pt_in_rect(pt.x, pt.y, rc_sidebar_)) {
                const int sb_view = std::max(1, static_cast<int>(rc_sidebar_.bottom - rc_sidebar_.top));
                const int max_scroll = std::max(0, sidebar_content_h_ - sb_view);
                const int next_scroll = std::clamp(sidebar_scroll_ + step, 0, max_scroll);
                if (next_scroll == sidebar_scroll_) return 0;
                sidebar_scroll_ = next_scroll;
                recompute_layout();
                InvalidateRect(hwnd_, &rc_sidebar_, FALSE);
            } else if (is_inspector_visible() && pt_in_rect(pt.x, pt.y, rc_inspector_)) {
                const int insp_hdr_bottom = static_cast<int>(rc_inspector_.top) + 42;
                const int insp_view = std::max(1, static_cast<int>(rc_inspector_.bottom) - insp_hdr_bottom);
                const int max_scroll = std::max(0, inspector_content_h_ - insp_view);
                const int next_scroll = std::clamp(inspector_scroll_ + step, 0, max_scroll);
                if (next_scroll == inspector_scroll_) return 0;
                inspector_scroll_ = next_scroll;
                recompute_layout();
                InvalidateRect(hwnd_, &rc_inspector_, FALSE);
            }
            return 0;
        }

        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            if (!tracking_mouse_) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
                TrackMouseEvent(&tme);
                tracking_mouse_ = true;
            }

            if (active_slider_ != SliderId::None) {
                update_slider_from_x(active_slider_, x);
                return 0;
            }

            if (dragging_keys_) {
                int dx = x - drag_start_pt_.x;
                int dy = y - drag_start_pt_.y;
                if (!drag_moved_ && (std::abs(dx) > 3 || std::abs(dy) > 3)) {
                    push_undo();
                    drag_moved_ = true;
                }
                if (drag_moved_) {
                    const double step = 60.0 / std::max(1, cfg_.display.grid_size);
                    const int gdx = static_cast<int>(std::lround(dx / step));
                    const int gdy = static_cast<int>(std::lround(dy / step));
                    if (gdx == last_drag_gdx_ && gdy == last_drag_gdy_) {
                        return 0;
                    }
                    last_drag_gdx_ = gdx;
                    last_drag_gdy_ = gdy;
                    for (const auto& [idx, orig] : drag_orig_positions_) {
                        if (idx < cfg_.keys.size()) {
                            cfg_.keys[idx].x = std::max(0, static_cast<int>(orig.x) + gdx);
                            cfg_.keys[idx].y = std::max(0, static_cast<int>(orig.y) + gdy);
                        }
                    }
                    overlay_.sync_config_in_memory();
                    InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                }
                return 0;
            }

            if (marquee_active_) {
                marquee_curr_ = {x, y};
                RECT mr{
                    std::min(marquee_start_.x, marquee_curr_.x),
                    std::min(marquee_start_.y, marquee_curr_.y),
                    std::max(marquee_start_.x, marquee_curr_.x),
                    std::max(marquee_start_.y, marquee_curr_.y),
                };
                selected_indices_ = marquee_base_selection_;
                for (size_t i = 0; i < cfg_.keys.size(); ++i) {
                    if (rects_intersect(mr, key_canvas_rect(cfg_.keys[i]))) {
                        selected_indices_.insert(i);
                    }
                }
                InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                return 0;
            }

            int cid = hit_test_control(x, y);
            int kid = (cid == kCtrlNone) ? hit_test_canvas_key(x, y) : -1;
            if (cid != hover_ctrl_ || kid != hover_key_idx_) {
                const int prev_cid = hover_ctrl_;
                const int prev_kid = hover_key_idx_;
                hover_ctrl_ = cid;
                hover_key_idx_ = kid;
                if (prev_cid != cid) {
                    invalidate_ctrl_panel(prev_cid);
                    invalidate_ctrl_panel(cid);
                }
                if (prev_kid != kid) {
                    InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                }
            }
            return 0;
        }

        case WM_MOUSELEAVE: {
            tracking_mouse_ = false;
            const int prev_hover = hover_ctrl_;
            const int prev_pressed = pressed_ctrl_;
            const int prev_kid = hover_key_idx_;
            hover_ctrl_ = kCtrlNone;
            pressed_ctrl_ = kCtrlNone;
            hover_key_idx_ = -1;
            invalidate_ctrl_panel(prev_hover);
            if (prev_pressed != prev_hover) {
                invalidate_ctrl_panel(prev_pressed);
            }
            if (prev_kid >= 0) {
                InvalidateRect(hwnd_, &rc_canvas_, FALSE);
            }
            return 0;
        }

        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            SetFocus(hwnd_);

            int cid = hit_test_control(x, y);
            if (cid != kCtrlNone) {
                pressed_ctrl_ = cid;
                auto start_slider = [&](SliderId sid, bool key_prop) {
                    if (key_prop) push_undo();
                    active_slider_ = sid;
                    for (const auto& c : controls_) {
                        if (c.id == cid) {
                            active_slider_track_ = c.draw_rc;
                            break;
                        }
                    }
                    SetCapture(hwnd_);
                    update_slider_from_x(sid, x);
                };
                switch (cid) {
                    case kCtrlRainSpeed: start_slider(SliderId::RainSpeed, false); return 0;
                    case kCtrlGridSize: start_slider(SliderId::GridSize, false); return 0;
                    case kCtrlKeySpacing: start_slider(SliderId::KeySpacing, false); return 0;
                    case kCtrlKeyWidth: start_slider(SliderId::KeyWidth, true); return 0;
                    case kCtrlKeyHeight: start_slider(SliderId::KeyHeight, true); return 0;
                    case kCtrlBorderWidth: start_slider(SliderId::BorderWidth, true); return 0;
                    case kCtrlCornerRadius: start_slider(SliderId::CornerRadius, true); return 0;
                    case kCtrlFontSize: start_slider(SliderId::FontSize, true); return 0;
                    default:
                        InvalidateRect(hwnd_, nullptr, FALSE);
                        return 0;
                }
            }

            if (pt_in_rect(x, y, rc_canvas_)) {
                if (is_inspector_visible() && pt_in_rect(x, y, rc_inspector_)) {
                    return 0;
                }
                int kid = hit_test_canvas_key(x, y);
                const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                if (kid >= 0) {
                    size_t idx = static_cast<size_t>(kid);
                    if (format_painter_active_) {
                        apply_format_painter_to(idx);
                        if (!ctrl) format_painter_active_ = false;
                        InvalidateRect(hwnd_, nullptr, FALSE);
                        return 0;
                    }
                    const bool was_insp_vis = is_inspector_visible();
                    bool selection_changed = false;
                    if (ctrl) {
                        if (selected_indices_.contains(idx)) selected_indices_.erase(idx);
                        else selected_indices_.insert(idx);
                        selection_changed = true;
                    } else if (!selected_indices_.contains(idx)) {
                        selected_indices_.clear();
                        selected_indices_.insert(idx);
                        selection_changed = true;
                    }
                    if (selection_changed && (was_insp_vis || is_inspector_visible())) {
                        recompute_layout();
                        sync_edit_controls();
                    }

                    // Start dragging selected keys
                    dragging_keys_ = true;
                    drag_moved_ = false;
                    drag_start_pt_ = {x, y};
                    last_drag_gdx_ = 0;
                    last_drag_gdy_ = 0;
                    drag_orig_positions_.clear();
                    for (size_t s : selected_indices_) {
                        if (s < cfg_.keys.size()) {
                            drag_orig_positions_.push_back({s, {cfg_.keys[s].x, cfg_.keys[s].y}});
                        }
                    }
                    SetCapture(hwnd_);
                    InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                } else {
                    if (format_painter_active_) {
                        format_painter_active_ = false;
                    }
                    if (!ctrl) {
                        selected_indices_.clear();
                        recompute_layout();
                    }
                    marquee_base_selection_ = selected_indices_;
                    marquee_active_ = true;
                    marquee_start_ = {x, y};
                    marquee_curr_ = {x, y};
                    SetCapture(hwnd_);
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return 0;
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);

            if (active_slider_ != SliderId::None) {
                active_slider_ = SliderId::None;
                pressed_ctrl_ = kCtrlNone;
                ReleaseCapture();
                save_and_sync_overlay();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }

            if (dragging_keys_) {
                bool moved = drag_moved_;
                dragging_keys_ = false;
                drag_moved_ = false;
                ReleaseCapture();
                if (moved) {
                    save_and_sync_overlay();
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }

            if (marquee_active_) {
                marquee_active_ = false;
                ReleaseCapture();
                recompute_layout();
                sync_edit_controls();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }

            int cid = hit_test_control(x, y);
            int prev_pressed = pressed_ctrl_;
            pressed_ctrl_ = kCtrlNone;
            if (cid != kCtrlNone && cid == prev_pressed) {
                handle_control_click(cid);
            }
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }

        case WM_CAPTURECHANGED: {
            bool need_save = (active_slider_ != SliderId::None) || (dragging_keys_ && drag_moved_);
            active_slider_ = SliderId::None;
            dragging_keys_ = false;
            drag_moved_ = false;
            marquee_active_ = false;
            pressed_ctrl_ = kCtrlNone;
            if (need_save) {
                save_and_sync_overlay();
            }
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }

        case WM_LBUTTONDBLCLK: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            int kid = hit_test_canvas_key(x, y);
            if (kid >= 0) {
                size_t idx = static_cast<size_t>(kid);
                bool same_single = (selected_indices_.size() == 1 && selected_indices_.contains(idx));
                if (!same_single) {
                    selected_indices_.clear();
                    selected_indices_.insert(idx);
                    inspector_open_ = true;
                } else {
                    inspector_open_ = !inspector_open_;
                }
                recompute_layout();
                sync_edit_controls();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            return 0;
        }

        case WM_RBUTTONUP: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            int kid = hit_test_canvas_key(x, y);
            if (kid >= 0) {
                size_t idx = static_cast<size_t>(kid);
                if (!selected_indices_.contains(idx)) {
                    selected_indices_.clear();
                    selected_indices_.insert(idx);
                    recompute_layout();
                    sync_edit_controls();
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                HMENU menu = CreatePopupMenu();
                AppendMenuW(menu, MF_STRING, kCtxEdit, I18n::w("edit_key").c_str());
                AppendMenuW(menu, MF_STRING, kCtxFormatPainter, I18n::w("format_painter").c_str());
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING, kCtxDelete, I18n::w("delete_key").c_str());

                POINT scr{x, y};
                ClientToScreen(hwnd_, &scr);
                UINT cmd = static_cast<UINT>(TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                                            scr.x, scr.y, 0, hwnd_, nullptr));
                DestroyMenu(menu);
                if (!hwnd_) return 0;

                if (cmd == kCtxEdit) {
                    inspector_open_ = true;
                    recompute_layout();
                    sync_edit_controls();
                    InvalidateRect(hwnd_, nullptr, FALSE);
                } else if (cmd == kCtxFormatPainter && idx < cfg_.keys.size()) {
                    format_painter_src_ = cfg_.keys[idx];
                    format_painter_active_ = true;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                } else if (cmd == kCtxDelete) {
                    delete_selected();
                }
                return 0;
            }
            return 0;
        }

        case WM_KEYDOWN: {
            if (dragging_keys_ || active_slider_ != SliderId::None || marquee_active_) {
                if (wParam == VK_ESCAPE) {
                    if (dragging_keys_) {
                        if (drag_moved_) {
                            for (const auto& [idx, orig] : drag_orig_positions_) {
                                if (idx < cfg_.keys.size()) {
                                    cfg_.keys[idx].x = static_cast<int>(orig.x);
                                    cfg_.keys[idx].y = static_cast<int>(orig.y);
                                }
                            }
                            if (!undo_stack_.empty()) {
                                undo_stack_.pop_back();
                            }
                            overlay_.sync_config_in_memory();
                        }
                        dragging_keys_ = false;
                        drag_moved_ = false;
                        ReleaseCapture();
                    } else if (active_slider_ != SliderId::None) {
                        active_slider_ = SliderId::None;
                        pressed_ctrl_ = kCtrlNone;
                        ReleaseCapture();
                    } else if (marquee_active_) {
                        marquee_active_ = false;
                        selected_indices_ = marquee_base_selection_;
                        ReleaseCapture();
                        recompute_layout();
                        sync_edit_controls();
                    }
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return 0;
            }

            const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

            if (ctrl && wParam == 'Z') {
                if (shift) redo();
                else undo();
                return 0;
            }
            if (ctrl && wParam == 'Y') {
                redo();
                return 0;
            }
            if (ctrl && wParam == 'C') {
                copy_selected();
                return 0;
            }
            if (ctrl && wParam == 'V') {
                paste_clipboard();
                return 0;
            }
            switch (wParam) {
                case VK_LEFT: nudge_selected(-1, 0); return 0;
                case VK_RIGHT: nudge_selected(1, 0); return 0;
                case VK_UP: nudge_selected(0, -1); return 0;
                case VK_DOWN: nudge_selected(0, 1); return 0;
                case VK_DELETE: delete_selected(); return 0;
                case VK_ESCAPE:
                    if (format_painter_active_) {
                        format_painter_active_ = false;
                    } else if (inspector_open_) {
                        inspector_open_ = false;
                        recompute_layout();
                    } else {
                        selected_indices_.clear();
                    }
                    InvalidateRect(hwnd_, nullptr, FALSE);
                    return 0;
                default:
                    break;
            }
            return 0;
        }

        case WM_CLOSE:
            flush_debounced_save();
            if (!first_show_) {
                capture_window_geometry();
                save_app_config_state(base_dir_, cfg_);
            }
            if (force_close_) {
                DestroyWindow(hwnd_);
            } else {
                ShowWindow(hwnd_, SW_HIDE);
            }
            return 0;

        case WM_DESTROY:
            hwnd_ = nullptr;
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

}  // namespace mercy
