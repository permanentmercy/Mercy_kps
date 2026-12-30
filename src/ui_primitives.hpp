#pragma once

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

namespace mercy::ui {

inline constexpr const wchar_t* kUiFontName = L"Segoe UI";

struct GdipScope {
    ULONG_PTR token = 0;
    GdipScope();
    ~GdipScope();
    GdipScope(const GdipScope&) = delete;
    GdipScope& operator=(const GdipScope&) = delete;
};

struct FontCache {
    std::unique_ptr<Gdiplus::FontFamily> family;
    std::unordered_map<int, std::unique_ptr<Gdiplus::Font>> fonts;
    std::unordered_map<uint64_t, std::unique_ptr<Gdiplus::StringFormat>> formats;

    explicit FontCache(const wchar_t* family_name = kUiFontName);
    Gdiplus::Font* get(float size_px, bool bold);
    Gdiplus::StringFormat* get_format(
        Gdiplus::StringAlignment h_align,
        Gdiplus::StringAlignment v_align,
        Gdiplus::StringTrimming trimming = Gdiplus::StringTrimmingEllipsisCharacter,
        INT flags = Gdiplus::StringFormatFlagsNoWrap);
};

bool pt_in_rect(int x, int y, const RECT& r);
bool rects_intersect(const RECT& a, const RECT& b);
Gdiplus::RectF to_rectf(const RECT& r);
void add_round_rect(Gdiplus::GraphicsPath& path, Gdiplus::RectF r, Gdiplus::REAL radius);
void fill_round_rect(Gdiplus::Graphics& g, const RECT& rc, float radius, Gdiplus::Color fill);
void stroke_round_rect(Gdiplus::Graphics& g,
                       const RECT& rc,
                       float radius,
                       Gdiplus::Color stroke,
                       float width = 1.0f);

void draw_text(Gdiplus::Graphics& g,
               FontCache* font_cache,
               std::wstring_view text,
               const RECT& rc,
               float size_px,
               bool bold,
               Gdiplus::Color color,
               Gdiplus::StringAlignment h_align = Gdiplus::StringAlignmentNear,
               Gdiplus::StringAlignment v_align = Gdiplus::StringAlignmentCenter);

void draw_text(Gdiplus::Graphics& g,
               std::wstring_view text,
               const RECT& rc,
               float size_px,
               bool bold,
               Gdiplus::Color color,
               Gdiplus::StringAlignment h_align = Gdiplus::StringAlignmentNear,
               Gdiplus::StringAlignment v_align = Gdiplus::StringAlignmentCenter);

void draw_close_button(Gdiplus::Graphics& g, const RECT& rc, bool hovered, bool pressed);
void draw_checkbox(Gdiplus::Graphics& g, const RECT& box, bool checked, bool hovered);
void draw_primary_button(Gdiplus::Graphics& g,
                         FontCache* font_cache,
                         const RECT& rc,
                         std::wstring_view label,
                         float radius,
                         bool hovered,
                         bool pressed,
                         float font_size = 12.5f,
                         bool disabled = false);
void draw_secondary_button(Gdiplus::Graphics& g,
                           FontCache* font_cache,
                           const RECT& rc,
                           std::wstring_view label,
                           float radius,
                           bool hovered,
                           bool pressed,
                           bool disabled = false,
                           float font_size = 12.5f);
void draw_danger_button(Gdiplus::Graphics& g,
                        FontCache* font_cache,
                        const RECT& rc,
                        std::wstring_view label,
                        float radius,
                        bool hovered,
                        bool pressed,
                        bool disabled = false,
                        float font_size = 12.5f);
void draw_segmented_button(Gdiplus::Graphics& g,
                           FontCache* font_cache,
                           const RECT& rc,
                           std::wstring_view label,
                           bool checked,
                           bool hovered,
                           bool pressed,
                           float font_size = 12.0f);
void draw_tile_button(Gdiplus::Graphics& g,
                      FontCache* font_cache,
                      const RECT& rc,
                      std::wstring_view label,
                      float radius,
                      bool hovered,
                      bool pressed,
                      float font_size = 12.0f);
POINT center_on_parent(HWND parent, int w, int h);

template <typename T>
inline T* get_window_user_data(HWND hwnd) {
    return reinterpret_cast<T*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
}

template <typename T>
inline void set_window_user_data(HWND hwnd, T* ptr) {
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ptr));
}

// Shared base class for frameless dark Monochrome OLED modal dialogs.
// Centralizes Win32 class registration, DWM rounded corners, modal loop,
// mouse hover/press tracking, header dragging, and close handling.
class FramelessDialogBase {
public:
    virtual ~FramelessDialogBase();

    bool done = false;
    int hover_id = -1;
    int pressed_id = -1;
    bool close_pressed = false;
    bool tracking_mouse = false;

    bool show_modal(HWND parent, const wchar_t* cls_name, int w, int h, bool dbl_clicks = false);
    bool show_modal(HWND parent,
                    const wchar_t* cls_name,
                    int x,
                    int y,
                    int w,
                    int h,
                    bool dbl_clicks = false);

protected:
    HDC ensure_backbuffer(HDC hdc, int w, int h);
    void release_backbuffer();

    std::unique_ptr<FontCache> font_cache_;
    HDC back_dc_ = nullptr;
    HBITMAP back_bmp_ = nullptr;
    HGDIOBJ back_old_bmp_ = nullptr;
    int back_w_ = 0;
    int back_h_ = 0;

    virtual int header_drag_height() const = 0;
    virtual void paint(HWND hwnd) = 0;
    virtual int hit_test(int x, int y) const = 0;
    virtual void on_click(HWND hwnd, int id) = 0;

    virtual void on_created(HWND) {}
    virtual bool handle_message(HWND, UINT, WPARAM, LPARAM, LRESULT&) { return false; }
    virtual void on_destroy(HWND) {}
    virtual bool on_press(HWND, int) { return false; }
    virtual void on_double_click(HWND, int) {}
    virtual void on_mouse_wheel(HWND, int) {}
    virtual bool on_key_down(HWND, UINT msg, WPARAM wParam, LPARAM) {
        if (msg == WM_KEYDOWN && wParam == VK_ESCAPE) {
            on_close_requested();
            return true;
        }
        return false;
    }
    virtual void on_close_requested() { done = true; }

private:
    static void ensure_class(const wchar_t* cls_name, bool dbl_clicks);
    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
};

}  // namespace mercy::ui
