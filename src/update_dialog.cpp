#include "update_dialog.hpp"

#include "i18n.hpp"
#include "logger.hpp"
#include "theme.hpp"
#include "ui_primitives.hpp"

#include <windows.h>
#include <shellapi.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace mercy {
namespace {

using namespace mercy::theme;
using namespace mercy::ui;

constexpr UINT WM_APP_UPDATE_PROGRESS = WM_APP + 101;
constexpr UINT WM_APP_UPDATE_DONE = WM_APP + 102;

std::wstring format_version_tag(const std::string& ver) {
    if (ver.empty()) return L"v0.0.0";
    if (ver.front() == 'v' || ver.front() == 'V') {
        return I18n::utf8_to_wide(ver);
    }
    return L"v" + I18n::utf8_to_wide(ver);
}

std::wstring normalize_notes(const std::string& raw, const std::string& fallback_tag) {
    std::string cleaned;
    cleaned.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\r') {
            if (i + 1 < raw.size() && raw[i + 1] == '\n') continue;
            cleaned.push_back('\n');
        } else {
            cleaned.push_back(raw[i]);
        }
    }
    if (cleaned.empty()) {
        return I18n::utf8_to_wide(fallback_tag);
    }
    return I18n::utf8_to_wide(cleaned);
}

void draw_primary_btn(Gdiplus::Graphics& g, FontCache* fc, const RECT& rc,
                      std::wstring_view label, bool hovered, bool pressed, bool disabled) {
    if (disabled) {
        fill_round_rect(g, rc, 6.0f, gdip(kBgElevated));
        stroke_round_rect(g, rc, 6.0f, gdip(kBorderSubtle));
        draw_text(g, fc, label, rc, 12.5f, true, gdip(kTextSubtle), Gdiplus::StringAlignmentCenter);
        return;
    }
    const COLORREF bg = pressed ? kAccentPressed : (hovered ? kAccentHover : kAccent);
    fill_round_rect(g, rc, 6.0f, gdip(bg));
    draw_text(g, fc, label, rc, 12.5f, true, gdip(kAccentFg), Gdiplus::StringAlignmentCenter);
}

void draw_secondary_btn(Gdiplus::Graphics& g, FontCache* fc, const RECT& rc,
                        std::wstring_view label, bool hovered, bool pressed, bool disabled) {
    if (disabled) {
        fill_round_rect(g, rc, 6.0f, gdip(kBgElevated));
        stroke_round_rect(g, rc, 6.0f, gdip(kBorderSubtle));
        draw_text(g, fc, label, rc, 12.0f, false, gdip(kTextSubtle), Gdiplus::StringAlignmentCenter);
        return;
    }
    const COLORREF bg = pressed ? kBgPressed : (hovered ? kBgHover : kBgControl);
    const COLORREF bd = pressed ? kBorderStrong : (hovered ? kBorderHover : kBorderDefault);
    fill_round_rect(g, rc, 6.0f, gdip(bg));
    stroke_round_rect(g, rc, 6.0f, gdip(bd));
    draw_text(g, fc, label, rc, 12.0f, false, gdip(kTextPrimary), Gdiplus::StringAlignmentCenter);
}

struct UpdateDialogState final : public FramelessDialogBase {
    static constexpr int kW = 500;
    static constexpr int kH = 420;
    static constexpr int kHeaderDragH = 48;
    static constexpr int kMarginX = 20;

    static constexpr int kIdClose = 0;
    static constexpr int kIdSkip = 1;
    static constexpr int kIdOpenPage = 2;
    static constexpr int kIdLater = 3;
    static constexpr int kIdUpdateNow = 4;

    std::wstring version_transition;
    std::wstring notes_text;
    ReleaseInfo release_info;
    std::filesystem::path app_dir;

    UpdateDialogOutcome outcome = UpdateDialogOutcome::Later;
    bool downloading = false;
    int progress_pct = 0;
    std::wstring status_text;
    std::wstring error_text;

    int scroll_y = 0;
    int max_scroll_y = 0;

    RECT rc_close{};
    RECT rc_notes_card{};
    RECT rc_progress_track{};
    RECT rc_btn_skip{};
    RECT rc_btn_page{};
    RECT rc_btn_later{};
    RECT rc_btn_update{};

    WNDPROC orig_wnd_proc = nullptr;
    std::atomic<bool> cancel_flag{false};
    std::mutex state_mutex;
    std::wstring shared_status;
    std::wstring shared_error;
    std::thread worker;

