import copy

from PyQt6.QtCore import QPoint, Qt, pyqtSignal
from PyQt6.QtWidgets import QFrame, QHBoxLayout, QLabel, QPushButton, QScrollArea, QVBoxLayout, QWidget

from core.config_manager import ConfigManager
from core.events import events
from core.i18n import Trans
from core.logger import get_logger
from core.theme import set_style_props
from widgets.property_sections import (
    build_basic_group,
    build_colors_group,
    build_layers_group,
    build_rain_effect_group,
    build_shape_group,
    build_text_counter_group,
    build_visualizer_group,
    populate_panel_controls,
    populate_viz_source_combo,
    retranslate_panel_sections,
)
from widgets.ui_kit import create_close_button

_logger = get_logger("property_panel")


class DraggablePropertyPanel(QFrame):
    """Floating monochrome OLED property inspector supporting single & multi-key batch editing."""

    before_mutate = pyqtSignal()
    keys_visual_updated = pyqtSignal()
    delete_requested = pyqtSignal()
    counter_reset = pyqtSignal()
    panel_closed = pyqtSignal()

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setObjectName("FloatingEditPanel")
        self._dragging = False
        self._drag_start = None
        self._custom_pos: QPoint | None = None
        self._target_ids: list[str] = []
        self._binding_key = False
        self._slider_undo_pushed = False

        self._build_ui()
        self.setFixedWidth(348)
        self.hide()

    # ── Header Dragging ────────────────────────────────────────────────────

    def _header_mouse_press(self, e):
        if e.button() == Qt.MouseButton.LeftButton:
            self._dragging = True
            self._drag_start = e.globalPosition().toPoint()
            self._drag_origin = self.pos()
            self.header.setCursor(Qt.CursorShape.ClosedHandCursor)
            e.accept()

    def _header_mouse_move(self, e):
        if self._dragging and self._drag_start is not None:
            delta = e.globalPosition().toPoint() - self._drag_start
            new_pos = self._drag_origin + delta
            if self.parentWidget():
                pw = self.parentWidget().width()
                ph = self.parentWidget().height()
                new_pos.setX(max(0, min(new_pos.x(), max(0, pw - self.width()))))
                new_pos.setY(max(0, min(new_pos.y(), max(0, ph - self.height()))))
            self.move(new_pos)
            self._custom_pos = new_pos
            e.accept()

    def _header_mouse_release(self, e):
        if e.button() == Qt.MouseButton.LeftButton and self._dragging:
            self._dragging = False
            self.header.setCursor(Qt.CursorShape.OpenHandCursor)
            e.accept()

    def update_geometry_in_parent(self):
        parent = self.parentWidget()
        if not parent:
            return
        pw, ph = parent.width(), parent.height()
        target_h = max(240, ph - 20)
        self.setFixedHeight(target_h)
        if self._custom_pos is not None:
            nx = max(0, min(self._custom_pos.x(), max(0, pw - self.width())))
            ny = max(10, min(self._custom_pos.y(), max(10, ph - target_h - 10)))
            self.move(nx, ny)
            self._custom_pos = QPoint(nx, ny)
        else:
            self.move(max(10, pw - self.width() - 10), 10)

    # ── UI Construction ────────────────────────────────────────────────────

    def _build_ui(self):
        root = QVBoxLayout(self)
        root.setContentsMargins(0, 0, 0, 0)
        root.setSpacing(0)

        self.header = QFrame(self)
        self.header.setObjectName("FloatingHeader")
        self.header.setFixedHeight(42)
        self.header.setCursor(Qt.CursorShape.OpenHandCursor)
        self.header.mousePressEvent = self._header_mouse_press
        self.header.mouseMoveEvent = self._header_mouse_move
        self.header.mouseReleaseEvent = self._header_mouse_release

        hdr_layout = QHBoxLayout(self.header)
        hdr_layout.setContentsMargins(14, 0, 10, 0)
        hdr_layout.setSpacing(8)

        lbl_grip = QLabel("⋮⋮")
        set_style_props(lbl_grip, role="grip")
        hdr_layout.addWidget(lbl_grip)

        self.lbl_editing = QLabel()
        set_style_props(self.lbl_editing, role="panel-title")
        hdr_layout.addWidget(self.lbl_editing, 1)

        self.btn_close_panel = create_close_button(on_click=self.close_panel, parent=self.header)
        hdr_layout.addWidget(self.btn_close_panel)

        root.addWidget(self.header)

        scroll = QScrollArea(self)
        scroll.setObjectName("FloatingScroll")
        scroll.setWidgetResizable(True)

        body = QWidget()
        body.setObjectName("FloatingBody")
        vbox = QVBoxLayout(body)
        vbox.setContentsMargins(12, 10, 12, 14)
        vbox.setSpacing(8)

        for builder in (
            build_basic_group,
            build_colors_group,
            build_shape_group,
            build_text_counter_group,
            build_rain_effect_group,
            build_layers_group,
            build_visualizer_group,
        ):
            vbox.addWidget(builder(self))

        self.btn_delete_key = QPushButton()
        set_style_props(self.btn_delete_key, variant="danger")
        self.btn_delete_key.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_delete_key.setMinimumHeight(36)
        self.btn_delete_key.clicked.connect(self.delete_requested.emit)
        vbox.addWidget(self.btn_delete_key)

        scroll.setWidget(body)
        root.addWidget(scroll, 1)

    # ── Binding & Data Loading ─────────────────────────────────────────────

    def cancel_bind(self):
        if self._binding_key:
            try:
                events.key_pressed.disconnect(self._on_bind_key)
            except (TypeError, RuntimeError):
                pass
            self._binding_key = False
            self.btn_bind.setText(Trans.t("bind", "绑定"))
            self.btn_bind.setEnabled(True)

    def _start_bind(self):
        if self._binding_key:
            return
        self._binding_key = True
        self.btn_bind.setText(Trans.t("listening", "请按键..."))
        self.btn_bind.setEnabled(False)
        events.key_pressed.connect(self._on_bind_key)

    def _on_bind_key(self, key_code: str):
        self.cancel_bind()
        self.edit_key_code.setText(key_code)

    def close_panel(self):
        self.cancel_bind()
        self._target_ids.clear()
        self.hide()
        self.panel_closed.emit()

    def load_keys(self, key_ids: list[str]):
        self.cancel_bind()
        self._target_ids = list(key_ids)
        if not self._target_ids:
            self.hide()
            return

        cfg = ConfigManager.load()
        key_map = {k.get("id"): k for k in cfg.get("keys", [])}
        targets = [key_map[kid] for kid in self._target_ids if kid in key_map]
        if not targets:
            self._target_ids.clear()
            self.hide()
            return

        primary = targets[0]
        is_batch = len(targets) > 1
        key_type = primary.get("key_type", "normal")
        has_normal = any(k.get("key_type", "normal") == "normal" for k in targets)
        has_viz = any(k.get("key_type", "normal") == "kps_visualizer" for k in targets)
        has_special_non_viz = any(k.get("key_type", "normal") not in ("normal", "kps_visualizer") for k in targets)

        if is_batch:
            self.lbl_editing.setText(Trans.t("batch_editing_title", "批量编辑 · {n} 个按键").format(n=len(targets)))
        else:
            name = primary.get("nickname") or primary.get("display_name", "Key")
            self.lbl_editing.setText(f"{Trans.t('editing_title', '正在编辑: ')}{name}")

        self.group_basic.setVisible(not is_batch)
        self.widget_key_code.setVisible(not is_batch and key_type == "normal")
        self.widget_nickname.setVisible(not is_batch)

        self.row_rain_color.setVisible(has_normal)
        self.group_rain_effect.setVisible(has_normal)
        self.widget_rain_layer.setVisible(has_normal)
        self.chk_show_counter.setVisible(has_normal)
        self.btn_reset_counter.setVisible(has_normal)
        self.chk_simulate_press.setVisible(has_special_non_viz)
        self.group_visualizer.setVisible(has_viz)

        populate_panel_controls(self, primary, has_viz)
        self.update_geometry_in_parent()
        self.show()
        self.raise_()

    # ── Mutations ──────────────────────────────────────────────────────────

    def _apply_field(self, field: str, value, save: bool = True, push_undo: bool = False):
        if not self._target_ids:
            return
        if push_undo:
            self.before_mutate.emit()

        cfg = ConfigManager.load()
        target_set = set(self._target_ids)
        for k in cfg.get("keys", []):
            if k.get("id") in target_set:
                k[field] = copy.deepcopy(value)

        if save:
            ConfigManager.save()
        self.keys_visual_updated.emit()
        events.config_changed.emit(cfg)

    def _on_key_code_changed(self, text: str):
        if len(self._target_ids) != 1:
            return
        self.before_mutate.emit()
        cfg = ConfigManager.load()
        for k in cfg.get("keys", []):
            if k.get("id") == self._target_ids[0]:
                k["key_code"] = text.lower()
                k["display_name"] = text.upper()
                name = k.get("nickname") or k.get("display_name", "Key")
                self.lbl_editing.setText(f"{Trans.t('editing_title', '正在编辑: ')}{name}")
                break
        ConfigManager.save()
        self.keys_visual_updated.emit()
        events.config_changed.emit(cfg)

    def _on_nickname_changed(self, text: str):
        if len(self._target_ids) != 1:
            return
        self.before_mutate.emit()
        cfg = ConfigManager.load()
        for k in cfg.get("keys", []):
            if k.get("id") == self._target_ids[0]:
                k["nickname"] = text
                name = text or k.get("display_name", "Key")
                self.lbl_editing.setText(f"{Trans.t('editing_title', '正在编辑: ')}{name}")
                break
        ConfigManager.save()
        self.keys_visual_updated.emit()
        events.config_changed.emit(cfg)

    def _reset_counters(self):
        if not self._target_ids:
            return
        self.before_mutate.emit()
        cfg = ConfigManager.load()
        target_set = set(self._target_ids)
        for k in cfg.get("keys", []):
            if k.get("id") in target_set:
                k["counter"] = 0
        ConfigManager.save()
        self.keys_visual_updated.emit()
        events.config_changed.emit(cfg)
        self.counter_reset.emit()

    def _populate_viz_source_combo(self):
        populate_viz_source_combo(self)

    def _on_viz_source_changed(self, idx: int):
        data = self.combo_viz_source.itemData(idx)
        if not self._target_ids:
            return
        self.before_mutate.emit()
        cfg = ConfigManager.load()
        target_set = set(self._target_ids)
        for k in cfg.get("keys", []):
            if k.get("id") in target_set:
                if data == "kps":
                    k["viz_source"] = "kps"
                    k["viz_device_name"] = "default"
                else:
                    k["viz_source"] = "audio"
                    k["viz_device_name"] = data
        ConfigManager.save()
        self.keys_visual_updated.emit()
        events.config_changed.emit(cfg)
        if data != "kps":
            try:
                from core.audio_capture import AudioCapture

                AudioCapture.instance().start(data, force_retry=True)
            except Exception as exc:
                _logger.warning("Failed to switch visualizer audio source to %s: %s", data, exc)

    def retranslate_ui(self):
        retranslate_panel_sections(self)
        if self.isVisible() and self._target_ids:
            self.load_keys(self._target_ids)
