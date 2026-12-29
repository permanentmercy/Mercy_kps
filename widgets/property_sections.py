"""Section builders, population, and retranslation helpers for DraggablePropertyPanel."""

from PyQt6.QtCore import Qt
from PyQt6.QtWidgets import (
    QCheckBox,
    QComboBox,
    QGroupBox,
    QHBoxLayout,
    QLabel,
    QLineEdit,
    QPushButton,
    QVBoxLayout,
    QWidget,
)

from core.config_manager import ConfigManager
from core.events import events
from core.i18n import Trans
from core.theme import set_style_props
from widgets.color_button import ColorButton
from widgets.key_renderers import resolve_pressed_bg_color
from widgets.ui_kit import create_slider_row


def _set_blocked(widget, setter, value) -> None:
    widget.blockSignals(True)
    try:
        setter(value)
    finally:
        widget.blockSignals(False)


def make_color_row(slot):
    row = QWidget()
    hbox = QHBoxLayout(row)
    hbox.setContentsMargins(0, 0, 0, 0)
    hbox.setSpacing(8)
    lbl = QLabel()
    lbl.setFixedWidth(56)
    set_style_props(lbl, role="muted")
    hbox.addWidget(lbl)
    btn = ColorButton()
    btn.colorChanged.connect(slot)
    hbox.addWidget(btn, 1)
    return row, lbl, btn


def make_slider_row(
    panel,
    parent_layout: QVBoxLayout,
    min_v: int,
    max_v: int,
    field: str,
    unit: str,
    scale_div: float = 1.0,
):
    lbl, val_lbl, slider = create_slider_row(parent_layout, min_v, max_v, min_v, unit)

    def on_live(v):
        val_lbl.setText(f"{v}{unit}")
        if not panel._slider_undo_pushed:
            panel.before_mutate.emit()
            panel._slider_undo_pushed = True
        stored = round(v / scale_div, 3) if scale_div != 1.0 else v
        panel._apply_field(field, stored, save=False, push_undo=False)

    def on_release():
        panel._slider_undo_pushed = False
        ConfigManager.save()
        events.config_changed.emit(ConfigManager.load())

    slider.valueChanged.connect(on_live)
    slider.sliderReleased.connect(on_release)
    return lbl, val_lbl, slider


def build_basic_group(panel) -> QGroupBox:
    panel.group_basic = QGroupBox()
    vb_basic = QVBoxLayout(panel.group_basic)
    vb_basic.setSpacing(8)

    panel.widget_key_code = QWidget()
    hb_code = QHBoxLayout(panel.widget_key_code)
    hb_code.setContentsMargins(0, 0, 0, 0)
    hb_code.setSpacing(6)
    panel.lbl_key_code = QLabel()
    panel.lbl_key_code.setFixedWidth(56)
    set_style_props(panel.lbl_key_code, role="muted")
    hb_code.addWidget(panel.lbl_key_code)
    panel.edit_key_code = QLineEdit()
    panel.edit_key_code.textChanged.connect(panel._on_key_code_changed)
    hb_code.addWidget(panel.edit_key_code, 1)
    panel.btn_bind = QPushButton()
    panel.btn_bind.setCursor(Qt.CursorShape.PointingHandCursor)
    panel.btn_bind.setFixedWidth(68)
    panel.btn_bind.clicked.connect(panel._start_bind)
    hb_code.addWidget(panel.btn_bind)
    vb_basic.addWidget(panel.widget_key_code)

    panel.widget_nickname = QWidget()
    hb_nick = QHBoxLayout(panel.widget_nickname)
    hb_nick.setContentsMargins(0, 0, 0, 0)
    hb_nick.setSpacing(6)
    panel.lbl_nickname = QLabel()
    panel.lbl_nickname.setFixedWidth(56)
    set_style_props(panel.lbl_nickname, role="muted")
    hb_nick.addWidget(panel.lbl_nickname)
    panel.edit_nickname = QLineEdit()
    panel.edit_nickname.setPlaceholderText("...")
    panel.edit_nickname.textChanged.connect(panel._on_nickname_changed)
    hb_nick.addWidget(panel.edit_nickname, 1)
    vb_basic.addWidget(panel.widget_nickname)
    return panel.group_basic


