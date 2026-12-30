#include "color_picker_dialog.hpp"

#include "i18n.hpp"
#include "theme.hpp"
#include "ui_primitives.hpp"

#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <memory>
#include <string>
#include <string_view>

namespace mercy {
namespace {

using namespace mercy::theme;
using namespace mercy::ui;

constexpr const wchar_t* kColorPickerClass = L"MercyKPS_ColorPickerDialog";
constexpr int kEditHexId = 6101;

// Exact 16 presets: white, light gray, black, transparent, purple, blue, teal, green,
// yellow, orange, red, pink, frosted white, translucent white, translucent purple, translucent black.
constexpr std::array<ColorRGBA, 16> kPresets = {{
    {255, 255, 255, 255},
    {212, 212, 216, 255},
    {0, 0, 0, 255},
    {0, 0, 0, 0},
    {168, 85, 247, 255},
    {59, 130, 246, 255},
    {20, 184, 166, 255},
    {34, 197, 94, 255},
    {234, 179, 8, 255},
    {249, 115, 22, 255},
    {239, 68, 68, 255},
    {236, 72, 153, 255},
    {240, 240, 245, 60},
    {255, 255, 255, 160},
    {108, 99, 255, 180},
    {0, 0, 0, 160},
}};

void hsv_to_rgb(float h, float s, float v, uint8_t& out_r, uint8_t& out_g, uint8_t& out_b) {
    float hh = std::fmod(h, 360.0f);
    if (hh < 0.0f) hh += 360.0f;
    const float ss = std::clamp(s, 0.0f, 1.0f);
    const float vv = std::clamp(v, 0.0f, 1.0f);

    const float c = vv * ss;
    const float sector = hh / 60.0f;
    const float x = c * (1.0f - std::abs(std::fmod(sector, 2.0f) - 1.0f));
    const float m = vv - c;

    float rf = 0.0f;
    float gf = 0.0f;
    float bf = 0.0f;
    if (sector < 1.0f) {
        rf = c; gf = x; bf = 0.0f;
    } else if (sector < 2.0f) {
        rf = x; gf = c; bf = 0.0f;
    } else if (sector < 3.0f) {
        rf = 0.0f; gf = c; bf = x;
    } else if (sector < 4.0f) {
        rf = 0.0f; gf = x; bf = c;
    } else if (sector < 5.0f) {
        rf = x; gf = 0.0f; bf = c;
    } else {
        rf = c; gf = 0.0f; bf = x;
    }

    out_r = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((rf + m) * 255.0f)), 0, 255));
    out_g = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((gf + m) * 255.0f)), 0, 255));
    out_b = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((bf + m) * 255.0f)), 0, 255));
}

void rgb_to_hsv(uint8_t r, uint8_t g, uint8_t b, float& io_h, float& out_s, float& out_v) {
    const float rf = static_cast<float>(r) / 255.0f;
    const float gf = static_cast<float>(g) / 255.0f;
    const float bf = static_cast<float>(b) / 255.0f;

    const float cmax = std::max(rf, std::max(gf, bf));
    const float cmin = std::min(rf, std::min(gf, bf));
    const float delta = cmax - cmin;

    out_v = cmax;
    out_s = (cmax > 1e-6f) ? (delta / cmax) : 0.0f;
    if (delta > 1e-6f) {
        float h = 0.0f;
        if (cmax == rf) {
            h = 60.0f * std::fmod(((gf - bf) / delta), 6.0f);
        } else if (cmax == gf) {
            h = 60.0f * (((bf - rf) / delta) + 2.0f);
        } else {
            h = 60.0f * (((rf - gf) / delta) + 4.0f);
        }
        if (h < 0.0f) h += 360.0f;
        io_h = h;
    }
}

void pure_hue_rgb(float h, float& out_r, float& out_g, float& out_b) {
    float hh = std::fmod(h, 360.0f);
    if (hh < 0.0f) hh += 360.0f;
    const float sector = hh / 60.0f;
    const float x = 1.0f - std::abs(std::fmod(sector, 2.0f) - 1.0f);
    if (sector < 1.0f) {
        out_r = 1.0f; out_g = x; out_b = 0.0f;
    } else if (sector < 2.0f) {
        out_r = x; out_g = 1.0f; out_b = 0.0f;
    } else if (sector < 3.0f) {
        out_r = 0.0f; out_g = 1.0f; out_b = x;
    } else if (sector < 4.0f) {
        out_r = 0.0f; out_g = x; out_b = 1.0f;
    } else if (sector < 5.0f) {
        out_r = x; out_g = 0.0f; out_b = 1.0f;
    } else {
        out_r = 1.0f; out_g = 0.0f; out_b = x;
    }
}

bool parse_hex_color(std::string_view raw, uint8_t cur_alpha, ColorRGBA& out) {
    while (!raw.empty() && (raw.front() == ' ' || raw.front() == '\t' || raw.front() == '#')) {
        raw.remove_prefix(1);
    }
    while (!raw.empty() && (raw.back() == ' ' || raw.back() == '\t')) {
        raw.remove_suffix(1);
    }
    if (raw.size() != 6 && raw.size() != 8) return false;

    auto parse_byte = [](const char* p, uint8_t& dst) -> bool {
        unsigned int v = 0;
        auto [ptr, ec] = std::from_chars(p, p + 2, v, 16);
        if (ec != std::errc{} || ptr != p + 2 || v > 255u) return false;
        dst = static_cast<uint8_t>(v);
        return true;
    };

    ColorRGBA parsed{};
    if (!parse_byte(raw.data() + 0, parsed.r)) return false;
    if (!parse_byte(raw.data() + 2, parsed.g)) return false;
    if (!parse_byte(raw.data() + 4, parsed.b)) return false;
    if (raw.size() == 8) {
        if (!parse_byte(raw.data() + 6, parsed.a)) return false;
    } else {
        parsed.a = cur_alpha;
    }
    out = parsed;
    return true;
}

