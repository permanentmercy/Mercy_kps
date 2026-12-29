import copy
from PyQt6.QtWidgets import (
    QWidget, QVBoxLayout, QFrame, QSplitter, QDialog, QApplication, QLineEdit, QTextEdit
)
from PyQt6.QtCore import Qt, QEvent, QTimer
from PyQt6.QtGui import QGuiApplication, QCursor
from widgets.title_bar import TitleBar
from widgets.grid_canvas import GridCanvas
from widgets.sidebar_panel import SidebarPanel
from widgets.property_panel import DraggablePropertyPanel
from widgets.profile_dialog import ProfileSelectionDialog
from widgets.add_key_dialog import AddKeyDialog
from widgets.toast import Toast
from core.config_manager import ConfigManager
from core.coordinate_utils import get_canvas_cell_size
from core.key_listener import MOUSE_DISPLAY_NAMES
from core.window_utils import (
    clamp_to_screens,
    enable_win32_taskbar_minimize,
    enable_win32_dwm_rounded_corners,
    hit_resize_edges,
    cursor_for_resize_edges,
)
from core.undo_manager import UndoManager
from core.events import events
from core.i18n import Trans


class ControlWindow(QWidget):
    def __init__(self, display_win, listener, parent=None):
        super().__init__(parent)
        self.display_win = display_win
        self.listener = listener
        self._config = ConfigManager.load()
        self._undo = UndoManager(max_history=50)
        self._clipboard_keys_data: list[dict] = []
        self._force_close = False

        self.setObjectName("ControlWindow")
        self.setWindowFlags(Qt.WindowType.FramelessWindowHint)

        enable_win32_taskbar_minimize(self)
        enable_win32_dwm_rounded_corners(self)

        cw_cfg = self._config.get("control_window", {})
        w = max(720, cw_cfg.get("width", 1040))
        h = max(480, cw_cfg.get("height", 660))
        x, y = clamp_to_screens(cw_cfg.get("x", 100), cw_cfg.get("y", 100), w, h)
        self.setGeometry(x, y, w, h)
        self.setMinimumSize(720, 480)

        self.setFocusPolicy(Qt.FocusPolicy.StrongFocus)
        self.setMouseTracking(True)
        self._is_resizing = False
        self._resize_edge = []
        self._drag_start_pos = None
        self._drag_start_geo = None
        self._resize_margin = 8

        QGuiApplication.instance().installEventFilter(self)

        self._init_ui()
        self.retranslate_ui()

    # ── UI Construction ────────────────────────────────────────────────────

    def _init_ui(self):
        outer_layout = QVBoxLayout(self)
        outer_layout.setContentsMargins(0, 0, 0, 0)

        self.container = QFrame(self)
        self.container.setObjectName("MainWindowContainer")
        outer_layout.addWidget(self.container)

        main_layout = QVBoxLayout(self.container)
        main_layout.setContentsMargins(0, 0, 0, 0)
        main_layout.setSpacing(0)

        # Title Bar
        self.title_bar = TitleBar("MercyKPS", self)
        self.title_bar.settings_clicked.connect(self._show_settings_dialog)
        self.title_bar.profile_clicked.connect(self._show_profile_dialog)
        self.title_bar.toggle_overlay_clicked.connect(self._toggle_overlay_visibility)
        main_layout.addWidget(self.title_bar)

        # Main Splitter
        self.splitter = QSplitter(Qt.Orientation.Horizontal)
        self.splitter.setChildrenCollapsible(False)

        splitter_wrapper = QWidget()
        splitter_wrapper.setObjectName("SplitterWrapper")
        splitter_layout = QVBoxLayout(splitter_wrapper)
        splitter_layout.setContentsMargins(14, 12, 14, 14)
        splitter_layout.addWidget(self.splitter)
        main_layout.addWidget(splitter_wrapper, 1)

        # Left Sidebar
        self.sidebar = SidebarPanel(self._config, self.listener.is_running, self)
        self.sidebar.listener_toggled.connect(self._toggle_listener)
        self.sidebar.rain_toggled.connect(self._toggle_rain)
        self.sidebar.rain_direction_changed.connect(self._change_rain_direction)
        self.sidebar.rain_speed_changed.connect(self._on_rain_speed_changed)
        self.sidebar.rain_fade_toggled.connect(self._toggle_rain_fade)
        self.sidebar.grid_toggled.connect(self._toggle_grid)
        self.sidebar.click_through_toggled.connect(self._toggle_click_through)
        self.sidebar.grid_size_changed.connect(self._change_grid_size)
        self.sidebar.editor_key_size_changed.connect(self._change_editor_key_size)
        self.sidebar.key_spacing_changed.connect(self._on_key_spacing_changed)
        self.sidebar.add_key_clicked.connect(self._add_key)
        self.sidebar.select_profile_clicked.connect(self._show_profile_dialog)
        self.splitter.addWidget(self.sidebar)

        # Right Canvas Wrapper
        self.canvas_wrapper = QWidget()
        canvas_layout = QVBoxLayout(self.canvas_wrapper)
        canvas_layout.setContentsMargins(0, 0, 0, 0)
        self.grid_canvas = GridCanvas(self.display_win, self.canvas_wrapper)
        self.grid_canvas.before_mutate.connect(self._push_undo)
        self.grid_canvas.format_painter_state_changed.connect(self._on_format_painter_changed)
        canvas_layout.addWidget(self.grid_canvas)
        self.splitter.addWidget(self.canvas_wrapper)

        cw_cfg = self._config.get("control_window", {})
        splitter_sizes = cw_cfg.get("splitter_sizes")
        if not isinstance(splitter_sizes, list) or len(splitter_sizes) < 2:
            splitter_sizes = [270, 730]
        self.splitter.setSizes(splitter_sizes)

        # Floating Property Panel (overlaid on canvas_wrapper)
        self.floating_panel = DraggablePropertyPanel(self.canvas_wrapper)
        self.floating_panel.before_mutate.connect(self._push_undo)
        self.floating_panel.keys_visual_updated.connect(self.grid_canvas.update_keys_inplace)
        self.floating_panel.delete_requested.connect(self._delete_selected_keys)
        self.floating_panel.counter_reset.connect(
            lambda: Toast(self, Trans.t("counter_reset_done", "已清零按压计数"), 1800)
        )

        # Connect global events
        events.edit_key_requested.connect(self._on_edit_key_requested)
        events.selection_changed.connect(self._on_selection_changed)
        events.display_visibility_changed.connect(self.title_bar.set_overlay_visible)

    # ── Event Filter (Frameless Resize + Keyboard Shortcuts) ──────────────

    def eventFilter(self, obj, e):
        if isinstance(obj, QWidget) and obj.window() == self:
            etype = e.type()
            if etype == QEvent.Type.MouseMove:
                if not self._is_resizing:
                    pos = self.mapFromGlobal(e.globalPosition().toPoint())
                    edges = hit_resize_edges(pos.x(), pos.y(), self.width(), self.height(), self._resize_margin)
                    if edges:
                        self.setCursor(cursor_for_resize_edges(edges))
                        return True
                    self.unsetCursor()
                else:
                    self._apply_resize(e.globalPosition())
                    return True
            elif etype == QEvent.Type.MouseButtonPress and e.button() == Qt.MouseButton.LeftButton:
                pos = self.mapFromGlobal(e.globalPosition().toPoint())
                edges = hit_resize_edges(pos.x(), pos.y(), self.width(), self.height(), self._resize_margin)
                if edges:
                    self._is_resizing = True
                    self._resize_edge = edges
                    self._drag_start_pos = e.globalPosition()
                    self._drag_start_geo = self.geometry()
                    return True
            elif etype == QEvent.Type.MouseButtonRelease and e.button() == Qt.MouseButton.LeftButton:
                if self._is_resizing:
                    self._is_resizing = False
                    self._resize_edge = []
                    self.unsetCursor()
                    return True
            elif etype == QEvent.Type.KeyPress:
                focused = QApplication.focusWidget()
                if not isinstance(focused, (QLineEdit, QTextEdit)):
                    if self._handle_shortcut(e):
                        return True
            elif etype == QEvent.Type.KeyRelease:
                if e.key() == Qt.Key.Key_Control and self.grid_canvas.format_painter_style:
                    self.grid_canvas.apply_format_painter()
        return super().eventFilter(obj, e)

    def _apply_resize(self, global_pos):
        delta = global_pos - self._drag_start_pos
        dx, dy = int(delta.x()), int(delta.y())
        geo = self._drag_start_geo
        nx, ny, nw, nh = geo.x(), geo.y(), geo.width(), geo.height()

        if "left" in self._resize_edge:
            nx += dx
            nw -= dx
        elif "right" in self._resize_edge:
            nw += dx
        if "top" in self._resize_edge:
            ny += dy
            nh -= dy
        elif "bottom" in self._resize_edge:
            nh += dy

        if nw < self.minimumWidth():
            if "left" in self._resize_edge:
                nx = geo.x() + geo.width() - self.minimumWidth()
            nw = self.minimumWidth()
        if nh < self.minimumHeight():
            if "top" in self._resize_edge:
                ny = geo.y() + geo.height() - self.minimumHeight()
            nh = self.minimumHeight()
        self.setGeometry(nx, ny, nw, nh)

    def _handle_shortcut(self, e) -> bool:
        key = e.key()
        mods = e.modifiers()
        ctrl = bool(mods & Qt.KeyboardModifier.ControlModifier)

        if key == Qt.Key.Key_Escape:
            if self.grid_canvas.format_painter_style:
                self.grid_canvas.cancel_format_painter()
                return True
            if self.floating_panel.isVisible():
                self.floating_panel.close_panel()
                return True
            return False

        if key == Qt.Key.Key_Delete:
            self._delete_selected_keys()
            return True

        if ctrl:
            if key == Qt.Key.Key_C:
                self._copy_key()
                return True
            if key == Qt.Key.Key_X:
                self._cut_key()
                return True
            if key == Qt.Key.Key_V:
                self._paste_key()
                return True
            if key == Qt.Key.Key_Z:
                self._perform_undo()
                return True
            if key == Qt.Key.Key_Y:
                self._perform_redo()
                return True

        # Arrow key nudge
        step = 1
        if key == Qt.Key.Key_Left:
            return self.grid_canvas.nudge_selected(-step, 0)
        if key == Qt.Key.Key_Right:
            return self.grid_canvas.nudge_selected(step, 0)
        if key == Qt.Key.Key_Up:
            return self.grid_canvas.nudge_selected(0, -step)
        if key == Qt.Key.Key_Down:
            return self.grid_canvas.nudge_selected(0, step)
        return False

    def resizeEvent(self, e):
        super().resizeEvent(e)
        self.floating_panel.update_geometry_in_parent()

    # ── Selection, Edit & Undo ─────────────────────────────────────────────

    def _push_undo(self):
        self._undo.push(self._config.get("keys", []))

    def _perform_undo(self):
        prev = self._undo.undo(self._config.get("keys", []))
        if prev is None:
            return
        self._config["keys"] = prev
        ConfigManager.save()
        self.grid_canvas.reload_keys(preserve_selection=True)
        events.config_changed.emit(self._config)
        self._refresh_panel_for_selection()
        Toast(self, Trans.t("undo_done", "已撤销"), 1400)

    def _perform_redo(self):
        nxt = self._undo.redo(self._config.get("keys", []))
        if nxt is None:
            return
        self._config["keys"] = nxt
        ConfigManager.save()
        self.grid_canvas.reload_keys(preserve_selection=True)
        events.config_changed.emit(self._config)
        self._refresh_panel_for_selection()
        Toast(self, Trans.t("redo_done", "已重做"), 1400)

    def _on_edit_key_requested(self, key_id: str):
        if not key_id:
            self.floating_panel.close_panel()
            return
        selected = self.grid_canvas.get_selected_ids()
        if key_id in selected and len(selected) > 1:
            self.floating_panel.load_keys(selected)
        else:
            self.floating_panel.load_keys([key_id])
        self.setFocus()

    def _on_selection_changed(self, selected_ids: list[str]):
        # If property panel is already open, dynamically update target keys for batch editing
        if self.floating_panel.isVisible():
            if selected_ids:
                self.floating_panel.load_keys(selected_ids)
            else:
                self.floating_panel.close_panel()

    def _refresh_panel_for_selection(self):
        if self.floating_panel.isVisible():
            selected = self.grid_canvas.get_selected_ids()
            if selected:
                self.floating_panel.load_keys(selected)
            else:
                self.floating_panel.close_panel()

    def _on_format_painter_changed(self, active: bool):
        if active:
            Toast(self, Trans.t("format_painter_active"), 2600)

    # ── Sidebar Actions ────────────────────────────────────────────────────

    def _toggle_listener(self, enabled: bool):
        self._config["enable_listener"] = enabled
        ConfigManager.save(save_profile=False)
        if enabled:
            self.listener.start()
        else:
            self.listener.stop()

    def _toggle_rain(self, enabled: bool):
        self._config.setdefault("rain", {})["enabled"] = enabled
        ConfigManager.save(save_profile=False)
        events.config_changed.emit(self._config)

    def _change_rain_direction(self, direction: str):
        self._config.setdefault("rain", {})["direction"] = "down" if direction == "down" else "up"
        ConfigManager.save(save_profile=False)
        events.config_changed.emit(self._config)

    def _on_rain_speed_changed(self, val: int, save: bool):
        rain_cfg = self._config.setdefault("rain", {})
        rain_cfg["speed_up"] = val
        rain_cfg["grow_speed"] = val
        if save:
            ConfigManager.save(save_profile=False)
        events.config_changed.emit(self._config)

    def _toggle_rain_fade(self, enabled: bool):
        self._config.setdefault("rain", {})["fade_enabled"] = enabled
        ConfigManager.save(save_profile=False)
        events.config_changed.emit(self._config)

    def _toggle_grid(self, visible: bool):
        self._config.setdefault("display_window", {})["grid_visible"] = visible
        ConfigManager.save(save_profile=False)
        self.grid_canvas.update()

    def _toggle_click_through(self, enabled: bool):
        enabled = bool(enabled)
        self._config.setdefault("display_window", {})["click_through"] = enabled
        ConfigManager.save(save_profile=False)
        self.display_win.set_click_through(enabled)
        self.sidebar.chk_click_through.blockSignals(True)
        self.sidebar.chk_click_through.setChecked(enabled)
        self.sidebar.chk_click_through.blockSignals(False)
        if hasattr(self, "action_lock_overlay") and self.action_lock_overlay:
            self.action_lock_overlay.blockSignals(True)
            self.action_lock_overlay.setChecked(enabled)
            self.action_lock_overlay.blockSignals(False)

    def _change_grid_size(self, new_grid: int):
        old_grid = self._config.get("display_window", {}).get("grid_size", 2)
        if old_grid == new_grid:
            return
        self._push_undo()
        self._config.setdefault("display_window", {})["grid_size"] = new_grid
        for k in self._config.get("keys", []):
            pixel_x = k.get("x", 0) if old_grid == 0 else k.get("x", 0) * (60.0 / old_grid)
            pixel_y = k.get("y", 0) if old_grid == 0 else k.get("y", 0) * (60.0 / old_grid)
            if new_grid == 0:
                k["x"] = int(round(pixel_x))
                k["y"] = int(round(pixel_y))
            else:
                k["x"] = int(round(pixel_x / (60.0 / new_grid)))
                k["y"] = int(round(pixel_y / (60.0 / new_grid)))
        ConfigManager.save()
        self.grid_canvas.update_keys_inplace()
        self.grid_canvas.update()
        events.config_changed.emit(self._config)

    def _change_editor_key_size(self, val: int):
        self._config.setdefault("display_window", {})["editor_key_size"] = val
        ConfigManager.save(save_profile=False)
        self.grid_canvas.update_keys_inplace()
        self.grid_canvas.update()
        events.config_changed.emit(self._config)

    def _on_key_spacing_changed(self, val: int, save: bool):
        self._config.setdefault("display_window", {})["key_spacing"] = val
        if save:
            ConfigManager.save(save_profile=False)
        events.config_changed.emit(self._config)

    def _toggle_overlay_visibility(self):
        if self.display_win.isVisible():
            self.display_win._user_hidden = True
            self.display_win.hide()
            events.display_visibility_changed.emit(False)
        else:
            self.display_win._user_hidden = False
            self.display_win.show()
            self.display_win.raise_()
            events.display_visibility_changed.emit(True)

    # ── Key CRUD & Clipboard ───────────────────────────────────────────────

    def _generate_unique_id(self) -> str:
        existing_ids = {k.get("id") for k in self._config.get("keys", [])}
        counter = 1
        while True:
            new_id = f"key_{counter:03d}"
            if new_id not in existing_ids:
                return new_id
            counter += 1

    def _add_key(self):
        dialog = AddKeyDialog(self)
        dialog.move(self.geometry().center() - dialog.rect().center())
        if dialog.exec() != QDialog.DialogCode.Accepted:
            return

        key_type = dialog.selected_key_type
        key_code = dialog.selected_key_code
        if key_type == "normal" and not key_code:
            return

        self._push_undo()
        new_key = copy.deepcopy(ConfigManager.default_keys()[0])
        new_key["id"] = self._generate_unique_id()
        new_key["key_type"] = key_type

        if key_type == "normal":
            new_key["display_name"] = MOUSE_DISPLAY_NAMES.get(key_code, key_code.upper())
            new_key["key_code"] = key_code
        elif key_type == "kps":
            new_key["display_name"] = "KPS"
            new_key["key_code"] = ""
        elif key_type == "total_clicks":
            new_key["display_name"] = "TOTAL"
            new_key["key_code"] = ""
        elif key_type == "active_keys_count":
            new_key["display_name"] = "ACTIVE"
            new_key["key_code"] = ""
        elif key_type == "max_kps":
            new_key["display_name"] = "MAX"
            new_key["key_code"] = ""
        elif key_type == "bpm":
            new_key["display_name"] = "BPM"
            new_key["key_code"] = ""
        elif key_type == "kps_visualizer":
            new_key["display_name"] = "VIZ"
            new_key["key_code"] = ""
            new_key["display_width"] = 240
            new_key["display_height"] = 60
            new_key["viz_bar_count"] = 16
            new_key["viz_max_height"] = 80
            new_key["viz_color_start"] = [108, 99, 255, 220]
            new_key["viz_color_end"] = [255, 80, 120, 220]
            new_key["viz_bar_gap"] = 2
            new_key["viz_smoothing"] = 60
            new_key["viz_mirror"] = False
            new_key["viz_show_name"] = True
            new_key["viz_show_peaks"] = True
            new_key["viz_monstercat"] = True
            new_key["viz_style"] = "bars"
            new_key["viz_source"] = "kps"
            new_key["viz_device_name"] = "default"

        grid_size = self._config.get("display_window", {}).get("grid_size", 2)
        if grid_size == 0:
            new_key["x"], new_key["y"] = 50, 50
        else:
            new_key["x"] = int(round(50 / (60.0 / grid_size)))
            new_key["y"] = int(round(50 / (60.0 / grid_size)))

        self._config.setdefault("keys", []).append(new_key)
        ConfigManager.save(self._config)
        self.grid_canvas.reload_keys(preserve_selection=False)
        self.grid_canvas.set_selected_ids([new_key["id"]])
        events.config_changed.emit(self._config)

    def _delete_selected_keys(self):
        selected_ids = self.grid_canvas.get_selected_ids()
        if not selected_ids and self.floating_panel._target_ids:
            selected_ids = list(self.floating_panel._target_ids)
        if not selected_ids:
            return

        self._push_undo()
        id_set = set(selected_ids)
        self._config["keys"] = [k for k in self._config.get("keys", []) if k.get("id") not in id_set]
        ConfigManager.save()
        self.floating_panel.close_panel()
        self.grid_canvas.reload_keys(preserve_selection=False)
        events.config_changed.emit(self._config)

    def _copy_key(self):
        selected_ids = self.grid_canvas.get_selected_ids()
        if not selected_ids and self.floating_panel._target_ids:
            selected_ids = list(self.floating_panel._target_ids)
        if not selected_ids:
            return
        id_set = set(selected_ids)
        self._clipboard_keys_data = [
            copy.deepcopy(k) for k in self._config.get("keys", []) if k.get("id") in id_set
        ]

    def _cut_key(self):
        self._copy_key()
        if self._clipboard_keys_data:
            self._delete_selected_keys()

    def _paste_key(self):
        if not self._clipboard_keys_data:
            return

        self._push_undo()
        canvas_pos = self.grid_canvas.mapFromGlobal(QCursor.pos())
        dw_cfg = self._config.get("display_window", {})
        grid_size = dw_cfg.get("grid_size", 2)
        editor_key_size = dw_cfg.get("editor_key_size", 60)
        sx, sy = self.grid_canvas._get_scale()
        cell_w, cell_h = get_canvas_cell_size(grid_size, editor_key_size, sx, sy)

        avg_x = sum(k.get("x", 0) for k in self._clipboard_keys_data) / len(self._clipboard_keys_data)
        avg_y = sum(k.get("y", 0) for k in self._clipboard_keys_data) / len(self._clipboard_keys_data)
        is_over_canvas = self.grid_canvas.rect().contains(canvas_pos)

        pasted_ids = []
        for k in self._clipboard_keys_data:
            new_key = copy.deepcopy(k)
            new_key["id"] = self._generate_unique_id()
            pasted_ids.append(new_key["id"])

            old_x, old_y = k.get("x", 0), k.get("y", 0)
            if is_over_canvas and cell_w > 0 and cell_h > 0:
                cursor_grid_x = canvas_pos.x() / cell_w
                cursor_grid_y = canvas_pos.y() / cell_h
                new_key["x"] = max(0, int(round(old_x + (cursor_grid_x - avg_x))))
                new_key["y"] = max(0, int(round(old_y + (cursor_grid_y - avg_y))))
            else:
                shift = 1 if grid_size > 0 else 10
                new_key["x"] = old_x + shift
                new_key["y"] = old_y + shift

            self._config.setdefault("keys", []).append(new_key)

        ConfigManager.save()
        self.grid_canvas.reload_keys(preserve_selection=False)
        self.grid_canvas.set_selected_ids(pasted_ids)
        events.config_changed.emit(self._config)

        if len(pasted_ids) == 1:
            self.floating_panel.load_keys(pasted_ids)
        else:
            self.floating_panel.close_panel()

    # ── Dialogs & Reload ───────────────────────────────────────────────────

    def _show_settings_dialog(self):
        from widgets.settings_dialog import SettingsDialog
        dialog = SettingsDialog(self, self.display_win, self)
        dialog.exec()

    def _show_profile_dialog(self):
        dialog = ProfileSelectionDialog(self)
        if dialog.exec() == QDialog.DialogCode.Accepted:
            self._undo.clear()
            self.floating_panel.close_panel()
            self._reload_ui_from_config()

    def _reload_ui_from_config(self):
        self._config = ConfigManager.load()
        self.sidebar.sync_from_config(self._config, self.listener.is_running)
        self.grid_canvas.reload_keys(preserve_selection=False)
        self.retranslate_ui()

    def retranslate_ui(self):
        profile_name = ConfigManager.get_current_profile_name()
        self.title_bar.retranslate_ui(profile_name, self.display_win.isVisible())
        self.sidebar.retranslate_ui()
        self.floating_panel.retranslate_ui()

        if hasattr(self, "action_show_gui") and self.action_show_gui:
            self.action_show_gui.setText(Trans.t("tray_open_settings", "打开编辑器"))
        if hasattr(self, "action_toggle_overlay") and self.action_toggle_overlay:
            self.action_toggle_overlay.setText(Trans.t("tray_toggle_overlay", "显示 / 隐藏浮窗"))
        if hasattr(self, "action_lock_overlay") and self.action_lock_overlay:
            self.action_lock_overlay.setText(Trans.t("tray_lock_overlay", "锁定浮窗穿透"))
        if hasattr(self, "action_check_update") and self.action_check_update:
            self.action_check_update.setText(Trans.t("tray_check_update", "检查更新"))
        if hasattr(self, "action_exit") and self.action_exit:
            self.action_exit.setText(Trans.t("tray_exit", "退出"))

    # ── Lifecycle ──────────────────────────────────────────────────────────

    def showEvent(self, e):
        super().showEvent(e)
        self.title_bar.set_overlay_visible(self.display_win.isVisible())
        if getattr(self, "_first_show", True):
            self._first_show = False
            if ConfigManager._profile_missing_alert:
                Toast(self, Trans.t("profile_not_found", "未找到上次使用的配置文件，请重新选择"), 3000)
                QTimer.singleShot(1500, self._show_profile_dialog)

    def closeEvent(self, event):
        self.floating_panel.cancel_bind()
        cw_cfg = self._config.setdefault("control_window", {})
        cw_cfg["x"] = self.x()
        cw_cfg["y"] = self.y()
        cw_cfg["width"] = self.width()
        cw_cfg["height"] = self.height()
        cw_cfg["splitter_sizes"] = self.splitter.sizes()
        ConfigManager.save()

        if self._force_close:
            app = QGuiApplication.instance()
            if app:
                app.removeEventFilter(self)
            event.accept()
        else:
            event.ignore()
            self.hide()