def build_colors_group(panel) -> QGroupBox:
    panel.group_colors = QGroupBox()
    vb_colors = QVBoxLayout(panel.group_colors)
    vb_colors.setSpacing(7)
    panel.row_bg_color, panel.lbl_bg_color, panel.btn_bg_color = make_color_row(
        lambda c: panel._apply_field("bg_color", c, save=True, push_undo=True)
    )
    panel.row_pressed_bg_color, panel.lbl_pressed_bg_color, panel.btn_pressed_bg_color = make_color_row(
        lambda c: panel._apply_field("pressed_bg_color", c, save=True, push_undo=True)
    )
    panel.row_rain_color, panel.lbl_rain_color, panel.btn_rain_color = make_color_row(
        lambda c: panel._apply_field("rain_color", c, save=True, push_undo=True)
    )
    panel.row_border_color, panel.lbl_border_color, panel.btn_border_color = make_color_row(
        lambda c: panel._apply_field("border_color", c, save=True, push_undo=True)
    )
    panel.row_text_color, panel.lbl_text_color, panel.btn_text_color = make_color_row(
        lambda c: panel._apply_field("text_color", c, save=True, push_undo=True)
    )
    for row in (
        panel.row_bg_color,
        panel.row_pressed_bg_color,
        panel.row_rain_color,
        panel.row_border_color,
        panel.row_text_color,
    ):
        vb_colors.addWidget(row)
    return panel.group_colors


def build_shape_group(panel) -> QGroupBox:
    panel.group_shape = QGroupBox()
    vb_shape = QVBoxLayout(panel.group_shape)
    vb_shape.setSpacing(6)
    panel.lbl_display_width, panel.val_display_width, panel.slider_display_width = make_slider_row(
        panel, vb_shape, 10, 1500, "display_width", "px"
    )
    panel.lbl_display_height, panel.val_display_height, panel.slider_display_height = make_slider_row(
        panel, vb_shape, 10, 300, "display_height", "px"
    )
    panel.lbl_border_width, panel.val_border_width, panel.slider_border_width = make_slider_row(
        panel, vb_shape, 0, 10, "border_width", "px"
    )
    panel.lbl_corner_radius, panel.val_corner_radius, panel.slider_corner_radius = make_slider_row(
        panel, vb_shape, 0, 30, "corner_radius", "px"
    )
    panel.lbl_press_scale, panel.val_press_scale, panel.slider_press_scale = make_slider_row(
        panel, vb_shape, 50, 120, "press_scale", "%", scale_div=100.0
    )
    return panel.group_shape


def build_text_counter_group(panel) -> QGroupBox:
    panel.group_text_counter = QGroupBox()
    vb_tc = QVBoxLayout(panel.group_text_counter)
    vb_tc.setSpacing(6)
    panel.lbl_text_size, panel.val_text_size, panel.slider_text_size = make_slider_row(
        panel, vb_tc, 8, 48, "font_size", "pt"
    )
    panel.lbl_text_offset_y, panel.val_text_offset_y, panel.slider_text_offset_y = make_slider_row(
        panel, vb_tc, -50, 50, "text_offset_y", "px"
    )
    panel.lbl_counter_size, panel.val_counter_size, panel.slider_counter_size = make_slider_row(
        panel, vb_tc, 8, 64, "counter_size", "pt"
    )
    panel.lbl_counter_offset_x, panel.val_counter_offset_x, panel.slider_counter_offset_x = make_slider_row(
        panel, vb_tc, -100, 100, "counter_offset_x", "px"
    )
    panel.lbl_counter_offset_y, panel.val_counter_offset_y, panel.slider_counter_offset_y = make_slider_row(
        panel, vb_tc, -100, 100, "counter_offset_y", "px"
    )

    panel.chk_text_bold = QCheckBox()
    panel.chk_text_bold.toggled.connect(lambda v: panel._apply_field("font_bold", v, save=True, push_undo=True))
    vb_tc.addWidget(panel.chk_text_bold)

    panel.chk_show_counter = QCheckBox()
    panel.chk_show_counter.toggled.connect(lambda v: panel._apply_field("show_counter", v, save=True, push_undo=True))
    vb_tc.addWidget(panel.chk_show_counter)

    panel.chk_counter_autofit = QCheckBox()
    panel.chk_counter_autofit.toggled.connect(lambda v: panel._apply_field("counter_autofit", v, save=True, push_undo=True))
    vb_tc.addWidget(panel.chk_counter_autofit)

    panel.chk_simulate_press = QCheckBox()
    panel.chk_simulate_press.toggled.connect(lambda v: panel._apply_field("simulate_press", v, save=True, push_undo=True))
    vb_tc.addWidget(panel.chk_simulate_press)

    panel.btn_reset_counter = QPushButton()
    panel.btn_reset_counter.setCursor(Qt.CursorShape.PointingHandCursor)
    panel.btn_reset_counter.clicked.connect(panel._reset_counters)
    vb_tc.addWidget(panel.btn_reset_counter)
    return panel.group_text_counter


