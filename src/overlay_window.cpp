#include "overlay_window.hpp"

#include "input_hook.hpp"

#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace mercy {
namespace {

constexpr UINT_PTR kTimerId = 1;
constexpr UINT kFrameMs = 16;

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

void add_rounded_rect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    float radius = std::min({r, w * 0.5f, h * 0.5f});
    if (radius <= 0.5f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    float d = radius * 2.0f;
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

}  // namespace

OverlayWindow::OverlayWindow(const std::filesystem::path& base_dir, AppConfig& cfg)
    : base_dir_(base_dir), cfg_(cfg) {
    Gdiplus::GdiplusStartupInput input;
    Gdiplus::GdiplusStartup(&gdip_token_, &input, nullptr);
    sync_visual_states();
}

OverlayWindow::~OverlayWindow() {
    destroy();
    if (gdip_token_) {
        Gdiplus::GdiplusShutdown(gdip_token_);
        gdip_token_ = 0;
    }
}

void OverlayWindow::sync_visual_states() {
    key_states_.assign(cfg_.keys.size(), KeyVisualState{});
    dirty_ = true;
}

bool OverlayWindow::create(HINSTANCE hInstance, TrayCommandCallback tray_cb) {
    tray_cb_ = std::move(tray_cb);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"MercyKPS_NativeOverlay";
    RegisterClassExW(&wc);

    int w = 400, h = 240;
    compute_overlay_size(cfg_, w, h);

    DWORD ex_style = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    if (cfg_.display.click_through) ex_style |= WS_EX_TRANSPARENT;

    hwnd_ = CreateWindowExW(
        ex_style,
        wc.lpszClassName,
        L"MercyKPS Overlay",
        WS_POPUP,
        cfg_.display.x,
        cfg_.display.y,
        w,
        h,
        nullptr,
        nullptr,
        hInstance,
        this);
    if (!hwnd_) return false;

    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    SetTimer(hwnd_, kTimerId, kFrameMs, nullptr);
    render();
    return true;
}

void OverlayWindow::destroy() {
    if (hwnd_) {
        KillTimer(hwnd_, kTimerId);
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

void OverlayWindow::show_overlay(bool visible) {
    if (!hwnd_) return;
    ShowWindow(hwnd_, visible ? SW_SHOWNOACTIVATE : SW_HIDE);
    if (visible) {
        dirty_ = true;
        render();
    }
}

bool OverlayWindow::is_visible() const {
    return hwnd_ && IsWindowVisible(hwnd_);
}

void OverlayWindow::set_click_through(bool enabled) {
    cfg_.display.click_through = enabled;
    if (enabled) dragging_ = false;
    if (hwnd_) {
        LONG_PTR ex = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
        if (enabled) ex |= WS_EX_TRANSPARENT;
        else ex &= ~WS_EX_TRANSPARENT;
        SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, ex);
    }
    save_app_config_state(base_dir_, cfg_);
}

void OverlayWindow::update_window_size() {
    if (!hwnd_) return;
    int w = 400, h = 240;
    compute_overlay_size(cfg_, w, h);
    SetWindowPos(hwnd_, HWND_TOPMOST, cfg_.display.x, cfg_.display.y, w, h,
                 SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

void OverlayWindow::sync_config_in_memory() {
    sync_visual_states();
    set_click_through(cfg_.display.click_through);
    update_window_size();
    bool need_audio = false;
    for (const auto& k : cfg_.keys) {
        if (k.key_type == "kps_visualizer" && k.viz_source == "audio") {
            need_audio = true;
            break;
        }
    }
    if (need_audio) {
        AudioCaptureNative::instance().start();
    }
    dirty_ = true;
    render();
}

void OverlayWindow::reload_config() {
    cfg_ = load_app_config(base_dir_);
    rain_.clear();
    sync_config_in_memory();
}

void OverlayWindow::reset_counters() {
    for (auto& k : cfg_.keys) k.counter = 0;
    stats_.reset_peak();
    save_profile_counters(base_dir_, cfg_);
    dirty_ = true;
    render();
}

void OverlayWindow::on_input(const std::string& key_code, bool pressed) {
    if (!cfg_.enable_listener) return;

    if (pressed) {
        stats_.record_press();
        viz_click_times_.push_back(std::chrono::steady_clock::now());
        rain_.on_key_press(cfg_, key_code);
    } else {
        rain_.on_key_release(key_code);
    }

    for (size_t i = 0; i < cfg_.keys.size() && i < key_states_.size(); ++i) {
        auto& k = cfg_.keys[i];
        if (k.key_type != "normal") continue;
        if (!key_code_matches(k.key_code, key_code)) continue;
        if (pressed && !key_states_[i].pressed) {
            key_states_[i].pressed = true;
            dirty_ = true;
        } else if (!pressed && key_states_[i].pressed) {
            key_states_[i].pressed = false;
            k.counter += 1;
            dirty_ = true;
        }
    }
}

void OverlayWindow::on_timer_tick() {
    bool animating = false;

    for (size_t i = 0; i < cfg_.keys.size() && i < key_states_.size(); ++i) {
        float target = key_states_[i].pressed ? cfg_.keys[i].press_scale : 1.0f;
        float diff = target - key_states_[i].scale;
        if (std::fabs(diff) > 0.002f) {
            key_states_[i].scale += diff * 0.38f;
            animating = true;
        } else if (key_states_[i].scale != target) {
            key_states_[i].scale = target;
            animating = true;
        }
    }

    RECT rc{};
    GetWindowRect(hwnd_, &rc);
    int win_h = std::max(1, static_cast<int>(rc.bottom - rc.top));
    if (rain_.tick(cfg_.rain, win_h)) animating = true;

    int cur_kps = stats_.current_kps();
    if (cur_kps != last_kps_) {
        last_kps_ = cur_kps;
        animating = true;
    }

    // Update visualizer spectrum if any kps_visualizer key exists
    for (const auto& k : cfg_.keys) {
        if (k.key_type != "kps_visualizer") continue;
        int n_bars = std::max(4, k.viz_bar_count);
        float smooth = std::clamp(k.viz_smoothing / 100.0f, 0.0f, 0.95f);
        if (k.viz_source == "audio") {
            auto& ac = AudioCaptureNative::instance();
            if (!ac.is_running()) ac.start();
            int sr = 48000;
            bool ok = ac.get_pcm_frame(pcm_scratch_, sr);
            spectrum_.process_audio(ok ? pcm_scratch_ : std::vector<float>{}, sr, n_bars, smooth, true,
                                    viz_bars_, viz_peaks_);
        } else {
            auto now = std::chrono::steady_clock::now();
            while (!viz_click_times_.empty() &&
                   std::chrono::duration<double>(now - viz_click_times_.front()).count() > 2.0) {
                viz_click_times_.pop_front();
            }
            std::vector<double> ages;
            ages.reserve(viz_click_times_.size());
            for (const auto& tp : viz_click_times_) {
                ages.push_back(std::chrono::duration<double>(now - tp).count());
            }
            spectrum_.process_kps(ages, n_bars, smooth, true, viz_bars_, viz_peaks_);
        }
        animating = true;
        break;
    }

    if (dirty_ || animating) {
        dirty_ = false;
        render();
    }
}

void OverlayWindow::render() {
    if (!hwnd_ || !IsWindowVisible(hwnd_)) return;

    RECT rc{};
    GetWindowRect(hwnd_, &rc);
    int w = std::max(1, static_cast<int>(rc.right - rc.left));
    int h = std::max(1, static_cast<int>(rc.bottom - rc.top));

    HDC screen_dc = GetDC(nullptr);
    HDC mem_dc = CreateCompatibleDC(screen_dc);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;  // top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(mem_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old_bmp = SelectObject(mem_dc, dib);

    {
        Gdiplus::Graphics g(mem_dc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

        const auto& bg = cfg_.display.background_color;
        g.Clear(Gdiplus::Color(bg.a, bg.r, bg.g, bg.b));

        // 1. Draw Key Rain bars behind keys
        for (const auto& bar : rain_.bars()) {
            BYTE a = static_cast<BYTE>(std::clamp(static_cast<int>(bar.color.a * bar.opacity), 0, 255));
            if (a == 0 || bar.height <= 0.5f) continue;

            float bw = static_cast<float>(bar.border_width);
            float draw_w = std::max(1.0f, bar.width - 2.0f * bw);
            float draw_x = bar.cx - bar.width * 0.5f + bw;
            float draw_top = bar.down ? (bar.anchor_y + bw) : (bar.anchor_y - bw - bar.height);
            float r = std::max(0.0f, static_cast<float>(bar.corner_radius) - bw);

            Gdiplus::GraphicsPath path;
            add_rounded_rect(path, draw_x, draw_top, draw_w, bar.height, r);
            Gdiplus::SolidBrush brush(Gdiplus::Color(a, bar.color.r, bar.color.g, bar.color.b));
            g.FillPath(&brush, &path);
        }

        // Precompute aggregate stats once per frame
        int total_clicks = 0;
        int active_count = 0;
        for (size_t i = 0; i < cfg_.keys.size(); ++i) {
            if (cfg_.keys[i].key_type == "normal") {
                total_clicks += cfg_.keys[i].counter;
                if (i < key_states_.size() && key_states_[i].pressed) ++active_count;
            }
        }
        int cur_kps = stats_.current_kps();
        int max_kps = stats_.peak_kps();
        int cur_bpm = stats_.current_bpm();

        Gdiplus::StringFormat fmt;
        fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
        fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        // 2. Draw keys
        for (size_t i = 0; i < cfg_.keys.size(); ++i) {
            const auto& k = cfg_.keys[i];
            const bool is_pressed = (i < key_states_.size()) && key_states_[i].pressed;
            const float scale = (i < key_states_.size()) ? key_states_[i].scale : 1.0f;

            RectI r = compute_key_display_rect(k, cfg_.display.grid_size, cfg_.display.key_spacing);
            float cx = r.x + r.w * 0.5f;
            float cy = r.y + r.h * 0.5f;

            Gdiplus::GraphicsState state = g.Save();
            g.TranslateTransform(cx, cy);
            g.ScaleTransform(scale, scale);
            g.TranslateTransform(-cx, -cy);

            float bw = static_cast<float>(std::max(0, k.border_width));
            float inset = bw * 0.5f;
            Gdiplus::GraphicsPath path;
            add_rounded_rect(path, r.x + inset, r.y + inset, r.w - bw, r.h - bw,
                             static_cast<float>(k.corner_radius));

            ColorRGBA fill = is_pressed ? resolve_pressed_bg(k) : k.bg_color;
            Gdiplus::SolidBrush fill_brush(Gdiplus::Color(fill.a, fill.r, fill.g, fill.b));
            g.FillPath(&fill_brush, &path);

            if (bw > 0.0f && k.border_color.a > 0) {
                Gdiplus::Pen border_pen(
                    Gdiplus::Color(k.border_color.a, k.border_color.r, k.border_color.g, k.border_color.b),
                    bw);
                g.DrawPath(&border_pen, &path);
            }

            if (k.key_type == "kps_visualizer") {
                float margin = std::max(bw, 2.0f);
                float draw_w = std::max(2.0f, r.w - margin * 2.0f);
                float draw_h = std::max(2.0f, r.h - margin * 2.0f);
                float max_h_pct = std::clamp(k.viz_max_height, 10, 100) / 100.0f;
                float gap = static_cast<float>(std::max(0, k.viz_bar_gap));

                std::vector<float> bars = viz_bars_;
                std::vector<float> peaks = viz_peaks_;
                if (bars.empty()) {
                    bars.assign(static_cast<size_t>(std::max(4, k.viz_bar_count)), 0.0f);
                    peaks.assign(bars.size(), 0.0f);
                }
                if (k.viz_mirror) {
                    std::vector<float> mb(bars.rbegin(), bars.rend());
                    mb.insert(mb.end(), bars.begin(), bars.end());
                    bars = std::move(mb);
                    std::vector<float> mp(peaks.rbegin(), peaks.rend());
                    mp.insert(mp.end(), peaks.begin(), peaks.end());
                    peaks = std::move(mp);
                }

                int actual_n = static_cast<int>(bars.size());
                float total_gap = gap * std::max(0, actual_n - 1);
                float bar_w = std::max(1.5f, (draw_w - total_gap) / std::max(1, actual_n));
                auto lerp_c = [&](float t, int boost = 0) -> Gdiplus::Color {
                    auto cl = [](int v) -> BYTE { return static_cast<BYTE>(std::clamp(v, 0, 255)); };
                    int rr = static_cast<int>(k.viz_color_start.r + (k.viz_color_end.r - k.viz_color_start.r) * t) + boost;
                    int gg = static_cast<int>(k.viz_color_start.g + (k.viz_color_end.g - k.viz_color_start.g) * t) + boost;
                    int bb = static_cast<int>(k.viz_color_start.b + (k.viz_color_end.b - k.viz_color_start.b) * t) + boost;
                    int aa = static_cast<int>(k.viz_color_start.a + (k.viz_color_end.a - k.viz_color_start.a) * t);
                    return Gdiplus::Color(cl(aa), cl(rr), cl(gg), cl(bb));
                };

                g.SetClip(Gdiplus::RectF(r.x + margin, r.y + margin, draw_w, draw_h));
                if (k.viz_style == "wave" && actual_n >= 2) {
                    std::vector<Gdiplus::PointF> pts;
                    pts.reserve(static_cast<size_t>(actual_n) + 2);
                    float step_x = draw_w / static_cast<float>(actual_n - 1);
                    for (int bi = 0; bi < actual_n; ++bi) {
                        float px = r.x + margin + bi * step_x;
                        float py = r.y + r.h - margin - draw_h * max_h_pct * std::clamp(bars[static_cast<size_t>(bi)], 0.0f, 1.0f);
                        pts.emplace_back(px, py);
                    }
                    Gdiplus::Pen wave_pen(lerp_c(0.5f, 40), 2.0f);
                    g.DrawCurve(&wave_pen, pts.data(), actual_n);
                } else {
                    float cap_h = std::clamp(draw_h * 0.045f, 2.0f, 3.5f);
                    for (int bi = 0; bi < actual_n; ++bi) {
                        float t = actual_n > 1 ? static_cast<float>(bi) / (actual_n - 1) : 0.0f;
                        float val = std::clamp(bars[static_cast<size_t>(bi)], 0.0f, 1.0f);
                        float bx = r.x + margin + bi * (bar_w + gap);
                        float bh = draw_h * max_h_pct * val;
                        if (bh > 0.5f) {
                            float by = r.y + r.h - margin - bh;
                            Gdiplus::SolidBrush bbrush(lerp_c(t));
                            Gdiplus::GraphicsPath bp;
                            add_rounded_rect(bp, bx, by, bar_w, bh, std::min(bar_w * 0.5f, 3.0f));
                            g.FillPath(&bbrush, &bp);
                        }
                        if (k.viz_show_peaks && static_cast<size_t>(bi) < peaks.size() && peaks[static_cast<size_t>(bi)] > 0.02f) {
                            float py = r.y + r.h - margin - draw_h * max_h_pct * std::clamp(peaks[static_cast<size_t>(bi)], 0.0f, 1.0f) - cap_h;
                            py = std::clamp(py, r.y + margin, r.y + r.h - margin - cap_h);
                            Gdiplus::SolidBrush pbrush(lerp_c(t, 80));
                            g.FillRectangle(&pbrush, bx, py, bar_w, cap_h);
                        }
                    }
                }
                g.ResetClip();

                if (k.viz_show_name) {
                    std::string label = !k.nickname.empty() ? k.nickname : (k.display_name.empty() ? "VIZ" : k.display_name);
                    Gdiplus::SolidBrush text_brush(
                        Gdiplus::Color(k.text_color.a, k.text_color.r, k.text_color.g, k.text_color.b));
                    int style = k.font_bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular;
                    Gdiplus::Font title_font(L"Segoe UI", static_cast<Gdiplus::REAL>(std::max(6, k.font_size)),
                                             style, Gdiplus::UnitPoint);
                    std::wstring wlabel = utf8_to_wide(label);
                    Gdiplus::RectF label_rect(static_cast<float>(r.x),
                                              static_cast<float>(r.y + k.text_offset_y),
                                              static_cast<float>(r.w),
                                              static_cast<float>(r.h) * 0.4f);
                    g.DrawString(wlabel.c_str(), -1, &title_font, label_rect, &fmt, &text_brush);
                }
                g.Restore(state);
                continue;
            }

            std::string label = !k.nickname.empty() ? k.nickname : k.display_name;
            std::string val_str;
            if (k.key_type == "normal") {
                val_str = std::to_string(k.counter);
            } else if (k.key_type == "kps") {
                if (label.empty()) label = "KPS";
                val_str = std::to_string(cur_kps);
            } else if (k.key_type == "max_kps") {
                if (label.empty()) label = "MAX";
                val_str = std::to_string(max_kps);
            } else if (k.key_type == "bpm") {
                if (label.empty()) label = "BPM";
                val_str = std::to_string(cur_bpm);
            } else if (k.key_type == "total_clicks") {
                if (label.empty()) label = "TOTAL";
                val_str = std::to_string(total_clicks);
            } else if (k.key_type == "active_keys_count") {
                if (label.empty()) label = "ACTIVE";
                val_str = std::to_string(active_count);
            }

            Gdiplus::SolidBrush text_brush(
                Gdiplus::Color(k.text_color.a, k.text_color.r, k.text_color.g, k.text_color.b));
            int style = k.font_bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular;
            Gdiplus::Font title_font(L"Segoe UI", static_cast<Gdiplus::REAL>(std::max(6, k.font_size)),
                                     style, Gdiplus::UnitPoint);

            std::wstring wlabel = utf8_to_wide(label);
            Gdiplus::RectF label_rect(static_cast<float>(r.x),
                                      static_cast<float>(r.y + k.text_offset_y),
                                      static_cast<float>(r.w),
                                      static_cast<float>(r.h));
            g.DrawString(wlabel.c_str(), -1, &title_font, label_rect, &fmt, &text_brush);

            if (k.show_counter || k.key_type != "normal") {
                Gdiplus::Font val_font(L"Segoe UI", static_cast<Gdiplus::REAL>(std::max(6, k.counter_size)),
                                       style, Gdiplus::UnitPoint);
                std::wstring wval = utf8_to_wide(val_str);
                Gdiplus::RectF val_rect(static_cast<float>(r.x + k.counter_offset_x),
                                        static_cast<float>(r.y + k.counter_offset_y),
                                        static_cast<float>(r.w),
                                        static_cast<float>(r.h));
                g.DrawString(wval.c_str(), -1, &val_font, val_rect, &fmt, &text_brush);
            }

            g.Restore(state);
        }
    }

    POINT pt_src{0, 0};
    SIZE sz{w, h};
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;

    UpdateLayeredWindow(hwnd_, screen_dc, nullptr, &sz, mem_dc, &pt_src, 0, &bf, ULW_ALPHA);

    SelectObject(mem_dc, old_bmp);
    DeleteObject(dib);
    DeleteDC(mem_dc);
    ReleaseDC(nullptr, screen_dc);
}

LRESULT CALLBACK OverlayWindow::wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    OverlayWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<OverlayWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<OverlayWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->handle_message(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT OverlayWindow::handle_message(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_TIMER:
            if (wParam == kTimerId) on_timer_tick();
            return 0;

        case WM_LBUTTONDOWN:
            if (!cfg_.display.click_through) {
                dragging_ = true;
                GetCursorPos(&drag_start_screen_);
                RECT rc{};
                GetWindowRect(hwnd_, &rc);
                win_start_pos_ = {rc.left, rc.top};
                SetCapture(hwnd_);
            }
            return 0;

        case WM_MOUSEMOVE:
            if (dragging_) {
                POINT cur{};
                GetCursorPos(&cur);
                int nx = win_start_pos_.x + (cur.x - drag_start_screen_.x);
                int ny = win_start_pos_.y + (cur.y - drag_start_screen_.y);
                cfg_.display.x = nx;
                cfg_.display.y = ny;
                SetWindowPos(hwnd_, HWND_TOPMOST, nx, ny, 0, 0,
                             SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
            }
            return 0;

        case WM_LBUTTONUP:
            if (dragging_) {
                dragging_ = false;
                ReleaseCapture();
                save_app_config_state(base_dir_, cfg_);
            }
            return 0;

        case WM_TRAYICON:
            if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                if (tray_cb_) tray_cb_(0);
            } else if (lParam == WM_LBUTTONDBLCLK) {
                if (tray_cb_) tray_cb_(1000);
            }
            return 0;

        case WM_COMMAND:
            if (tray_cb_) tray_cb_(LOWORD(wParam));
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;

        default:
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
    }
}

}  // namespace mercy
