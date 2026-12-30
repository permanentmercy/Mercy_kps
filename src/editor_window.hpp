#pragma once

#include "app_config.hpp"
#include "input_hook.hpp"
#include "overlay_window.hpp"

#include <windows.h>

#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace mercy {

namespace ui {
struct FontCache;
}
using EditorFontCache = ui::FontCache;

class EditorWindow {
public:
    EditorWindow(const std::filesystem::path& base_dir,
                 AppConfig& cfg,
                 OverlayWindow& overlay,
                 InputHook& hook);
    ~EditorWindow();

    bool create(HINSTANCE hInstance);
    void show_and_focus();
    void destroy();
    void set_force_close(bool force);
    HWND hwnd() const { return hwnd_; }

private:
    enum class SliderId {
        None,
        RainSpeed,
        GridSize,
        KeySpacing,
        KeyWidth,
        KeyHeight,
        BorderWidth,
        CornerRadius,
        FontSize,
    };

    struct ControlHit {
        int id = 0;
        RECT rc{};
        RECT draw_rc{};
    };

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handle_message(UINT msg, WPARAM wParam, LPARAM lParam);

    // Layout & rendering
    struct CheckerBrushCache;

    void recompute_layout();
    void capture_window_geometry();
    void sync_edit_controls();
    void ensure_backbuffer(HDC hdc, int w, int h);
    void release_backbuffer();
    void invalidate_ctrl_panel(int ctrl_id);
    void update_profile_label();
    void paint();
    void paint_titlebar(void* g_ptr);
    void paint_sidebar(void* g_ptr);
    void paint_canvas(void* g_ptr);
    void paint_inspector(void* g_ptr);

    // Interaction helpers
    int hit_test_control(int x, int y) const;
    int hit_test_canvas_key(int x, int y) const;
    RECT key_canvas_rect(const KeyItem& key) const;
    enum class ColorField {
        Bg,
        Pressed,
        Rain,
        Border,
        Text,
    };

    void handle_control_click(int id);
    void update_slider_from_x(SliderId slider, int x);
    bool open_color_picker(ColorField field);

    // Key editing & undo/redo
    void push_undo();
    void undo();
    void redo();
    void copy_selected();
    void paste_clipboard();
    void delete_selected();
    void nudge_selected(int dx, int dy);
    void add_key_via_dialog();
    void apply_format_painter_to(size_t target_idx);
    std::string generate_key_id() const;
    void save_and_sync_overlay();
    void schedule_debounced_save();
    void flush_debounced_save();
    void sync_listener_hook();
    KeyItem* primary_selected_key();
    const KeyItem* primary_selected_key() const;
    bool is_inspector_visible() const { return inspector_open_ && !selected_indices_.empty(); }

    std::filesystem::path base_dir_;
    AppConfig& cfg_;
    OverlayWindow& overlay_;
    InputHook& hook_;

    HWND hwnd_ = nullptr;
    HWND edit_label_ = nullptr;
    HWND edit_keycode_ = nullptr;
    HFONT edit_font_ = nullptr;
    HBRUSH edit_bg_brush_ = nullptr;
    ULONG_PTR gdip_token_ = 0;
    std::unique_ptr<EditorFontCache> font_cache_;
    std::unique_ptr<CheckerBrushCache> checker_cache_;
    std::string cached_profile_path_;
    std::wstring cached_profile_label_;

    HDC back_dc_ = nullptr;
    HBITMAP back_bmp_ = nullptr;
    HGDIOBJ back_old_bmp_ = nullptr;
    int back_w_ = 0;
    int back_h_ = 0;

    bool force_close_ = false;
    bool first_show_ = true;
    bool syncing_edits_ = false;
    bool edit_undo_pushed_ = false;
    bool save_debounce_pending_ = false;
    bool tracking_mouse_ = false;

    int client_w_ = 1040;
    int client_h_ = 660;
    RECT rc_titlebar_{};
    RECT rc_sidebar_{};
    RECT rc_canvas_{};
    RECT rc_inspector_{};

    int sidebar_scroll_ = 0;
    int sidebar_content_h_ = 0;
    int inspector_scroll_ = 0;
    int inspector_content_h_ = 0;

    std::vector<ControlHit> controls_;
    int hover_ctrl_ = 0;
    int pressed_ctrl_ = 0;
    SliderId active_slider_ = SliderId::None;
    RECT active_slider_track_{};

    // Canvas state
    std::set<size_t> selected_indices_;
    bool inspector_open_ = false;
    int hover_key_idx_ = -1;

    bool dragging_keys_ = false;
    bool drag_moved_ = false;
    POINT drag_start_pt_{};
    int last_drag_gdx_ = 0;
    int last_drag_gdy_ = 0;
    std::vector<std::pair<size_t, POINT>> drag_orig_positions_;

    bool marquee_active_ = false;
    POINT marquee_start_{};
    POINT marquee_curr_{};
    std::set<size_t> marquee_base_selection_;

    bool format_painter_active_ = false;
    KeyItem format_painter_src_{};

    std::vector<std::vector<KeyItem>> undo_stack_;
    std::vector<std::vector<KeyItem>> redo_stack_;
    std::vector<KeyItem> clipboard_;
};

}  // namespace mercy