def build_rain_effect_group(panel) -> QGroupBox:
    panel.group_rain_effect = QGroupBox()
    vb_re = QVBoxLayout(panel.group_rain_effect)
    vb_re.setSpacing(6)
    panel.lbl_rain_offset_y, panel.val_rain_offset_y, panel.slider_rain_offset_y = make_slider_row(
        panel, vb_re, -200, 200, "rain_offset_y", "px"
    )
    panel.lbl_rain_thickness, panel.val_rain_thickness, panel.slider_rain_thickness = make_slider_row(
        panel, vb_re, -50, 50, "rain_thickness", "px"
    )
    return panel.group_rain_effect


def build_layers_group(panel) -> QGroupBox:
    panel.group_layers = QGroupBox()
    vb_lay = QVBoxLayout(panel.group_layers)
    vb_lay.setSpacing(6)
    panel.lbl_key_layer, panel.val_key_layer, panel.slider_key_layer = make_slider_row(
        panel, vb_lay, 0, 5, "key_layer", ""
    )
    panel.widget_rain_layer = QWidget()
    vb_rl = QVBoxLayout(panel.widget_rain_layer)
    vb_rl.setContentsMargins(0, 0, 0, 0)
    vb_rl.setSpacing(4)
    panel.lbl_rain_layer, panel.val_rain_layer, panel.slider_rain_layer = make_slider_row(
        panel, vb_rl, 0, 5, "rain_layer", ""
    )
    vb_lay.addWidget(panel.widget_rain_layer)
    return panel.group_layers


def build_visualizer_group(panel) -> QGroupBox:
    panel.group_visualizer = QGroupBox()
    vb_viz = QVBoxLayout(panel.group_visualizer)
    vb_viz.setSpacing(7)

    row_src = QHBoxLayout()
    row_src.setSpacing(8)
    panel.lbl_viz_source = QLabel()
    panel.lbl_viz_source.setFixedWidth(56)
    set_style_props(panel.lbl_viz_source, role="muted")
    row_src.addWidget(panel.lbl_viz_source)
    panel.combo_viz_source = QComboBox()
    panel.combo_viz_source.wheelEvent = lambda e: e.ignore()
    panel.combo_viz_source.currentIndexChanged.connect(panel._on_viz_source_changed)
    row_src.addWidget(panel.combo_viz_source, 1)
    vb_viz.addLayout(row_src)

    row_style = QHBoxLayout()
    row_style.setSpacing(8)
    panel.lbl_viz_style = QLabel()
    panel.lbl_viz_style.setFixedWidth(56)
    set_style_props(panel.lbl_viz_style, role="muted")
    row_style.addWidget(panel.lbl_viz_style)
    panel.combo_viz_style = QComboBox()
    panel.combo_viz_style.wheelEvent = lambda e: e.ignore()
    panel.combo_viz_style.addItem("", "bars")
    panel.combo_viz_style.addItem("", "wave")
    panel.combo_viz_style.addItem("", "led")
    panel.combo_viz_style.currentIndexChanged.connect(
        lambda idx: panel._apply_field("viz_style", panel.combo_viz_style.itemData(idx) or "bars", save=True, push_undo=True)
    )
    row_style.addWidget(panel.combo_viz_style, 1)
    vb_viz.addLayout(row_style)

    panel.row_viz_c1, panel.lbl_viz_color_start, panel.btn_viz_color_start = make_color_row(
        lambda c: panel._apply_field("viz_color_start", c, save=True, push_undo=True)
    )
    panel.row_viz_c2, panel.lbl_viz_color_end, panel.btn_viz_color_end = make_color_row(
        lambda c: panel._apply_field("viz_color_end", c, save=True, push_undo=True)
    )
    vb_viz.addWidget(panel.row_viz_c1)
    vb_viz.addWidget(panel.row_viz_c2)

    panel.lbl_viz_bar_count, panel.val_viz_bar_count, panel.slider_viz_bar_count = make_slider_row(
        panel, vb_viz, 4, 64, "viz_bar_count", ""
    )
    panel.lbl_viz_max_height, panel.val_viz_max_height, panel.slider_viz_max_height = make_slider_row(
        panel, vb_viz, 10, 100, "viz_max_height", "%"
    )
    panel.lbl_viz_bar_gap, panel.val_viz_bar_gap, panel.slider_viz_bar_gap = make_slider_row(
        panel, vb_viz, 0, 8, "viz_bar_gap", "px"
    )
    panel.lbl_viz_smoothing, panel.val_viz_smoothing, panel.slider_viz_smoothing = make_slider_row(
        panel, vb_viz, 0, 95, "viz_smoothing", "%"
    )

    panel.chk_viz_mirror = QCheckBox()
    panel.chk_viz_mirror.toggled.connect(lambda v: panel._apply_field("viz_mirror", v, save=True, push_undo=True))
    vb_viz.addWidget(panel.chk_viz_mirror)

    panel.chk_viz_show_peaks = QCheckBox()
    panel.chk_viz_show_peaks.toggled.connect(lambda v: panel._apply_field("viz_show_peaks", v, save=True, push_undo=True))
    vb_viz.addWidget(panel.chk_viz_show_peaks)

    panel.chk_viz_monstercat = QCheckBox()
    panel.chk_viz_monstercat.toggled.connect(lambda v: panel._apply_field("viz_monstercat", v, save=True, push_undo=True))
    vb_viz.addWidget(panel.chk_viz_monstercat)

    panel.chk_viz_show_name = QCheckBox()
    panel.chk_viz_show_name.toggled.connect(lambda v: panel._apply_field("viz_show_name", v, save=True, push_undo=True))
    vb_viz.addWidget(panel.chk_viz_show_name)
    return panel.group_visualizer


