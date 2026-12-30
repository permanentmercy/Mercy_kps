#include "overlay_window.hpp"

#include "input_hook.hpp"
#include "tray_menu.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace mercy {
namespace {

constexpr UINT_PTR kTimerId = 1;
constexpr UINT kFrameMs = 16;
constexpr UINT kAudioIdleMs = 100;
constexpr size_t kMaxVizClicks = 2048;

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
    if (Gdiplus::GdiplusStartup(&gdip_token_, &input, nullptr) == Gdiplus::Ok) {
        font_family_ = std::make_unique<Gdiplus::FontFamily>(L"Segoe UI");
        text_fmt_ = std::make_unique<Gdiplus::StringFormat>(Gdiplus::StringFormat::GenericTypographic());
        text_fmt_->SetFormatFlags(text_fmt_->GetFormatFlags() |
                                  Gdiplus::StringFormatFlagsNoWrap |
                                  Gdiplus::StringFormatFlagsNoClip);
        text_fmt_->SetAlignment(Gdiplus::StringAlignmentCenter);
        text_fmt_->SetLineAlignment(Gdiplus::StringAlignmentCenter);
    }
    sync_visual_states();
}

OverlayWindow::~OverlayWindow() {
    destroy();
    text_fmt_.reset();
    font_cache_.clear();
    font_family_.reset();
    if (gdip_token_) {
        Gdiplus::GdiplusShutdown(gdip_token_);
        gdip_token_ = 0;
    }
}

void OverlayWindow::sync_visual_states() {
    key_states_.clear();
    key_states_.resize(cfg_.keys.size());
    has_audio_visualizer_ = false;
    has_kps_visualizer_ = false;
    has_stats_key_ = false;
    audio_device_name_.clear();

    int initial_total_clicks = 0;
    for (const auto& k : cfg_.keys) {
        if (k.key_type == "normal") {
            initial_total_clicks += k.counter;
        }
    }

    for (size_t i = 0; i < cfg_.keys.size(); ++i) {
        const auto& k = cfg_.keys[i];
        std::string label = !k.nickname.empty() ? k.nickname : k.display_name;
        if (label.empty()) {
            if (k.key_type == "kps_visualizer") label = "VIZ";
            else if (k.key_type == "kps") label = "KPS";
            else if (k.key_type == "max_kps") label = "MAX";
            else if (k.key_type == "bpm") label = "BPM";
            else if (k.key_type == "total_clicks") label = "TOTAL";
            else if (k.key_type == "active_keys_count") label = "ACTIVE";
        }
        key_states_[i].label_wide = utf8_to_wide(label);

        if (k.key_type == "kps_visualizer") {
            key_states_[i].viz = std::make_unique<VizSlot>();
            if (k.viz_source == "audio") {
                if (!has_audio_visualizer_) {
                    audio_device_name_ = k.viz_device_name;
                }
                has_audio_visualizer_ = true;
            } else {
                has_kps_visualizer_ = true;
            }
        } else if (k.key_type == "kps" || k.key_type == "max_kps" || k.key_type == "bpm" ||
                   k.key_type == "total_clicks" || k.key_type == "active_keys_count") {
            has_stats_key_ = true;
            if (k.key_type == "total_clicks") {
                key_states_[i].last_stat_val = initial_total_clicks;
            }
        }
    }

    if (!has_kps_visualizer_) {
        viz_click_times_.clear();
    }
    dirty_ = true;
}

void OverlayWindow::clamp_position_to_virtual_screen(int w, int h) {
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vw <= 0 || vh <= 0) return;

    const bool off_x = (cfg_.display.x + w <= vx) || (cfg_.display.x >= vx + vw);
    const bool off_y = (cfg_.display.y + h <= vy) || (cfg_.display.y >= vy + vh);
    if (off_x) {
        cfg_.display.x = std::clamp(cfg_.display.x, vx, std::max(vx, vx + vw - w));
    }
    if (off_y) {
        cfg_.display.y = std::clamp(cfg_.display.y, vy, std::max(vy, vy + vh - h));
    }
}

void OverlayWindow::set_timer_mode(TimerMode mode) {
    if (mode == timer_mode_) return;
    if (!hwnd_) {
        timer_mode_ = TimerMode::Stopped;
        return;
    }
    if (mode == TimerMode::Stopped) {
        KillTimer(hwnd_, kTimerId);
        timer_mode_ = TimerMode::Stopped;
    } else {
        const UINT interval = (mode == TimerMode::Active16ms) ? kFrameMs : kAudioIdleMs;
        if (SetTimer(hwnd_, kTimerId, interval, nullptr) != 0) {
            timer_mode_ = mode;
        }
    }
}

bool OverlayWindow::ensure_surface(int w, int h) {
    if (mem_dc_ && dib_ && dib_bits_ && surface_bmp_ && surface_gfx_ &&
        cached_w_ == w && cached_h_ == h) {
        return true;
    }
    release_surface();

    mem_dc_ = CreateCompatibleDC(nullptr);
    if (!mem_dc_) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;  // top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    dib_ = CreateDIBSection(mem_dc_, &bmi, DIB_RGB_COLORS, &dib_bits_, nullptr, 0);
    if (!dib_ || !dib_bits_) {
        release_surface();
        return false;
    }
    old_bmp_ = SelectObject(mem_dc_, dib_);

    surface_bmp_ = std::make_unique<Gdiplus::Bitmap>(
        w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(dib_bits_));
    if (surface_bmp_->GetLastStatus() != Gdiplus::Ok) {
        release_surface();
        return false;
    }
    surface_gfx_ = std::make_unique<Gdiplus::Graphics>(surface_bmp_.get());
    if (surface_gfx_->GetLastStatus() != Gdiplus::Ok) {
        release_surface();
        return false;
    }
    surface_gfx_->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    surface_gfx_->SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

    cached_w_ = w;
    cached_h_ = h;
    return true;
}