    UpdateDialogState(const std::string& current_ver,
                      const ReleaseInfo& info,
                      const std::filesystem::path& dir)
        : version_transition(format_version_tag(current_ver) + L"  \u2192  " +
                             format_version_tag(info.version)),
          notes_text(normalize_notes(info.notes, info.tag)),
          release_info(info),
          app_dir(dir) {
        layout_rects();
    }

    ~UpdateDialogState() override {
        join_worker();
    }

    void join_worker() {
        cancel_flag.store(true);
        if (worker.joinable()) {
            worker.join();
        }
    }

    void layout_rects() {
        rc_close = RECT{kW - 38, 12, kW - 12, 38};
        rc_notes_card = RECT{kMarginX, 88, kW - kMarginX, 314};
        rc_progress_track = RECT{kMarginX, 344, kW - kMarginX, 350};

        const int btn_y = 368;
        const int btn_h = 34;
        rc_btn_skip = RECT{kMarginX, btn_y, kMarginX + 94, btn_y + btn_h};
        rc_btn_page = RECT{rc_btn_skip.right + 8, btn_y, rc_btn_skip.right + 102, btn_y + btn_h};

        const int update_w = 112;
        const int later_w = 88;
        rc_btn_update = RECT{kW - kMarginX - update_w, btn_y, kW - kMarginX, btn_y + btn_h};
        rc_btn_later = RECT{rc_btn_update.left - 8 - later_w, btn_y, rc_btn_update.left - 8, btn_y + btn_h};
    }

