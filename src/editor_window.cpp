#include "editor_window.hpp"

#include "audio_spectrum.hpp"
#include "color_picker_dialog.hpp"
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
constexpr int kInspectorW = 348;
constexpr int kInspHeaderH = 42;
constexpr int kOuterPadX = 14;
constexpr int kOuterPadTop = 12;
constexpr int kOuterPadBottom = 14;
constexpr int kPaneGap = 12;
constexpr int kInspectorInset = 10;
constexpr int kCanvasPadX = 28;
constexpr int kCanvasPadY = 28;
constexpr int kResizeBorder = 8;
constexpr UINT kEmSetCueBanner = 0x1501;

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
    kCtrlEditorKeySize = 109,
    kCtrlKeySpacing = 110,
    kCtrlAddKey = 111,
    kCtrlProfiles = 112,

    // Inspector
    kCtrlInspClose = 200,
    kCtrlBindKey = 201,
    kCtrlColorBg = 202,
    kCtrlColorPressed = 203,
    kCtrlColorRain = 204,
    kCtrlColorBorder = 205,
    kCtrlColorText = 206,
    kCtrlKeyWidth = 207,
    kCtrlKeyHeight = 208,
    kCtrlBorderWidth = 209,
    kCtrlCornerRadius = 210,
    kCtrlPressScale = 211,
    kCtrlFontSize = 212,
    kCtrlFontBold = 213,
    kCtrlTextOffsetY = 214,
    kCtrlShowCounter = 215,
    kCtrlCounterSize = 216,
    kCtrlCounterOffsetX = 217,
    kCtrlCounterOffsetY = 218,
    kCtrlCounterAutofit = 219,
    kCtrlResetCounter = 220,
    kCtrlSimulatePress = 221,
    kCtrlRainThickness = 222,
    kCtrlRainOffsetY = 223,
    kCtrlKeyLayer = 224,
    kCtrlRainLayer = 225,
    kCtrlVizAudio = 226,
    kCtrlVizKps = 227,
    kCtrlVizDevice = 228,
    kCtrlVizBars = 229,
    kCtrlVizWave = 230,
    kCtrlVizLed = 231,
    kCtrlColorVizStart = 232,
    kCtrlColorVizEnd = 233,
    kCtrlVizBarCount = 234,
    kCtrlVizMaxHeight = 235,
    kCtrlVizBarGap = 236,
    kCtrlVizSmoothing = 237,
    kCtrlVizMirror = 238,
    kCtrlVizShowPeaks = 239,
    kCtrlVizMonstercat = 240,
    kCtrlVizShowName = 241,
    kCtrlDeleteKey = 242,
};

constexpr int kEditLabelId = 4001;
constexpr int kEditKeyCodeId = 4002;
constexpr UINT_PTR kSaveDebounceTimerId = 1001;
constexpr UINT kCtxEdit = 5001;
constexpr UINT kCtxFormatPainter = 5002;
constexpr UINT kCtxDelete = 5003;

std::pair<std::string, std::string> vk_to_code_and_label(WPARAM wParam, LPARAM lParam) {
    const UINT vk = static_cast<UINT>(wParam);
    const UINT scancode = (static_cast<UINT>(lParam) >> 16) & 0xFF;
    const bool extended = ((lParam & (1LL << 24)) != 0);

    if (vk == VK_SHIFT) {
        const UINT mapped = MapVirtualKeyW(scancode, MAPVK_VSC_TO_VK_EX);
        if (mapped == VK_RSHIFT) return {"shift_r", "RSHIFT"};
        return {"shift_l", "LSHIFT"};
    }
    if (vk == VK_CONTROL) {
        return extended ? std::make_pair("ctrl_r", "RCTRL") : std::make_pair("ctrl_l", "LCTRL");
    }
    if (vk == VK_MENU) {
        return extended ? std::make_pair("alt_r", "RALT") : std::make_pair("alt_l", "LALT");
    }

    if (vk >= 'A' && vk <= 'Z') {
        const char upper = static_cast<char>(vk);
        const char lower = static_cast<char>(vk - 'A' + 'a');
        return {std::string(1, lower), std::string(1, upper)};
    }
    if (vk >= '0' && vk <= '9') {
        const std::string s(1, static_cast<char>(vk));
        return {s, s};
    }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
        const int n = static_cast<int>(vk - VK_NUMPAD0);
        return {"num_" + std::to_string(n), "N" + std::to_string(n)};
    }
    if (vk >= VK_F1 && vk <= VK_F12) {
        const int n = static_cast<int>(vk - VK_F1 + 1);
        return {"f" + std::to_string(n), "F" + std::to_string(n)};
    }

    switch (vk) {
        case VK_SPACE: return {"space", "SPACE"};
        case VK_RETURN: return {"enter", "ENTER"};
        case VK_BACK: return {"backspace", "BKSP"};
        case VK_TAB: return {"tab", "TAB"};
        case VK_CAPITAL: return {"caps_lock", "CAPS"};
        case VK_LSHIFT: return {"shift_l", "LSHIFT"};
        case VK_RSHIFT: return {"shift_r", "RSHIFT"};
        case VK_LCONTROL: return {"ctrl_l", "LCTRL"};
        case VK_RCONTROL: return {"ctrl_r", "RCTRL"};
        case VK_LMENU: return {"alt_l", "LALT"};
        case VK_RMENU: return {"alt_r", "RALT"};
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

    const float r_inner = 3.0f * kScale;
    g.DrawEllipse(&pen, cx - r_inner, cy - r_inner, r_inner * 2.0f, r_inner * 2.0f);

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
    RECT box{row.left, static_cast<LONG>(cy - 8), row.left + 17, static_cast<LONG>(cy + 9)};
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
    draw_text(g, font_cache, label, txt, 12.5f, false, gdip(kTextSecondary));
}

