from PyQt6.QtWidgets import (
    QWidget, QVBoxLayout, QHBoxLayout, QLabel, QGroupBox,
    QPushButton, QCheckBox, QScrollArea
)
from PyQt6.QtCore import Qt, pyqtSignal
from widgets.smooth_slider import SmoothSlider
from core.i18n import Trans


class SidebarPanel(QScrollArea):
    listener_toggled = pyqtSignal(bool)
    rain_toggled = pyqtSignal(bool)
    rain_speed_changed = pyqtSignal(int, bool)  # (value, save_to_disk)
    rain_fade_toggled = pyqtSignal(bool)
    grid_toggled = pyqtSignal(bool)
    grid_size_changed = pyqtSignal(int)
    editor_key_size_changed = pyqtSignal(int)
    key_spacing_changed = pyqtSignal(int, bool)  # (value, save_to_disk)
    add_key_clicked = pyqtSignal()
    select_profile_clicked = pyqtSignal()

    def __init__(self, config: dict, listener_running: bool, parent=None):
        super().__init__(parent)
        self.setWidgetResizable(True)
        self.setMinimumWidth(240)
        self.setMaximumWidth(360)
        self.setStyleSheet("""
            SidebarPanel QGroupBox {
                margin-top: 0px;
                padding: 12px;
            }
        """)

        content = QWidget()
        layout = QVBoxLayout(content)
        layout.setContentsMargins(2, 2, 6, 2)
        layout.setSpacing(12)

        # ── General ────────────────────────────────────────────
        self.group_general = QGroupBox()
        vbox_general = QVBoxLayout(self.group_general)
        vbox_general.setSpacing(8)

        self.chk_listen = QCheckBox()
        self.chk_listen.setChecked(listener_running)
        self.chk_listen.toggled.connect(self.listener_toggled.emit)
        vbox_general.addWidget(self.chk_listen)
        layout.addWidget(self.group_general)

        # ── Rain Effect ────────────────────────────────────────
        self.group_rain = QGroupBox()
        vbox_rain = QVBoxLayout(self.group_rain)
        vbox_rain.setSpacing(8)

        rain_cfg = config.get("rain", {})
        self.chk_rain = QCheckBox()
        self.chk_rain.setChecked(rain_cfg.get("enabled", True))
        self.chk_rain.toggled.connect(self.rain_toggled.emit)
        vbox_rain.addWidget(self.chk_rain)

        rain_speed_val = rain_cfg.get("speed_up", 6)
        self.lbl_rain_speed, self.lbl_rain_speed_val, self.slider_rain_speed = self._add_slider_row(
            vbox_rain, 1, 30, rain_speed_val
        )
        self.slider_rain_speed.valueChanged.connect(self._on_rain_speed_live)
        self.slider_rain_speed.sliderReleased.connect(
            lambda: self.rain_speed_changed.emit(self.slider_rain_speed.value(), True)
        )

        self.chk_rain_fade = QCheckBox()
        self.chk_rain_fade.setChecked(rain_cfg.get("fade_enabled", True))
        self.chk_rain_fade.toggled.connect(self.rain_fade_toggled.emit)
        vbox_rain.addWidget(self.chk_rain_fade)
        layout.addWidget(self.group_rain)

        # ── Display & Canvas ───────────────────────────────────
        self.group_display = QGroupBox()
        vbox_display = QVBoxLayout(self.group_display)
        vbox_display.setSpacing(8)

        dw_cfg = config.get("display_window", {})
        self.chk_grid = QCheckBox()
        self.chk_grid.setChecked(dw_cfg.get("grid_visible", True))
        self.chk_grid.toggled.connect(self.grid_toggled.emit)
        vbox_display.addWidget(self.chk_grid)

        grid_val = max(1, dw_cfg.get("grid_size", 2))
        self.lbl_grid_size, self.lbl_grid_val, self.slider_grid = self._add_slider_row(
            vbox_display, 1, 10, grid_val
        )
        self.slider_grid.valueChanged.connect(lambda v: self.lbl_grid_val.setText(str(v)))
        self.slider_grid.sliderReleased.connect(
            lambda: self.grid_size_changed.emit(self.slider_grid.value())
        )

        eks_val = dw_cfg.get("editor_key_size", 60)
        self.lbl_editor_key_size, self.lbl_editor_key_size_val, self.slider_editor_key_size = self._add_slider_row(
            vbox_display, 30, 120, eks_val
        )
        self.slider_editor_key_size.valueChanged.connect(lambda v: self.lbl_editor_key_size_val.setText(f"{v}px"))
        self.slider_editor_key_size.sliderReleased.connect(
            lambda: self.editor_key_size_changed.emit(self.slider_editor_key_size.value())
        )

        ks_val = dw_cfg.get("key_spacing", 0)
        self.lbl_key_spacing, self.lbl_key_spacing_val, self.slider_key_spacing = self._add_slider_row(
            vbox_display, -20, 20, ks_val
        )
        self.slider_key_spacing.valueChanged.connect(self._on_key_spacing_live)
        self.slider_key_spacing.sliderReleased.connect(
            lambda: self.key_spacing_changed.emit(self.slider_key_spacing.value(), True)
        )
        layout.addWidget(self.group_display)

        # ── Action Buttons ─────────────────────────────────────
        self.btn_add_key = QPushButton()
        self.btn_add_key.setProperty("primary", True)
        self.btn_add_key.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_add_key.setMinimumHeight(38)
        self.btn_add_key.clicked.connect(self.add_key_clicked.emit)
        layout.addWidget(self.btn_add_key)

        self.btn_select_profile = QPushButton()
        self.btn_select_profile.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_select_profile.setMinimumHeight(36)
        self.btn_select_profile.clicked.connect(self.select_profile_clicked.emit)
        layout.addWidget(self.btn_select_profile)

        layout.addStretch()
        self.setWidget(content)

    def _add_slider_row(self, parent_layout: QVBoxLayout, min_v: int, max_v: int, default_v: int):
        row = QHBoxLayout()
        row.setContentsMargins(0, 2, 0, 0)
        lbl = QLabel()
        lbl.setProperty("muted", True)
        row.addWidget(lbl)
        row.addStretch()
        val_lbl = QLabel(str(default_v))
        val_lbl.setStyleSheet("color: #FAFAFA; font-size: 12px; font-weight: 600;")
        row.addWidget(val_lbl)
        parent_layout.addLayout(row)

        slider = SmoothSlider(min_v, max_v, default_v)
        parent_layout.addWidget(slider)
        return lbl, val_lbl, slider

    def _on_rain_speed_live(self, val: int):
        self.lbl_rain_speed_val.setText(str(val))
        self.rain_speed_changed.emit(val, False)

    def _on_key_spacing_live(self, val: int):
        self.lbl_key_spacing_val.setText(f"{val}px")
        self.key_spacing_changed.emit(val, False)

    def sync_from_config(self, config: dict, listener_running: bool):
        dw = config.get("display_window", {})
        rain = config.get("rain", {})

        for w in (
            self.chk_listen, self.chk_rain, self.slider_rain_speed, self.chk_rain_fade,
            self.chk_grid, self.slider_grid, self.slider_editor_key_size, self.slider_key_spacing,
        ):
            w.blockSignals(True)

        self.chk_listen.setChecked(listener_running)
        self.chk_rain.setChecked(rain.get("enabled", True))
        rs = rain.get("speed_up", 6)
        self.slider_rain_speed.setValue(rs)
        self.lbl_rain_speed_val.setText(str(rs))
        self.chk_rain_fade.setChecked(rain.get("fade_enabled", True))

        self.chk_grid.setChecked(dw.get("grid_visible", True))
        gs = max(1, dw.get("grid_size", 2))
        self.slider_grid.setValue(gs)
        self.lbl_grid_val.setText(str(gs))

        eks = dw.get("editor_key_size", 60)
        self.slider_editor_key_size.setValue(eks)
        self.lbl_editor_key_size_val.setText(f"{eks}px")

        ks = dw.get("key_spacing", 0)
        self.slider_key_spacing.setValue(ks)
        self.lbl_key_spacing_val.setText(f"{ks}px")

        for w in (
            self.chk_listen, self.chk_rain, self.slider_rain_speed, self.chk_rain_fade,
            self.chk_grid, self.slider_grid, self.slider_editor_key_size, self.slider_key_spacing,
        ):
            w.blockSignals(False)

    def retranslate_ui(self):
        self.group_general.setTitle("")
        self.chk_listen.setText(Trans.t("enable_listener", "启用按键监听"))

        self.group_rain.setTitle("")
        self.chk_rain.setText(Trans.t("enable_rain", "启用键雨"))
        self.lbl_rain_speed.setText(Trans.t("rain_speed", "键雨速度"))
        self.chk_rain_fade.setText(Trans.t("rain_fade", "上升时渐隐"))

        self.group_display.setTitle("")
        self.chk_grid.setText(Trans.t("show_grid", "在编辑器显示网格"))
        self.lbl_grid_size.setText(Trans.t("grid_size", "网格吸附密度"))
        self.lbl_editor_key_size.setText(Trans.t("editor_key_size", "画布缩放基准"))
        self.lbl_key_spacing.setText(Trans.t("key_spacing", "按键间距微调"))

        self.lbl_editor_key_size_val.setText(f"{self.slider_editor_key_size.value()}px")
        self.lbl_key_spacing_val.setText(f"{self.slider_key_spacing.value()}px")

        self.btn_add_key.setText(f"＋  {Trans.t('add_key', '添加按键')}")
        self.btn_select_profile.setText(Trans.t("select_profile", "配置文件管理"))
