import copy
from PyQt6.QtWidgets import (
    QFrame, QWidget, QVBoxLayout, QHBoxLayout, QLabel, QGroupBox,
    QPushButton, QCheckBox, QScrollArea, QComboBox, QLineEdit
)
from PyQt6.QtCore import Qt, QPoint, pyqtSignal
from widgets.smooth_slider import SmoothSlider
from widgets.color_button import ColorButton
from core.config_manager import ConfigManager
from core.events import events
from core.i18n import Trans


class NonScrollSlider(SmoothSlider):
    def __init__(self, min_val=0, max_val=100, default_val=0, parent=None):
        super().__init__(min_val=min_val, max_val=max_val, default_val=default_val, parent=parent)

    def wheelEvent(self, e):
        e.ignore()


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

        self.setStyleSheet("""
            QFrame#FloatingEditPanel {
                background-color: rgba(14, 14, 17, 242);
                border: 1px solid #2C2C32;
                border-radius: 12px;
            }
            QFrame#FloatingHeader {
                background-color: #141417;
                border-bottom: 1px solid #222226;
                border-top-left-radius: 11px;
                border-top-right-radius: 11px;
            }
            QFrame#FloatingEditPanel QGroupBox {
                background-color: #111114;
                border: 1px solid #222226;
                border-radius: 8px;
                margin-top: 10px;
                padding: 12px 10px 10px 10px;
                color: #A1A1AA;
                font-size: 11px;
                font-weight: 700;
            }
            QFrame#FloatingEditPanel QGroupBox::title {
                subcontrol-origin: margin;
                subcontrol-position: top left;
                left: 10px;
                top: 2px;
                padding: 0 5px;
                background-color: #0E0E11;
            }
            QPushButton#btn_panel_close {
                background-color: transparent;
                border: none;
                border-radius: 6px;
                color: #71717A;
                font-size: 16px;
                font-weight: 600;
                padding: 0;
            }
            QPushButton#btn_panel_close:hover {
                background-color: #27272A;
                color: #FAFAFA;
            }
        """)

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

        # Draggable Header Bar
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
        lbl_grip.setStyleSheet("color: #52525B; font-size: 13px; font-weight: bold;")
        hdr_layout.addWidget(lbl_grip)

        self.lbl_editing = QLabel()
        self.lbl_editing.setStyleSheet("color: #FAFAFA; font-size: 13px; font-weight: 700;")
        hdr_layout.addWidget(self.lbl_editing, 1)

        self.btn_close_panel = QPushButton("×")
        self.btn_close_panel.setObjectName("btn_panel_close")
        self.btn_close_panel.setFixedSize(26, 26)
        self.btn_close_panel.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_close_panel.clicked.connect(self.close_panel)
        hdr_layout.addWidget(self.btn_close_panel)

        root.addWidget(self.header)

        # Scrollable Body
        scroll = QScrollArea(self)
        scroll.setObjectName("FloatingScroll")
        scroll.setWidgetResizable(True)
        scroll.setStyleSheet("QScrollArea#FloatingScroll { background: transparent; border: none; }")

        body = QWidget()
        body.setObjectName("FloatingBody")
        body.setStyleSheet("QWidget#FloatingBody { background: transparent; }")
        vbox = QVBoxLayout(body)
        vbox.setContentsMargins(12, 10, 12, 14)
        vbox.setSpacing(8)

        # 1. Basic Group
        self.group_basic = QGroupBox()
        vb_basic = QVBoxLayout(self.group_basic)
        vb_basic.setSpacing(8)

        self.widget_key_code = QWidget()
        hb_code = QHBoxLayout(self.widget_key_code)
        hb_code.setContentsMargins(0, 0, 0, 0)
        hb_code.setSpacing(6)
        self.lbl_key_code = QLabel()
        self.lbl_key_code.setFixedWidth(56)
        self.lbl_key_code.setProperty("muted", True)
        hb_code.addWidget(self.lbl_key_code)
        self.edit_key_code = QLineEdit()
        self.edit_key_code.textChanged.connect(self._on_key_code_changed)
        hb_code.addWidget(self.edit_key_code, 1)
        self.btn_bind = QPushButton()
        self.btn_bind.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_bind.setFixedWidth(68)
        self.btn_bind.clicked.connect(self._start_bind)
        hb_code.addWidget(self.btn_bind)
        vb_basic.addWidget(self.widget_key_code)

        self.widget_nickname = QWidget()
        hb_nick = QHBoxLayout(self.widget_nickname)
        hb_nick.setContentsMargins(0, 0, 0, 0)
        hb_nick.setSpacing(6)
        self.lbl_nickname = QLabel()
        self.lbl_nickname.setFixedWidth(56)
        self.lbl_nickname.setProperty("muted", True)
        hb_nick.addWidget(self.lbl_nickname)
        self.edit_nickname = QLineEdit()
        self.edit_nickname.setPlaceholderText("...")
        self.edit_nickname.textChanged.connect(self._on_nickname_changed)
        hb_nick.addWidget(self.edit_nickname, 1)
        vb_basic.addWidget(self.widget_nickname)
        vbox.addWidget(self.group_basic)

        # 2. Colors Group
        self.group_colors = QGroupBox()
        vb_colors = QVBoxLayout(self.group_colors)
        vb_colors.setSpacing(7)
        self.row_bg_color, self.lbl_bg_color, self.btn_bg_color = self._make_color_row(
            lambda c: self._apply_field("bg_color", c, save=True, push_undo=True)
        )
        self.row_rain_color, self.lbl_rain_color, self.btn_rain_color = self._make_color_row(
            lambda c: self._apply_field("rain_color", c, save=True, push_undo=True)
        )
        self.row_border_color, self.lbl_border_color, self.btn_border_color = self._make_color_row(
            lambda c: self._apply_field("border_color", c, save=True, push_undo=True)
        )
        self.row_text_color, self.lbl_text_color, self.btn_text_color = self._make_color_row(
            lambda c: self._apply_field("text_color", c, save=True, push_undo=True)
        )
        for row in (self.row_bg_color, self.row_rain_color, self.row_border_color, self.row_text_color):
            vb_colors.addWidget(row)
        vbox.addWidget(self.group_colors)

        # 3. Shape & Size Group
        self.group_shape = QGroupBox()
        vb_shape = QVBoxLayout(self.group_shape)
        vb_shape.setSpacing(6)
        self.lbl_display_width, self.val_display_width, self.slider_display_width = self._make_slider_row(
            vb_shape, 10, 1500, "display_width", "px"
        )
        self.lbl_display_height, self.val_display_height, self.slider_display_height = self._make_slider_row(
            vb_shape, 10, 300, "display_height", "px"
        )
        self.lbl_border_width, self.val_border_width, self.slider_border_width = self._make_slider_row(
            vb_shape, 0, 10, "border_width", "px"
        )
        self.lbl_corner_radius, self.val_corner_radius, self.slider_corner_radius = self._make_slider_row(
            vb_shape, 0, 30, "corner_radius", "px"
        )
        self.lbl_press_scale, self.val_press_scale, self.slider_press_scale = self._make_slider_row(
            vb_shape, 50, 120, "press_scale", "%", scale_div=100.0
        )
        vbox.addWidget(self.group_shape)

        # 4. Text & Counter Group
        self.group_text_counter = QGroupBox()
        vb_tc = QVBoxLayout(self.group_text_counter)
        vb_tc.setSpacing(6)
        self.lbl_text_size, self.val_text_size, self.slider_text_size = self._make_slider_row(
            vb_tc, 8, 48, "font_size", "pt"
        )
        self.lbl_text_offset_y, self.val_text_offset_y, self.slider_text_offset_y = self._make_slider_row(
            vb_tc, -50, 50, "text_offset_y", "px"
        )
        self.lbl_counter_size, self.val_counter_size, self.slider_counter_size = self._make_slider_row(
            vb_tc, 8, 64, "counter_size", "pt"
        )
        self.lbl_counter_offset_x, self.val_counter_offset_x, self.slider_counter_offset_x = self._make_slider_row(
            vb_tc, -100, 100, "counter_offset_x", "px"
        )
        self.lbl_counter_offset_y, self.val_counter_offset_y, self.slider_counter_offset_y = self._make_slider_row(
            vb_tc, -100, 100, "counter_offset_y", "px"
        )

        self.chk_text_bold = QCheckBox()
        self.chk_text_bold.toggled.connect(lambda v: self._apply_field("font_bold", v, save=True, push_undo=True))
        vb_tc.addWidget(self.chk_text_bold)

        self.chk_show_counter = QCheckBox()
        self.chk_show_counter.toggled.connect(lambda v: self._apply_field("show_counter", v, save=True, push_undo=True))
        vb_tc.addWidget(self.chk_show_counter)

        self.chk_counter_autofit = QCheckBox()
        self.chk_counter_autofit.toggled.connect(lambda v: self._apply_field("counter_autofit", v, save=True, push_undo=True))
        vb_tc.addWidget(self.chk_counter_autofit)

        self.chk_simulate_press = QCheckBox()
        self.chk_simulate_press.toggled.connect(lambda v: self._apply_field("simulate_press", v, save=True, push_undo=True))
        vb_tc.addWidget(self.chk_simulate_press)

        self.btn_reset_counter = QPushButton()
        self.btn_reset_counter.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_reset_counter.clicked.connect(self._reset_counters)
        vb_tc.addWidget(self.btn_reset_counter)

        vbox.addWidget(self.group_text_counter)

        # 5. Rain Effect Group
        self.group_rain_effect = QGroupBox()
        vb_re = QVBoxLayout(self.group_rain_effect)
        vb_re.setSpacing(6)
        self.lbl_rain_offset_y, self.val_rain_offset_y, self.slider_rain_offset_y = self._make_slider_row(
            vb_re, -200, 200, "rain_offset_y", "px"
        )
        self.lbl_rain_thickness, self.val_rain_thickness, self.slider_rain_thickness = self._make_slider_row(
            vb_re, -50, 50, "rain_thickness", "px"
        )
        vbox.addWidget(self.group_rain_effect)

        # 6. Layers Group
        self.group_layers = QGroupBox()
        vb_lay = QVBoxLayout(self.group_layers)
        vb_lay.setSpacing(6)
        self.lbl_key_layer, self.val_key_layer, self.slider_key_layer = self._make_slider_row(
            vb_lay, 0, 5, "key_layer", ""
        )
        self.widget_rain_layer = QWidget()
        vb_rl = QVBoxLayout(self.widget_rain_layer)
        vb_rl.setContentsMargins(0, 0, 0, 0)
        vb_rl.setSpacing(4)
        self.lbl_rain_layer, self.val_rain_layer, self.slider_rain_layer = self._make_slider_row(
            vb_rl, 0, 5, "rain_layer", ""
        )
        vb_lay.addWidget(self.widget_rain_layer)
        vbox.addWidget(self.group_layers)

        # 7. Visualizer Group
        self.group_visualizer = QGroupBox()
        vb_viz = QVBoxLayout(self.group_visualizer)
        vb_viz.setSpacing(7)

        row_src = QHBoxLayout()
        row_src.setSpacing(8)
        self.lbl_viz_source = QLabel()
        self.lbl_viz_source.setFixedWidth(56)
        self.lbl_viz_source.setProperty("muted", True)
        row_src.addWidget(self.lbl_viz_source)
        self.combo_viz_source = QComboBox()
        self.combo_viz_source.wheelEvent = lambda e: e.ignore()
        self.combo_viz_source.currentIndexChanged.connect(self._on_viz_source_changed)
        row_src.addWidget(self.combo_viz_source, 1)
        vb_viz.addLayout(row_src)

        row_style = QHBoxLayout()
        row_style.setSpacing(8)
        self.lbl_viz_style = QLabel()
        self.lbl_viz_style.setFixedWidth(56)
        self.lbl_viz_style.setProperty("muted", True)
        row_style.addWidget(self.lbl_viz_style)
        self.combo_viz_style = QComboBox()
        self.combo_viz_style.wheelEvent = lambda e: e.ignore()
        self.combo_viz_style.addItem("", "bars")
        self.combo_viz_style.addItem("", "wave")
        self.combo_viz_style.addItem("", "led")
        self.combo_viz_style.currentIndexChanged.connect(
            lambda idx: self._apply_field("viz_style", self.combo_viz_style.itemData(idx) or "bars", save=True, push_undo=True)
        )
        row_style.addWidget(self.combo_viz_style, 1)
        vb_viz.addLayout(row_style)

        self.row_viz_c1, self.lbl_viz_color_start, self.btn_viz_color_start = self._make_color_row(
            lambda c: self._apply_field("viz_color_start", c, save=True, push_undo=True)
        )
        self.row_viz_c2, self.lbl_viz_color_end, self.btn_viz_color_end = self._make_color_row(
            lambda c: self._apply_field("viz_color_end", c, save=True, push_undo=True)
        )
        vb_viz.addWidget(self.row_viz_c1)
        vb_viz.addWidget(self.row_viz_c2)

        self.lbl_viz_bar_count, self.val_viz_bar_count, self.slider_viz_bar_count = self._make_slider_row(
            vb_viz, 4, 64, "viz_bar_count", ""
        )
        self.lbl_viz_max_height, self.val_viz_max_height, self.slider_viz_max_height = self._make_slider_row(
            vb_viz, 10, 100, "viz_max_height", "%"
        )
        self.lbl_viz_bar_gap, self.val_viz_bar_gap, self.slider_viz_bar_gap = self._make_slider_row(
            vb_viz, 0, 8, "viz_bar_gap", "px"
        )
        self.lbl_viz_smoothing, self.val_viz_smoothing, self.slider_viz_smoothing = self._make_slider_row(
            vb_viz, 0, 95, "viz_smoothing", "%"
        )

        self.chk_viz_mirror = QCheckBox()
        self.chk_viz_mirror.toggled.connect(lambda v: self._apply_field("viz_mirror", v, save=True, push_undo=True))
        vb_viz.addWidget(self.chk_viz_mirror)

        self.chk_viz_show_peaks = QCheckBox()
        self.chk_viz_show_peaks.toggled.connect(lambda v: self._apply_field("viz_show_peaks", v, save=True, push_undo=True))
        vb_viz.addWidget(self.chk_viz_show_peaks)

        self.chk_viz_monstercat = QCheckBox()
        self.chk_viz_monstercat.toggled.connect(lambda v: self._apply_field("viz_monstercat", v, save=True, push_undo=True))
        vb_viz.addWidget(self.chk_viz_monstercat)

        self.chk_viz_show_name = QCheckBox()
        self.chk_viz_show_name.toggled.connect(lambda v: self._apply_field("viz_show_name", v, save=True, push_undo=True))
        vb_viz.addWidget(self.chk_viz_show_name)
        vbox.addWidget(self.group_visualizer)

        # Delete Button
        self.btn_delete_key = QPushButton()
        self.btn_delete_key.setObjectName("btn_delete")
        self.btn_delete_key.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_delete_key.setMinimumHeight(36)
        self.btn_delete_key.clicked.connect(self.delete_requested.emit)
        vbox.addWidget(self.btn_delete_key)

        scroll.setWidget(body)
        root.addWidget(scroll, 1)

    def _make_color_row(self, slot):
        row = QWidget()
        hbox = QHBoxLayout(row)
        hbox.setContentsMargins(0, 0, 0, 0)
        hbox.setSpacing(8)
        lbl = QLabel()
        lbl.setFixedWidth(56)
        lbl.setProperty("muted", True)
        hbox.addWidget(lbl)
        btn = ColorButton()
        btn.colorChanged.connect(slot)
        hbox.addWidget(btn, 1)
        return row, lbl, btn

    def _make_slider_row(self, parent_layout: QVBoxLayout, min_v: int, max_v: int, field: str, unit: str, scale_div: float = 1.0):
        hdr = QHBoxLayout()
        hdr.setContentsMargins(0, 2, 0, 0)
        lbl = QLabel()
        lbl.setProperty("muted", True)
        hdr.addWidget(lbl)
        hdr.addStretch()
        val_lbl = QLabel()
        val_lbl.setStyleSheet("color: #FAFAFA; font-size: 11px; font-weight: 600;")
        hdr.addWidget(val_lbl)
        parent_layout.addLayout(hdr)

        slider = NonScrollSlider(min_v, max_v, min_v)

        def on_live(v):
            val_lbl.setText(f"{v}{unit}")
            if not self._slider_undo_pushed:
                self.before_mutate.emit()
                self._slider_undo_pushed = True
            stored = round(v / scale_div, 3) if scale_div != 1.0 else v
            self._apply_field(field, stored, save=False, push_undo=False)

        def on_release():
            self._slider_undo_pushed = False
            ConfigManager.save()
            events.config_changed.emit(ConfigManager.load())

        slider.valueChanged.connect(on_live)
        slider.sliderReleased.connect(on_release)
        parent_layout.addWidget(slider)
        return lbl, val_lbl, slider

    # ── Binding & Data Loading ─────────────────────────────────────────────

    def cancel_bind(self):
        if self._binding_key:
            try:
                events.key_pressed.disconnect(self._on_bind_key)
            except Exception:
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

        # Header title
        if is_batch:
            self.lbl_editing.setText(Trans.t("batch_editing_title", "批量编辑 ({n} 个按键)").format(n=len(targets)))
        else:
            name = primary.get("nickname") or primary.get("display_name", "Key")
            self.lbl_editing.setText(f"{Trans.t('editing_title', '正在编辑: ')}{name}")

        # Show/hide contextual sections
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

        # Populate values from primary key with signals blocked
        self._populate_controls(primary, has_viz)
        self.update_geometry_in_parent()
        self.show()
        self.raise_()

    def _populate_controls(self, k: dict, has_viz: bool):
        def _set(widget, fn, val):
            widget.blockSignals(True)
            fn(val)
            widget.blockSignals(False)

        _set(self.edit_key_code, self.edit_key_code.setText, k.get("key_code", ""))
        _set(self.edit_nickname, self.edit_nickname.setText, k.get("nickname", ""))

        self.btn_bg_color.set_color(k.get("bg_color", [30, 30, 60, 180]))
        self.btn_rain_color.set_color(k.get("rain_color", [255, 255, 255, 160]))
        self.btn_border_color.set_color(k.get("border_color", [255, 255, 255, 255]))
        self.btn_text_color.set_color(k.get("text_color", [255, 255, 255, 255]))

        sliders = [
            (self.slider_display_width, self.val_display_width, int(k.get("display_width", k.get("width", 60))), "px"),
            (self.slider_display_height, self.val_display_height, int(k.get("display_height", k.get("height", 60))), "px"),
            (self.slider_border_width, self.val_border_width, int(k.get("border_width", 2)), "px"),
            (self.slider_corner_radius, self.val_corner_radius, int(k.get("corner_radius", 10)), "px"),
            (self.slider_press_scale, self.val_press_scale, int(round(k.get("press_scale", 0.92) * 100)), "%"),
            (self.slider_text_size, self.val_text_size, int(k.get("font_size", 16)), "pt"),
            (self.slider_text_offset_y, self.val_text_offset_y, int(k.get("text_offset_y", 0)), "px"),
            (self.slider_counter_size, self.val_counter_size, int(k.get("counter_size", 14)), "pt"),
            (self.slider_counter_offset_x, self.val_counter_offset_x, int(k.get("counter_offset_x", 0)), "px"),
            (self.slider_counter_offset_y, self.val_counter_offset_y, int(k.get("counter_offset_y", 20)), "px"),
            (self.slider_rain_offset_y, self.val_rain_offset_y, int(k.get("rain_offset_y", 0)), "px"),
            (self.slider_rain_thickness, self.val_rain_thickness, int(k.get("rain_thickness", 0)), "px"),
            (self.slider_key_layer, self.val_key_layer, int(k.get("key_layer", 0)), ""),
            (self.slider_rain_layer, self.val_rain_layer, int(k.get("rain_layer", 0)), ""),
        ]
        for s, lbl, val, unit in sliders:
            _set(s, s.setValue, val)
            lbl.setText(f"{val}{unit}")

        _set(self.chk_text_bold, self.chk_text_bold.setChecked, bool(k.get("font_bold", True)))
        _set(self.chk_show_counter, self.chk_show_counter.setChecked, bool(k.get("show_counter", False)))
        _set(self.chk_counter_autofit, self.chk_counter_autofit.setChecked, bool(k.get("counter_autofit", False)))
        _set(self.chk_simulate_press, self.chk_simulate_press.setChecked, bool(k.get("simulate_press", False)))

        if has_viz:
            self.btn_viz_color_start.set_color(k.get("viz_color_start", [108, 99, 255, 220]))
            self.btn_viz_color_end.set_color(k.get("viz_color_end", [255, 80, 120, 220]))
            viz_sliders = [
                (self.slider_viz_bar_count, self.val_viz_bar_count, int(k.get("viz_bar_count", 16)), ""),
                (self.slider_viz_max_height, self.val_viz_max_height, int(k.get("viz_max_height", 80)), "%"),
                (self.slider_viz_bar_gap, self.val_viz_bar_gap, int(k.get("viz_bar_gap", 2)), "px"),
                (self.slider_viz_smoothing, self.val_viz_smoothing, int(k.get("viz_smoothing", 60)), "%"),
            ]
            for s, lbl, val, unit in viz_sliders:
                _set(s, s.setValue, val)
                lbl.setText(f"{val}{unit}")

            _set(self.chk_viz_mirror, self.chk_viz_mirror.setChecked, bool(k.get("viz_mirror", False)))
            _set(self.chk_viz_show_peaks, self.chk_viz_show_peaks.setChecked, bool(k.get("viz_show_peaks", True)))
            _set(self.chk_viz_monstercat, self.chk_viz_monstercat.setChecked, bool(k.get("viz_monstercat", True)))
            _set(self.chk_viz_show_name, self.chk_viz_show_name.setChecked, bool(k.get("viz_show_name", True)))

            viz_style = k.get("viz_style", "bars")
            style_idx = self.combo_viz_style.findData(viz_style)
            _set(self.combo_viz_style, self.combo_viz_style.setCurrentIndex, max(0, style_idx))

            self._populate_viz_source_combo()
            src = k.get("viz_source", "kps")
            dev_name = k.get("viz_device_name", "default")
            self.combo_viz_source.blockSignals(True)
            if src == "kps":
                self.combo_viz_source.setCurrentIndex(0)
            else:
                idx = self.combo_viz_source.findData(dev_name)
                if idx >= 1:
                    self.combo_viz_source.setCurrentIndex(idx)
                else:
                    self.combo_viz_source.addItem(f"{dev_name} (Offline)", dev_name)
                    self.combo_viz_source.setCurrentIndex(self.combo_viz_source.count() - 1)
            self.combo_viz_source.blockSignals(False)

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
        self.combo_viz_source.blockSignals(True)
        selected_data = self.combo_viz_source.currentData()
        self.combo_viz_source.clear()
        self.combo_viz_source.addItem(Trans.t("viz_source_kps", "KPS 点击数据"), "kps")

        from core.audio_capture import AudioCapture
        for d in AudioCapture.get_loopback_devices():
            self.combo_viz_source.addItem(d["name"], d["name"])

        if selected_data is not None:
            idx = self.combo_viz_source.findData(selected_data)
            if idx >= 0:
                self.combo_viz_source.setCurrentIndex(idx)
        self.combo_viz_source.blockSignals(False)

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
            except Exception:
                pass

    def retranslate_ui(self):
        self.group_basic.setTitle(Trans.t("group_basic", "基本信息"))
        self.group_colors.setTitle(Trans.t("colors_group", "颜色"))
        self.group_shape.setTitle(Trans.t("group_shape", "尺寸与圆角"))
        self.group_text_counter.setTitle(Trans.t("group_text_counter", "文字与计数"))
        self.group_rain_effect.setTitle(Trans.t("group_rain_effect", "键雨效果"))
        self.group_layers.setTitle(Trans.t("group_layers", "图层层级"))
        self.group_visualizer.setTitle(Trans.t("group_visualizer", "可视化均衡器"))

        self.lbl_key_code.setText(Trans.t("key_code", "触发键码"))
        self.lbl_nickname.setText(Trans.t("nickname", "昵称"))
        self.btn_bind.setText(Trans.t("listening") if self._binding_key else Trans.t("bind", "绑定"))

        self.lbl_bg_color.setText(Trans.t("bg_color_short", "背景"))
        self.lbl_rain_color.setText(Trans.t("rain_color_short", "键雨"))
        self.lbl_border_color.setText(Trans.t("border_color_short", "边框"))
        self.lbl_text_color.setText(Trans.t("text_color_short", "文字"))

        self.lbl_display_width.setText(Trans.t("display_width", "显示宽度"))
        self.lbl_display_height.setText(Trans.t("display_height", "显示高度"))
        self.lbl_border_width.setText(Trans.t("border_width", "边框粗细"))
        self.lbl_corner_radius.setText(Trans.t("corner_radius", "圆角大小"))
        self.lbl_press_scale.setText(Trans.t("press_scale", "按压缩放"))

        self.lbl_text_size.setText(Trans.t("text_size", "文字大小"))
        self.lbl_text_offset_y.setText(Trans.t("text_offset_y", "文字垂直偏移"))
        self.lbl_counter_size.setText(Trans.t("counter_size", "次数文字大小"))
        self.lbl_counter_offset_x.setText(Trans.t("counter_offset_x", "次数水平偏移"))
        self.lbl_counter_offset_y.setText(Trans.t("counter_offset_y", "次数垂直偏移"))
        self.chk_text_bold.setText(Trans.t("text_bold", "文字加粗"))
        self.chk_show_counter.setText(Trans.t("show_counter", "显示按压次数"))
        self.chk_counter_autofit.setText(Trans.t("counter_autofit", "次数自适应大小"))
        self.chk_simulate_press.setText(Trans.t("simulate_press_effect", "更新时模拟按下效果"))
        self.btn_reset_counter.setText(Trans.t("reset_counter", "计数清零"))

        self.lbl_rain_offset_y.setText(Trans.t("rain_offset_y", "键雨垂直偏移"))
        self.lbl_rain_thickness.setText(Trans.t("rain_thickness", "键雨粗细微调"))
        self.lbl_key_layer.setText(Trans.t("key_layer", "按键图层"))
        self.lbl_rain_layer.setText(Trans.t("rain_layer", "键雨图层"))

        self.lbl_viz_source.setText(Trans.t("viz_source", "数据来源"))
        self.lbl_viz_style.setText(Trans.t("viz_style", "频谱样式"))
        self.combo_viz_style.setItemText(0, Trans.t("viz_style_bars", "经典柱状 (Bars)"))
        self.combo_viz_style.setItemText(1, Trans.t("viz_style_wave", "丝滑曲线 (Wave)"))
        self.combo_viz_style.setItemText(2, Trans.t("viz_style_led", "分段霓虹 (LED)"))
        self.lbl_viz_color_start.setText(Trans.t("viz_color_start", "低频色"))
        self.lbl_viz_color_end.setText(Trans.t("viz_color_end", "高频色"))
        self.lbl_viz_bar_count.setText(Trans.t("viz_bar_count", "柱数量"))
        self.lbl_viz_max_height.setText(Trans.t("viz_max_height", "最大高度"))
        self.lbl_viz_bar_gap.setText(Trans.t("viz_bar_gap", "柱间距"))
        self.lbl_viz_smoothing.setText(Trans.t("viz_smoothing", "平滑度"))
        self.chk_viz_mirror.setText(Trans.t("viz_mirror", "镜像对称显示"))
        self.chk_viz_show_peaks.setText(Trans.t("viz_show_peaks", "显示峰值浮标 (Peak Hold)"))
        self.chk_viz_monstercat.setText(Trans.t("viz_monstercat", "Monstercat 丝滑波形"))
        self.chk_viz_show_name.setText(Trans.t("viz_show_name", "显示键名文字"))
        if self.combo_viz_source.count() > 0:
            self.combo_viz_source.setItemText(0, Trans.t("viz_source_kps", "KPS 点击数据"))

        self.btn_delete_key.setText(Trans.t("delete_key", "删除按键"))

        if self.isVisible() and self._target_ids:
            self.load_keys(self._target_ids)