void OverlayWindow::release_surface() {
    surface_gfx_.reset();
    surface_bmp_.reset();
    if (mem_dc_) {
        if (old_bmp_) {
            SelectObject(mem_dc_, old_bmp_);
            old_bmp_ = nullptr;
        }
        if (dib_) {
            DeleteObject(dib_);
            dib_ = nullptr;
        }
        DeleteDC(mem_dc_);
        mem_dc_ = nullptr;
    } else if (dib_) {
        DeleteObject(dib_);
        dib_ = nullptr;
    }
    dib_bits_ = nullptr;
    cached_w_ = 0;
    cached_h_ = 0;
}

Gdiplus::Font* OverlayWindow::get_font(int size, bool bold) {
    const int clamped = std::max(4, size);
    const uint32_t key = (static_cast<uint32_t>(clamped) << 1) | (bold ? 1u : 0u);
    auto it = font_cache_.find(key);
    if (it != font_cache_.end()) return it->second.get();

    const int style = bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular;
    std::unique_ptr<Gdiplus::Font> font;
    if (font_family_ && font_family_->IsAvailable()) {
        font = std::make_unique<Gdiplus::Font>(
            font_family_.get(), static_cast<Gdiplus::REAL>(clamped), style, Gdiplus::UnitPoint);
    } else {
        font = std::make_unique<Gdiplus::Font>(
            L"Segoe UI", static_cast<Gdiplus::REAL>(clamped), style, Gdiplus::UnitPoint);
    }
    Gdiplus::Font* ptr = font.get();
    font_cache_.emplace(key, std::move(font));
    return ptr;
}

bool OverlayWindow::create(HINSTANCE hInstance, TrayCommandCallback tray_cb) {
    tray_cb_ = std::move(tray_cb);
    wm_taskbar_created_ = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW owner_wc{};
    owner_wc.cbSize = sizeof(owner_wc);
    owner_wc.lpfnWndProc = DefWindowProcW;
    owner_wc.hInstance = hInstance;
    owner_wc.lpszClassName = L"MercyKPS_HiddenOwner";
    RegisterClassExW(&owner_wc);

    owner_hwnd_ = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        owner_wc.lpszClassName,
        L"",
        WS_POPUP,
        0, 0, 0, 0,
        nullptr,
        nullptr,
        hInstance,
        nullptr);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"MercyKPS_NativeOverlay";
    RegisterClassExW(&wc);

    int w = 400, h = 240;
    compute_overlay_size(cfg_, w, h);
    clamp_position_to_virtual_screen(w, h);
    win_w_ = std::max(1, w);
    win_h_ = std::max(1, h);

    // Use hidden tool-window owner so overlay stays hidden from taskbar AND visible to OBS Window Capture
    DWORD ex_style = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE;
    if (!owner_hwnd_) ex_style |= WS_EX_TOOLWINDOW;
    if (cfg_.display.click_through) ex_style |= WS_EX_TRANSPARENT;

    hwnd_ = CreateWindowExW(
        ex_style,
        wc.lpszClassName,
        L"MercyKPS Overlay",
        WS_POPUP,
        cfg_.display.x,
        cfg_.display.y,
        win_w_,
        win_h_,
        owner_hwnd_,
        nullptr,
        hInstance,
        this);
    if (!hwnd_) {
        if (owner_hwnd_) {
            DestroyWindow(owner_hwnd_);
            owner_hwnd_ = nullptr;
        }
        return false;
    }

    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    if (has_audio_visualizer_) {
        AudioCaptureNative::instance().start(audio_device_name_);
    }
    set_timer_mode(TimerMode::Active16ms);
    render();
    return true;
}

void OverlayWindow::destroy() {
    HWND h = hwnd_;
    hwnd_ = nullptr;
    if (h) {
        if (timer_mode_ != TimerMode::Stopped) {
            KillTimer(h, kTimerId);
            timer_mode_ = TimerMode::Stopped;
        }
        SetWindowLongPtrW(h, GWLP_USERDATA, 0);
        DestroyWindow(h);
    }
    HWND oh = owner_hwnd_;
    owner_hwnd_ = nullptr;
    if (oh) {
        DestroyWindow(oh);
    }
    release_surface();
}

void OverlayWindow::show_overlay(bool visible) {
    if (!hwnd_) return;
    ShowWindow(hwnd_, visible ? SW_SHOWNOACTIVATE : SW_HIDE);
    if (visible) {
        dirty_ = true;
        set_timer_mode(TimerMode::Active16ms);
        render();
    } else {
        set_timer_mode(TimerMode::Stopped);
    }
    if (visibility_cb_) {
        visibility_cb_(visible);
    }
}

bool OverlayWindow::is_visible() const {
    return hwnd_ && IsWindowVisible(hwnd_);
}

void OverlayWindow::set_click_through(bool enabled, bool persist) {
    cfg_.display.click_through = enabled;
    if (enabled && dragging_) {
        dragging_ = false;
        ReleaseCapture();
    }
    if (hwnd_) {
        const LONG_PTR ex = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
        const LONG_PTR next_ex = enabled ? (ex | WS_EX_TRANSPARENT) : (ex & ~WS_EX_TRANSPARENT);
        if (next_ex != ex) {
            SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, next_ex);
            SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
    }
    if (persist) {
        save_app_config_state(base_dir_, cfg_);
    }
}