def populate_viz_source_combo(panel) -> None:
    panel.combo_viz_source.blockSignals(True)
    try:
        selected_data = panel.combo_viz_source.currentData()
        panel.combo_viz_source.clear()
        panel.combo_viz_source.addItem(Trans.t("viz_source_kps", "KPS 点击数据"), "kps")

        from core.audio_capture import AudioCapture

        for d in AudioCapture.get_loopback_devices():
            panel.combo_viz_source.addItem(d["name"], d["name"])

        if selected_data is not None:
            idx = panel.combo_viz_source.findData(selected_data)
            if idx >= 0:
                panel.combo_viz_source.setCurrentIndex(idx)
    finally:
        panel.combo_viz_source.blockSignals(False)


def populate_panel_controls(panel, key_cfg: dict, has_viz: bool) -> None:
    _set_blocked(panel.edit_key_code, panel.edit_key_code.setText, key_cfg.get("key_code", ""))
    _set_blocked(panel.edit_nickname, panel.edit_nickname.setText, key_cfg.get("nickname", ""))

    panel.btn_bg_color.set_color(key_cfg.get("bg_color", [30, 30, 60, 180]))
    panel.btn_pressed_bg_color.set_color(resolve_pressed_bg_color(key_cfg))
    panel.btn_rain_color.set_color(key_cfg.get("rain_color", [255, 255, 255, 160]))
    panel.btn_border_color.set_color(key_cfg.get("border_color", [255, 255, 255, 255]))
    panel.btn_text_color.set_color(key_cfg.get("text_color", [255, 255, 255, 255]))

    sliders = [
        (panel.slider_display_width, panel.val_display_width, int(key_cfg.get("display_width", key_cfg.get("width", 60))), "px"),
        (panel.slider_display_height, panel.val_display_height, int(key_cfg.get("display_height", key_cfg.get("height", 60))), "px"),
        (panel.slider_border_width, panel.val_border_width, int(key_cfg.get("border_width", 2)), "px"),
        (panel.slider_corner_radius, panel.val_corner_radius, int(key_cfg.get("corner_radius", 10)), "px"),
        (panel.slider_press_scale, panel.val_press_scale, int(round(key_cfg.get("press_scale", 0.92) * 100)), "%"),
        (panel.slider_text_size, panel.val_text_size, int(key_cfg.get("font_size", 16)), "pt"),
        (panel.slider_text_offset_y, panel.val_text_offset_y, int(key_cfg.get("text_offset_y", 0)), "px"),
        (panel.slider_counter_size, panel.val_counter_size, int(key_cfg.get("counter_size", 14)), "pt"),
        (panel.slider_counter_offset_x, panel.val_counter_offset_x, int(key_cfg.get("counter_offset_x", 0)), "px"),
        (panel.slider_counter_offset_y, panel.val_counter_offset_y, int(key_cfg.get("counter_offset_y", 20)), "px"),
        (panel.slider_rain_offset_y, panel.val_rain_offset_y, int(key_cfg.get("rain_offset_y", 0)), "px"),
        (panel.slider_rain_thickness, panel.val_rain_thickness, int(key_cfg.get("rain_thickness", 0)), "px"),
        (panel.slider_key_layer, panel.val_key_layer, int(key_cfg.get("key_layer", 0)), ""),
        (panel.slider_rain_layer, panel.val_rain_layer, int(key_cfg.get("rain_layer", 0)), ""),
    ]
    for s, lbl, val, unit in sliders:
        _set_blocked(s, s.setValue, val)
        lbl.setText(f"{val}{unit}")

    _set_blocked(panel.chk_text_bold, panel.chk_text_bold.setChecked, bool(key_cfg.get("font_bold", True)))
    _set_blocked(panel.chk_show_counter, panel.chk_show_counter.setChecked, bool(key_cfg.get("show_counter", False)))
    _set_blocked(panel.chk_counter_autofit, panel.chk_counter_autofit.setChecked, bool(key_cfg.get("counter_autofit", False)))
    _set_blocked(panel.chk_simulate_press, panel.chk_simulate_press.setChecked, bool(key_cfg.get("simulate_press", False)))

    if not has_viz:
        return

    panel.btn_viz_color_start.set_color(key_cfg.get("viz_color_start", [108, 99, 255, 220]))
    panel.btn_viz_color_end.set_color(key_cfg.get("viz_color_end", [255, 80, 120, 220]))
    viz_sliders = [
        (panel.slider_viz_bar_count, panel.val_viz_bar_count, int(key_cfg.get("viz_bar_count", 16)), ""),
        (panel.slider_viz_max_height, panel.val_viz_max_height, int(key_cfg.get("viz_max_height", 80)), "%"),
        (panel.slider_viz_bar_gap, panel.val_viz_bar_gap, int(key_cfg.get("viz_bar_gap", 2)), "px"),
        (panel.slider_viz_smoothing, panel.val_viz_smoothing, int(key_cfg.get("viz_smoothing", 60)), "%"),
    ]
    for s, lbl, val, unit in viz_sliders:
        _set_blocked(s, s.setValue, val)
        lbl.setText(f"{val}{unit}")

    _set_blocked(panel.chk_viz_mirror, panel.chk_viz_mirror.setChecked, bool(key_cfg.get("viz_mirror", False)))
    _set_blocked(panel.chk_viz_show_peaks, panel.chk_viz_show_peaks.setChecked, bool(key_cfg.get("viz_show_peaks", True)))
    _set_blocked(panel.chk_viz_monstercat, panel.chk_viz_monstercat.setChecked, bool(key_cfg.get("viz_monstercat", True)))
    _set_blocked(panel.chk_viz_show_name, panel.chk_viz_show_name.setChecked, bool(key_cfg.get("viz_show_name", True)))

    viz_style = key_cfg.get("viz_style", "bars")
    style_idx = panel.combo_viz_style.findData(viz_style)
    _set_blocked(panel.combo_viz_style, panel.combo_viz_style.setCurrentIndex, max(0, style_idx))

    populate_viz_source_combo(panel)
    src = key_cfg.get("viz_source", "kps")
    dev_name = key_cfg.get("viz_device_name", "default")
    panel.combo_viz_source.blockSignals(True)
    try:
        if src == "kps":
            panel.combo_viz_source.setCurrentIndex(0)
        else:
            idx = panel.combo_viz_source.findData(dev_name)
            if idx >= 1:
                panel.combo_viz_source.setCurrentIndex(idx)
            else:
                panel.combo_viz_source.addItem(f"{dev_name} · Offline", dev_name)
                panel.combo_viz_source.setCurrentIndex(panel.combo_viz_source.count() - 1)
    finally:
        panel.combo_viz_source.blockSignals(False)