    void ensure_subclassed(HWND hwnd) {
        if (orig_wnd_proc || !hwnd) return;
        orig_wnd_proc = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&subclass_wnd_proc)));
    }

    static LRESULT CALLBACK subclass_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        auto* base = reinterpret_cast<FramelessDialogBase*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        auto* self = static_cast<UpdateDialogState*>(base);
        if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

        WNDPROC orig = self->orig_wnd_proc;
        if (msg == WM_APP_UPDATE_PROGRESS) {
            self->progress_pct = std::clamp(static_cast<int>(wParam), 0, 100);
            {
                std::lock_guard<std::mutex> lock(self->state_mutex);
                self->status_text = self->shared_status;
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (msg == WM_APP_UPDATE_DONE) {
            const bool ok = (wParam != 0);
            self->downloading = false;
            if (ok) {
                self->progress_pct = 100;
                self->outcome = UpdateDialogOutcome::Updated;
                self->done = true;
            } else {
                std::lock_guard<std::mutex> lock(self->state_mutex);
                self->error_text = self->shared_error;
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (msg == WM_DESTROY) {
            self->cancel_flag.store(true);
            if (orig) {
                SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(orig));
                self->orig_wnd_proc = nullptr;
            }
        }
        return orig ? CallWindowProcW(orig, hwnd, msg, wParam, lParam)
                    : DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    void start_update(HWND hwnd) {
        if (downloading) return;
        join_worker();

        ensure_subclassed(hwnd);
        cancel_flag.store(false);
        downloading = true;
        progress_pct = 2;
        status_text = I18n::w("update_downloading");
        error_text.clear();
        InvalidateRect(hwnd, nullptr, FALSE);

        worker = std::thread([this, hwnd]() {
            std::string err;
            const bool ok = download_and_apply_update(
                release_info,
                app_dir,
                cancel_flag,
                [this, hwnd](int pct, const std::wstring& status) {
                    {
                        std::lock_guard<std::mutex> lock(state_mutex);
                        shared_status = status;
                    }
                    if (IsWindow(hwnd)) {
                        PostMessageW(hwnd, WM_APP_UPDATE_PROGRESS, static_cast<WPARAM>(pct), 0);
                    }
                },
                err);

            if (!ok) {
                std::wstring msg = I18n::w("update_failed");
                if (!err.empty()) {
                    msg += L": ";
                    msg += I18n::utf8_to_wide(err);
                }
                std::lock_guard<std::mutex> lock(state_mutex);
                shared_error = std::move(msg);
            }
            if (IsWindow(hwnd)) {
                PostMessageW(hwnd, WM_APP_UPDATE_DONE, ok ? 1 : 0, 0);
            }
        });
    }

    int header_drag_height() const override { return kHeaderDragH; }

    void on_close_requested() override {
        cancel_flag.store(true);
        outcome = UpdateDialogOutcome::Later;
        done = true;
    }

    void on_mouse_wheel(HWND hwnd, int delta) override {
        if (max_scroll_y <= 0) return;
        const int step = 36;
        scroll_y = std::clamp(scroll_y - (delta / WHEEL_DELTA) * step, 0, max_scroll_y);
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    int hit_test(int x, int y) const override {
        if (pt_in_rect(x, y, rc_close)) return kIdClose;
        if (!downloading && pt_in_rect(x, y, rc_btn_skip)) return kIdSkip;
        if (pt_in_rect(x, y, rc_btn_page)) return kIdOpenPage;
        if (pt_in_rect(x, y, rc_btn_later)) return kIdLater;
        if (!downloading && pt_in_rect(x, y, rc_btn_update)) return kIdUpdateNow;
        return -1;
    }

    void on_click(HWND hwnd, int id) override {
        if (id == kIdClose || id == kIdLater) {
            on_close_requested();
            return;
        }
        if (id == kIdSkip && !downloading) {
            outcome = UpdateDialogOutcome::SkipVersion;
            done = true;
            return;
        }
        if (id == kIdOpenPage) {
            if (release_info.html_url.rfind("https://", 0) == 0) {
                const std::wstring url_w = I18n::utf8_to_wide(release_info.html_url);
                ShellExecuteW(hwnd, L"open", url_w.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            } else {
                log_warn("update_dialog", "Ignored non-HTTPS release page URL");
            }
            return;
        }
        if (id == kIdUpdateNow && !downloading) {
            start_update(hwnd);
        }
    }

    void paint(HWND hwnd) override {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        if (!hdc) return;

        HDC mem_dc = ensure_backbuffer(hdc, kW, kH);
        if (!mem_dc) {
            EndPaint(hwnd, &ps);
            return;
        }

        Gdiplus::Graphics g(mem_dc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        // Background + outer subtle border
        g.Clear(gdip(kBgSurface));
        stroke_round_rect(g, RECT{0, 0, kW, kH}, 8.0f, gdip(kBorderCard), 1.0f);

        // Header title & close button
        draw_text(g, font_cache_.get(), I18n::w("update_available_title"),
                  RECT{kMarginX, 12, kW - 50, 42}, 15.0f, true, gdip(kTextPrimary));
        draw_close_button(g, rc_close, hover_id == kIdClose, close_pressed);

        // Version transition pill row
        const RECT ver_badge{kMarginX, 50, kW - kMarginX, 76};
        fill_round_rect(g, ver_badge, 6.0f, gdip(kBgElevated));
        stroke_round_rect(g, ver_badge, 6.0f, gdip(kBorderDefault));
        draw_text(g, font_cache_.get(), version_transition,
                  RECT{ver_badge.left + 12, ver_badge.top, ver_badge.right - 12, ver_badge.bottom},
                  12.5f, true, gdip(kTextSecondary));

        // Release notes card (#09090B)
        fill_round_rect(g, rc_notes_card, 8.0f, gdip(kBgBase));
        stroke_round_rect(g, rc_notes_card, 8.0f, gdip(kBorderCard));

        const int pad_x = 14;
        const int pad_y = 12;
        const int text_w = (rc_notes_card.right - rc_notes_card.left) - pad_x * 2 - 8;
        const int view_h = (rc_notes_card.bottom - rc_notes_card.top) - pad_y * 2;

        Gdiplus::Font* notes_font = font_cache_->get(12.5f, false);
        Gdiplus::StringFormat* notes_fmt = font_cache_->get_format(
            Gdiplus::StringAlignmentNear,
            Gdiplus::StringAlignmentNear,
            Gdiplus::StringTrimmingNone,
            0);

        Gdiplus::RectF measure_box(0.0f, 0.0f, static_cast<Gdiplus::REAL>(text_w), 10000.0f);
        Gdiplus::RectF bounds;
        g.MeasureString(notes_text.c_str(), static_cast<INT>(notes_text.size()),
                        notes_font, measure_box, notes_fmt, &bounds);
        const int content_h = static_cast<int>(std::ceil(bounds.Height));
        max_scroll_y = std::max(0, content_h - view_h);
        scroll_y = std::clamp(scroll_y, 0, max_scroll_y);

        {
            const Gdiplus::GraphicsState saved = g.Save();
            g.SetClip(Gdiplus::RectF(
                static_cast<Gdiplus::REAL>(rc_notes_card.left + pad_x),
                static_cast<Gdiplus::REAL>(rc_notes_card.top + pad_y),
                static_cast<Gdiplus::REAL>(text_w),
                static_cast<Gdiplus::REAL>(view_h)));
            Gdiplus::SolidBrush notes_brush(gdip(kTextSoft));
            Gdiplus::RectF draw_rect(
                static_cast<Gdiplus::REAL>(rc_notes_card.left + pad_x),
                static_cast<Gdiplus::REAL>(rc_notes_card.top + pad_y - scroll_y),
                static_cast<Gdiplus::REAL>(text_w),
                static_cast<Gdiplus::REAL>(std::max(content_h + 16, view_h)));
            g.DrawString(notes_text.c_str(), static_cast<INT>(notes_text.size()),
                         notes_font, draw_rect, notes_fmt, &notes_brush);
            g.Restore(saved);
        }

        // Subtle vertical scrollbar thumb if notes overflow
        if (max_scroll_y > 0) {
            const int track_top = rc_notes_card.top + 8;
            const int track_h = (rc_notes_card.bottom - rc_notes_card.top) - 16;
            const int thumb_h = std::max(24, (track_h * view_h) / std::max(1, content_h));
            const int thumb_y = track_top + ((track_h - thumb_h) * scroll_y) / max_scroll_y;
            const RECT thumb_rc{rc_notes_card.right - 8, thumb_y, rc_notes_card.right - 4, thumb_y + thumb_h};
            fill_round_rect(g, thumb_rc, 2.0f, gdip(kBorderStrong));
        }

        // Progress / Status / Error area
        if (downloading) {
            const std::wstring pct_str = std::to_wstring(progress_pct) + L"%";
            draw_text(g, font_cache_.get(), status_text,
                      RECT{kMarginX, 322, kW - kMarginX - 48, 340}, 12.0f, false, gdip(kTextMuted));
            draw_text(g, font_cache_.get(), pct_str,
                      RECT{kW - kMarginX - 48, 322, kW - kMarginX, 340}, 12.0f, true,
                      gdip(kTextSecondary), Gdiplus::StringAlignmentFar);

            fill_round_rect(g, rc_progress_track, 3.0f, gdip(kBgControl));
            stroke_round_rect(g, rc_progress_track, 3.0f, gdip(kBorderDefault));
            const int track_w = rc_progress_track.right - rc_progress_track.left;
            const int fill_w = std::clamp((track_w * progress_pct) / 100, 0, track_w);
            if (fill_w > 0) {
                const RECT fill_rc{rc_progress_track.left, rc_progress_track.top,
                                   rc_progress_track.left + fill_w, rc_progress_track.bottom};
                fill_round_rect(g, fill_rc, 3.0f, gdip(kAccent));
            }
        } else if (!error_text.empty()) {
            draw_text(g, font_cache_.get(), error_text,
                      RECT{kMarginX, 324, kW - kMarginX, 354}, 12.0f, false, gdip(kDangerFg));
        }

        // Footer buttons
        draw_secondary_btn(g, font_cache_.get(), rc_btn_skip, I18n::w("update_skip"),
                           hover_id == kIdSkip, pressed_id == kIdSkip, downloading);
        draw_secondary_btn(g, font_cache_.get(), rc_btn_page, I18n::w("update_open_page"),
                           hover_id == kIdOpenPage, pressed_id == kIdOpenPage, false);

        const std::wstring& later_label = downloading ? I18n::w("cancel") : I18n::w("update_later");
        draw_secondary_btn(g, font_cache_.get(), rc_btn_later, later_label,
                           hover_id == kIdLater, pressed_id == kIdLater, false);

        draw_primary_btn(g, font_cache_.get(), rc_btn_update, I18n::w("update_now"),
                         hover_id == kIdUpdateNow, pressed_id == kIdUpdateNow, downloading);

        BitBlt(hdc, 0, 0, kW, kH, mem_dc, 0, 0, SRCCOPY);
        EndPaint(hwnd, &ps);
    }
};

}  // namespace

UpdateDialogOutcome show_update_dialog(HWND parent,
                                       const std::string& current_version,
                                       const ReleaseInfo& info,
                                       const std::filesystem::path& app_dir) {
    UpdateDialogState state(current_version, info, app_dir);
    state.show_modal(parent, L"MercyKPS_UpdateDialog", UpdateDialogState::kW, UpdateDialogState::kH);
    state.join_worker();
    return state.outcome;
}

}  // namespace mercy
