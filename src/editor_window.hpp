#pragma once

#include "app_config.hpp"
#include "input_hook.hpp"
#include "overlay_window.hpp"

#include <windows.h>

#include <deque>
#include <filesystem>
#include <functional>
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
    void refresh_overlay_toggle();
    void set_check_updates_callback(std::function<void()> cb);
    HWND hwnd() const { return hwnd_; }

private:
    enum class SliderId {
        None,
        RainSpeed,
        GridSize,
        EditorKeySize,
        KeySpacing,
        KeyWidth,
        KeyHeight,
        BorderWidth,
        CornerRadius,
        PressScale,
        FontSize,
        TextOffsetY,
        CounterSize,
        CounterOffsetX,
        CounterOffsetY,
        RainThickness,
        RainOffsetY,
        KeyLayer,
        RainLayer,
        VizBarCount,
        VizMaxHeight,
        VizBarGap,
        VizSmoothing,
    };

    enum class ColorField {
        Bg,
        Pressed,
        Rain,
        Border,
        Text,
        VizStart,
        VizEnd,
    };

    struct ControlHit {
        int id = 0;
        RECT rc{};
        RECT draw_rc{};
    };

    struct InspectorCard {
        RECT rc{};
        const char* title_key = nullptr;
    };

    struct SelectionFlags {
        bool has_normal = false;
        bool has_viz = false;
        bool has_special_non_viz = false;
        bool single_sel = false;
    };

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handle_message(UINT msg, WPARAM wParam, LPARAM lParam);

    // Layout & rendering
    struct CheckerBrushCache;
    struct GridBrushCache;

    void recompute_layout();
    void capture_window_geometry();
    void sync_edit_controls();
    void update_child_edit(HWND ctrl,
                           const RECT& target_rc,
                           bool visible,
                           bool enabled,
                           RECT& last_rc,
                           bool& last_vis,
                           bool* last_enabled);
    void ensure_backbuffer(HDC hdc, int w, int h);
    void shrink_backbuffer_if_needed(int w, int h);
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
    double canvas_scale() const;
    RECT key_canvas_rect(const KeyItem& key) const;
    RECT inspector_header_rect() const;
    SelectionFlags compute_selection_flags() const;

    void handle_control_click(int id);
    void update_slider_from_x(SliderId slider, int x);
    bool open_color_picker(ColorField field);
    void apply_bound_key(const std::string& code, const std::string& label);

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
    void apply_format_painter_to_batch(const std::vector<size_t>& targets);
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
    std::function<void()> on_check_updates_;

    HWND hwnd_ = nullptr;
    HWND edit_label_ = nullptr;
    HWND edit_keycode_ = nullptr;
    HFONT edit_font_ = nullptr;
    HBRUSH edit_bg_brush_ = nullptr;
    ULONG_PTR gdip_token_ = 0;
    std::unique_ptr<EditorFontCache> font_cache_;
    std::unique_ptr<CheckerBrushCache> checker_cache_;
    std::unique_ptr<GridBrushCache> grid_cache_;
    std::string cached_profile_path_;
    std::wstring cached_profile_label_;
    int cached_profile_pill_w_ = 124;

    HDC back_dc_ = nullptr;
    HBITMAP back_bmp_ = nullptr;
    HGDIOBJ back_old_bmp_ = nullptr;
    int back_cap_w_ = 0;
    int back_cap_h_ = 0;

    RECT last_edit_label_rc_{};
    bool last_edit_label_vis_ = false;
    RECT last_edit_code_rc_{};
    bool last_edit_code_vis_ = false;
    bool last_edit_code_enabled_ = false;

    bool force_close_ = false;
    bool first_show_ = true;
    bool in_sizemove_ = false;
    bool syncing_edits_ = false;
    bool edit_undo_pushed_ = false;
    bool save_debounce_pending_ = false;
    bool tracking_mouse_ = false;

    int client_w_ = 1040;
    int client_h_ = 660;
    int sidebar_w_ = 260;
    RECT rc_titlebar_{};
    RECT rc_sidebar_{};
    RECT rc_splitter_{};
    RECT rc_canvas_{};
    RECT rc_inspector_{};

    bool dragging_splitter_ = false;
    int splitter_drag_start_x_ = 0;
    int splitter_start_w_ = 260;

    int sidebar_scroll_ = 0;
    int sidebar_content_h_ = 0;
    int inspector_scroll_ = 0;
    int inspector_content_h_ = 0;

    bool inspector_has_custom_pos_ = false;
    POINT inspector_pos_{0, 0};
    bool dragging_inspector_ = false;
    POINT inspector_drag_offset_{0, 0};
    bool binding_key_ = false;

    std::vector<ControlHit> controls_;
    std::vector<InspectorCard> insp_cards_;
    RECT insp_lbl_box_{};
    RECT insp_code_box_{};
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
    bool marquee_format_paint_ = false;
    POINT marquee_start_{};
    POINT marquee_curr_{};
    std::set<size_t> marquee_base_selection_;

    bool format_painter_active_ = false;
    KeyItem format_painter_src_{};

    std::deque<std::vector<KeyItem>> undo_stack_;
    std::deque<std::vector<KeyItem>> redo_stack_;
    std::vector<KeyItem> clipboard_;
};

}  // namespace mercy