COLORREF contrast_text_over_checker(const ColorRGBA& c) {
    const float alpha = static_cast<float>(c.a) / 255.0f;
    constexpr float kCheckerMid = 57.0f;
    const float r = static_cast<float>(c.r) * alpha + kCheckerMid * (1.0f - alpha);
    const float g = static_cast<float>(c.g) * alpha + kCheckerMid * (1.0f - alpha);
    const float b = static_cast<float>(c.b) * alpha + kCheckerMid * (1.0f - alpha);
    const float lum = 0.299f * r + 0.587f * g + 0.114f * b;
    return (lum > 140.0f) ? kAccentFg : kTextPrimary;
}

class ColorPickerDialog final : public FramelessDialogBase {
public:
    static constexpr int kW = 296;
    static constexpr int kH = 510;
    static constexpr int kHeaderDragH = 44;

    static constexpr int kSvW = 224;
    static constexpr int kSvH = 192;
    static constexpr int kHueW = 20;
    static constexpr int kHueH = 192;

    enum HitId : int {
        kHitClose = 0,
        kHitCancel = 1,
        kHitConfirm = 2,
        kHitSv = 10,
        kHitHue = 11,
        kHitAlpha = 12,
        kHitPillBase = 20,    // 20..23 = R, G, B, A
        kHitPresetBase = 30,  // 30..45 = 16 presets
    };

    enum class DragMode {
        None,
        Sv,
        Hue,
        Alpha,
    };

    ColorPickerDialog(const ColorRGBA& initial,
                      AppConfig& cfg,
                      const std::filesystem::path& base_dir)
        : cfg_(cfg), base_dir_(base_dir), old_color_(initial), cur_color_(initial) {
        rgb_to_hsv(cur_color_.r, cur_color_.g, cur_color_.b, h_, s_, v_);
        result_.color = initial;
        init_rects();
    }

    ~ColorPickerDialog() override {
        release_resources();
    }

    ColorPickerResult run(HWND parent) {
        show_modal(parent, kColorPickerClass, kW, kH, false);
        release_resources();
        return result_;
    }

protected:
    int header_drag_height() const override { return kHeaderDragH; }

    void on_close_requested() override {
        result_.accepted = false;
        done = true;
    }

    bool on_key_down(HWND, UINT msg, WPARAM wParam, LPARAM) override {
        if (msg == WM_KEYDOWN) {
            if (wParam == VK_ESCAPE) {
                on_close_requested();
                return true;
            }
            if (wParam == VK_RETURN) {
                confirm_and_close();
                return true;
            }
        }
        return false;
    }

    int hit_test(int x, int y) const override {
        if (pt_in_rect(x, y, rc_close_)) return kHitClose;
        if (pt_in_rect(x, y, rc_cancel_)) return kHitCancel;
        if (pt_in_rect(x, y, rc_confirm_)) return kHitConfirm;
        if (pt_in_rect(x, y, rc_sv_)) return kHitSv;
        if (pt_in_rect(x, y, rc_hue_)) return kHitHue;
        if (pt_in_rect(x, y, rc_alpha_)) return kHitAlpha;
        for (int i = 0; i < 4; ++i) {
            if (pt_in_rect(x, y, rc_pills_[static_cast<size_t>(i)])) {
                return kHitPillBase + i;
            }
        }
        for (int i = 0; i < 16; ++i) {
            if (pt_in_rect(x, y, rc_presets_[static_cast<size_t>(i)])) {
                return kHitPresetBase + i;
            }
        }
        return -1;
    }