void OverlayWindow::update_window_size() {
    if (!hwnd_) return;
    int w = 400, h = 240;
    compute_overlay_size(cfg_, w, h);
    clamp_position_to_virtual_screen(w, h);
    const int next_w = std::max(1, w);
    const int next_h = std::max(1, h);
    RECT cur_rc{};
    const bool same_rect = GetWindowRect(hwnd_, &cur_rc) &&
                           cur_rc.left == cfg_.display.x &&
                           cur_rc.top == cfg_.display.y &&
                           (cur_rc.right - cur_rc.left) == next_w &&
                           (cur_rc.bottom - cur_rc.top) == next_h;
    win_w_ = next_w;
    win_h_ = next_h;
    if (!same_rect) {
        SetWindowPos(hwnd_, HWND_TOPMOST, cfg_.display.x, cfg_.display.y, win_w_, win_h_,
                     SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
}

void OverlayWindow::sync_config_in_memory() {
    sync_visual_states();
    set_click_through(cfg_.display.click_through, false);
    update_window_size();
    if (has_audio_visualizer_) {
        AudioCaptureNative::instance().start(audio_device_name_);
    } else {
        AudioCaptureNative::instance().stop();
    }
    dirty_ = true;
    set_timer_mode(TimerMode::Active16ms);
    render();
}

void OverlayWindow::reload_config() {
    cfg_ = load_app_config(base_dir_);
    rain_.clear();
    sync_config_in_memory();
}

void OverlayWindow::reset_counters() {
    for (auto& k : cfg_.keys) k.counter = 0;
    for (auto& st : key_states_) st.last_stat_val = 0;
    stats_.reset_peak();
    save_profile_counters(base_dir_, cfg_);
    dirty_ = true;
    set_timer_mode(TimerMode::Active16ms);
    render();
}

void OverlayWindow::clear_rain() {
    rain_.clear();
    dirty_ = true;
    render();
}

void OverlayWindow::on_input(std::string_view key_code, bool pressed) {
    if (!cfg_.enable_listener) return;

    if (pressed) {
        stats_.record_press();
        if (has_kps_visualizer_) {
            const auto now = std::chrono::steady_clock::now();
            while (!viz_click_times_.empty() &&
                   std::chrono::duration<double>(now - viz_click_times_.front()).count() > 2.0) {
                viz_click_times_.pop_front();
            }
            if (viz_click_times_.size() >= kMaxVizClicks) {
                viz_click_times_.pop_front();
            }
            viz_click_times_.push_back(now);
        }
        rain_.on_key_press(cfg_, key_code);
    } else {
        rain_.on_key_release(key_code);
    }

    const auto now_input = std::chrono::steady_clock::now();
    for (size_t i = 0; i < cfg_.keys.size() && i < key_states_.size(); ++i) {
        auto& k = cfg_.keys[i];
        if (k.key_type != "normal") continue;
        if (!key_code_matches(k.key_code, key_code)) continue;
        auto& st = key_states_[i];
        if (pressed && !st.pressed) {
            st.pressed = true;
            if (std::fabs(k.press_scale - st.scale) > 0.0001f) {
                st.anim_start_scale = st.scale;
                st.anim_target_scale = k.press_scale;
                st.anim_start_time = now_input;
                st.animating = true;
            } else {
                st.scale = k.press_scale;
                st.animating = false;
            }
            dirty_ = true;
        } else if (!pressed && st.pressed) {
            st.pressed = false;
            if (std::fabs(1.0f - st.scale) > 0.0001f) {
                st.anim_start_scale = st.scale;
                st.anim_target_scale = 1.0f;
                st.anim_start_time = now_input;
                st.animating = true;
            } else {
                st.scale = 1.0f;
                st.animating = false;
            }
            k.counter += 1;
            dirty_ = true;
        }
    }

    if (is_visible()) {
        set_timer_mode(TimerMode::Active16ms);
    }
}

void OverlayWindow::on_timer_tick() {
    if (!hwnd_ || !IsWindowVisible(hwnd_)) {
        set_timer_mode(TimerMode::Stopped);
        return;
    }

    bool animating = false;

    constexpr double kPressAnimMs = 80.0;
    const auto now_tick = std::chrono::steady_clock::now();
    for (size_t i = 0; i < cfg_.keys.size() && i < key_states_.size(); ++i) {
        auto& st = key_states_[i];
        if (!st.animating) continue;
        const double elapsed_ms =
            std::chrono::duration<double, std::milli>(now_tick - st.anim_start_time).count();
        if (elapsed_ms >= kPressAnimMs) {
            st.scale = st.anim_target_scale;
            st.animating = false;
            animating = true;
        } else {
            const float t = static_cast<float>(std::clamp(elapsed_ms / kPressAnimMs, 0.0, 1.0));
            const float inv = 1.0f - t;
            const float t_eased = 1.0f - inv * inv;  // OutQuad
            st.scale = st.anim_start_scale + (st.anim_target_scale - st.anim_start_scale) * t_eased;
            animating = true;
        }
    }

    if (rain_.tick(cfg_.rain, win_h_)) animating = true;

    stats_.snapshot(cached_kps_, cached_peak_kps_, cached_bpm_);
    stats_snapshot_fresh_ = true;
    if (cached_kps_ != last_kps_) {
        last_kps_ = cached_kps_;
        if (has_stats_key_) {
            animating = true;
        }
    }

    // Stat key 120ms simulated press animation on value increase
    if (has_stats_key_) {
        int total_clicks = 0;
        int active_count = 0;
        for (size_t i = 0; i < cfg_.keys.size(); ++i) {
            if (cfg_.keys[i].key_type == "normal") {
                total_clicks += cfg_.keys[i].counter;
                if (i < key_states_.size() && key_states_[i].pressed) ++active_count;
            }
        }

        for (size_t i = 0; i < cfg_.keys.size() && i < key_states_.size(); ++i) {
            const auto& k = cfg_.keys[i];
            int stat_val = 0;
            if (k.key_type == "kps") stat_val = cached_kps_;
            else if (k.key_type == "max_kps") stat_val = cached_peak_kps_;
            else if (k.key_type == "bpm") stat_val = cached_bpm_;
            else if (k.key_type == "total_clicks") stat_val = total_clicks;
            else if (k.key_type == "active_keys_count") stat_val = active_count;
            else continue;

            auto& st = key_states_[i];
            if (k.simulate_press) {
                if (stat_val > st.last_stat_val) {
                    st.sim_press_until = now_tick + std::chrono::milliseconds(120);
                    if (!st.sim_pressed) {
                        st.sim_pressed = true;
                        if (std::fabs(k.press_scale - st.scale) > 0.0001f) {
                            st.anim_start_scale = st.scale;
                            st.anim_target_scale = k.press_scale;
                            st.anim_start_time = now_tick;
                            st.animating = true;
                        } else {
                            st.scale = k.press_scale;
                            st.animating = false;
                        }
                    }
                    animating = true;
                    dirty_ = true;
                }
                st.last_stat_val = stat_val;

                if (st.sim_pressed) {
                    if (now_tick >= st.sim_press_until) {
                        st.sim_pressed = false;
                        if (std::fabs(1.0f - st.scale) > 0.0001f) {
                            st.anim_start_scale = st.scale;
                            st.anim_target_scale = 1.0f;
                            st.anim_start_time = now_tick;
                            st.animating = true;
                        } else {
                            st.scale = 1.0f;
                            st.animating = false;
                        }
                        animating = true;
                        dirty_ = true;
                    } else {
                        animating = true;
                    }
                }
            } else {
                st.last_stat_val = stat_val;
                if (st.sim_pressed) {
                    st.sim_pressed = false;
                    st.scale = 1.0f;
                    st.animating = false;
                    dirty_ = true;
                }
            }
        }
    }

    // Update every kps_visualizer key independently
    if (has_audio_visualizer_ || has_kps_visualizer_) {
        static const std::vector<float> kEmptyPcm;
        auto has_active_bars = [](const VizSlot& slot) -> bool {
            for (float v : slot.bars) {
                if (v > 0.001f) return true;
            }
            for (float v : slot.peaks) {
                if (v > 0.001f) return true;
            }
            return false;
        };

        int sr = 48000;
        bool active_pcm = false;
        if (has_audio_visualizer_) {
            auto& ac = AudioCaptureNative::instance();
            if (!ac.is_running()) ac.start(audio_device_name_);
            const bool ok = ac.get_pcm_frame(pcm_scratch_, sr);
            active_pcm = ok && !pcm_scratch_.empty();
            if (active_pcm) {
                set_timer_mode(TimerMode::Active16ms);
            }
        }

        if (has_kps_visualizer_) {
            while (!viz_click_times_.empty() &&
                   std::chrono::duration<double>(now_tick - viz_click_times_.front()).count() > 2.0) {
                viz_click_times_.pop_front();
            }
            viz_ages_.clear();
            viz_ages_.reserve(viz_click_times_.size());
            for (const auto& tp : viz_click_times_) {
                viz_ages_.push_back(std::chrono::duration<double>(now_tick - tp).count());
            }
        }

        for (size_t i = 0; i < cfg_.keys.size() && i < key_states_.size(); ++i) {
            const auto& k = cfg_.keys[i];
            if (k.key_type != "kps_visualizer" || !key_states_[i].viz) continue;
            auto& slot = *key_states_[i].viz;
            const int n_bars = std::max(4, k.viz_bar_count);
            const float smooth = std::clamp(k.viz_smoothing / 100.0f, 0.0f, 0.95f);
            const bool was_active = has_active_bars(slot);

            if (k.viz_source == "audio") {
                if (active_pcm || was_active) {
                    slot.engine.process_audio(active_pcm ? pcm_scratch_ : kEmptyPcm, sr, n_bars, smooth,
                                              k.viz_monstercat, slot.bars, slot.peaks);
                    if (active_pcm || was_active || has_active_bars(slot)) {
                        animating = true;
                    }
                }
            } else {
                if (!viz_click_times_.empty() || was_active) {
                    slot.engine.process_kps(viz_ages_, n_bars, smooth, k.viz_monstercat,
                                            slot.bars, slot.peaks);
                    if (!viz_click_times_.empty() || was_active || has_active_bars(slot)) {
                        animating = true;
                    }
                }
            }
        }
    }

    if (dirty_ || animating) {
        dirty_ = false;
        render();
    }
    stats_snapshot_fresh_ = false;

    if (!animating && !dirty_ && (!has_stats_key_ || cached_kps_ == 0)) {
        if (has_audio_visualizer_) {
            set_timer_mode(TimerMode::AudioIdle100ms);
        } else {
            set_timer_mode(TimerMode::Stopped);
        }
    }
}

void OverlayWindow::render() {
    if (!hwnd_ || !IsWindowVisible(hwnd_)) return;

    const int w = win_w_;
    const int h = win_h_;
    if (!ensure_surface(w, h) || !text_fmt_) return;

    {
        Gdiplus::Graphics& g = *surface_gfx_;

        const auto& bg = cfg_.display.background_color;
        g.Clear(Gdiplus::Color(bg.a, bg.r, bg.g, bg.b));

        Gdiplus::GraphicsPath shared_path;
        Gdiplus::SolidBrush shared_brush(Gdiplus::Color(0, 0, 0, 0));
        Gdiplus::Pen shared_pen(Gdiplus::Color(0, 0, 0, 0), 1.0f);

        // Precompute aggregate stats once per frame
        int total_clicks = 0;
        int active_count = 0;
        for (size_t i = 0; i < cfg_.keys.size(); ++i) {
            if (cfg_.keys[i].key_type == "normal") {
                total_clicks += cfg_.keys[i].counter;
                if (i < key_states_.size() && key_states_[i].pressed) ++active_count;
            }
        }
        if (!stats_snapshot_fresh_) {
            stats_.snapshot(cached_kps_, cached_peak_kps_, cached_bpm_);
        }
        stats_snapshot_fresh_ = false;
        const int cur_kps = cached_kps_;
        const int max_kps = cached_peak_kps_;
        const int cur_bpm = cached_bpm_;

        static const std::wstring kEmptyWide;

        // Collect distinct layers from keys and rain bars for Z-order interleaving
        std::vector<int> layers;
        layers.reserve(cfg_.keys.size() + rain_.bars().size());
        for (const auto& bar : rain_.bars()) {
            layers.push_back(bar.rain_layer);
        }
        for (const auto& k : cfg_.keys) {
            layers.push_back(k.key_layer);
        }
        std::sort(layers.begin(), layers.end());
        layers.erase(std::unique(layers.begin(), layers.end()), layers.end());

        // Interleave rain bars and keys by layer: for each layer L, draw rain bars first then keys
        for (int layer : layers) {
            for (const auto& bar : rain_.bars()) {
                if (bar.rain_layer != layer) continue;
                BYTE a = static_cast<BYTE>(std::clamp(static_cast<int>(bar.color.a * bar.opacity), 0, 255));
                if (a == 0 || bar.height <= 0.5f) continue;

                float bw = static_cast<float>(std::max(0, bar.border_width));
                float draw_w = std::max(1.0f, bar.width - 2.0f * bw);
                float draw_x = bar.cx - bar.width * 0.5f + bw;
                float draw_top = bar.down ? (bar.anchor_y + bw) : (bar.anchor_y - bw - bar.height);
                float r = std::max(0.0f, static_cast<float>(bar.corner_radius) - bw);

                shared_path.Reset();
                add_rounded_rect(shared_path, draw_x, draw_top, draw_w, bar.height, r);
                shared_brush.SetColor(Gdiplus::Color(a, bar.color.r, bar.color.g, bar.color.b));
                g.FillPath(&shared_brush, &shared_path);
            }

            for (size_t i = 0; i < cfg_.keys.size(); ++i) {
                const auto& k = cfg_.keys[i];
                if (k.key_layer != layer) continue;
                const bool is_pressed =
                    (i < key_states_.size()) && (key_states_[i].pressed || key_states_[i].sim_pressed);
                const float scale = (i < key_states_.size()) ? key_states_[i].scale : 1.0f;
                const std::wstring& wlabel = (i < key_states_.size()) ? key_states_[i].label_wide : kEmptyWide;

                RectI r = compute_key_display_rect(k, cfg_.display.grid_size, cfg_.display.key_spacing);

                const bool need_transform = std::fabs(scale - 1.0f) > 1e-4f;
                Gdiplus::GraphicsState state = 0;
                if (need_transform) {
                    float cx = static_cast<float>(r.x) + static_cast<float>(r.w) * 0.5f;
                    float cy = static_cast<float>(r.y) + static_cast<float>(r.h) * 0.5f;
                    state = g.Save();
                    g.TranslateTransform(cx, cy);
                    g.ScaleTransform(scale, scale);
                    g.TranslateTransform(-cx, -cy);
                }

                float bw = static_cast<float>(std::max(0, k.border_width));
                float inset = std::max(0.5f, bw * 0.5f);
                float bg_w = std::max(1.0f, static_cast<float>(r.w) - std::max(1.0f, bw));
                float bg_h = std::max(1.0f, static_cast<float>(r.h) - std::max(1.0f, bw));
                shared_path.Reset();
                add_rounded_rect(shared_path, static_cast<float>(r.x) + inset, static_cast<float>(r.y) + inset,
                                 bg_w, bg_h, static_cast<float>(k.corner_radius));

                ColorRGBA fill = is_pressed ? resolve_pressed_bg(k) : k.bg_color;
                shared_brush.SetColor(Gdiplus::Color(fill.a, fill.r, fill.g, fill.b));
                g.FillPath(&shared_brush, &shared_path);

                if (bw > 0.0f && k.border_color.a > 0) {
                    shared_pen.SetColor(
                        Gdiplus::Color(k.border_color.a, k.border_color.r, k.border_color.g, k.border_color.b));
                    shared_pen.SetWidth(bw);
                    g.DrawPath(&shared_pen, &shared_path);
                }

                if (k.key_type == "kps_visualizer") {
                    float margin = std::max(bw, 2.0f);
                    float draw_w = std::max(2.0f, static_cast<float>(r.w) - margin * 2.0f);
                    float draw_h = std::max(2.0f, static_cast<float>(r.h) - margin * 2.0f);
                    float max_h_pct = std::clamp(k.viz_max_height, 10, 100) / 100.0f;
                    float gap = static_cast<float>(std::max(0, k.viz_bar_gap));

                    static const std::vector<float> kEmptyVec;
                    const VizSlot* slot = (i < key_states_.size()) ? key_states_[i].viz.get() : nullptr;
                    const std::vector<float>& src_bars = slot ? slot->bars : kEmptyVec;
                    const std::vector<float>& src_peaks = slot ? slot->peaks : kEmptyVec;

                    viz_draw_bars_.clear();
                    viz_draw_peaks_.clear();
                    if (src_bars.empty()) {
                        const size_t n_default = static_cast<size_t>(std::max(4, k.viz_bar_count));
                        viz_draw_bars_.assign(k.viz_mirror ? n_default * 2 : n_default, 0.0f);
                        viz_draw_peaks_.assign(viz_draw_bars_.size(), 0.0f);
                    } else if (k.viz_mirror) {
                        viz_draw_bars_.reserve(src_bars.size() * 2);
                        viz_draw_bars_.insert(viz_draw_bars_.end(), src_bars.rbegin(), src_bars.rend());
                        viz_draw_bars_.insert(viz_draw_bars_.end(), src_bars.begin(), src_bars.end());
                        viz_draw_peaks_.reserve(src_peaks.size() * 2);
                        viz_draw_peaks_.insert(viz_draw_peaks_.end(), src_peaks.rbegin(), src_peaks.rend());
                        viz_draw_peaks_.insert(viz_draw_peaks_.end(), src_peaks.begin(), src_peaks.end());
                    } else {
                        viz_draw_bars_.assign(src_bars.begin(), src_bars.end());
                        viz_draw_peaks_.assign(src_peaks.begin(), src_peaks.end());
                    }

                int actual_n = static_cast<int>(viz_draw_bars_.size());
                float total_gap = gap * static_cast<float>(std::max(0, actual_n - 1));
                float bar_w = std::max(1.5f, (draw_w - total_gap) / static_cast<float>(std::max(1, actual_n)));
                auto clamp_byte = [](int v) -> BYTE {
                    return static_cast<BYTE>(std::clamp(v, 0, 255));
                };
                auto lerp_rgba = [&](float t, int& out_r, int& out_g, int& out_b, int& out_a) {
                    out_r = static_cast<int>(k.viz_color_start.r + (k.viz_color_end.r - k.viz_color_start.r) * t);
                    out_g = static_cast<int>(k.viz_color_start.g + (k.viz_color_end.g - k.viz_color_start.g) * t);
                    out_b = static_cast<int>(k.viz_color_start.b + (k.viz_color_end.b - k.viz_color_start.b) * t);
                    out_a = static_cast<int>(k.viz_color_start.a + (k.viz_color_end.a - k.viz_color_start.a) * t);
                };

                const float left_x = static_cast<float>(r.x) + margin;
                const float right_x = left_x + draw_w;
                const float top_y = static_cast<float>(r.y) + margin;
                const float bottom_y = static_cast<float>(r.y + r.h) - margin;

                g.SetClip(Gdiplus::RectF(left_x, top_y, draw_w, draw_h));
                if (k.viz_style == "wave" && actual_n >= 2) {
                    wave_pts_.clear();
                    wave_pts_.reserve(static_cast<size_t>(actual_n));
                    float step_x = draw_w / static_cast<float>(actual_n - 1);
                    for (int bi = 0; bi < actual_n; ++bi) {
                        float px = left_x + static_cast<float>(bi) * step_x;
                        float py = bottom_y - draw_h * max_h_pct *
                                   std::clamp(viz_draw_bars_[static_cast<size_t>(bi)], 0.0f, 1.0f);
                        wave_pts_.emplace_back(px, py);
                    }

                    Gdiplus::GraphicsPath stroke_path;
                    Gdiplus::GraphicsPath fill_path;
                    fill_path.AddLine(wave_pts_.front().X, bottom_y,
                                      wave_pts_.front().X, wave_pts_.front().Y);
                    for (int bi = 0; bi + 1 < actual_n; ++bi) {
                        const float x0 = wave_pts_[static_cast<size_t>(bi)].X;
                        const float y0 = wave_pts_[static_cast<size_t>(bi)].Y;
                        const float x1 = wave_pts_[static_cast<size_t>(bi + 1)].X;
                        const float y1 = wave_pts_[static_cast<size_t>(bi + 1)].Y;
                        const float mid_x = (x0 + x1) * 0.5f;
                        stroke_path.AddBezier(x0, y0, mid_x, y0, mid_x, y1, x1, y1);
                        fill_path.AddBezier(x0, y0, mid_x, y0, mid_x, y1, x1, y1);
                    }
                    fill_path.AddLine(wave_pts_.back().X, wave_pts_.back().Y,
                                      wave_pts_.back().X, bottom_y);
                    fill_path.CloseFigure();

                    Gdiplus::Color fill_start(
                        clamp_byte(static_cast<int>(k.viz_color_start.a * 0.65f)),
                        k.viz_color_start.r,
                        k.viz_color_start.g,
                        k.viz_color_start.b);
                    Gdiplus::Color fill_end(
                        clamp_byte(static_cast<int>(k.viz_color_end.a * 0.65f)),
                        k.viz_color_end.r,
                        k.viz_color_end.g,
                        k.viz_color_end.b);
                    Gdiplus::LinearGradientBrush fill_grad(
                        Gdiplus::PointF(left_x, bottom_y),
                        Gdiplus::PointF(right_x, bottom_y),
                        fill_start,
                        fill_end);
                    fill_grad.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
                    g.FillPath(&fill_grad, &fill_path);

                    Gdiplus::Color stroke_start(
                        clamp_byte(static_cast<int>(k.viz_color_start.a) + 35),
                        clamp_byte(static_cast<int>(k.viz_color_start.r) + 50),
                        clamp_byte(static_cast<int>(k.viz_color_start.g) + 50),
                        clamp_byte(static_cast<int>(k.viz_color_start.b) + 50));
                    Gdiplus::Color stroke_end(
                        clamp_byte(static_cast<int>(k.viz_color_end.a) + 35),
                        clamp_byte(static_cast<int>(k.viz_color_end.r) + 50),
                        clamp_byte(static_cast<int>(k.viz_color_end.g) + 50),
                        clamp_byte(static_cast<int>(k.viz_color_end.b) + 50));
                    Gdiplus::LinearGradientBrush stroke_grad(
                        Gdiplus::PointF(left_x, bottom_y),
                        Gdiplus::PointF(right_x, bottom_y),
                        stroke_start,
                        stroke_end);
                    stroke_grad.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
                    Gdiplus::Pen wave_pen(&stroke_grad, 2.0f);
                    wave_pen.SetStartCap(Gdiplus::LineCapRound);
                    wave_pen.SetEndCap(Gdiplus::LineCapRound);
                    wave_pen.SetLineJoin(Gdiplus::LineJoinRound);
                    g.DrawPath(&wave_pen, &stroke_path);
                } else if (k.viz_style == "led") {
                    const float seg_h = std::max(2.5f, draw_h / 18.0f);
                    const float seg_gap = std::max(1.0f, seg_h * 0.45f);
                    const float step_y = seg_h + seg_gap;
                    const float max_bar_h = draw_h * max_h_pct;
                    const int max_segs = std::max(1, static_cast<int>(max_bar_h / step_y));

                    for (int bi = 0; bi < actual_n; ++bi) {
                        float t_x = actual_n > 1 ? static_cast<float>(bi) / static_cast<float>(actual_n - 1) : 0.0f;
                        float val = std::clamp(viz_draw_bars_[static_cast<size_t>(bi)], 0.0f, 1.0f);
                        float bx = left_x + static_cast<float>(bi) * (bar_w + gap);
                        int cr = 0, cg = 0, cb = 0, ca = 0;
                        lerp_rgba(t_x, cr, cg, cb, ca);

                        int lit = static_cast<int>(std::round(val * static_cast<float>(max_segs)));
                        for (int s = 0; s < lit; ++s) {
                            float bright = 0.72f + 0.28f * (static_cast<float>(s) / static_cast<float>(std::max(1, max_segs - 1)));
                            float sy = bottom_y - static_cast<float>(s + 1) * step_y + seg_gap;
                            shared_brush.SetColor(Gdiplus::Color(
                                clamp_byte(ca),
                                clamp_byte(static_cast<int>(cr * bright + 25.0f)),
                                clamp_byte(static_cast<int>(cg * bright + 25.0f)),
                                clamp_byte(static_cast<int>(cb * bright + 25.0f))));
                            g.FillRectangle(&shared_brush, bx, sy, bar_w, seg_h);
                        }
                        if (k.viz_show_peaks && static_cast<size_t>(bi) < viz_draw_peaks_.size()) {
                            float pval = std::clamp(viz_draw_peaks_[static_cast<size_t>(bi)], 0.0f, 1.0f);
                            int pk_seg = std::min(max_segs, static_cast<int>(std::round(pval * static_cast<float>(max_segs))));
                            if (pk_seg > lit && pk_seg > 0) {
                                float py = bottom_y - static_cast<float>(pk_seg) * step_y + seg_gap;
                                shared_brush.SetColor(Gdiplus::Color(
                                    clamp_byte(ca + 35),
                                    clamp_byte(cr + 90),
                                    clamp_byte(cg + 90),
                                    clamp_byte(cb + 90)));
                                g.FillRectangle(&shared_brush, bx, py, bar_w, seg_h);
                            }
                        }
                    }
                } else {
                    float cap_h = std::clamp(draw_h * 0.045f, 2.0f, 3.5f);
                    for (int bi = 0; bi < actual_n; ++bi) {
                        float t = actual_n > 1 ? static_cast<float>(bi) / static_cast<float>(actual_n - 1) : 0.0f;
                        float val = std::clamp(viz_draw_bars_[static_cast<size_t>(bi)], 0.0f, 1.0f);
                        float bx = left_x + static_cast<float>(bi) * (bar_w + gap);
                        float bh = draw_h * max_h_pct * val;
                        int cr = 0, cg = 0, cb = 0, ca = 0;
                        lerp_rgba(t, cr, cg, cb, ca);

                        if (bh > 0.5f) {
                            float by = bottom_y - bh;
                            Gdiplus::Color c_top(
                                clamp_byte(ca),
                                clamp_byte(cr + 45),
                                clamp_byte(cg + 45),
                                clamp_byte(cb + 45));
                            Gdiplus::Color c_bot(
                                clamp_byte(std::max(20, static_cast<int>(ca * 0.55f))),
                                clamp_byte(cr - 35),
                                clamp_byte(cg - 35),
                                clamp_byte(cb - 35));
                            Gdiplus::LinearGradientBrush bbrush(
                                Gdiplus::PointF(bx, by),
                                Gdiplus::PointF(bx, by + bh),
                                c_top,
                                c_bot);
                            bbrush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
                            shared_path.Reset();
                            add_rounded_rect(shared_path, bx, by, bar_w, bh, std::min(bar_w * 0.5f, 3.0f));
                            g.FillPath(&bbrush, &shared_path);
                        }
                        if (k.viz_show_peaks && static_cast<size_t>(bi) < viz_draw_peaks_.size() &&
                            viz_draw_peaks_[static_cast<size_t>(bi)] > 0.02f) {
                            float py = bottom_y -
                                       draw_h * max_h_pct * std::clamp(viz_draw_peaks_[static_cast<size_t>(bi)], 0.0f, 1.0f) -
                                       cap_h;
                            py = std::clamp(py, top_y, bottom_y - cap_h);
                            shared_brush.SetColor(Gdiplus::Color(
                                clamp_byte(ca + 35),
                                clamp_byte(cr + 95),
                                clamp_byte(cg + 95),
                                clamp_byte(cb + 95)));
                            shared_path.Reset();
                            add_rounded_rect(shared_path, bx, py, bar_w, cap_h, std::min(bar_w * 0.5f, 1.5f));
                            g.FillPath(&shared_brush, &shared_path);
                        }
                    }
                }
                g.ResetClip();

                if (k.viz_show_name) {
                    shared_brush.SetColor(
                        Gdiplus::Color(k.text_color.a, k.text_color.r, k.text_color.g, k.text_color.b));
                    Gdiplus::Font* title_font = get_font(k.font_size, k.font_bold);
                    Gdiplus::RectF label_rect(static_cast<float>(r.x),
                                              static_cast<float>(r.y + k.text_offset_y + cfg_.display.text_offset_y),
                                              static_cast<float>(r.w),
                                              static_cast<float>(r.h) * 0.4f);
                    g.DrawString(wlabel.c_str(), static_cast<INT>(wlabel.size()), title_font,
                                 label_rect, text_fmt_.get(), &shared_brush);
                }
                if (need_transform) g.Restore(state);
                continue;
            }

            int val = 0;
            bool has_val = true;
            if (k.key_type == "normal") {
                val = k.counter;
            } else if (k.key_type == "kps") {
                val = cur_kps;
            } else if (k.key_type == "max_kps") {
                val = max_kps;
            } else if (k.key_type == "bpm") {
                val = cur_bpm;
            } else if (k.key_type == "total_clicks") {
                val = total_clicks;
            } else if (k.key_type == "active_keys_count") {
                val = active_count;
            } else {
                has_val = false;
            }

            shared_brush.SetColor(
                Gdiplus::Color(k.text_color.a, k.text_color.r, k.text_color.g, k.text_color.b));
            Gdiplus::Font* title_font = get_font(k.font_size, k.font_bold);

            Gdiplus::RectF label_rect(static_cast<float>(r.x),
                                      static_cast<float>(r.y + k.text_offset_y + cfg_.display.text_offset_y),
                                      static_cast<float>(r.w),
                                      static_cast<float>(r.h));
            g.DrawString(wlabel.c_str(), static_cast<INT>(wlabel.size()), title_font,
                         label_rect, text_fmt_.get(), &shared_brush);

            if ((k.show_counter || k.key_type != "normal") && has_val && i < key_states_.size()) {
                auto& st = key_states_[i];
                if (val != st.cached_val || st.cached_fit_size == 0) {
                    st.cached_val = val;
                    st.cached_val_wide = std::to_wstring(val);
                    int fit_size = std::max(4, k.counter_size);
                    if (k.counter_autofit) {
                        Gdiplus::Font* val_font = get_font(fit_size, k.font_bold);
                        const float max_val_w = static_cast<float>(r.w) - 8.0f;
                        if (max_val_w > 0.0f && !st.cached_val_wide.empty()) {
                            Gdiplus::RectF bounds;
                            const Gdiplus::PointF origin(0.0f, 0.0f);
                            while (fit_size > 4) {
                                g.MeasureString(st.cached_val_wide.c_str(),
                                                static_cast<INT>(st.cached_val_wide.size()),
                                                val_font, origin, text_fmt_.get(), &bounds);
                                if (bounds.Width <= max_val_w) break;
                                --fit_size;
                                val_font = get_font(fit_size, k.font_bold);
                            }
                        }
                    }
                    st.cached_fit_size = fit_size;
                }
                Gdiplus::Font* val_font = get_font(st.cached_fit_size, k.font_bold);
                const int eff_counter_y = k.counter_offset_y + (cfg_.display.counter_offset_y - 20);
                Gdiplus::RectF val_rect(static_cast<float>(r.x + k.counter_offset_x),
                                        static_cast<float>(r.y + eff_counter_y),
                                        static_cast<float>(r.w),
                                        static_cast<float>(r.h));
                g.DrawString(st.cached_val_wide.c_str(), static_cast<INT>(st.cached_val_wide.size()),
                             val_font, val_rect, text_fmt_.get(), &shared_brush);
            }

            if (need_transform) g.Restore(state);
            }
        }
    }

    POINT pt_src{0, 0};
    SIZE sz{w, h};
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;

    UpdateLayeredWindow(hwnd_, nullptr, nullptr, &sz, mem_dc_, &pt_src, 0, &bf, ULW_ALPHA);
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
    if (wm_taskbar_created_ != 0 && msg == wm_taskbar_created_) {
        if (tray_cb_) tray_cb_(kCmdTaskbarCreated);
        return 0;
    }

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

        case WM_CAPTURECHANGED:
            if (dragging_) {
                dragging_ = false;
                if (cfg_.display.x != win_start_pos_.x || cfg_.display.y != win_start_pos_.y) {
                    save_app_config_state(base_dir_, cfg_);
                }
            }
            return 0;

        case WM_TRAYICON:
            if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                if (tray_cb_) tray_cb_(0);
            } else if (lParam == WM_LBUTTONDBLCLK) {
                if (tray_cb_) tray_cb_(kCmdOpenEditor);
            }
            return 0;

        case WM_COMMAND:
            if (tray_cb_) tray_cb_(LOWORD(wParam));
            return 0;

        case WM_DESTROY:
            set_timer_mode(TimerMode::Stopped);
            PostQuitMessage(0);
            return 0;

        case WM_NCDESTROY:
            SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
            hwnd_ = nullptr;
            timer_mode_ = TimerMode::Stopped;
            return 0;

        default:
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
    }
}

}  // namespace mercy