void draw_slider_row(Gdiplus::Graphics& g, EditorFontCache* font_cache, const RECT& area,
                     const std::wstring& label, int value, int min_v, int max_v,
                     bool hovered, bool active, const wchar_t* unit = L"") {
    constexpr int kValW = 60;
    RECT lbl_rc{area.left, area.top, area.right - kValW, area.top + 18};
    RECT val_rc{area.right - kValW, area.top, area.right, area.top + 18};
    draw_text(g, font_cache, label, lbl_rc, 12.0f, false, gdip(kTextMuted));
    std::wstring val_str = std::to_wstring(value);
    if (unit && unit[0] != L'\0') {
        val_str += unit;
    }
    draw_text(g, font_cache, val_str, val_rc, 12.0f, true, gdip(kTextPrimary), Gdiplus::StringAlignmentFar);

    const int track_y = static_cast<int>(area.top) + 28;
    RECT track{area.left + 8, static_cast<LONG>(track_y - 2), area.right - 8, static_cast<LONG>(track_y + 2)};
    fill_round_rect(g, track, 2.0f, gdip(kBorderDefault));

    const float t = (max_v > min_v)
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

void draw_scrollbar_thumb(Gdiplus::Graphics& g, const RECT& viewport, int content_h, int scroll_pos) {
    const int view_h = static_cast<int>(viewport.bottom - viewport.top);
    if (view_h <= 16 || content_h <= view_h) return;

    const int track_pad = 6;
    const int track_h = std::max(1, view_h - track_pad * 2);
    const int thumb_h = std::clamp(static_cast<int>(std::lround(static_cast<double>(view_h) * track_h / content_h)),
                                   24, track_h);
    const int max_scroll = std::max(1, content_h - view_h);
    const double ratio = std::clamp(static_cast<double>(scroll_pos) / max_scroll, 0.0, 1.0);
    const int thumb_y = static_cast<int>(viewport.top) + track_pad +
                        static_cast<int>(std::lround(ratio * (track_h - thumb_h)));
    RECT thumb_rc{
        static_cast<LONG>(static_cast<int>(viewport.right) - 6),
        static_cast<LONG>(thumb_y),
        static_cast<LONG>(static_cast<int>(viewport.right) - 2),
        static_cast<LONG>(thumb_y + thumb_h),
    };
    fill_round_rect(g, thumb_rc, 2.0f, Gdiplus::Color(92, 161, 161, 170));
}

void draw_visualizer_preview(Gdiplus::Graphics& g, const KeyItem& key, const RECT& rc) {
    const int pad = std::max(4, key.border_width + 3);
    const int ix = static_cast<int>(rc.left) + pad;
    const int iy = static_cast<int>(rc.top) + pad;
    const int iw = std::max(8, static_cast<int>(rc.right - rc.left) - pad * 2);
    const int ih = std::max(8, static_cast<int>(rc.bottom - rc.top) - pad * 2);

    const int bars = std::clamp(key.viz_bar_count > 0 ? key.viz_bar_count : 16, 4, 48);
    const float max_h_ratio = std::clamp(key.viz_max_height, 10, 100) / 100.0f;
    auto lerp_col = [&](float t) -> Gdiplus::Color {
        const auto& a = key.viz_color_start;
        const auto& b = key.viz_color_end;
        const BYTE cr = static_cast<BYTE>(std::clamp(static_cast<int>(a.r + (b.r - a.r) * t), 0, 255));
        const BYTE cg = static_cast<BYTE>(std::clamp(static_cast<int>(a.g + (b.g - a.g) * t), 0, 255));
        const BYTE cb = static_cast<BYTE>(std::clamp(static_cast<int>(a.b + (b.b - a.b) * t), 0, 255));
        const BYTE ca = static_cast<BYTE>(std::clamp(static_cast<int>(a.a + (b.a - a.a) * t), 120, 255));
        return Gdiplus::Color(ca, cr, cg, cb);
    };

    auto sample_height = [&](int i) -> float {
        float u = (bars > 1) ? static_cast<float>(i) / static_cast<float>(bars - 1) : 0.5f;
        if (key.viz_mirror) u = std::abs(u - 0.5f) * 2.0f;
        const float v = 0.25f + 0.65f * std::abs(std::sin(u * 4.2f + 0.7f)) * (0.65f + 0.35f * std::cos(u * 7.5f));
        return std::clamp(v, 0.15f, 0.95f) * max_h_ratio;
    };

    if (key.viz_style == "wave") {
        std::vector<Gdiplus::PointF> pts;
        pts.reserve(static_cast<size_t>(bars));
        for (int i = 0; i < bars; ++i) {
            const float u = (bars > 1) ? static_cast<float>(i) / static_cast<float>(bars - 1) : 0.5f;
            const float px = static_cast<float>(ix) + u * static_cast<float>(iw);
            const float py = static_cast<float>(iy + ih) - sample_height(i) * static_cast<float>(ih);
            pts.emplace_back(px, py);
        }
        Gdiplus::Pen pen(lerp_col(0.5f), 2.0f);
        if (pts.size() >= 2) {
            g.DrawCurve(&pen, pts.data(), static_cast<INT>(pts.size()));
        }
        return;
    }

    const float gap = static_cast<float>(std::clamp(key.viz_bar_gap, 0, 8));
    const float bw = std::max(1.5f, (static_cast<float>(iw) - gap * static_cast<float>(bars - 1)) / static_cast<float>(bars));
    for (int i = 0; i < bars; ++i) {
        const float t = (bars > 1) ? static_cast<float>(i) / static_cast<float>(bars - 1) : 0.5f;
        const float bh = sample_height(i) * static_cast<float>(ih);
        const float bx = static_cast<float>(ix) + static_cast<float>(i) * (bw + gap);
        const float by = static_cast<float>(iy + ih) - bh;
        Gdiplus::SolidBrush br(lerp_col(t));
        if (key.viz_style == "led") {
            const float seg_h = 3.0f;
            const float seg_gap = 2.0f;
            for (float sy = static_cast<float>(iy + ih) - seg_h; sy >= by; sy -= (seg_h + seg_gap)) {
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

void copy_key_style(KeyItem& dst, const KeyItem& src) {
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
    dst.text_offset_y = src.text_offset_y;
    dst.press_scale = src.press_scale;
    dst.simulate_press = src.simulate_press;
    dst.show_counter = src.show_counter;
    dst.counter_size = src.counter_size;
    dst.counter_offset_x = src.counter_offset_x;
    dst.counter_offset_y = src.counter_offset_y;
    dst.counter_autofit = src.counter_autofit;
    dst.rain_thickness = src.rain_thickness;
    dst.rain_offset_y = src.rain_offset_y;
    dst.key_layer = src.key_layer;
    dst.rain_layer = src.rain_layer;
    dst.viz_source = src.viz_source;
    dst.viz_style = src.viz_style;
    dst.viz_bar_count = src.viz_bar_count;
    dst.viz_max_height = src.viz_max_height;
    dst.viz_bar_gap = src.viz_bar_gap;
    dst.viz_smoothing = src.viz_smoothing;
    dst.viz_mirror = src.viz_mirror;
    dst.viz_show_peaks = src.viz_show_peaks;
    dst.viz_monstercat = src.viz_monstercat;
    dst.viz_show_name = src.viz_show_name;
    dst.viz_device_name = src.viz_device_name;
    dst.viz_color_start = src.viz_color_start;
    dst.viz_color_end = src.viz_color_end;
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

struct EditorWindow::GridBrushCache {
    int grid_size = 0;
    int editor_key_size = 0;
    int key_spacing = -1;
    int width = 0;
    int height = 0;
    std::unique_ptr<Gdiplus::Bitmap> bmp;

    void ensure(int gs, int eks, int spacing, int cv_w, int cv_h) {
        gs = std::max(1, gs);
        eks = std::clamp(eks, 30, 120);
        spacing = std::max(0, spacing);
        cv_w = std::max(1, cv_w);
        cv_h = std::max(1, cv_h);
        if (bmp && grid_size == gs && editor_key_size == eks &&
            key_spacing == spacing && width == cv_w && height == cv_h) {
            return;
        }
        grid_size = gs;
        editor_key_size = eks;
        key_spacing = spacing;
        width = cv_w;
        height = cv_h;
        bmp.reset();

        bmp = std::make_unique<Gdiplus::Bitmap>(cv_w, cv_h, PixelFormat32bppRGB);
        if (!bmp || bmp->GetLastStatus() != Gdiplus::Ok) {
            bmp.reset();
            return;
        }
        Gdiplus::Graphics tg(bmp.get());
        tg.Clear(gdip(kBgCanvas));
        Gdiplus::Pen pen(Gdiplus::Color(16, 250, 250, 250), 1.0f);

        const double scale = static_cast<double>(eks) / 60.0;
        const double step = std::max(1.0, (60.0 + spacing) * scale / gs);

        const int i_min_x = static_cast<int>(std::floor(-static_cast<double>(kCanvasPadX) / step));
        const int i_max_x = static_cast<int>(std::ceil(static_cast<double>(cv_w - kCanvasPadX) / step));
        for (int i = i_min_x; i <= i_max_x; ++i) {
            const int x = kCanvasPadX + static_cast<int>(std::lround(static_cast<double>(i) * step));
            if (x >= 0 && x < cv_w) {
                tg.DrawLine(&pen, x, 0, x, cv_h);
            }
        }

        const int i_min_y = static_cast<int>(std::floor(-static_cast<double>(kCanvasPadY) / step));
        const int i_max_y = static_cast<int>(std::ceil(static_cast<double>(cv_h - kCanvasPadY) / step));
        for (int i = i_min_y; i <= i_max_y; ++i) {
            const int y = kCanvasPadY + static_cast<int>(std::lround(static_cast<double>(i) * step));
            if (y >= 0 && y < cv_h) {
                tg.DrawLine(&pen, 0, y, cv_w, y);
            }
        }
    }
};

EditorWindow::EditorWindow(const std::filesystem::path& base_dir,
                           AppConfig& cfg,
                           OverlayWindow& overlay,
                           InputHook& hook)
    : base_dir_(base_dir),
      cfg_(cfg),
      overlay_(overlay),
      hook_(hook),
      sidebar_w_(std::clamp(cfg.control_window.sidebar_width, 240, 360)) {}

EditorWindow::~EditorWindow() { destroy(); }

void EditorWindow::refresh_overlay_toggle() {
    if (hwnd_) InvalidateRect(hwnd_, &rc_titlebar_, FALSE);
}

void EditorWindow::set_check_updates_callback(std::function<void()> cb) {
    on_check_updates_ = std::move(cb);
}

bool EditorWindow::create(HINSTANCE hInstance) {
    if (hwnd_) return true;

    sidebar_w_ = std::clamp(cfg_.control_window.sidebar_width, 240, 360);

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
    cfg_.control_window.sidebar_width = sidebar_w_;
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

    int measured_w = 100;
    if (hwnd_ && font_cache_) {
        HDC hdc = GetDC(hwnd_);
        if (hdc) {
            Gdiplus::Graphics g(hdc);
            if (auto* font = font_cache_->get(12.0f, false)) {
                Gdiplus::RectF bounds{};
                g.MeasureString(cached_profile_label_.c_str(),
                                static_cast<INT>(cached_profile_label_.size()),
                                font,
                                Gdiplus::PointF(0.0f, 0.0f),
                                &bounds);
                measured_w = static_cast<int>(std::ceil(bounds.Width));
            }
            ReleaseDC(hwnd_, hdc);
        }
    }
    cached_profile_pill_w_ = std::clamp(measured_w + 26, 84, 220);
}

void EditorWindow::ensure_backbuffer(HDC hdc, int w, int h) {
    if (!back_dc_) {
        back_dc_ = CreateCompatibleDC(hdc);
        if (!back_dc_) return;
    }
    if (back_bmp_ && w <= back_cap_w_ && h <= back_cap_h_) return;

    const int cap_w = ((std::max(1, w) + 255) / 256) * 256;
    const int cap_h = ((std::max(1, h) + 255) / 256) * 256;

    if (back_old_bmp_) {
        SelectObject(back_dc_, back_old_bmp_);
        back_old_bmp_ = nullptr;
    }
    if (back_bmp_) {
        DeleteObject(back_bmp_);
        back_bmp_ = nullptr;
    }

    back_bmp_ = CreateCompatibleBitmap(hdc, cap_w, cap_h);
    if (back_bmp_) {
        back_old_bmp_ = SelectObject(back_dc_, back_bmp_);
        back_cap_w_ = cap_w;
        back_cap_h_ = cap_h;
    } else {
        back_cap_w_ = 0;
        back_cap_h_ = 0;
    }
}

void EditorWindow::shrink_backbuffer_if_needed(int w, int h) {
    if (!hwnd_ || !back_dc_ || !back_bmp_) return;
    if (back_cap_w_ <= w + 256 && back_cap_h_ <= h + 256) return;

    HDC hdc = GetDC(hwnd_);
    if (!hdc) return;
    const int cap_w = ((std::max(1, w) + 255) / 256) * 256;
    const int cap_h = ((std::max(1, h) + 255) / 256) * 256;

    if (back_old_bmp_) {
        SelectObject(back_dc_, back_old_bmp_);
        back_old_bmp_ = nullptr;
    }
    DeleteObject(back_bmp_);
    back_bmp_ = CreateCompatibleBitmap(hdc, cap_w, cap_h);
    if (back_bmp_) {
        back_old_bmp_ = SelectObject(back_dc_, back_bmp_);
        back_cap_w_ = cap_w;
        back_cap_h_ = cap_h;
    } else {
        back_cap_w_ = 0;
        back_cap_h_ = 0;
    }
    ReleaseDC(hwnd_, hdc);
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
    back_cap_w_ = 0;
    back_cap_h_ = 0;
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
    grid_cache_.reset();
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
    const size_t idx = *selected_indices_.begin();
    if (idx >= cfg_.keys.size()) return nullptr;
    return &cfg_.keys[idx];
}

const KeyItem* EditorWindow::primary_selected_key() const {
    if (selected_indices_.empty()) return nullptr;
    const size_t idx = *selected_indices_.begin();
    if (idx >= cfg_.keys.size()) return nullptr;
    return &cfg_.keys[idx];
}

double EditorWindow::canvas_scale() const {
    return static_cast<double>(std::clamp(cfg_.display.editor_key_size, 30, 120)) / 60.0;
}

RECT EditorWindow::key_canvas_rect(const KeyItem& key) const {
    const RectI r = compute_key_display_rect(key, cfg_.display.grid_size, cfg_.display.key_spacing);
    const double scale = canvas_scale();
    const int left = static_cast<int>(rc_canvas_.left) + kCanvasPadX + static_cast<int>(std::lround(r.x * scale));
    const int top = static_cast<int>(rc_canvas_.top) + kCanvasPadY + static_cast<int>(std::lround(r.y * scale));
    const int w = std::max(8, static_cast<int>(std::lround(r.w * scale)));
    const int h = std::max(8, static_cast<int>(std::lround(r.h * scale)));
    return {left, top, left + w, top + h};
}

RECT EditorWindow::inspector_header_rect() const {
    return {rc_inspector_.left, rc_inspector_.top, rc_inspector_.right, rc_inspector_.top + kInspHeaderH};
}

EditorWindow::SelectionFlags EditorWindow::compute_selection_flags() const {
    SelectionFlags f;
    f.single_sel = (selected_indices_.size() == 1);
    for (size_t idx : selected_indices_) {
        if (idx >= cfg_.keys.size()) continue;
        const auto& kt = cfg_.keys[idx].key_type;
        if (kt == "normal") {
            f.has_normal = true;
        } else if (kt == "kps_visualizer") {
            f.has_viz = true;
        } else {
            f.has_special_non_viz = true;
        }
    }
    return f;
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
        const RECT r = key_canvas_rect(cfg_.keys[static_cast<size_t>(i)]);
        if (pt_in_rect(x, y, r)) return i;
    }
    return -1;
}

void EditorWindow::update_child_edit(HWND ctrl,
                                     const RECT& target_rc,
                                     bool visible,
                                     bool enabled,
                                     RECT& last_rc,
                                     bool& last_vis,
                                     bool* last_enabled) {
    if (!ctrl || in_sizemove_) return;
    if (last_enabled && *last_enabled != enabled) {
        EnableWindow(ctrl, enabled ? TRUE : FALSE);
        *last_enabled = enabled;
    }
    if (visible) {
        if (!EqualRect(&last_rc, &target_rc)) {
            SetWindowPos(ctrl, nullptr,
                         static_cast<int>(target_rc.left),
                         static_cast<int>(target_rc.top),
                         std::max(1, static_cast<int>(target_rc.right - target_rc.left)),
                         std::max(1, static_cast<int>(target_rc.bottom - target_rc.top)),
                         SWP_NOZORDER | SWP_NOACTIVATE);
            last_rc = target_rc;
        }
        if (!last_vis) {
            ShowWindow(ctrl, SW_SHOW);
            last_vis = true;
        }
    } else {
        if (last_vis) {
            ShowWindow(ctrl, SW_HIDE);
            last_vis = false;
        }
    }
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
    const int max_sb_w = std::max(240, std::min(360, client_w_ - 320));
    sidebar_w_ = std::clamp(sidebar_w_, 240, max_sb_w);

    const int sb_right = kOuterPadX + sidebar_w_;
    const int cv_left = sb_right + kPaneGap;
    const int cv_right = std::max(cv_left + 1, client_w_ - kOuterPadX);

    rc_titlebar_ = {0, 0, client_w_, kTitleBarH};
    rc_sidebar_ = {kOuterPadX, body_top, sb_right, body_bottom};
    rc_splitter_ = {sb_right, body_top, cv_left, body_bottom};
    rc_canvas_ = {cv_left, body_top, cv_right, body_bottom};

    if (show_insp) {
        const int avail_w = std::max(220, cv_right - cv_left - kInspectorInset * 2);
        const int insp_w = std::min(kInspectorW, avail_w);
        const int insp_h = std::max(200, body_bottom - body_top - kInspectorInset * 2);
        const int min_x = cv_left + kInspectorInset;
        const int max_x = std::max(min_x, cv_right - kInspectorInset - insp_w);
        const int min_y = body_top + kInspectorInset;
        const int max_y = std::max(min_y, body_bottom - kInspectorInset - insp_h);
        if (inspector_has_custom_pos_) {
            inspector_pos_.x = std::clamp(static_cast<int>(inspector_pos_.x), min_x, max_x);
            inspector_pos_.y = std::clamp(static_cast<int>(inspector_pos_.y), min_y, max_y);
            rc_inspector_ = {inspector_pos_.x, inspector_pos_.y,
                             inspector_pos_.x + insp_w, inspector_pos_.y + insp_h};
        } else {
            rc_inspector_ = {max_x, min_y, max_x + insp_w, min_y + insp_h};
        }
    } else {
        rc_inspector_ = {cv_right, body_top, cv_right, body_bottom};
    }

    controls_.clear();
    insp_cards_.clear();
    insp_lbl_box_ = {};
    insp_code_box_ = {};

    auto add_ctrl = [&](int id, RECT r) { controls_.push_back({id, r, r}); };
    auto add_clipped_ctrl = [&](int id, RECT r, const RECT& clip) {
        RECT hit{};
        if (IntersectRect(&hit, &r, &clip)) {
            controls_.push_back({id, hit, r});
        }
    };

    // Titlebar controls (44px tall)
    add_ctrl(kCtrlSettings, {0, 0, 48, kTitleBarH});

    const int close_l = client_w_ - 46;
    const int max_l = close_l - 46;
    const int min_l = max_l - 46;
    const int ov_r = min_l - 12;
    const int ov_l = ov_r - 112;
    const int pill_r = std::min(136 + cached_profile_pill_w_, std::max(136 + 64, ov_l - 10));
    add_ctrl(kCtrlProfilePill, {136, 10, pill_r, 34});
    add_ctrl(kCtrlOverlayToggle, {ov_l, 10, ov_r, 34});
    add_ctrl(kCtrlMin, {min_l, 0, max_l, kTitleBarH});
    add_ctrl(kCtrlMax, {max_l, 0, close_l, kTitleBarH});
    add_ctrl(kCtrlClose, {close_l, 0, client_w_, kTitleBarH});

    // Sidebar content height:
    // Card 1 (46) + 12 + Card 2 (184) + 12 + Card 3 (224) + 12 + AddKey (38) + 10 + Profiles (36) + 6
    sidebar_content_h_ = (46 + 12) + (184 + 12) + (224 + 12) + (38 + 10) + 36 + 6;
    const int sb_view = std::max(1, static_cast<int>(rc_sidebar_.bottom - rc_sidebar_.top));
    sidebar_scroll_ = std::clamp(sidebar_scroll_, 0, std::max(0, sidebar_content_h_ - sb_view));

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

    // Display card (h=224)
    add_clipped_ctrl(kCtrlShowGrid, {sx + 12, sy + 10, sx + sw - 12, sy + 38}, rc_sidebar_);
    add_clipped_ctrl(kCtrlClickThrough, {sx + 12, sy + 42, sx + sw - 12, sy + 70}, rc_sidebar_);
    add_clipped_ctrl(kCtrlGridSize, {sx + 12, sy + 76, sx + sw - 12, sy + 118}, rc_sidebar_);
    add_clipped_ctrl(kCtrlEditorKeySize, {sx + 12, sy + 124, sx + sw - 12, sy + 166}, rc_sidebar_);
    add_clipped_ctrl(kCtrlKeySpacing, {sx + 12, sy + 172, sx + sw - 12, sy + 214}, rc_sidebar_);
    sy += 224 + 12;

    // Action buttons
    add_clipped_ctrl(kCtrlAddKey, {sx, sy, sx + sw, sy + 38}, rc_sidebar_);
    sy += 38 + 10;
    add_clipped_ctrl(kCtrlProfiles, {sx, sy, sx + sw, sy + 36}, rc_sidebar_);

    // Inspector controls (floating card, scrollable body with 7 titled section cards)
    if (show_insp) {
        const KeyItem* pk = primary_selected_key();
        const SelectionFlags flags = compute_selection_flags();
        const int insp_left = static_cast<int>(rc_inspector_.left);
        const int insp_right = static_cast<int>(rc_inspector_.right);
        const int insp_top = static_cast<int>(rc_inspector_.top);
        const int insp_bottom = static_cast<int>(rc_inspector_.bottom);
        const int insp_hdr_bottom = insp_top + kInspHeaderH;

        add_ctrl(kCtrlInspClose, {insp_right - 36, insp_top + 7, insp_right - 8, insp_top + 35});

        const int card_x = insp_left + 12;
        const int card_w = std::max(1, insp_right - insp_left - 24);
        const int ix = card_x + 12;
        const int iw = std::max(1, card_w - 24);

        const RECT insp_clip{insp_left + 1, insp_hdr_bottom, insp_right - 1, insp_bottom - 1};

        // Two-pass layout: pass 0 computes total content height & clamps scroll; pass 1 emits controls.
        constexpr int kCardTitleH = 26;
        constexpr int kCardPadB = 12;
        constexpr int kCardGap = 10;
        constexpr int kSwatchLblW = 92;
        constexpr int kSwatchRowH = 28;
        constexpr int kSwatchGap = 7;

        auto layout_body = [&](bool emit) -> int {
            int y = emit ? (insp_hdr_bottom + 10 - inspector_scroll_) : 10;
            int card_start_y = 0;

            auto begin_card = [&](const char* title_key) {
                card_start_y = y;
                y += kCardTitleH + 6;
                if (emit) {
                    insp_cards_.push_back({{card_x, card_start_y, card_x + card_w, card_start_y}, title_key});
                }
            };
            auto end_card = [&]() {
                y += kCardPadB;
                if (emit && !insp_cards_.empty()) {
                    insp_cards_.back().rc.bottom = y;
                }
                y += kCardGap;
            };
            auto add_slider = [&](int cid) {
                if (emit) add_clipped_ctrl(cid, {ix, y, ix + iw, y + 40}, insp_clip);
                y += 44;
            };
            auto add_check = [&](int cid) {
                if (emit) add_clipped_ctrl(cid, {ix, y, ix + iw, y + 26}, insp_clip);
                y += 30;
            };
            auto add_swatch = [&](int cid) {
                if (emit) add_clipped_ctrl(cid, {ix + kSwatchLblW, y, ix + iw, y + kSwatchRowH}, insp_clip);
                y += kSwatchRowH + kSwatchGap;
            };

            // 1. group_basic (single selection only)
            if (flags.single_sel) {
                begin_card("group_basic");
                if (flags.has_normal) {
                    constexpr int kBindBtnW = 74;
                    if (emit) {
                        insp_code_box_ = {ix, y + 18, ix + iw - kBindBtnW - 6, y + 48};
                        add_clipped_ctrl(kCtrlBindKey, {ix + iw - kBindBtnW, y + 18, ix + iw, y + 48}, insp_clip);
                    }
                    y += 56;
                }
                if (emit) {
                    insp_lbl_box_ = {ix, y + 18, ix + iw, y + 48};
                }
                y += 52;
                end_card();
            }

            // 2. group_colors
            begin_card("group_colors");
            add_swatch(kCtrlColorBg);
            add_swatch(kCtrlColorPressed);
            add_swatch(kCtrlColorBorder);
            add_swatch(kCtrlColorText);
            if (flags.has_normal) {
                add_swatch(kCtrlColorRain);
            }
            y -= kSwatchGap;
            end_card();

            // 3. group_shape
            begin_card("group_shape");
            add_slider(kCtrlKeyWidth);
            add_slider(kCtrlKeyHeight);
            add_slider(kCtrlBorderWidth);
            add_slider(kCtrlCornerRadius);
            add_slider(kCtrlPressScale);
            y -= 4;
            end_card();

            // 4. group_text_counter
            begin_card("group_text_counter");
            add_slider(kCtrlFontSize);
            add_check(kCtrlFontBold);
            add_slider(kCtrlTextOffsetY);
            if (flags.has_normal) {
                add_check(kCtrlShowCounter);
                add_slider(kCtrlCounterSize);
                add_slider(kCtrlCounterOffsetX);
                add_slider(kCtrlCounterOffsetY);
                add_check(kCtrlCounterAutofit);
                if (emit) add_clipped_ctrl(kCtrlResetCounter, {ix, y + 2, ix + iw, y + 32}, insp_clip);
                y += 36;
            }
            if (flags.has_special_non_viz) {
                add_check(kCtrlSimulatePress);
            }
            end_card();

            // 5. group_rain_effect (if has_normal)
            if (flags.has_normal) {
                begin_card("group_rain_effect");
                add_slider(kCtrlRainThickness);
                add_slider(kCtrlRainOffsetY);
                y -= 4;
                end_card();
            }

            // 6. group_layers
            begin_card("group_layers");
            add_slider(kCtrlKeyLayer);
            if (flags.has_normal) {
                add_slider(kCtrlRainLayer);
            }
            y -= 4;
            end_card();

            // 7. group_visualizer (if has_viz)
            if (flags.has_viz) {
                begin_card("group_visualizer");
                y += 18;  // viz_source label
                const int half_w = (iw - 6) / 2;
                if (emit) {
                    add_clipped_ctrl(kCtrlVizAudio, {ix, y, ix + half_w, y + 28}, insp_clip);
                    add_clipped_ctrl(kCtrlVizKps, {ix + half_w + 6, y, ix + iw, y + 28}, insp_clip);
                }
                y += 36;

                if (pk && pk->viz_source != "kps") {
                    y += 18;  // viz_device label
                    if (emit) add_clipped_ctrl(kCtrlVizDevice, {ix, y, ix + iw, y + 28}, insp_clip);
                    y += 36;
                }

                y += 18;  // viz_style label
                const int third_w = (iw - 12) / 3;
                if (emit) {
                    add_clipped_ctrl(kCtrlVizBars, {ix, y, ix + third_w, y + 28}, insp_clip);
                    add_clipped_ctrl(kCtrlVizWave, {ix + third_w + 6, y, ix + third_w * 2 + 6, y + 28}, insp_clip);
                    add_clipped_ctrl(kCtrlVizLed, {ix + (third_w + 6) * 2, y, ix + iw, y + 28}, insp_clip);
                }
                y += 38;

                add_swatch(kCtrlColorVizStart);
                add_swatch(kCtrlColorVizEnd);
                y += 2;

                add_slider(kCtrlVizBarCount);
                add_slider(kCtrlVizMaxHeight);
                add_slider(kCtrlVizBarGap);
                add_slider(kCtrlVizSmoothing);

                add_check(kCtrlVizMirror);
                add_check(kCtrlVizShowPeaks);
                add_check(kCtrlVizMonstercat);
                add_check(kCtrlVizShowName);
                end_card();
            }

            // Bottom delete button
            if (emit) add_clipped_ctrl(kCtrlDeleteKey, {card_x, y, card_x + card_w, y + 36}, insp_clip);
            y += 48;
            return y;
        };

        inspector_content_h_ = layout_body(false);
        const int insp_view = std::max(1, insp_bottom - insp_hdr_bottom);
        inspector_scroll_ = std::clamp(inspector_scroll_, 0, std::max(0, inspector_content_h_ - insp_view));
        layout_body(true);

        // Update Win32 EDIT controls (skipped if no-op or during sizemove)
        const bool show_lbl = flags.single_sel &&
                              insp_lbl_box_.top >= insp_hdr_bottom + 2 &&
                              insp_lbl_box_.bottom <= insp_bottom - 6;
        RECT lbl_inner{
            insp_lbl_box_.left + 8,
            insp_lbl_box_.top + 6,
            insp_lbl_box_.right - 8,
            insp_lbl_box_.bottom - 6,
        };
        update_child_edit(edit_label_, lbl_inner, show_lbl, flags.single_sel,
                          last_edit_label_rc_, last_edit_label_vis_, nullptr);

        const bool code_enabled = flags.single_sel && flags.has_normal;
        const bool show_code = code_enabled &&
                               insp_code_box_.top >= insp_hdr_bottom + 2 &&
                               insp_code_box_.bottom <= insp_bottom - 6;
        RECT code_inner{
            insp_code_box_.left + 8,
            insp_code_box_.top + 6,
            insp_code_box_.right - 8,
            insp_code_box_.bottom - 6,
        };
        update_child_edit(edit_keycode_, code_inner, show_code, code_enabled,
                          last_edit_code_rc_, last_edit_code_vis_, &last_edit_code_enabled_);
    } else {
        update_child_edit(edit_label_, {}, false, false,
                          last_edit_label_rc_, last_edit_label_vis_, nullptr);
        update_child_edit(edit_keycode_, {}, false, false,
                          last_edit_code_rc_, last_edit_code_vis_, &last_edit_code_enabled_);
    }
}

void EditorWindow::sync_edit_controls() {
    syncing_edits_ = true;
    const KeyItem* pk = primary_selected_key();
    if (pk) {
        if (edit_label_) {
            const std::wstring nick = I18n::utf8_to_wide(pk->nickname);
            SetWindowTextW(edit_label_, nick.c_str());
            const std::wstring cue = I18n::utf8_to_wide(pk->display_name);
            SendMessageW(edit_label_, kEmSetCueBanner, TRUE, reinterpret_cast<LPARAM>(cue.c_str()));
        }
        if (edit_keycode_) {
            const std::wstring kc = I18n::utf8_to_wide(pk->key_code);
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
        undo_stack_.pop_front();
    }
    redo_stack_.clear();
}

void EditorWindow::undo() {
    if (undo_stack_.empty()) return;
    binding_key_ = false;

    std::set<std::string> prev_ids;
    for (size_t idx : selected_indices_) {
        if (idx < cfg_.keys.size()) prev_ids.insert(cfg_.keys[idx].id);
    }

    redo_stack_.push_back(cfg_.keys);
    cfg_.keys = std::move(undo_stack_.back());
    undo_stack_.pop_back();

    selected_indices_.clear();
    for (size_t i = 0; i < cfg_.keys.size(); ++i) {
        if (prev_ids.contains(cfg_.keys[i].id)) {
            selected_indices_.insert(i);
        }
    }
    if (selected_indices_.empty()) inspector_open_ = false;

    recompute_layout();
    sync_edit_controls();
    save_and_sync_overlay();
    InvalidateRect(hwnd_, nullptr, FALSE);
    show_toast(hwnd_, I18n::w("toast_undo"));
}

void EditorWindow::redo() {
    if (redo_stack_.empty()) return;
    binding_key_ = false;

    std::set<std::string> prev_ids;
    for (size_t idx : selected_indices_) {
        if (idx < cfg_.keys.size()) prev_ids.insert(cfg_.keys[idx].id);
    }

    undo_stack_.push_back(cfg_.keys);
    cfg_.keys = std::move(redo_stack_.back());
    redo_stack_.pop_back();

    selected_indices_.clear();
    for (size_t i = 0; i < cfg_.keys.size(); ++i) {
        if (prev_ids.contains(cfg_.keys[i].id)) {
            selected_indices_.insert(i);
        }
    }
    if (selected_indices_.empty()) inspector_open_ = false;

    recompute_layout();
    sync_edit_controls();
    save_and_sync_overlay();
    InvalidateRect(hwnd_, nullptr, FALSE);
    show_toast(hwnd_, I18n::w("toast_redo"));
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
    binding_key_ = false;
    push_undo();
    selected_indices_.clear();

    POINT pt{};
    GetCursorPos(&pt);
    ScreenToClient(hwnd_, &pt);
    const bool in_canvas = pt_in_rect(static_cast<int>(pt.x), static_cast<int>(pt.y), rc_canvas_) &&
                           !(is_inspector_visible() &&
                             pt_in_rect(static_cast<int>(pt.x), static_cast<int>(pt.y), rc_inspector_));

    if (in_canvas) {
        int min_x = clipboard_[0].x;
        int max_x = clipboard_[0].x;
        int min_y = clipboard_[0].y;
        int max_y = clipboard_[0].y;
        for (const auto& item : clipboard_) {
            min_x = std::min(min_x, item.x);
            max_x = std::max(max_x, item.x);
            min_y = std::min(min_y, item.y);
            max_y = std::max(max_y, item.y);
        }
        const int cx = (min_x + max_x) / 2;
        const int cy = (min_y + max_y) / 2;
        const double step = static_cast<double>(std::clamp(cfg_.display.editor_key_size, 30, 120)) /
                            std::max(1, cfg_.display.grid_size);
        const int target_gx = std::max(0, static_cast<int>(std::lround(
            (static_cast<int>(pt.x) - (static_cast<int>(rc_canvas_.left) + kCanvasPadX)) / step)));
        const int target_gy = std::max(0, static_cast<int>(std::lround(
            (static_cast<int>(pt.y) - (static_cast<int>(rc_canvas_.top) + kCanvasPadY)) / step)));
        const int off_x = target_gx - cx;
        const int off_y = target_gy - cy;

        for (const auto& item : clipboard_) {
            KeyItem copy = item;
            copy.x = std::max(0, item.x + off_x);
            copy.y = std::max(0, item.y + off_y);
            copy.id = generate_key_id();
            copy.counter = 0;
            cfg_.keys.push_back(std::move(copy));
            selected_indices_.insert(cfg_.keys.size() - 1);
        }
    } else {
        for (auto& item : clipboard_) {
            item.x += 1;
            item.y += 1;
            KeyItem copy = item;
            copy.id = generate_key_id();
            copy.counter = 0;
            cfg_.keys.push_back(std::move(copy));
            selected_indices_.insert(cfg_.keys.size() - 1);
        }
    }

    recompute_layout();
    sync_edit_controls();
    save_and_sync_overlay();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void EditorWindow::delete_selected() {
    if (selected_indices_.empty()) return;
    binding_key_ = false;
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
    binding_key_ = false;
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
    apply_format_painter_to_batch({target_idx});
}

void EditorWindow::apply_format_painter_to_batch(const std::vector<size_t>& targets) {
    if (targets.empty()) return;
    bool any_valid = false;
    for (size_t idx : targets) {
        if (idx < cfg_.keys.size()) {
            any_valid = true;
            break;
        }
    }
    if (!any_valid) return;

    push_undo();
    for (size_t idx : targets) {
        if (idx < cfg_.keys.size()) {
            copy_key_style(cfg_.keys[idx], format_painter_src_);
        }
    }
    save_and_sync_overlay();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void EditorWindow::apply_bound_key(const std::string& code, const std::string& label) {
    if (!binding_key_) return;
    binding_key_ = false;
    KeyItem* pk = primary_selected_key();
    if (!pk || selected_indices_.size() != 1 || pk->key_type != "normal") {
        InvalidateRect(hwnd_, &rc_inspector_, FALSE);
        return;
    }
    push_undo();
    pk->key_code = code;
    pk->display_name = label;
    sync_edit_controls();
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
        case ColorField::VizStart: initial = pk->viz_color_start; break;
        case ColorField::VizEnd: initial = pk->viz_color_end; break;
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
            case ColorField::VizStart: dst = &k.viz_color_start; break;
            case ColorField::VizEnd: dst = &k.viz_color_end; break;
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
    const int left = static_cast<int>(active_slider_track_.left) + 8;
    const int right = static_cast<int>(active_slider_track_.right) - 8;
    const float t = (right > left)
                        ? std::clamp(static_cast<float>(x - left) / static_cast<float>(right - left), 0.0f, 1.0f)
                        : 0.0f;
    auto map_i = [&](int lo, int hi) { return lo + static_cast<int>(std::lround(t * (hi - lo))); };

    bool changed = false;
    auto apply_selected = [&](auto fn) {
        for (size_t idx : selected_indices_) {
            if (idx < cfg_.keys.size() && fn(cfg_.keys[idx])) {
                changed = true;
            }
        }
    };

    switch (slider) {
        case SliderId::RainSpeed: {
            const int v = map_i(1, 30);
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
            const int v = map_i(1, 10);
            const int old_gs = std::max(1, cfg_.display.grid_size);
            if (old_gs == v) return;
            for (auto& k : cfg_.keys) {
                k.x = static_cast<int>(std::lround(static_cast<double>(k.x) * v / old_gs));
                k.y = static_cast<int>(std::lround(static_cast<double>(k.y) * v / old_gs));
            }
            cfg_.display.grid_size = v;
            changed = true;
            break;
        }
        case SliderId::EditorKeySize: {
            const int v = map_i(30, 120);
            if (cfg_.display.editor_key_size == v) return;
            cfg_.display.editor_key_size = v;
            changed = true;
            break;
        }
        case SliderId::KeySpacing: {
            const int v = map_i(-20, 20);
            if (cfg_.display.key_spacing == v) return;
            cfg_.display.key_spacing = v;
            changed = true;
            break;
        }
        case SliderId::KeyWidth: {
            const int v = map_i(10, 1500);
            apply_selected([v](KeyItem& k) {
                if (k.width == v) return false;
                k.width = v;
                return true;
            });
            break;
        }
        case SliderId::KeyHeight: {
            const int v = map_i(10, 300);
            apply_selected([v](KeyItem& k) {
                if (k.height == v) return false;
                k.height = v;
                return true;
            });
            break;
        }
        case SliderId::BorderWidth: {
            const int v = map_i(0, 10);
            apply_selected([v](KeyItem& k) {
                if (k.border_width == v) return false;
                k.border_width = v;
                return true;
            });
            break;
        }
        case SliderId::CornerRadius: {
            const int v = map_i(0, 30);
            apply_selected([v](KeyItem& k) {
                if (k.corner_radius == v) return false;
                k.corner_radius = v;
                return true;
            });
            break;
        }
        case SliderId::PressScale: {
            const int v = map_i(50, 120);
            const float f = static_cast<float>(v) / 100.0f;
            apply_selected([v, f](KeyItem& k) {
                if (static_cast<int>(std::lround(k.press_scale * 100.0f)) == v) return false;
                k.press_scale = f;
                return true;
            });
            break;
        }
        case SliderId::FontSize: {
            const int v = map_i(8, 48);
            apply_selected([v](KeyItem& k) {
                if (k.font_size == v) return false;
                k.font_size = v;
                return true;
            });
            break;
        }
        case SliderId::TextOffsetY: {
            const int v = map_i(-50, 50);
            apply_selected([v](KeyItem& k) {
                if (k.text_offset_y == v) return false;
                k.text_offset_y = v;
                return true;
            });
            break;
        }
        case SliderId::CounterSize: {
            const int v = map_i(8, 64);
            apply_selected([v](KeyItem& k) {
                if (k.counter_size == v) return false;
                k.counter_size = v;
                return true;
            });
            break;
        }
        case SliderId::CounterOffsetX: {
            const int v = map_i(-100, 100);
            apply_selected([v](KeyItem& k) {
                if (k.counter_offset_x == v) return false;
                k.counter_offset_x = v;
                return true;
            });
            break;
        }
        case SliderId::CounterOffsetY: {
            const int v = map_i(-100, 100);
            apply_selected([v](KeyItem& k) {
                if (k.counter_offset_y == v) return false;
                k.counter_offset_y = v;
                return true;
            });
            break;
        }
        case SliderId::RainThickness: {
            const int v = map_i(-50, 50);
            apply_selected([v](KeyItem& k) {
                if (k.rain_thickness == v) return false;
                k.rain_thickness = v;
                return true;
            });
            break;
        }
        case SliderId::RainOffsetY: {
            const int v = map_i(-200, 200);
            apply_selected([v](KeyItem& k) {
                if (k.rain_offset_y == v) return false;
                k.rain_offset_y = v;
                return true;
            });
            break;
        }
        case SliderId::KeyLayer: {
            const int v = map_i(0, 5);
            apply_selected([v](KeyItem& k) {
                if (k.key_layer == v) return false;
                k.key_layer = v;
                return true;
            });
            break;
        }
        case SliderId::RainLayer: {
            const int v = map_i(0, 5);
            apply_selected([v](KeyItem& k) {
                if (k.rain_layer == v) return false;
                k.rain_layer = v;
                return true;
            });
            break;
        }
        case SliderId::VizBarCount: {
            const int v = map_i(4, 64);
            apply_selected([v](KeyItem& k) {
                if (k.viz_bar_count == v) return false;
                k.viz_bar_count = v;
                return true;
            });
            break;
        }
        case SliderId::VizMaxHeight: {
            const int v = map_i(10, 100);
            apply_selected([v](KeyItem& k) {
                if (k.viz_max_height == v) return false;
                k.viz_max_height = v;
                return true;
            });
            break;
        }
        case SliderId::VizBarGap: {
            const int v = map_i(0, 8);
            apply_selected([v](KeyItem& k) {
                if (k.viz_bar_gap == v) return false;
                k.viz_bar_gap = v;
                return true;
            });
            break;
        }
        case SliderId::VizSmoothing: {
            const int v = map_i(0, 95);
            apply_selected([v](KeyItem& k) {
                if (k.viz_smoothing == v) return false;
                k.viz_smoothing = v;
                return true;
            });
            break;
        }
        default:
            return;
    }
    if (!changed) return;
    switch (slider) {
        case SliderId::RainSpeed:
            InvalidateRect(hwnd_, &rc_sidebar_, FALSE);
            break;
        case SliderId::GridSize:
        case SliderId::EditorKeySize:
        case SliderId::KeySpacing:
            InvalidateRect(hwnd_, &rc_sidebar_, FALSE);
            InvalidateRect(hwnd_, &rc_canvas_, FALSE);
            break;
        default:
            if (is_inspector_visible()) {
                InvalidateRect(hwnd_, &rc_inspector_, FALSE);
            }
            InvalidateRect(hwnd_, &rc_canvas_, FALSE);
            break;
    }
}

void EditorWindow::handle_control_click(int id) {
    if (id != kCtrlBindKey) {
        binding_key_ = false;
    }

    switch (id) {
        case kCtrlSettings: {
            bool changed = show_settings_dialog(hwnd_, base_dir_, cfg_, [this]() {
                if (!hwnd_) return;
                overlay_.sync_config_in_memory();
                recompute_layout();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }, on_check_updates_);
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
            InvalidateRect(hwnd_, &rc_titlebar_, FALSE);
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
            InvalidateRect(hwnd_, &rc_sidebar_, FALSE);
            break;
        case kCtrlRainEnable:
            cfg_.rain.enabled = !cfg_.rain.enabled;
            save_and_sync_overlay();
            InvalidateRect(hwnd_, &rc_sidebar_, FALSE);
            break;
        case kCtrlRainFade:
            cfg_.rain.fade_enabled = !cfg_.rain.fade_enabled;
            save_and_sync_overlay();
            InvalidateRect(hwnd_, &rc_sidebar_, FALSE);
            break;
        case kCtrlRainUp:
            cfg_.rain.direction = "up";
            save_and_sync_overlay();
            InvalidateRect(hwnd_, &rc_sidebar_, FALSE);
            break;
        case kCtrlRainDown:
            cfg_.rain.direction = "down";
            save_and_sync_overlay();
            InvalidateRect(hwnd_, &rc_sidebar_, FALSE);
            break;
        case kCtrlShowGrid:
            cfg_.display.grid_visible = !cfg_.display.grid_visible;
            save_app_config_state(base_dir_, cfg_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case kCtrlClickThrough:
            overlay_.set_click_through(!cfg_.display.click_through);
            save_app_config_state(base_dir_, cfg_);
            InvalidateRect(hwnd_, &rc_sidebar_, FALSE);
            break;
        case kCtrlAddKey:
            add_key_via_dialog();
            break;

        // Inspector
        case kCtrlInspClose:
            inspector_open_ = false;
            recompute_layout();
            InvalidateRect(hwnd_, &rc_canvas_, FALSE);
            break;
        case kCtrlBindKey:
            binding_key_ = !binding_key_;
            InvalidateRect(hwnd_, &rc_inspector_, FALSE);
            break;
        case kCtrlColorBg: open_color_picker(ColorField::Bg); break;
        case kCtrlColorPressed: open_color_picker(ColorField::Pressed); break;
        case kCtrlColorRain: open_color_picker(ColorField::Rain); break;
        case kCtrlColorBorder: open_color_picker(ColorField::Border); break;
        case kCtrlColorText: open_color_picker(ColorField::Text); break;
        case kCtrlColorVizStart: open_color_picker(ColorField::VizStart); break;
        case kCtrlColorVizEnd: open_color_picker(ColorField::VizEnd); break;

        case kCtrlFontBold:
            if (auto* pk = primary_selected_key()) {
                push_undo();
                const bool next = !pk->font_bold;
                for (size_t idx : selected_indices_)
                    if (idx < cfg_.keys.size()) cfg_.keys[idx].font_bold = next;
                save_and_sync_overlay();
                InvalidateRect(hwnd_, &rc_canvas_, FALSE);
            }
            break;
        case kCtrlShowCounter:
            if (auto* pk = primary_selected_key()) {
                push_undo();
                const bool next = !pk->show_counter;
                for (size_t idx : selected_indices_)
                    if (idx < cfg_.keys.size()) cfg_.keys[idx].show_counter = next;
                save_and_sync_overlay();
                InvalidateRect(hwnd_, &rc_canvas_, FALSE);
            }
            break;
        case kCtrlCounterAutofit:
            if (auto* pk = primary_selected_key()) {
                push_undo();
                const bool next = !pk->counter_autofit;
                for (size_t idx : selected_indices_)
                    if (idx < cfg_.keys.size()) cfg_.keys[idx].counter_autofit = next;
                save_and_sync_overlay();
                InvalidateRect(hwnd_, &rc_canvas_, FALSE);
            }
            break;
        case kCtrlSimulatePress:
            if (auto* pk = primary_selected_key()) {
                push_undo();
                const bool next = !pk->simulate_press;
                for (size_t idx : selected_indices_)
                    if (idx < cfg_.keys.size()) cfg_.keys[idx].simulate_press = next;
                save_and_sync_overlay();
                InvalidateRect(hwnd_, &rc_inspector_, FALSE);
            }
            break;
        case kCtrlResetCounter:
            if (!selected_indices_.empty()) {
                push_undo();
                for (size_t idx : selected_indices_)
                    if (idx < cfg_.keys.size()) cfg_.keys[idx].counter = 0;
                save_and_sync_overlay();
                InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                show_toast(hwnd_, I18n::w("toast_reset_counter"));
            }
            break;
        case kCtrlVizAudio:
        case kCtrlVizKps: {
            push_undo();
            const std::string src = (id == kCtrlVizAudio) ? "audio" : "kps";
            for (size_t idx : selected_indices_)
                if (idx < cfg_.keys.size()) cfg_.keys[idx].viz_source = src;
            recompute_layout();
            save_and_sync_overlay();
            InvalidateRect(hwnd_, &rc_canvas_, FALSE);
            break;
        }
        case kCtrlVizDevice:
            if (auto* pk = primary_selected_key()) {
                std::vector<std::string> devices = {""};
                auto listed = AudioCaptureNative::enumerate_loopback_devices();
                devices.insert(devices.end(), listed.begin(), listed.end());
                auto it = std::find(devices.begin(), devices.end(), pk->viz_device_name);
                const size_t next_i = (it == devices.end())
                                          ? 0
                                          : (static_cast<size_t>(std::distance(devices.begin(), it)) + 1) % devices.size();
                const std::string next_dev = devices[next_i];
                push_undo();
                for (size_t idx : selected_indices_)
                    if (idx < cfg_.keys.size()) cfg_.keys[idx].viz_device_name = next_dev;
                save_and_sync_overlay();
                InvalidateRect(hwnd_, &rc_inspector_, FALSE);
            }
            break;
        case kCtrlVizBars:
        case kCtrlVizWave:
        case kCtrlVizLed: {
            push_undo();
            const std::string st = (id == kCtrlVizBars) ? "bars" : (id == kCtrlVizWave ? "wave" : "led");
            for (size_t idx : selected_indices_)
                if (idx < cfg_.keys.size()) cfg_.keys[idx].viz_style = st;
            save_and_sync_overlay();
            InvalidateRect(hwnd_, &rc_canvas_, FALSE);
            break;
        }
        case kCtrlVizMirror:
            if (auto* pk = primary_selected_key()) {
                push_undo();
                const bool next = !pk->viz_mirror;
                for (size_t idx : selected_indices_)
                    if (idx < cfg_.keys.size()) cfg_.keys[idx].viz_mirror = next;
                save_and_sync_overlay();
                InvalidateRect(hwnd_, &rc_canvas_, FALSE);
            }
            break;
        case kCtrlVizShowPeaks:
            if (auto* pk = primary_selected_key()) {
                push_undo();
                const bool next = !pk->viz_show_peaks;
                for (size_t idx : selected_indices_)
                    if (idx < cfg_.keys.size()) cfg_.keys[idx].viz_show_peaks = next;
                save_and_sync_overlay();
                InvalidateRect(hwnd_, &rc_inspector_, FALSE);
            }
            break;
        case kCtrlVizMonstercat:
            if (auto* pk = primary_selected_key()) {
                push_undo();
                const bool next = !pk->viz_monstercat;
                for (size_t idx : selected_indices_)
                    if (idx < cfg_.keys.size()) cfg_.keys[idx].viz_monstercat = next;
                save_and_sync_overlay();
                InvalidateRect(hwnd_, &rc_inspector_, FALSE);
            }
            break;
        case kCtrlVizShowName:
            if (auto* pk = primary_selected_key()) {
                push_undo();
                const bool next = !pk->viz_show_name;
                for (size_t idx : selected_indices_)
                    if (idx < cfg_.keys.size()) cfg_.keys[idx].viz_show_name = next;
                save_and_sync_overlay();
                InvalidateRect(hwnd_, &rc_canvas_, FALSE);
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

    // Settings gear button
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

    // Profile pill
    RECT rc_prof = find_rc(kCtrlProfilePill);
    const bool prof_hovered = (hover_ctrl_ == kCtrlProfilePill);
    fill_round_rect(g, rc_prof, 12.0f, gdip(prof_hovered ? kBgHover : kBgElevated));
    stroke_round_rect(g, rc_prof, 12.0f, gdip(kBorderDefault));
    update_profile_label();
    RECT rc_prof_txt{rc_prof.left + 10, rc_prof.top, rc_prof.right - 10, rc_prof.bottom};
    draw_text(g, font_cache_.get(), cached_profile_label_, rc_prof_txt, 12.0f, false,
              gdip(prof_hovered ? kTextPrimary : kTextSoft), Gdiplus::StringAlignmentCenter);

    // Overlay Show/Hide pill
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

    // Window control buttons
    Gdiplus::Pen win_pen(gdip(kTextPrimary), 1.5f);
    win_pen.SetStartCap(Gdiplus::LineCapRound);
    win_pen.SetEndCap(Gdiplus::LineCapRound);
    win_pen.SetLineJoin(Gdiplus::LineJoinRound);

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
            Gdiplus::GraphicsPath max_path;
            add_round_rect(max_path, Gdiplus::RectF(cx - 5.0f, cy - 5.0f, 10.0f, 10.0f), 1.5f);
            g.DrawPath(&win_pen, &max_path);
        }
    }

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

    // Display card (h=224)
    RECT c3{sx, sy, sx + sw, sy + 224};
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
    if (find_rc(kCtrlEditorKeySize, r)) {
        draw_slider_row(g, font_cache_.get(), r, I18n::w("editor_key_size"),
                        std::clamp(cfg_.display.editor_key_size, 30, 120), 30, 120,
                        hover_ctrl_ == kCtrlEditorKeySize, active_slider_ == SliderId::EditorKeySize, L"px");
    }
    if (find_rc(kCtrlKeySpacing, r)) {
        draw_slider_row(g, font_cache_.get(), r, I18n::w("key_spacing"),
                        cfg_.display.key_spacing, -20, 20,
                        hover_ctrl_ == kCtrlKeySpacing, active_slider_ == SliderId::KeySpacing, L"px");
    }

    // Primary Add Key button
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

    // Profiles button
    if (find_rc(kCtrlProfiles, r)) {
        const COLORREF bg = (pressed_ctrl_ == kCtrlProfiles)
                                ? kBgPressed
                                : (hover_ctrl_ == kCtrlProfiles ? kBgHover : kBgControl);
        fill_round_rect(g, r, 8.0f, gdip(bg));
        stroke_round_rect(g, r, 8.0f, gdip(hover_ctrl_ == kCtrlProfiles ? kBorderHover : kBorderDefault));
        draw_text(g, font_cache_.get(), I18n::w("profiles"), r, 12.5f, false, gdip(kTextPrimary), Gdiplus::StringAlignmentCenter);
    }

    draw_scrollbar_thumb(g, rc_sidebar_, sidebar_content_h_, sidebar_scroll_);
    g.Restore(sb_state);
}

void EditorWindow::paint_canvas(void* g_ptr) {
    auto& g = *static_cast<Gdiplus::Graphics*>(g_ptr);

    Gdiplus::GraphicsState cv_state = g.Save();
    const int cv_x = static_cast<int>(rc_canvas_.left);
    const int cv_y = static_cast<int>(rc_canvas_.top);
    const int cv_w = static_cast<int>(rc_canvas_.right - rc_canvas_.left);
    const int cv_h = static_cast<int>(rc_canvas_.bottom - rc_canvas_.top);

    g.SetClip(Gdiplus::Rect(cv_x, cv_y, cv_w, cv_h), Gdiplus::CombineModeIntersect);

    Gdiplus::RectF clip_f{};
    g.GetClipBounds(&clip_f);
    const int d_left = std::clamp(static_cast<int>(std::floor(clip_f.GetLeft())), cv_x, cv_x + cv_w);
    const int d_top = std::clamp(static_cast<int>(std::floor(clip_f.GetTop())), cv_y, cv_y + cv_h);
    const int d_right = std::clamp(static_cast<int>(std::ceil(clip_f.GetRight())), d_left, cv_x + cv_w);
    const int d_bottom = std::clamp(static_cast<int>(std::ceil(clip_f.GetBottom())), d_top, cv_y + cv_h);
    const RECT dirty_cv{d_left, d_top, d_right, d_bottom};
    const int d_w = d_right - d_left;
    const int d_h = d_bottom - d_top;

    // Cached opaque zero-drift grid matching key_spacing + grid_size + editor_key_size
    if (d_w > 0 && d_h > 0) {
        if (cfg_.display.grid_visible && cv_w > 0 && cv_h > 0) {
            if (!grid_cache_) {
                grid_cache_ = std::make_unique<GridBrushCache>();
            }
            grid_cache_->ensure(cfg_.display.grid_size,
                                cfg_.display.editor_key_size,
                                cfg_.display.key_spacing,
                                cv_w,
                                cv_h);
            if (grid_cache_->bmp) {
                const auto prev_mode = g.GetCompositingMode();
                const auto prev_interp = g.GetInterpolationMode();
                const auto prev_qual = g.GetCompositingQuality();
                g.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
                g.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
                g.SetCompositingQuality(Gdiplus::CompositingQualityHighSpeed);
                g.DrawImage(grid_cache_->bmp.get(),
                            d_left, d_top,
                            d_left - cv_x, d_top - cv_y,
                            d_w, d_h,
                            Gdiplus::UnitPixel);
                g.SetCompositingQuality(prev_qual);
                g.SetInterpolationMode(prev_interp);
                g.SetCompositingMode(prev_mode);
            } else {
                Gdiplus::SolidBrush cv_bg(gdip(kBgCanvas));
                g.FillRectangle(&cv_bg, d_left, d_top, d_w, d_h);
            }
        } else {
            Gdiplus::SolidBrush cv_bg(gdip(kBgCanvas));
            g.FillRectangle(&cv_bg, d_left, d_top, d_w, d_h);
        }
    }

    const double scale = canvas_scale();

    // Render keys scaled to editor_key_size (culled to dirty_cv)
    for (size_t i = 0; i < cfg_.keys.size(); ++i) {
        const auto& k = cfg_.keys[i];
        const RECT kr = key_canvas_rect(k);
        const int pad = std::max(4, k.border_width + 2);
        const RECT k_bound{kr.left - pad, kr.top - pad, kr.right + pad, kr.bottom + pad};
        if (!rects_intersect(k_bound, dirty_cv)) continue;
        const int kw = static_cast<int>(kr.right - kr.left);
        const int kh = static_cast<int>(kr.bottom - kr.top);
        const int max_rad = std::max(0, std::min(kw, kh) / 2);
        const float rad = static_cast<float>(std::clamp(static_cast<int>(std::lround(k.corner_radius * scale)), 0, max_rad));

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

        if (k.border_width > 0) {
            Gdiplus::Color bd_col(k.border_color.a, k.border_color.r, k.border_color.g, k.border_color.b);
            stroke_round_rect(g, kr, rad, bd_col, static_cast<float>(k.border_width));
        }

        if (k.key_type == "kps_visualizer") {
            draw_visualizer_preview(g, k, kr);
            if (k.viz_show_name) {
                const std::wstring vlabel = I18n::utf8_to_wide(!k.nickname.empty() ? k.nickname : k.display_name);
                if (!vlabel.empty()) {
                    Gdiplus::Color tc(k.text_color.a, k.text_color.r, k.text_color.g, k.text_color.b);
                    draw_text(g, font_cache_.get(), vlabel, kr,
                              std::max(8.0f, static_cast<float>(k.font_size * scale)), k.font_bold,
                              tc, Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
                }
            }
        } else {
            const std::wstring label = I18n::utf8_to_wide(!k.nickname.empty() ? k.nickname : k.display_name);
            Gdiplus::Color tc(k.text_color.a, k.text_color.r, k.text_color.g, k.text_color.b);
            const int toff_y = static_cast<int>(std::lround(k.text_offset_y * scale));
            RECT txt_rc{kr.left, kr.top + toff_y, kr.right, kr.bottom + toff_y};
            if (k.show_counter) {
                txt_rc.bottom = kr.top + (kh * 62 / 100) + toff_y;
            }
            draw_text(g, font_cache_.get(), label, txt_rc,
                      std::max(8.0f, static_cast<float>(k.font_size * scale)), k.font_bold,
                      tc, Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);

            if (k.show_counter) {
                const int coff_x = static_cast<int>(std::lround(k.counter_offset_x * scale));
                const int coff_y = static_cast<int>(std::lround((k.counter_offset_y - 20) * scale));
                RECT cnt_rc{
                    kr.left + coff_x,
                    kr.top + (kh * 56 / 100) + coff_y,
                    kr.right + coff_x,
                    kr.bottom - 3 + coff_y,
                };
                Gdiplus::Color cc(static_cast<BYTE>(std::max(120, static_cast<int>(k.text_color.a) - 40)),
                                  k.text_color.r, k.text_color.g, k.text_color.b);
                draw_text(g, font_cache_.get(), std::to_wstring(k.counter), cnt_rc,
                          std::clamp(static_cast<float>(k.counter_size * scale), 8.0f, 32.0f), false,
                          cc, Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
            }
        }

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

    // Marquee rectangle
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

    if (cfg_.keys.empty()) {
        draw_text(g, font_cache_.get(), I18n::w("edit_hint"), rc_canvas_, 13.0f, false,
                  gdip(kTextSubtle), Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
    }

    if (format_painter_active_) {
        const std::wstring hint = I18n::w("format_painter_hint");
        RECT banner_rc{rc_canvas_.left + 16, rc_canvas_.bottom - 34, rc_canvas_.right - 16, rc_canvas_.bottom - 8};
        fill_round_rect(g, banner_rc, 8.0f, gdip(kBgFloating, 235));
        stroke_round_rect(g, banner_rc, 8.0f, gdip(kBorderFloating));
        draw_text(g, font_cache_.get(), hint, banner_rc, 11.5f, true,
                  gdip(kAccent), Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
    }

    g.Restore(cv_state);
    Gdiplus::Pen border_pen(gdip(kBorderCard), 1.0f);
    g.DrawRectangle(&border_pen, cv_x, cv_y, std::max(0, cv_w - 1), std::max(0, cv_h - 1));
}

void EditorWindow::paint_inspector(void* g_ptr) {
    if (!is_inspector_visible()) return;
    const KeyItem* pk = primary_selected_key();
    if (!pk) return;

    auto& g = *static_cast<Gdiplus::Graphics*>(g_ptr);
    const SelectionFlags flags = compute_selection_flags();

    const int insp_x = static_cast<int>(rc_inspector_.left);
    const int insp_y = static_cast<int>(rc_inspector_.top);
    const int insp_w = static_cast<int>(rc_inspector_.right - rc_inspector_.left);
    const int insp_h = static_cast<int>(rc_inspector_.bottom - rc_inspector_.top);
    const int hdr_bottom = insp_y + kInspHeaderH;

    Gdiplus::GraphicsState insp_state = g.Save();
    g.SetClip(Gdiplus::Rect(insp_x, insp_y, insp_w, insp_h), Gdiplus::CombineModeIntersect);

    // Floating panel background (opaque for fast GDI+ compositing)
    Gdiplus::SolidBrush bg(gdip(kBgFloating));
    g.FillRectangle(&bg, insp_x, insp_y, insp_w, insp_h);

    // Elevated 42px draggable header
    Gdiplus::SolidBrush hdr_bg(gdip(kBgElevated));
    g.FillRectangle(&hdr_bg, insp_x, insp_y, insp_w, kInspHeaderH);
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

    // Grip + dynamic header title + close button
    RECT grip_rc{insp_x + 12, insp_y, insp_x + 28, hdr_bottom};
    draw_text(g, font_cache_.get(), L"\u22EE\u22EE", grip_rc, 13.0f, false, gdip(kTextSubtle));

    std::wstring title;
    if (selected_indices_.size() > 1) {
        title = I18n::w("batch_editing") + L" \u00B7 " + std::to_wstring(selected_indices_.size());
    } else {
        const std::string& lbl_src = !pk->nickname.empty() ? pk->nickname : pk->display_name;
        title = I18n::w("editing_key") + L": " + I18n::utf8_to_wide(lbl_src);
    }
    RECT hdr_rc{insp_x + 30, insp_y, insp_x + insp_w - 44, hdr_bottom};
    draw_text(g, font_cache_.get(), title, hdr_rc, 13.0f, true, gdip(kTextPrimary));

    RECT rc_ic{};
    if (find_rc(kCtrlInspClose, rc_ic)) {
        draw_close_x(g, rc_ic, hover_ctrl_ == kCtrlInspClose, pressed_ctrl_ == kCtrlInspClose, 6.0f);
    }

    // Clip scrollable body
    const RECT body_vp{insp_x + 1, hdr_bottom, insp_x + insp_w - 1, insp_y + insp_h - 1};
    g.SetClip(Gdiplus::Rect(static_cast<int>(body_vp.left), static_cast<int>(body_vp.top),
                            std::max(0, static_cast<int>(body_vp.right - body_vp.left)),
                            std::max(0, static_cast<int>(body_vp.bottom - body_vp.top))),
              Gdiplus::CombineModeIntersect);

    // Draw all 7 titled section cards
    for (const auto& card : insp_cards_) {
        if (card.rc.bottom < body_vp.top || card.rc.top > body_vp.bottom) continue;
        fill_round_rect(g, card.rc, 10.0f, gdip(kBgSurface));
        stroke_round_rect(g, card.rc, 10.0f, gdip(kBorderCard));
        if (card.title_key) {
            RECT title_rc{card.rc.left + 12, card.rc.top + 6, card.rc.right - 12, card.rc.top + 26};
            draw_text(g, font_cache_.get(), I18n::w(card.title_key), title_rc, 12.0f, true, gdip(kTextMuted));
        }
    }

    const int ix = insp_x + 24;
    const int iw = std::max(1, insp_w - 48);

    // 1. Basic section EDIT chrome & Bind Key button
    if (flags.single_sel) {
        if (flags.has_normal && insp_code_box_.bottom > insp_code_box_.top) {
            RECT klbl{ix, insp_code_box_.top - 18, ix + iw, insp_code_box_.top};
            draw_text(g, font_cache_.get(), I18n::w("key_code"), klbl, 11.5f, false, gdip(kTextMuted));
            fill_round_rect(g, insp_code_box_, 8.0f, gdip(kBgBase));
            stroke_round_rect(g, insp_code_box_, 8.0f, gdip(binding_key_ ? kBorderFocus : kBorderDefault));

            RECT r_bind{};
            if (find_rc(kCtrlBindKey, r_bind)) {
                const bool hov = (hover_ctrl_ == kCtrlBindKey);
                const bool prs = (pressed_ctrl_ == kCtrlBindKey);
                if (binding_key_) {
                    fill_round_rect(g, r_bind, 8.0f, gdip(kAccent));
                    draw_text(g, font_cache_.get(), I18n::w("bind_listening"), r_bind, 11.5f, true,
                              gdip(kAccentFg), Gdiplus::StringAlignmentCenter);
                } else {
                    const COLORREF bg_c = prs ? kBgPressed : (hov ? kBgHover : kBgControl);
                    fill_round_rect(g, r_bind, 8.0f, gdip(bg_c));
                    stroke_round_rect(g, r_bind, 8.0f, gdip(hov ? kBorderHover : kBorderDefault));
                    draw_text(g, font_cache_.get(), I18n::w("bind_key"), r_bind, 11.5f, false,
                              gdip(kTextPrimary), Gdiplus::StringAlignmentCenter);
                }
            }
        }
        if (insp_lbl_box_.bottom > insp_lbl_box_.top) {
            RECT llbl{ix, insp_lbl_box_.top - 18, ix + iw, insp_lbl_box_.top};
            draw_text(g, font_cache_.get(), I18n::w("nickname"), llbl, 11.5f, false, gdip(kTextMuted));
            fill_round_rect(g, insp_lbl_box_, 8.0f, gdip(kBgBase));
            stroke_round_rect(g, insp_lbl_box_, 8.0f, gdip(kBorderDefault));
        }
    }

    // Swatch row helper
    auto draw_swatch_row = [&](int id, const std::wstring& lbl, const ColorRGBA& col) {
        RECT btn{};
        if (!find_rc(id, btn)) return;
        RECT lbl_rc{ix, btn.top, btn.left - 6, btn.bottom};
        draw_text(g, font_cache_.get(), lbl, lbl_rc, 12.0f, false, gdip(kTextMuted));

        const bool hov = (hover_ctrl_ == id);
        fill_round_rect(g, btn, 8.0f, gdip(kBgBase));

        Gdiplus::GraphicsState state = g.Save();
        RECT swatch_rc{btn.left, btn.top, btn.left + 30, btn.bottom};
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

        Gdiplus::Pen sep_pen(gdip(kBorderDefault), 1.0f);
        g.DrawLine(&sep_pen, static_cast<int>(btn.left) + 30, static_cast<int>(btn.top) + 1,
                   static_cast<int>(btn.left) + 30, static_cast<int>(btn.bottom) - 1);

        const int pct = static_cast<int>(std::lround(static_cast<double>(col.a) * 100.0 / 255.0));
        wchar_t hex_buf[32]{};
        std::swprintf(hex_buf, 32, L"#%02X%02X%02X \u00B7 %d%%",
                      static_cast<unsigned>(col.r), static_cast<unsigned>(col.g),
                      static_cast<unsigned>(col.b), pct);
        RECT tr{btn.left + 38, btn.top, btn.right - 8, btn.bottom};
        draw_text(g, font_cache_.get(), hex_buf, tr, 11.5f, false, gdip(kTextSecondary));
        stroke_round_rect(g, btn, 8.0f, gdip(hov ? kBorderFocus : kBorderDefault));
    };

    // 2. Colors
    draw_swatch_row(kCtrlColorBg, I18n::w("bg_color"), pk->bg_color);
    draw_swatch_row(kCtrlColorPressed, I18n::w("pressed_color"), resolve_pressed_bg(*pk));
    draw_swatch_row(kCtrlColorBorder, I18n::w("border_color"), pk->border_color);
    draw_swatch_row(kCtrlColorText, I18n::w("text_color"), pk->text_color);
    if (flags.has_normal) {
        draw_swatch_row(kCtrlColorRain, I18n::w("rain_color"), pk->rain_color);
    }

    auto paint_slider = [&](int cid, SliderId sid, const char* key, int val, int lo, int hi, const wchar_t* unit = L"") {
        RECT r{};
        if (find_rc(cid, r)) {
            draw_slider_row(g, font_cache_.get(), r, I18n::w(key), val, lo, hi,
                            hover_ctrl_ == cid, active_slider_ == sid, unit);
        }
    };
    auto paint_check = [&](int cid, const char* key, bool val) {
        RECT r{};
        if (find_rc(cid, r)) {
            draw_checkbox_row(g, font_cache_.get(), r, I18n::w(key), val, hover_ctrl_ == cid);
        }
    };

    // 3. Shape
    paint_slider(kCtrlKeyWidth, SliderId::KeyWidth, "width", pk->width, 10, 1500, L"px");
    paint_slider(kCtrlKeyHeight, SliderId::KeyHeight, "height", pk->height, 10, 300, L"px");
    paint_slider(kCtrlBorderWidth, SliderId::BorderWidth, "border_width", pk->border_width, 0, 10, L"px");
    paint_slider(kCtrlCornerRadius, SliderId::CornerRadius, "corner_radius", pk->corner_radius, 0, 30, L"px");
    paint_slider(kCtrlPressScale, SliderId::PressScale, "press_scale",
                 static_cast<int>(std::lround(pk->press_scale * 100.0f)), 50, 120, L"%");

    // 4. Text & Counter
    paint_slider(kCtrlFontSize, SliderId::FontSize, "font_size", pk->font_size, 8, 48, L"pt");
    paint_check(kCtrlFontBold, "font_bold", pk->font_bold);
    paint_slider(kCtrlTextOffsetY, SliderId::TextOffsetY, "text_offset_y", pk->text_offset_y, -50, 50, L"px");
    if (flags.has_normal) {
        paint_check(kCtrlShowCounter, "show_counter", pk->show_counter);
        paint_slider(kCtrlCounterSize, SliderId::CounterSize, "counter_size", pk->counter_size, 8, 64, L"pt");
        paint_slider(kCtrlCounterOffsetX, SliderId::CounterOffsetX, "counter_offset_x", pk->counter_offset_x, -100, 100, L"px");
        paint_slider(kCtrlCounterOffsetY, SliderId::CounterOffsetY, "counter_offset_y", pk->counter_offset_y, -100, 100, L"px");
        paint_check(kCtrlCounterAutofit, "counter_autofit", pk->counter_autofit);

        RECT r_rst{};
        if (find_rc(kCtrlResetCounter, r_rst)) {
            const COLORREF rc_bg = (pressed_ctrl_ == kCtrlResetCounter)
                                       ? kBgPressed
                                       : (hover_ctrl_ == kCtrlResetCounter ? kBgHover : kBgControl);
            fill_round_rect(g, r_rst, 8.0f, gdip(rc_bg));
            stroke_round_rect(g, r_rst, 8.0f, gdip(hover_ctrl_ == kCtrlResetCounter ? kBorderHover : kBorderDefault));
            draw_text(g, font_cache_.get(), I18n::w("reset_counter"), r_rst, 12.0f, false,
                      gdip(kTextPrimary), Gdiplus::StringAlignmentCenter);
        }
    }
    if (flags.has_special_non_viz) {
        paint_check(kCtrlSimulatePress, "simulate_press", pk->simulate_press);
    }

    // 5. Rain Effect
    if (flags.has_normal) {
        paint_slider(kCtrlRainThickness, SliderId::RainThickness, "rain_thickness", pk->rain_thickness, -50, 50, L"px");
        paint_slider(kCtrlRainOffsetY, SliderId::RainOffsetY, "rain_offset_y", pk->rain_offset_y, -200, 200, L"px");
    }

    // 6. Layers
    paint_slider(kCtrlKeyLayer, SliderId::KeyLayer, "key_layer", pk->key_layer, 0, 5);
    if (flags.has_normal) {
        paint_slider(kCtrlRainLayer, SliderId::RainLayer, "rain_layer", pk->rain_layer, 0, 5);
    }

    // 7. Visualizer
    if (flags.has_viz) {
        RECT r_va{}, r_vk{};
        const bool has_va = find_rc(kCtrlVizAudio, r_va);
        const bool has_vk = find_rc(kCtrlVizKps, r_vk);
        if (has_va || has_vk) {
            const RECT& ref = has_va ? r_va : r_vk;
            RECT r_slbl{ix, ref.top - 18, ix + iw, ref.top - 2};
            draw_text(g, font_cache_.get(), I18n::w("viz_source"), r_slbl, 11.5f, false, gdip(kTextMuted));
        }

        const bool is_audio = (pk->viz_source != "kps");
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

        RECT r_dev{};
        if (find_rc(kCtrlVizDevice, r_dev)) {
            RECT r_dlbl{ix, r_dev.top - 18, ix + iw, r_dev.top - 2};
            draw_text(g, font_cache_.get(), I18n::w("viz_device"), r_dlbl, 11.5f, false, gdip(kTextMuted));
            const COLORREF dbg = (pressed_ctrl_ == kCtrlVizDevice)
                                     ? kBgPressed
                                     : (hover_ctrl_ == kCtrlVizDevice ? kBgHover : kBgControl);
            fill_round_rect(g, r_dev, 6.0f, gdip(dbg));
            stroke_round_rect(g, r_dev, 6.0f, gdip(hover_ctrl_ == kCtrlVizDevice ? kBorderHover : kBorderDefault));
            const std::wstring dev_txt = pk->viz_device_name.empty()
                                             ? I18n::w("viz_default_device")
                                             : I18n::utf8_to_wide(pk->viz_device_name);
            RECT r_dtxt{r_dev.left + 8, r_dev.top, r_dev.right - 8, r_dev.bottom};
            draw_text(g, font_cache_.get(), dev_txt, r_dtxt, 11.5f, false, gdip(kTextPrimary));
        }

        RECT r_vb{}, r_vw{}, r_vl{};
        const bool has_vb = find_rc(kCtrlVizBars, r_vb);
        const bool has_vw = find_rc(kCtrlVizWave, r_vw);
        const bool has_vl = find_rc(kCtrlVizLed, r_vl);
        if (has_vb || has_vw || has_vl) {
            const RECT& ref = has_vb ? r_vb : (has_vw ? r_vw : r_vl);
            RECT r_stlbl{ix, ref.top - 18, ix + iw, ref.top - 2};
            draw_text(g, font_cache_.get(), I18n::w("viz_style"), r_stlbl, 11.5f, false, gdip(kTextMuted));
        }

        auto draw_seg = [&](const RECT& sr, int cid, const std::wstring& l, bool act) {
            fill_round_rect(g, sr, 6.0f, gdip(act ? kAccent : (hover_ctrl_ == cid ? kBgHover : kBgControl)));
            if (!act) stroke_round_rect(g, sr, 6.0f, gdip(kBorderDefault));
            draw_text(g, font_cache_.get(), l, sr, 11.0f, act,
                      gdip(act ? kAccentFg : kTextSecondary), Gdiplus::StringAlignmentCenter);
        };
        if (has_vb) draw_seg(r_vb, kCtrlVizBars, I18n::w("viz_bars"), pk->viz_style == "bars" || pk->viz_style.empty());
        if (has_vw) draw_seg(r_vw, kCtrlVizWave, I18n::w("viz_wave"), pk->viz_style == "wave");
        if (has_vl) draw_seg(r_vl, kCtrlVizLed, I18n::w("viz_led"), pk->viz_style == "led");

        draw_swatch_row(kCtrlColorVizStart, I18n::w("viz_color_start"), pk->viz_color_start);
        draw_swatch_row(kCtrlColorVizEnd, I18n::w("viz_color_end"), pk->viz_color_end);

        paint_slider(kCtrlVizBarCount, SliderId::VizBarCount, "viz_bar_count", pk->viz_bar_count, 4, 64);
        paint_slider(kCtrlVizMaxHeight, SliderId::VizMaxHeight, "viz_max_height", pk->viz_max_height, 10, 100, L"%");
        paint_slider(kCtrlVizBarGap, SliderId::VizBarGap, "viz_bar_gap", pk->viz_bar_gap, 0, 8, L"px");
        paint_slider(kCtrlVizSmoothing, SliderId::VizSmoothing, "viz_smoothing", pk->viz_smoothing, 0, 95, L"%");

        paint_check(kCtrlVizMirror, "viz_mirror", pk->viz_mirror);
        paint_check(kCtrlVizShowPeaks, "viz_show_peaks", pk->viz_show_peaks);
        paint_check(kCtrlVizMonstercat, "viz_monstercat", pk->viz_monstercat);
        paint_check(kCtrlVizShowName, "viz_show_name", pk->viz_show_name);
    }

    // Delete button
    RECT r_del{};
    if (find_rc(kCtrlDeleteKey, r_del)) {
        const bool del_pressed = (pressed_ctrl_ == kCtrlDeleteKey);
        const bool del_hovered = (hover_ctrl_ == kCtrlDeleteKey);
        const COLORREF del_bg = del_pressed ? kDangerBgPressed : (del_hovered ? kDangerBgHover : kDangerBg);
        const COLORREF del_fg = (del_hovered || del_pressed) ? kDangerFgHover : kDangerFg;
        fill_round_rect(g, r_del, 8.0f, gdip(del_bg));
        stroke_round_rect(g, r_del, 8.0f, gdip((del_hovered || del_pressed) ? kDanger : kDangerBorder));
        draw_text(g, font_cache_.get(), I18n::w("delete_key"), r_del, 12.5f, true,
                  gdip(del_fg), Gdiplus::StringAlignmentCenter);
    }

    draw_scrollbar_thumb(g, body_vp, inspector_content_h_, inspector_scroll_);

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
        g.SetSmoothingMode(in_sizemove_ ? Gdiplus::SmoothingModeHighSpeed : Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        const Gdiplus::Rect dirty_clip(static_cast<int>(dirty.left), static_cast<int>(dirty.top), dw, dh);
        g.SetClip(dirty_clip);

        Gdiplus::SolidBrush base_bg(gdip(kBgBase));
        g.FillRectangle(&base_bg, dirty_clip);

        const bool paint_tb = rects_intersect(dirty, rc_titlebar_);
        const bool paint_sb = rects_intersect(dirty, rc_sidebar_);
        const bool paint_cv = rects_intersect(dirty, rc_canvas_);
        const bool paint_insp = is_inspector_visible() && rects_intersect(dirty, rc_inspector_);

        if (paint_tb) paint_titlebar(&g);
        if (paint_sb) paint_sidebar(&g);
        if (paint_cv) paint_canvas(&g);
        if (paint_insp) paint_inspector(&g);

        // Subtle splitter grip when dragging
        if (dragging_splitter_ && rects_intersect(dirty, rc_splitter_)) {
            const int mid_x = (static_cast<int>(rc_splitter_.left) + static_cast<int>(rc_splitter_.right)) / 2;
            const int mid_y = (static_cast<int>(rc_splitter_.top) + static_cast<int>(rc_splitter_.bottom)) / 2;
            RECT grip{mid_x - 1, mid_y - 24, mid_x + 2, mid_y + 24};
            fill_round_rect(g, grip, 1.5f, gdip(kBorderHover));
        }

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

        case WM_ENTERSIZEMOVE:
            in_sizemove_ = true;
            return 0;

        case WM_EXITSIZEMOVE:
            in_sizemove_ = false;
            shrink_backbuffer_if_needed(client_w_, client_h_);
            recompute_layout();
            capture_window_geometry();
            save_app_config_state(base_dir_, cfg_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;

        case WM_SIZE:
            if (wParam == SIZE_MINIMIZED) return 0;
            recompute_layout();
            if (!in_sizemove_ && !first_show_ && IsWindowVisible(hwnd_)) {
                if (wParam == SIZE_MAXIMIZED ||
                    (wParam == SIZE_RESTORED && cfg_.control_window.maximized)) {
                    capture_window_geometry();
                    save_app_config_state(base_dir_, cfg_);
                }
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;

        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(hwnd_, &pt);
                const int px = static_cast<int>(pt.x);
                const int py = static_cast<int>(pt.y);
                if (dragging_splitter_ || pt_in_rect(px, py, rc_splitter_)) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
                    return TRUE;
                }
                if (dragging_inspector_ ||
                    (is_inspector_visible() && pt_in_rect(px, py, inspector_header_rect()) &&
                     hit_test_control(px, py) == kCtrlNone)) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                    return TRUE;
                }
                if (format_painter_active_ && pt_in_rect(px, py, rc_canvas_) &&
                    !(is_inspector_visible() && pt_in_rect(px, py, rc_inspector_))) {
                    SetCursor(LoadCursorW(nullptr, IDC_CROSS));
                    return TRUE;
                }
                if (hit_test_control(px, py) != kCtrlNone) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                    return TRUE;
                }
                SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                return TRUE;
            }
            break;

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

            if (pt.y < kTitleBarH && hit_test_control(static_cast<int>(pt.x), static_cast<int>(pt.y)) == kCtrlNone) {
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
                    binding_key_ = false;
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
                        const std::string utf8 = I18n::wide_to_utf8(buf);
                        for (size_t idx : selected_indices_) {
                            if (idx < cfg_.keys.size()) {
                                cfg_.keys[idx].nickname = utf8;
                            }
                        }
                        overlay_.sync_config_in_memory();
                        schedule_debounced_save();
                        InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                        InvalidateRect(hwnd_, &rc_inspector_, FALSE);
                    } else if (cid == kEditKeyCodeId && edit_keycode_ && selected_indices_.size() == 1) {
                        wchar_t buf[64] = {};
                        GetWindowTextW(edit_keycode_, buf, 64);
                        std::string utf8 = I18n::wide_to_utf8(buf);
                        std::transform(utf8.begin(), utf8.end(), utf8.begin(),
                                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                        const size_t idx = *selected_indices_.begin();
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
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            const int step = -(delta / WHEEL_DELTA) * 32;
            if (pt_in_rect(static_cast<int>(pt.x), static_cast<int>(pt.y), rc_sidebar_)) {
                const int sb_view = std::max(1, static_cast<int>(rc_sidebar_.bottom - rc_sidebar_.top));
                const int max_scroll = std::max(0, sidebar_content_h_ - sb_view);
                const int next_scroll = std::clamp(sidebar_scroll_ + step, 0, max_scroll);
                if (next_scroll == sidebar_scroll_) return 0;
                sidebar_scroll_ = next_scroll;
                recompute_layout();
                InvalidateRect(hwnd_, &rc_sidebar_, FALSE);
            } else if (is_inspector_visible() &&
                       pt_in_rect(static_cast<int>(pt.x), static_cast<int>(pt.y), rc_inspector_)) {
                const int insp_hdr_bottom = static_cast<int>(rc_inspector_.top) + kInspHeaderH;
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
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            if (!tracking_mouse_) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
                TrackMouseEvent(&tme);
                tracking_mouse_ = true;
            }

            if (dragging_splitter_) {
                const int max_sb_w = std::max(240, std::min(360, client_w_ - 320));
                const int next_w = std::clamp(splitter_start_w_ + (x - splitter_drag_start_x_), 240, max_sb_w);
                if (next_w != sidebar_w_) {
                    sidebar_w_ = next_w;
                    recompute_layout();
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return 0;
            }

            if (dragging_inspector_) {
                const RECT old_insp = rc_inspector_;
                inspector_has_custom_pos_ = true;
                inspector_pos_ = {x - inspector_drag_offset_.x, y - inspector_drag_offset_.y};
                recompute_layout();
                RECT dirty_insp{};
                UnionRect(&dirty_insp, &old_insp, &rc_inspector_);
                InflateRect(&dirty_insp, 4, 4);
                RECT clipped{};
                if (IntersectRect(&clipped, &dirty_insp, &rc_canvas_)) {
                    InvalidateRect(hwnd_, &clipped, FALSE);
                }
                return 0;
            }

            if (active_slider_ != SliderId::None) {
                update_slider_from_x(active_slider_, x);
                return 0;
            }

            if (dragging_keys_) {
                const int dx = x - static_cast<int>(drag_start_pt_.x);
                const int dy = y - static_cast<int>(drag_start_pt_.y);
                if (!drag_moved_ && (std::abs(dx) > 3 || std::abs(dy) > 3)) {
                    push_undo();
                    drag_moved_ = true;
                }
                if (drag_moved_) {
                    const double scale = canvas_scale();
                    const double step = (60.0 + std::max(0, cfg_.display.key_spacing)) * scale /
                                        std::max(1, cfg_.display.grid_size);
                    const int gdx = static_cast<int>(std::lround(dx / step));
                    const int gdy = static_cast<int>(std::lround(dy / step));
                    if (gdx == last_drag_gdx_ && gdy == last_drag_gdy_) {
                        return 0;
                    }
                    last_drag_gdx_ = gdx;
                    last_drag_gdy_ = gdy;

                    const int avail_w = std::max(60, static_cast<int>(rc_canvas_.right - rc_canvas_.left) - kCanvasPadX * 2);
                    const int avail_h = std::max(60, static_cast<int>(rc_canvas_.bottom - rc_canvas_.top) - kCanvasPadY * 2);
                    RECT dirty_drag{};
                    bool has_dirty = false;
                    auto expand_dirty = [&](const RECT& r) {
                        if (!has_dirty) {
                            dirty_drag = r;
                            has_dirty = true;
                        } else {
                            UnionRect(&dirty_drag, &dirty_drag, &r);
                        }
                    };
                    for (const auto& [idx, orig] : drag_orig_positions_) {
                        if (idx < cfg_.keys.size()) {
                            expand_dirty(key_canvas_rect(cfg_.keys[idx]));
                            const int kw_px = std::max(8, static_cast<int>(std::lround(cfg_.keys[idx].width * scale)));
                            const int kh_px = std::max(8, static_cast<int>(std::lround(cfg_.keys[idx].height * scale)));
                            const int max_gx = std::max(0, static_cast<int>(std::floor(std::max(0, avail_w - kw_px) / step)));
                            const int max_gy = std::max(0, static_cast<int>(std::floor(std::max(0, avail_h - kh_px) / step)));
                            cfg_.keys[idx].x = std::clamp(static_cast<int>(orig.x) + gdx, 0, max_gx);
                            cfg_.keys[idx].y = std::clamp(static_cast<int>(orig.y) + gdy, 0, max_gy);
                            expand_dirty(key_canvas_rect(cfg_.keys[idx]));
                        }
                    }
                    if (has_dirty) {
                        InflateRect(&dirty_drag, 6, 6);
                        RECT clipped{};
                        if (IntersectRect(&clipped, &dirty_drag, &rc_canvas_)) {
                            InvalidateRect(hwnd_, &clipped, FALSE);
                        }
                    } else {
                        InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                    }
                }
                return 0;
            }

            if (marquee_active_) {
                const RECT old_mr{
                    std::min(marquee_start_.x, marquee_curr_.x),
                    std::min(marquee_start_.y, marquee_curr_.y),
                    std::max(marquee_start_.x, marquee_curr_.x),
                    std::max(marquee_start_.y, marquee_curr_.y),
                };
                marquee_curr_ = {x, y};
                const RECT new_mr{
                    std::min(marquee_start_.x, marquee_curr_.x),
                    std::min(marquee_start_.y, marquee_curr_.y),
                    std::max(marquee_start_.x, marquee_curr_.x),
                    std::max(marquee_start_.y, marquee_curr_.y),
                };
                RECT dirty_m{};
                UnionRect(&dirty_m, &old_mr, &new_mr);
                if (!marquee_format_paint_) {
                    auto next_sel = marquee_base_selection_;
                    for (size_t i = 0; i < cfg_.keys.size(); ++i) {
                        const RECT kr = key_canvas_rect(cfg_.keys[i]);
                        if (rects_intersect(new_mr, kr)) {
                            next_sel.insert(i);
                        }
                        if (next_sel.contains(i) != selected_indices_.contains(i)) {
                            UnionRect(&dirty_m, &dirty_m, &kr);
                        }
                    }
                    selected_indices_ = std::move(next_sel);
                }
                InflateRect(&dirty_m, 6, 6);
                RECT clipped{};
                if (IntersectRect(&clipped, &dirty_m, &rc_canvas_)) {
                    InvalidateRect(hwnd_, &clipped, FALSE);
                }
                return 0;
            }

            const int cid = hit_test_control(x, y);
            const int kid = (cid == kCtrlNone) ? hit_test_canvas_key(x, y) : -1;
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
                    RECT dirty_h{};
                    bool has_dirty = false;
                    auto expand_key = [&](int idx) {
                        if (idx >= 0 && static_cast<size_t>(idx) < cfg_.keys.size()) {
                            const RECT kr = key_canvas_rect(cfg_.keys[static_cast<size_t>(idx)]);
                            if (!has_dirty) {
                                dirty_h = kr;
                                has_dirty = true;
                            } else {
                                UnionRect(&dirty_h, &dirty_h, &kr);
                            }
                        }
                    };
                    expand_key(prev_kid);
                    expand_key(kid);
                    if (has_dirty) {
                        InflateRect(&dirty_h, 6, 6);
                        RECT clipped{};
                        if (IntersectRect(&clipped, &dirty_h, &rc_canvas_)) {
                            InvalidateRect(hwnd_, &clipped, FALSE);
                        }
                    }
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
            if (prev_kid >= 0 && static_cast<size_t>(prev_kid) < cfg_.keys.size()) {
                RECT dirty_h = key_canvas_rect(cfg_.keys[static_cast<size_t>(prev_kid)]);
                InflateRect(&dirty_h, 6, 6);
                RECT clipped{};
                if (IntersectRect(&clipped, &dirty_h, &rc_canvas_)) {
                    InvalidateRect(hwnd_, &clipped, FALSE);
                }
            }
            return 0;
        }

        case WM_LBUTTONDOWN: {
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            SetFocus(hwnd_);

            // Interactive key binding: clicking canvas binds mouse_left
            if (binding_key_ && pt_in_rect(x, y, rc_canvas_) &&
                !(is_inspector_visible() && pt_in_rect(x, y, rc_inspector_))) {
                apply_bound_key("mouse_left", "LMB");
                return 0;
            }

            // Sidebar splitter drag
            if (pt_in_rect(x, y, rc_splitter_)) {
                dragging_splitter_ = true;
                splitter_drag_start_x_ = x;
                splitter_start_w_ = sidebar_w_;
                SetCapture(hwnd_);
                InvalidateRect(hwnd_, &rc_splitter_, FALSE);
                return 0;
            }

            const int cid = hit_test_control(x, y);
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
                    case kCtrlGridSize: start_slider(SliderId::GridSize, true); return 0;
                    case kCtrlEditorKeySize: start_slider(SliderId::EditorKeySize, false); return 0;
                    case kCtrlKeySpacing: start_slider(SliderId::KeySpacing, false); return 0;
                    case kCtrlKeyWidth: start_slider(SliderId::KeyWidth, true); return 0;
                    case kCtrlKeyHeight: start_slider(SliderId::KeyHeight, true); return 0;
                    case kCtrlBorderWidth: start_slider(SliderId::BorderWidth, true); return 0;
                    case kCtrlCornerRadius: start_slider(SliderId::CornerRadius, true); return 0;
                    case kCtrlPressScale: start_slider(SliderId::PressScale, true); return 0;
                    case kCtrlFontSize: start_slider(SliderId::FontSize, true); return 0;
                    case kCtrlTextOffsetY: start_slider(SliderId::TextOffsetY, true); return 0;
                    case kCtrlCounterSize: start_slider(SliderId::CounterSize, true); return 0;
                    case kCtrlCounterOffsetX: start_slider(SliderId::CounterOffsetX, true); return 0;
                    case kCtrlCounterOffsetY: start_slider(SliderId::CounterOffsetY, true); return 0;
                    case kCtrlRainThickness: start_slider(SliderId::RainThickness, true); return 0;
                    case kCtrlRainOffsetY: start_slider(SliderId::RainOffsetY, true); return 0;
                    case kCtrlKeyLayer: start_slider(SliderId::KeyLayer, true); return 0;
                    case kCtrlRainLayer: start_slider(SliderId::RainLayer, true); return 0;
                    case kCtrlVizBarCount: start_slider(SliderId::VizBarCount, true); return 0;
                    case kCtrlVizMaxHeight: start_slider(SliderId::VizMaxHeight, true); return 0;
                    case kCtrlVizBarGap: start_slider(SliderId::VizBarGap, true); return 0;
                    case kCtrlVizSmoothing: start_slider(SliderId::VizSmoothing, true); return 0;
                    default:
                        invalidate_ctrl_panel(cid);
                        return 0;
                }
            }

            if (is_inspector_visible() && pt_in_rect(x, y, rc_inspector_)) {
                if (pt_in_rect(x, y, inspector_header_rect())) {
                    dragging_inspector_ = true;
                    inspector_drag_offset_ = {x - rc_inspector_.left, y - rc_inspector_.top};
                    SetCapture(hwnd_);
                }
                return 0;
            }

            if (pt_in_rect(x, y, rc_canvas_)) {
                const int kid = hit_test_canvas_key(x, y);
                const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                if (kid >= 0) {
                    const size_t idx = static_cast<size_t>(kid);
                    if (format_painter_active_) {
                        apply_format_painter_to(idx);
                        if (!ctrl) format_painter_active_ = false;
                        InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                        return 0;
                    }
                    binding_key_ = false;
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
                    if (selection_changed && is_inspector_visible()) {
                        InvalidateRect(hwnd_, &rc_inspector_, FALSE);
                    }
                } else {
                    binding_key_ = false;
                    if (format_painter_active_) {
                        marquee_format_paint_ = true;
                        marquee_active_ = true;
                        marquee_start_ = {x, y};
                        marquee_curr_ = {x, y};
                        SetCapture(hwnd_);
                        InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                        return 0;
                    }
                    if (!ctrl) {
                        selected_indices_.clear();
                        recompute_layout();
                    }
                    marquee_format_paint_ = false;
                    marquee_base_selection_ = selected_indices_;
                    marquee_active_ = true;
                    marquee_start_ = {x, y};
                    marquee_curr_ = {x, y};
                    SetCapture(hwnd_);
                    InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                }
                return 0;
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);

            if (dragging_splitter_) {
                dragging_splitter_ = false;
                ReleaseCapture();
                cfg_.control_window.sidebar_width = sidebar_w_;
                save_app_config_state(base_dir_, cfg_);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }

            if (dragging_inspector_) {
                dragging_inspector_ = false;
                ReleaseCapture();
                return 0;
            }

            if (active_slider_ != SliderId::None) {
                active_slider_ = SliderId::None;
                pressed_ctrl_ = kCtrlNone;
                ReleaseCapture();
                save_and_sync_overlay();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }

            if (dragging_keys_) {
                const bool moved = drag_moved_;
                dragging_keys_ = false;
                drag_moved_ = false;
                ReleaseCapture();
                if (moved) {
                    save_and_sync_overlay();
                }
                InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                return 0;
            }

            if (marquee_active_) {
                const bool was_fp = marquee_format_paint_;
                marquee_active_ = false;
                marquee_format_paint_ = false;
                ReleaseCapture();
                if (was_fp) {
                    RECT mr{
                        std::min(marquee_start_.x, marquee_curr_.x),
                        std::min(marquee_start_.y, marquee_curr_.y),
                        std::max(marquee_start_.x, marquee_curr_.x),
                        std::max(marquee_start_.y, marquee_curr_.y),
                    };
                    std::vector<size_t> targets;
                    for (size_t i = 0; i < cfg_.keys.size(); ++i) {
                        if (rects_intersect(mr, key_canvas_rect(cfg_.keys[i]))) {
                            targets.push_back(i);
                        }
                    }
                    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                    if (!targets.empty()) {
                        apply_format_painter_to_batch(targets);
                        if (!ctrl) format_painter_active_ = false;
                    } else {
                        format_painter_active_ = false;
                    }
                    InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                    return 0;
                }
                recompute_layout();
                sync_edit_controls();
                InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                if (is_inspector_visible()) {
                    InvalidateRect(hwnd_, &rc_inspector_, FALSE);
                }
                return 0;
            }

            const int cid = hit_test_control(x, y);
            const int prev_pressed = pressed_ctrl_;
            pressed_ctrl_ = kCtrlNone;
            if (cid != kCtrlNone && cid == prev_pressed) {
                handle_control_click(cid);
            }
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }

        case WM_CAPTURECHANGED: {
            const bool need_save = (active_slider_ != SliderId::None) ||
                                   (dragging_keys_ && drag_moved_) ||
                                   dragging_splitter_;
            if (dragging_splitter_) {
                cfg_.control_window.sidebar_width = sidebar_w_;
            }
            dragging_splitter_ = false;
            dragging_inspector_ = false;
            active_slider_ = SliderId::None;
            dragging_keys_ = false;
            drag_moved_ = false;
            marquee_active_ = false;
            marquee_format_paint_ = false;
            pressed_ctrl_ = kCtrlNone;
            if (need_save) {
                save_and_sync_overlay();
            }
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }

        case WM_LBUTTONDBLCLK: {
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            const int kid = hit_test_canvas_key(x, y);
            if (kid >= 0) {
                binding_key_ = false;
                const size_t idx = static_cast<size_t>(kid);
                if (selected_indices_.size() > 1 && selected_indices_.contains(idx)) {
                    // Keep multi-selection intact and ensure inspector is open
                    inspector_open_ = true;
                } else if (selected_indices_.size() == 1 && selected_indices_.contains(idx)) {
                    inspector_open_ = !inspector_open_;
                } else {
                    selected_indices_.clear();
                    selected_indices_.insert(idx);
                    inspector_open_ = true;
                }
                recompute_layout();
                sync_edit_controls();
                InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                return 0;
            }
            return 0;
        }

        case WM_RBUTTONDOWN:
            if (binding_key_) {
                apply_bound_key("mouse_right", "RMB");
                return 0;
            }
            break;

        case WM_MBUTTONDOWN:
            if (binding_key_) {
                apply_bound_key("mouse_middle", "MMB");
                return 0;
            }
            break;

        case WM_XBUTTONDOWN:
            if (binding_key_) {
                const WORD xbtn = GET_XBUTTON_WPARAM(wParam);
                if (xbtn == XBUTTON1) apply_bound_key("mouse_x1", "MB4");
                else if (xbtn == XBUTTON2) apply_bound_key("mouse_x2", "MB5");
                return TRUE;
            }
            break;

        case WM_RBUTTONUP: {
            if (format_painter_active_) {
                format_painter_active_ = false;
                InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                return 0;
            }
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            const int kid = hit_test_canvas_key(x, y);
            if (kid >= 0) {
                const size_t idx = static_cast<size_t>(kid);
                if (!selected_indices_.contains(idx)) {
                    selected_indices_.clear();
                    selected_indices_.insert(idx);
                    recompute_layout();
                    sync_edit_controls();
                    InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                }
                HMENU menu = CreatePopupMenu();
                AppendMenuW(menu, MF_STRING, kCtxEdit, I18n::w("edit_key").c_str());
                AppendMenuW(menu, MF_STRING, kCtxFormatPainter, I18n::w("format_painter").c_str());
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING, kCtxDelete, I18n::w("delete_key").c_str());

                POINT scr{x, y};
                ClientToScreen(hwnd_, &scr);
                const UINT cmd = static_cast<UINT>(TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                                                  scr.x, scr.y, 0, hwnd_, nullptr));
                DestroyMenu(menu);
                if (!hwnd_) return 0;

                if (cmd == kCtxEdit) {
                    inspector_open_ = true;
                    recompute_layout();
                    sync_edit_controls();
                    InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                } else if (cmd == kCtxFormatPainter && idx < cfg_.keys.size()) {
                    format_painter_src_ = cfg_.keys[idx];
                    format_painter_active_ = true;
                    InvalidateRect(hwnd_, &rc_canvas_, FALSE);
                } else if (cmd == kCtxDelete) {
                    delete_selected();
                }
                return 0;
            }
            return 0;
        }

        case WM_SYSKEYDOWN:
            if (binding_key_) {
                if (wParam == VK_ESCAPE) {
                    binding_key_ = false;
                    InvalidateRect(hwnd_, &rc_inspector_, FALSE);
                    return 0;
                }
                auto [code, label] = vk_to_code_and_label(wParam, lParam);
                if (!code.empty()) {
                    apply_bound_key(code, label);
                    return 0;
                }
            }
            break;

        case WM_KEYDOWN: {
            if (binding_key_) {
                if (wParam == VK_ESCAPE) {
                    binding_key_ = false;
                    InvalidateRect(hwnd_, &rc_inspector_, FALSE);
                    return 0;
                }
                auto [code, label] = vk_to_code_and_label(wParam, lParam);
                if (!code.empty()) {
                    apply_bound_key(code, label);
                }
                return 0;
            }

            if (dragging_keys_ || active_slider_ != SliderId::None || marquee_active_ ||
                dragging_splitter_ || dragging_inspector_) {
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
                        const bool was_fp = marquee_format_paint_;
                        marquee_active_ = false;
                        marquee_format_paint_ = false;
                        if (!was_fp) {
                            selected_indices_ = marquee_base_selection_;
                        }
                        ReleaseCapture();
                        recompute_layout();
                        sync_edit_controls();
                    } else if (dragging_splitter_) {
                        dragging_splitter_ = false;
                        sidebar_w_ = splitter_start_w_;
                        ReleaseCapture();
                        recompute_layout();
                    } else if (dragging_inspector_) {
                        dragging_inspector_ = false;
                        ReleaseCapture();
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
            if (ctrl && wParam == 'X') {
                copy_selected();
                delete_selected();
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
                release_backbuffer();
                grid_cache_.reset();
                checker_cache_.reset();
                if (font_cache_) {
                    font_cache_->fonts.clear();
                }
                redo_stack_.clear();
                redo_stack_.shrink_to_fit();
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