def retranslate_panel_sections(panel) -> None:
    panel.group_basic.setTitle(Trans.t("group_basic", "基本信息"))
    panel.group_colors.setTitle(Trans.t("colors_group", "颜色"))
    panel.group_shape.setTitle(Trans.t("group_shape", "尺寸与圆角"))
    panel.group_text_counter.setTitle(Trans.t("group_text_counter", "文字与计数"))
    panel.group_rain_effect.setTitle(Trans.t("group_rain_effect", "键雨效果"))
    panel.group_layers.setTitle(Trans.t("group_layers", "图层层级"))
    panel.group_visualizer.setTitle(Trans.t("group_visualizer", "可视化均衡器"))

    panel.lbl_key_code.setText(Trans.t("key_code", "触发键码"))
    panel.lbl_nickname.setText(Trans.t("nickname", "昵称"))
    panel.btn_bind.setText(Trans.t("listening") if panel._binding_key else Trans.t("bind", "绑定"))

    panel.lbl_bg_color.setText(Trans.t("bg_color_short", "背景"))
    panel.lbl_pressed_bg_color.setText(Trans.t("pressed_bg_color_short", "按下"))
    panel.lbl_rain_color.setText(Trans.t("rain_color_short", "键雨"))
    panel.lbl_border_color.setText(Trans.t("border_color_short", "边框"))
    panel.lbl_text_color.setText(Trans.t("text_color_short", "文字"))

    panel.lbl_display_width.setText(Trans.t("display_width", "显示宽度"))
    panel.lbl_display_height.setText(Trans.t("display_height", "显示高度"))
    panel.lbl_border_width.setText(Trans.t("border_width", "边框粗细"))
    panel.lbl_corner_radius.setText(Trans.t("corner_radius", "圆角大小"))
    panel.lbl_press_scale.setText(Trans.t("press_scale", "按压缩放"))

    panel.lbl_text_size.setText(Trans.t("text_size", "文字大小"))
    panel.lbl_text_offset_y.setText(Trans.t("text_offset_y", "文字垂直偏移"))
    panel.lbl_counter_size.setText(Trans.t("counter_size", "次数文字大小"))
    panel.lbl_counter_offset_x.setText(Trans.t("counter_offset_x", "次数水平偏移"))
    panel.lbl_counter_offset_y.setText(Trans.t("counter_offset_y", "次数垂直偏移"))
    panel.chk_text_bold.setText(Trans.t("text_bold", "文字加粗"))
    panel.chk_show_counter.setText(Trans.t("show_counter", "显示按压次数"))
    panel.chk_counter_autofit.setText(Trans.t("counter_autofit", "次数自适应大小"))
    panel.chk_simulate_press.setText(Trans.t("simulate_press_effect", "更新时模拟按下效果"))
    panel.btn_reset_counter.setText(Trans.t("reset_counter", "计数清零"))

    panel.lbl_rain_offset_y.setText(Trans.t("rain_offset_y", "键雨垂直偏移"))
    panel.lbl_rain_thickness.setText(Trans.t("rain_thickness", "键雨粗细微调"))
    panel.lbl_key_layer.setText(Trans.t("key_layer", "按键图层"))
    panel.lbl_rain_layer.setText(Trans.t("rain_layer", "键雨图层"))

    panel.lbl_viz_source.setText(Trans.t("viz_source", "数据来源"))
    panel.lbl_viz_style.setText(Trans.t("viz_style", "频谱样式"))
    panel.combo_viz_style.setItemText(0, Trans.t("viz_style_bars", "经典柱状"))
    panel.combo_viz_style.setItemText(1, Trans.t("viz_style_wave", "丝滑曲线"))
    panel.combo_viz_style.setItemText(2, Trans.t("viz_style_led", "分段霓虹"))
    panel.lbl_viz_color_start.setText(Trans.t("viz_color_start", "低频色"))
    panel.lbl_viz_color_end.setText(Trans.t("viz_color_end", "高频色"))
    panel.lbl_viz_bar_count.setText(Trans.t("viz_bar_count", "柱数量"))
    panel.lbl_viz_max_height.setText(Trans.t("viz_max_height", "最大高度"))
    panel.lbl_viz_bar_gap.setText(Trans.t("viz_bar_gap", "柱间距"))
    panel.lbl_viz_smoothing.setText(Trans.t("viz_smoothing", "平滑度"))
    panel.chk_viz_mirror.setText(Trans.t("viz_mirror", "镜像对称显示"))
    panel.chk_viz_show_peaks.setText(Trans.t("viz_show_peaks", "显示峰值浮标"))
    panel.chk_viz_monstercat.setText(Trans.t("viz_monstercat", "Monstercat 丝滑波形"))
    panel.chk_viz_show_name.setText(Trans.t("viz_show_name", "显示键名文字"))
    if panel.combo_viz_source.count() > 0:
        panel.combo_viz_source.setItemText(0, Trans.t("viz_source_kps", "KPS 点击数据"))

    panel.btn_delete_key.setText(Trans.t("delete_key", "删除按键"))