    void on_click(HWND hwnd, int id) override {
        if (id == kHitClose || id == kHitCancel) {
            on_close_requested();
            return;
        }
        if (id == kHitConfirm) {
            confirm_and_close();
            return;
        }
        if (id >= kHitPresetBase && id < kHitPresetBase + 16) {
            cur_color_ = kPresets[static_cast<size_t>(id - kHitPresetBase)];
            rgb_to_hsv(cur_color_.r, cur_color_.g, cur_color_.b, h_, s_, v_);
            sync_hex_edit();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }

    void on_mouse_wheel(HWND hwnd, int delta) override {
        POINT pt{};
        if (!GetCursorPos(&pt)) return;
        ScreenToClient(hwnd, &pt);
        const int id = hit_test(static_cast<int>(pt.x), static_cast<int>(pt.y));
        if (id < kHitPillBase || id >= kHitPillBase + 4) return;

        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        const int step = (delta > 0 ? 1 : -1) * (shift ? 1 : 5);
        const int ch = id - kHitPillBase;

        auto adjust = [&](uint8_t& c) {
            c = static_cast<uint8_t>(std::clamp(static_cast<int>(c) + step, 0, 255));
        };
        if (ch == 0) adjust(cur_color_.r);
        else if (ch == 1) adjust(cur_color_.g);
        else if (ch == 2) adjust(cur_color_.b);
        else adjust(cur_color_.a);

        if (ch < 3) {
            rgb_to_hsv(cur_color_.r, cur_color_.g, cur_color_.b, h_, s_, v_);
        }
        sync_hex_edit();
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void paint(HWND hwnd) override {
        if (!initialized_) {
            init_window(hwnd);
        }

        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        HDC mem_dc = ensure_backbuffer(hdc, kW, kH);
        if (!mem_dc) {
            EndPaint(hwnd, &ps);
            return;
        }

        ensure_checker_brush();
        ensure_hue_bitmap();
        ensure_sv_bitmap();

        {
            Gdiplus::Graphics g(mem_dc);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            // Surface background & subtle border
            Gdiplus::SolidBrush bg_br(gdip(kBgSurface));
            g.FillRectangle(&bg_br, 0, 0, kW, kH);

            // Header
            RECT rc_title{18, 10, 244, 38};
            draw_text(g, font_cache_.get(), I18n::w("select_color"), rc_title, 15.0f, true, gdip(kTextPrimary));
            draw_close_button(g, rc_close_, hover_id == kHitClose, close_pressed);

            // SV Square
            if (sv_bmp_) {
                Gdiplus::GraphicsState st = g.Save();
                Gdiplus::GraphicsPath sv_clip;
                add_round_rect(sv_clip, to_rectf(rc_sv_), 6.0f);
                g.SetClip(&sv_clip, Gdiplus::CombineModeIntersect);
                g.DrawImage(sv_bmp_.get(),
                            static_cast<int>(rc_sv_.left), static_cast<int>(rc_sv_.top),
                            kSvW, kSvH);
                g.Restore(st);
            }
            stroke_round_rect(g, rc_sv_, 6.0f, gdip(kBorderDefault));

            // SV Crosshair (white 2px + black 1px circle)
            {
                const float cx = static_cast<float>(rc_sv_.left) + s_ * static_cast<float>(kSvW - 1);
                const float cy = static_cast<float>(rc_sv_.top) + (1.0f - v_) * static_cast<float>(kSvH - 1);
                Gdiplus::Pen outer_pen(Gdiplus::Color(255, 255, 255, 255), 2.0f);
                Gdiplus::Pen inner_pen(Gdiplus::Color(255, 0, 0, 0), 1.0f);
                g.DrawEllipse(&outer_pen, cx - 6.0f, cy - 6.0f, 12.0f, 12.0f);
                g.DrawEllipse(&inner_pen, cx - 4.5f, cy - 4.5f, 9.0f, 9.0f);
            }

            // Hue Strip
            if (hue_bmp_) {
                Gdiplus::GraphicsState st = g.Save();
                Gdiplus::GraphicsPath hue_clip;
                add_round_rect(hue_clip, to_rectf(rc_hue_), 5.0f);
                g.SetClip(&hue_clip, Gdiplus::CombineModeIntersect);
                g.DrawImage(hue_bmp_.get(),
                            static_cast<int>(rc_hue_.left), static_cast<int>(rc_hue_.top),
                            kHueW, kHueH);
                g.Restore(st);
            }
            stroke_round_rect(g, rc_hue_, 5.0f, gdip(kBorderDefault));

            // Hue Indicator
            {
                const float hy = static_cast<float>(rc_hue_.top) +
                                 std::clamp(h_ / 360.0f, 0.0f, 1.0f) * static_cast<float>(kHueH - 1);
                Gdiplus::RectF bar(static_cast<float>(rc_hue_.left) - 1.0f, hy - 2.5f,
                                   static_cast<float>(kHueW) + 2.0f, 5.0f);
                Gdiplus::SolidBrush wbr(Gdiplus::Color(255, 250, 250, 250));
                Gdiplus::Pen bpen(Gdiplus::Color(255, 0, 0, 0), 1.0f);
                g.FillRectangle(&wbr, bar);
                g.DrawRectangle(&bpen, bar);
            }

            // Alpha Strip
            {
                Gdiplus::GraphicsState st = g.Save();
                Gdiplus::GraphicsPath alpha_clip;
                add_round_rect(alpha_clip, to_rectf(rc_alpha_), 5.0f);
                g.SetClip(&alpha_clip, Gdiplus::CombineModeIntersect);
                fill_checker(g, rc_alpha_);
                Gdiplus::LinearGradientBrush lgb(
                    Gdiplus::Point(static_cast<int>(rc_alpha_.left), static_cast<int>(rc_alpha_.top)),
                    Gdiplus::Point(static_cast<int>(rc_alpha_.right), static_cast<int>(rc_alpha_.top)),
                    Gdiplus::Color(0, cur_color_.r, cur_color_.g, cur_color_.b),
                    Gdiplus::Color(255, cur_color_.r, cur_color_.g, cur_color_.b));
                g.FillRectangle(&lgb,
                                static_cast<int>(rc_alpha_.left), static_cast<int>(rc_alpha_.top),
                                static_cast<int>(rc_alpha_.right - rc_alpha_.left),
                                static_cast<int>(rc_alpha_.bottom - rc_alpha_.top));
                g.Restore(st);
                stroke_round_rect(g, rc_alpha_, 5.0f, gdip(kBorderDefault));

                const float aw = static_cast<float>(rc_alpha_.right - rc_alpha_.left - 1);
                const float ax = static_cast<float>(rc_alpha_.left) +
                                 (static_cast<float>(cur_color_.a) / 255.0f) * aw;
                Gdiplus::RectF bar(ax - 2.5f, static_cast<float>(rc_alpha_.top) - 1.0f,
                                   5.0f, static_cast<float>(rc_alpha_.bottom - rc_alpha_.top) + 2.0f);
                Gdiplus::SolidBrush wbr(Gdiplus::Color(255, 250, 250, 250));
                Gdiplus::Pen bpen(Gdiplus::Color(255, 0, 0, 0), 1.0f);
                g.FillRectangle(&wbr, bar);
                g.DrawRectangle(&bpen, bar);
            }

            // Old vs New Preview
            {
                const int mid_x = (static_cast<int>(rc_preview_.left) + static_cast<int>(rc_preview_.right)) / 2;
                RECT rc_old{rc_preview_.left, rc_preview_.top, static_cast<LONG>(mid_x), rc_preview_.bottom};
                RECT rc_new{static_cast<LONG>(mid_x), rc_preview_.top, rc_preview_.right, rc_preview_.bottom};

                Gdiplus::GraphicsState st = g.Save();
                Gdiplus::GraphicsPath prev_clip;
                add_round_rect(prev_clip, to_rectf(rc_preview_), 8.0f);
                g.SetClip(&prev_clip, Gdiplus::CombineModeIntersect);

                fill_checker(g, rc_preview_);

                Gdiplus::SolidBrush old_br(Gdiplus::Color(old_color_.a, old_color_.r, old_color_.g, old_color_.b));
                g.FillRectangle(&old_br,
                                static_cast<int>(rc_old.left), static_cast<int>(rc_old.top),
                                static_cast<int>(rc_old.right - rc_old.left),
                                static_cast<int>(rc_old.bottom - rc_old.top));

                Gdiplus::SolidBrush new_br(Gdiplus::Color(cur_color_.a, cur_color_.r, cur_color_.g, cur_color_.b));
                g.FillRectangle(&new_br,
                                static_cast<int>(rc_new.left), static_cast<int>(rc_new.top),
                                static_cast<int>(rc_new.right - rc_new.left),
                                static_cast<int>(rc_new.bottom - rc_new.top));

                Gdiplus::Pen div_pen(gdip(kBorderDefault), 1.0f);
                g.DrawLine(&div_pen, mid_x, static_cast<int>(rc_preview_.top),
                           mid_x, static_cast<int>(rc_preview_.bottom));

                draw_text(g, font_cache_.get(), I18n::w("old_color"), rc_old, 11.0f, true,
                          gdip(contrast_text_over_checker(old_color_)), Gdiplus::StringAlignmentCenter);
                draw_text(g, font_cache_.get(), I18n::w("new_color"), rc_new, 11.0f, true,
                          gdip(contrast_text_over_checker(cur_color_)), Gdiplus::StringAlignmentCenter);

                g.Restore(st);
                stroke_round_rect(g, rc_preview_, 8.0f, gdip(kBorderDefault));
            }

            // RGBA Readout Pills
            {
                constexpr std::array<const wchar_t*, 4> kLabels = {L"R", L"G", L"B", L"A"};
                const std::array<uint8_t, 4> vals = {cur_color_.r, cur_color_.g, cur_color_.b, cur_color_.a};
                for (int i = 0; i < 4; ++i) {
                    const RECT& pr = rc_pills_[static_cast<size_t>(i)];
                    const bool hov = (hover_id == kHitPillBase + i);
                    fill_round_rect(g, pr, 6.0f, gdip(kBgBase));
                    stroke_round_rect(g, pr, 6.0f, gdip(hov ? kBorderHover : kBorderDefault));

                    RECT lbl_rc{pr.left + 7, pr.top, pr.left + 21, pr.bottom};
                    RECT val_rc{pr.left + 19, pr.top, pr.right - 7, pr.bottom};
                    draw_text(g, font_cache_.get(), kLabels[static_cast<size_t>(i)], lbl_rc, 11.0f, true,
                              gdip(kTextDim), Gdiplus::StringAlignmentNear);
                    draw_text(g, font_cache_.get(), std::to_wstring(vals[static_cast<size_t>(i)]), val_rc, 11.5f, false,
                              gdip(kTextPrimary), Gdiplus::StringAlignmentFar);
                }
            }

            // Hex Input Row chrome
            {
                fill_round_rect(g, rc_hex_row_, 6.0f, gdip(kBgBase));
                stroke_round_rect(g, rc_hex_row_, 6.0f, gdip(kBorderDefault));
                RECT hash_rc{rc_hex_row_.left + 8, rc_hex_row_.top, rc_hex_row_.left + 24, rc_hex_row_.bottom};
                draw_text(g, font_cache_.get(), L"#", hash_rc, 12.5f, true,
                          gdip(kTextMuted), Gdiplus::StringAlignmentCenter);
            }

            // 16-Color Preset Grid
            for (int i = 0; i < 16; ++i) {
                const RECT& sr = rc_presets_[static_cast<size_t>(i)];
                const ColorRGBA& pc = kPresets[static_cast<size_t>(i)];
                const bool hov = (hover_id == kHitPresetBase + i);

                Gdiplus::GraphicsState st = g.Save();
                Gdiplus::GraphicsPath spath;
                add_round_rect(spath, to_rectf(sr), 6.0f);
                g.SetClip(&spath, Gdiplus::CombineModeIntersect);
                if (pc.a < 255) {
                    fill_checker(g, sr);
                }
                Gdiplus::SolidBrush pbr(Gdiplus::Color(pc.a, pc.r, pc.g, pc.b));
                g.FillRectangle(&pbr,
                                static_cast<int>(sr.left), static_cast<int>(sr.top),
                                static_cast<int>(sr.right - sr.left),
                                static_cast<int>(sr.bottom - sr.top));
                g.Restore(st);

                stroke_round_rect(g, sr, 6.0f, gdip(hov ? kBorderFocus : kBorderDefault), hov ? 1.5f : 1.0f);
            }

            // Footer buttons
            {
                const bool cancel_hov = (hover_id == kHitCancel);
                const bool cancel_prs = (pressed_id == kHitCancel);
                const COLORREF cbg = cancel_prs ? kBgPressed : (cancel_hov ? kBgHover : kBgControl);
                const COLORREF cbd = cancel_prs ? kBorderStrong : (cancel_hov ? kBorderHover : kBorderDefault);
                fill_round_rect(g, rc_cancel_, 8.0f, gdip(cbg));
                stroke_round_rect(g, rc_cancel_, 8.0f, gdip(cbd));
                draw_text(g, font_cache_.get(), I18n::w("cancel"), rc_cancel_, 12.5f, false,
                          gdip(kTextPrimary), Gdiplus::StringAlignmentCenter);

                const bool ok_hov = (hover_id == kHitConfirm);
                const bool ok_prs = (pressed_id == kHitConfirm);
                const COLORREF obg = ok_prs ? kAccentPressed : (ok_hov ? kAccentHover : kAccent);
                fill_round_rect(g, rc_confirm_, 8.0f, gdip(obg));
                draw_text(g, font_cache_.get(), I18n::w("confirm"), rc_confirm_, 12.5f, true,
                          gdip(kAccentFg), Gdiplus::StringAlignmentCenter);
            }

            // Subtle 1px outer frame
            Gdiplus::Pen frame_pen(gdip(kBorderCard), 1.0f);
            g.DrawRectangle(&frame_pen, 0, 0, kW - 1, kH - 1);
        }

        BitBlt(hdc, 0, 0, kW, kH, mem_dc, 0, 0, SRCCOPY);
        EndPaint(hwnd, &ps);
    }

private:
    void init_rects() {
        rc_close_ = {kW - 18 - 28, 8, kW - 18, 36};

        // SV Square (224x192) + Hue Strip (20x192, 10px right of SV)
        const int sv_left = 21;
        const int sv_top = 48;
        rc_sv_ = {sv_left, sv_top, sv_left + kSvW, sv_top + kSvH};
        rc_hue_ = {rc_sv_.right + 10, sv_top, rc_sv_.right + 10 + kHueW, sv_top + kHueH};

        // Alpha Strip (18px tall, full inner width)
        rc_alpha_ = {18, 250, kW - 18, 268};

        // Old vs New Preview (34px tall)
        rc_preview_ = {18, 278, kW - 18, 312};

        // RGBA Readout Pills (4 columns)
        const int pill_top = 322;
        const int pill_bottom = 350;
        const int pill_gap = 6;
        const int pill_x0 = 18;
        const int pill_ws[4] = {60, 61, 61, 60};
        int px = pill_x0;
        for (int i = 0; i < 4; ++i) {
            rc_pills_[static_cast<size_t>(i)] = {px, pill_top, px + pill_ws[i], pill_bottom};
            px += pill_ws[i] + pill_gap;
        }

        // Hex Input Row (28px tall)
        rc_hex_row_ = {18, 358, kW - 18, 386};

        // 16-Color Preset Grid (2 rows x 8 cols)
        const int grid_x0 = 19;
        const int grid_y0 = 396;
        const int cell_w = 27;
        const int cell_h = 24;
        const int cell_gap = 6;
        for (int r = 0; r < 2; ++r) {
            for (int c = 0; c < 8; ++c) {
                const int idx = r * 8 + c;
                const int x = grid_x0 + c * (cell_w + cell_gap);
                const int y = grid_y0 + r * (cell_h + cell_gap);
                rc_presets_[static_cast<size_t>(idx)] = {x, y, x + cell_w, y + cell_h};
            }
        }

        // Footer (Cancel + Confirm)
        rc_cancel_ = {18, 460, 143, 492};
        rc_confirm_ = {153, 460, kW - 18, 492};
    }

    void init_window(HWND hwnd) {
        initialized_ = true;
        hwnd_ = hwnd;

        // Restore persisted picker position if valid, clamped to nearest monitor work area
        if (cfg_.control_window.picker_x >= 0 && cfg_.control_window.picker_y >= 0) {
            int px = cfg_.control_window.picker_x;
            int py = cfg_.control_window.picker_y;
            RECT desired{px, py, px + kW, py + kH};
            HMONITOR mon = MonitorFromRect(&desired, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(mon, &mi)) {
                const int min_x = static_cast<int>(mi.rcWork.left);
                const int min_y = static_cast<int>(mi.rcWork.top);
                const int max_x = std::max(min_x, static_cast<int>(mi.rcWork.right) - kW);
                const int max_y = std::max(min_y, static_cast<int>(mi.rcWork.bottom) - kH);
                px = std::clamp(px, min_x, max_x);
                py = std::clamp(py, min_y, max_y);
            }
            SetWindowPos(hwnd, nullptr, px, py, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }

        // Subclass dialog wndproc for smooth drag, WM_COMMAND, WM_CTLCOLOREDIT, WM_EXITSIZEMOVE
        prev_wnd_proc_ = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(dialog_sub_proc)));

        // Create Hex EDIT control (Consolas 13px, kBgBase, kTextPrimary, 8-char limit)
        hex_font_ = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
        hex_bg_brush_ = CreateSolidBrush(kBgBase);

        edit_hex_ = CreateWindowExW(
            0, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_UPPERCASE,
            static_cast<int>(rc_hex_row_.left) + 26,
            static_cast<int>(rc_hex_row_.top) + 6,
            static_cast<int>(rc_hex_row_.right - rc_hex_row_.left) - 34,
            static_cast<int>(rc_hex_row_.bottom - rc_hex_row_.top) - 10,
            hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditHexId)),
            GetModuleHandleW(nullptr),
            nullptr);

        if (edit_hex_) {
            SendMessageW(edit_hex_, WM_SETFONT, reinterpret_cast<WPARAM>(hex_font_), FALSE);
            SendMessageW(edit_hex_, EM_SETLIMITTEXT, 8, 0);
            SetWindowLongPtrW(edit_hex_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
            edit_orig_proc_ = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrW(edit_hex_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(edit_sub_proc)));
            sync_hex_edit();
        }
    }

    void release_resources() {
        if (edit_hex_ && edit_orig_proc_ && IsWindow(edit_hex_)) {
            SetWindowLongPtrW(edit_hex_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(edit_orig_proc_));
            SetWindowLongPtrW(edit_hex_, GWLP_USERDATA, 0);
        }
        edit_orig_proc_ = nullptr;
        edit_hex_ = nullptr;

        if (hwnd_ && prev_wnd_proc_ && IsWindow(hwnd_)) {
            SetWindowLongPtrW(hwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(prev_wnd_proc_));
        }
        prev_wnd_proc_ = nullptr;
        hwnd_ = nullptr;

        sv_bmp_.reset();
        hue_bmp_.reset();
        checker_brush_.reset();
        checker_bmp_.reset();

        if (hex_font_) {
            DeleteObject(hex_font_);
            hex_font_ = nullptr;
        }
        if (hex_bg_brush_) {
            DeleteObject(hex_bg_brush_);
            hex_bg_brush_ = nullptr;
        }
    }

    void confirm_and_close() {
        result_.accepted = true;
        result_.color = cur_color_;
        done = true;
    }

    void sync_hex_edit() {
        if (!edit_hex_) return;
        wchar_t buf[16]{};
        std::swprintf(buf, 16, L"%02X%02X%02X%02X",
                      static_cast<unsigned>(cur_color_.r),
                      static_cast<unsigned>(cur_color_.g),
                      static_cast<unsigned>(cur_color_.b),
                      static_cast<unsigned>(cur_color_.a));
        syncing_hex_ = true;
        SetWindowTextW(edit_hex_, buf);
        syncing_hex_ = false;
    }

    void ensure_checker_brush() {
        if (checker_brush_) return;
        constexpr int kCell = 5;
        constexpr int kTile = kCell * 2;
        checker_bmp_ = std::make_unique<Gdiplus::Bitmap>(kTile, kTile, PixelFormat32bppARGB);
        if (checker_bmp_ && checker_bmp_->GetLastStatus() == Gdiplus::Ok) {
            Gdiplus::Graphics tg(checker_bmp_.get());
            Gdiplus::SolidBrush c1(gdip(kCheckerLight));
            Gdiplus::SolidBrush c2(gdip(kCheckerDark));
            tg.FillRectangle(&c1, 0, 0, kCell, kCell);
            tg.FillRectangle(&c2, kCell, 0, kCell, kCell);
            tg.FillRectangle(&c2, 0, kCell, kCell, kCell);
            tg.FillRectangle(&c1, kCell, kCell, kCell, kCell);
            checker_brush_ = std::make_unique<Gdiplus::TextureBrush>(checker_bmp_.get(), Gdiplus::WrapModeTile);
        }
    }

    void fill_checker(Gdiplus::Graphics& g, const RECT& rc) {
        if (!checker_brush_) return;
        checker_brush_->ResetTransform();
        checker_brush_->TranslateTransform(static_cast<Gdiplus::REAL>(rc.left),
                                           static_cast<Gdiplus::REAL>(rc.top));
        g.FillRectangle(checker_brush_.get(),
                        static_cast<int>(rc.left), static_cast<int>(rc.top),
                        static_cast<int>(rc.right - rc.left),
                        static_cast<int>(rc.bottom - rc.top));
    }

    void ensure_hue_bitmap() {
        if (hue_bmp_) return;
        hue_bmp_ = std::make_unique<Gdiplus::Bitmap>(kHueW, kHueH, PixelFormat32bppARGB);
        if (!hue_bmp_ || hue_bmp_->GetLastStatus() != Gdiplus::Ok) {
            hue_bmp_.reset();
            return;
        }
        Gdiplus::Rect lock_rc(0, 0, kHueW, kHueH);
        Gdiplus::BitmapData bd{};
        if (hue_bmp_->LockBits(&lock_rc, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &bd) != Gdiplus::Ok) {
            return;
        }
        auto* base = static_cast<uint8_t*>(bd.Scan0);
        for (int y = 0; y < kHueH; ++y) {
            const float h = (static_cast<float>(y) / static_cast<float>(kHueH - 1)) * 360.0f;
            float rf = 0.0f;
            float gf = 0.0f;
            float bf = 0.0f;
            pure_hue_rgb(h, rf, gf, bf);
            const uint32_t r = static_cast<uint32_t>(std::lround(rf * 255.0f));
            const uint32_t g = static_cast<uint32_t>(std::lround(gf * 255.0f));
            const uint32_t b = static_cast<uint32_t>(std::lround(bf * 255.0f));
            const uint32_t argb = 0xFF000000u | (r << 16) | (g << 8) | b;
            auto* row = reinterpret_cast<uint32_t*>(base + static_cast<ptrdiff_t>(y) * bd.Stride);
            for (int x = 0; x < kHueW; ++x) {
                row[x] = argb;
            }
        }
        hue_bmp_->UnlockBits(&bd);
    }

    void ensure_sv_bitmap() {
        if (sv_bmp_ && std::abs(cached_sv_hue_ - h_) < 0.01f) return;
        if (!sv_bmp_) {
            sv_bmp_ = std::make_unique<Gdiplus::Bitmap>(kSvW, kSvH, PixelFormat32bppARGB);
            if (!sv_bmp_ || sv_bmp_->GetLastStatus() != Gdiplus::Ok) {
                sv_bmp_.reset();
                return;
            }
        }

        float hr = 1.0f;
        float hg = 0.0f;
        float hb = 0.0f;
        pure_hue_rgb(h_, hr, hg, hb);

        Gdiplus::Rect lock_rc(0, 0, kSvW, kSvH);
        Gdiplus::BitmapData bd{};
        if (sv_bmp_->LockBits(&lock_rc, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &bd) != Gdiplus::Ok) {
            return;
        }
        auto* base = static_cast<uint8_t*>(bd.Scan0);
        const float inv_w = 1.0f / static_cast<float>(kSvW - 1);
        const float inv_h = 1.0f / static_cast<float>(kSvH - 1);
        for (int y = 0; y < kSvH; ++y) {
            const float v = (1.0f - static_cast<float>(y) * inv_h) * 255.0f;
            auto* row = reinterpret_cast<uint32_t*>(base + static_cast<ptrdiff_t>(y) * bd.Stride);
            for (int x = 0; x < kSvW; ++x) {
                const float s = static_cast<float>(x) * inv_w;
                const float one_minus_s = 1.0f - s;
                const uint32_t r = static_cast<uint32_t>(v * (one_minus_s + s * hr) + 0.5f);
                const uint32_t g = static_cast<uint32_t>(v * (one_minus_s + s * hg) + 0.5f);
                const uint32_t b = static_cast<uint32_t>(v * (one_minus_s + s * hb) + 0.5f);
                row[x] = 0xFF000000u | (r << 16) | (g << 8) | b;
            }
        }
        sv_bmp_->UnlockBits(&bd);
        cached_sv_hue_ = h_;
    }

    void update_drag(HWND hwnd, int x, int y) {
        if (drag_mode_ == DragMode::Sv) {
            const float sw = static_cast<float>(std::max(1, static_cast<int>(rc_sv_.right - rc_sv_.left) - 1));
            const float sh = static_cast<float>(std::max(1, static_cast<int>(rc_sv_.bottom - rc_sv_.top) - 1));
            s_ = std::clamp(static_cast<float>(x - static_cast<int>(rc_sv_.left)) / sw, 0.0f, 1.0f);
            v_ = 1.0f - std::clamp(static_cast<float>(y - static_cast<int>(rc_sv_.top)) / sh, 0.0f, 1.0f);
            hsv_to_rgb(h_, s_, v_, cur_color_.r, cur_color_.g, cur_color_.b);
            sync_hex_edit();
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (drag_mode_ == DragMode::Hue) {
            const float hh = static_cast<float>(std::max(1, static_cast<int>(rc_hue_.bottom - rc_hue_.top) - 1));
            const float t = std::clamp(static_cast<float>(y - static_cast<int>(rc_hue_.top)) / hh, 0.0f, 1.0f);
            h_ = t * 360.0f;
            hsv_to_rgb(h_, s_, v_, cur_color_.r, cur_color_.g, cur_color_.b);
            sync_hex_edit();
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (drag_mode_ == DragMode::Alpha) {
            const float aw = static_cast<float>(std::max(1, static_cast<int>(rc_alpha_.right - rc_alpha_.left) - 1));
            const float t = std::clamp(static_cast<float>(x - static_cast<int>(rc_alpha_.left)) / aw, 0.0f, 1.0f);
            cur_color_.a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(t * 255.0f)), 0, 255));
            sync_hex_edit();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }

    static LRESULT CALLBACK edit_sub_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        auto* self = reinterpret_cast<ColorPickerDialog*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self || !self->edit_orig_proc_) return DefWindowProcW(hwnd, msg, wParam, lParam);
        if (msg == WM_KEYDOWN) {
            if (wParam == VK_RETURN) {
                self->confirm_and_close();
                return 0;
            }
            if (wParam == VK_ESCAPE) {
                self->on_close_requested();
                return 0;
            }
        } else if (msg == WM_CHAR) {
            if (wParam == L'\r' || wParam == 0x1B) {
                return 0;
            }
        }
        return CallWindowProcW(self->edit_orig_proc_, hwnd, msg, wParam, lParam);
    }

    static LRESULT CALLBACK dialog_sub_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        auto* base = reinterpret_cast<FramelessDialogBase*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        auto* self = static_cast<ColorPickerDialog*>(base);
        if (!self || !self->prev_wnd_proc_) return DefWindowProcW(hwnd, msg, wParam, lParam);
        WNDPROC next = self->prev_wnd_proc_;

        switch (msg) {
            case WM_CTLCOLOREDIT: {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetTextColor(hdc, kTextPrimary);
                SetBkColor(hdc, kBgBase);
                return reinterpret_cast<LRESULT>(self->hex_bg_brush_);
            }
            case WM_COMMAND: {
                const int cid = LOWORD(wParam);
                const int code = HIWORD(wParam);
                if (cid == kEditHexId && code == EN_CHANGE && !self->syncing_hex_ && self->edit_hex_) {
                    wchar_t wbuf[32]{};
                    GetWindowTextW(self->edit_hex_, wbuf, 32);
                    std::string utf8 = I18n::wide_to_utf8(wbuf);
                    ColorRGBA parsed{};
                    if (parse_hex_color(utf8, self->cur_color_.a, parsed)) {
                        self->cur_color_ = parsed;
                        rgb_to_hsv(self->cur_color_.r, self->cur_color_.g, self->cur_color_.b,
                                   self->h_, self->s_, self->v_);
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                    return 0;
                }
                break;
            }
            case WM_LBUTTONDOWN: {
                const int x = GET_X_LPARAM(lParam);
                const int y = GET_Y_LPARAM(lParam);
                if (pt_in_rect(x, y, self->rc_sv_)) {
                    SetFocus(hwnd);
                    self->drag_mode_ = DragMode::Sv;
                    SetCapture(hwnd);
                    self->update_drag(hwnd, x, y);
                    return 0;
                }
                if (pt_in_rect(x, y, self->rc_hue_)) {
                    SetFocus(hwnd);
                    self->drag_mode_ = DragMode::Hue;
                    SetCapture(hwnd);
                    self->update_drag(hwnd, x, y);
                    return 0;
                }
                if (pt_in_rect(x, y, self->rc_alpha_)) {
                    SetFocus(hwnd);
                    self->drag_mode_ = DragMode::Alpha;
                    SetCapture(hwnd);
                    self->update_drag(hwnd, x, y);
                    return 0;
                }
                if (!pt_in_rect(x, y, self->rc_hex_row_)) {
                    SetFocus(hwnd);
                }
                break;
            }
            case WM_MOUSEMOVE: {
                if (self->drag_mode_ != DragMode::None) {
                    self->update_drag(hwnd, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
                    return 0;
                }
                break;
            }
            case WM_LBUTTONUP: {
                if (self->drag_mode_ != DragMode::None) {
                    self->drag_mode_ = DragMode::None;
                    ReleaseCapture();
                    return 0;
                }
                break;
            }
            case WM_CAPTURECHANGED: {
                self->drag_mode_ = DragMode::None;
                return 0;
            }
            case WM_EXITSIZEMOVE: {
                RECT rc{};
                if (GetWindowRect(hwnd, &rc)) {
                    self->cfg_.control_window.picker_x = static_cast<int>(rc.left);
                    self->cfg_.control_window.picker_y = static_cast<int>(rc.top);
                    save_app_config_state(self->base_dir_, self->cfg_);
                }
                return 0;
            }
            case WM_DESTROY: {
                self->release_resources();
                return CallWindowProcW(next, hwnd, msg, wParam, lParam);
            }
            default:
                break;
        }
        return CallWindowProcW(next, hwnd, msg, wParam, lParam);
    }

    AppConfig& cfg_;
    std::filesystem::path base_dir_;
    ColorRGBA old_color_{};
    ColorRGBA cur_color_{};
    ColorPickerResult result_{};

    float h_ = 0.0f;
    float s_ = 0.0f;
    float v_ = 1.0f;
    float cached_sv_hue_ = -1.0f;

    bool initialized_ = false;
    bool syncing_hex_ = false;
    DragMode drag_mode_ = DragMode::None;

    HWND hwnd_ = nullptr;
    HWND edit_hex_ = nullptr;
    WNDPROC prev_wnd_proc_ = nullptr;
    WNDPROC edit_orig_proc_ = nullptr;
    HFONT hex_font_ = nullptr;
    HBRUSH hex_bg_brush_ = nullptr;

    std::unique_ptr<Gdiplus::Bitmap> sv_bmp_;
    std::unique_ptr<Gdiplus::Bitmap> hue_bmp_;
    std::unique_ptr<Gdiplus::Bitmap> checker_bmp_;
    std::unique_ptr<Gdiplus::TextureBrush> checker_brush_;

    RECT rc_close_{};
    RECT rc_sv_{};
    RECT rc_hue_{};
    RECT rc_alpha_{};
    RECT rc_preview_{};
    std::array<RECT, 4> rc_pills_{};
    RECT rc_hex_row_{};
    std::array<RECT, 16> rc_presets_{};
    RECT rc_cancel_{};
    RECT rc_confirm_{};
};

}  // namespace

ColorPickerResult show_color_picker_dialog(HWND parent,
                                           const ColorRGBA& initial,
                                           AppConfig& cfg,
                                           const std::filesystem::path& base_dir) {
    ColorPickerDialog dlg(initial, cfg, base_dir);
    return dlg.run(parent);
}

}  // namespace mercy
