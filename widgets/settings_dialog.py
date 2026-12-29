import os
from PyQt6.QtWidgets import (
    QDialog, QVBoxLayout, QHBoxLayout, QLabel, QPushButton, QWidget,
    QButtonGroup, QCheckBox, QGroupBox, QListWidget, QListWidgetItem, QFileDialog
)
from PyQt6.QtCore import Qt, QEvent
from PyQt6.QtGui import QGuiApplication
from core.config_manager import ConfigManager
from core.events import events
from core.i18n import Trans
from core.window_utils import clamp_to_screens


class SettingsDialog(QDialog):
    def __init__(self, control_win, display_win, parent=None):
        super().__init__(parent)
        self.control_win = control_win
        self.display_win = display_win
        self._filter_installed = False

        self.setWindowTitle(Trans.t("settings", "设置"))
        self.setWindowFlags(Qt.WindowType.FramelessWindowHint | Qt.WindowType.Dialog)
        self.setAttribute(Qt.WidgetAttribute.WA_TranslucentBackground)

        self.setStyleSheet("""
            QDialog { background-color: transparent; }
            #DialogBg {
                background-color: #111114;
                border: 1px solid #27272A;
                border-radius: 14px;
            }
            #DialogBg QGroupBox::title {
                background-color: #111114;
            }
            QLabel#lbl_title {
                font-size: 15px;
                font-weight: 700;
                color: #FAFAFA;
            }
            QLabel.sectionLbl {
                color: #A1A1AA;
                font-size: 12px;
                font-weight: 600;
            }
            QListWidget {
                background-color: #09090B;
                border: 1px solid #222226;
                border-radius: 8px;
                color: #E4E4E7;
                padding: 4px;
                outline: none;
            }
            QListWidget::item {
                border-radius: 5px;
                padding: 6px 10px;
            }
            QListWidget::item:hover { background-color: #18181B; }
            QListWidget::item:selected { background-color: #FAFAFA; color: #09090B; }
            QPushButton#btn_dlg_close {
                background-color: transparent;
                border: none;
                border-radius: 6px;
                color: #71717A;
                font-size: 16px;
                padding: 0;
            }
            QPushButton#btn_dlg_close:hover { background-color: #27272A; color: #FAFAFA; }
        """)

        self.resize(500, 580)
        if parent:
            center = parent.geometry().center()
            sx, sy = clamp_to_screens(
                center.x() - self.width() // 2,
                center.y() - self.height() // 2,
                self.width(),
                self.height(),
            )
            self.move(sx, sy)

        self._is_moving = False
        self._drag_start_pos = None
        self._drag_start_geo = None

        outer_layout = QVBoxLayout(self)
        outer_layout.setContentsMargins(0, 0, 0, 0)

        self.main_wrapper = QWidget(self)
        self.main_wrapper.setObjectName("DialogBg")
        outer_layout.addWidget(self.main_wrapper)

        layout = QVBoxLayout(self.main_wrapper)
        layout.setContentsMargins(20, 16, 20, 18)
        layout.setSpacing(14)

        # Header
        header = QHBoxLayout()
        header.setContentsMargins(0, 0, 0, 0)
        self.lbl_title = QLabel()
        self.lbl_title.setObjectName("lbl_title")
        header.addWidget(self.lbl_title)
        header.addStretch()
        btn_x = QPushButton("×")
        btn_x.setObjectName("btn_dlg_close")
        btn_x.setFixedSize(26, 26)
        btn_x.setCursor(Qt.CursorShape.PointingHandCursor)
        btn_x.clicked.connect(self.reject)
        header.addWidget(btn_x)
        layout.addLayout(header)

        # 1. Language
        self.lbl_lang = QLabel()
        self.lbl_lang.setProperty("class", "sectionLbl")
        layout.addWidget(self.lbl_lang)

        hbox_lang = QHBoxLayout()
        hbox_lang.setSpacing(8)
        self.btn_group_lang = QButtonGroup(self)

        self.btn_zh = QPushButton("简体中文")
        self.btn_zh.setCheckable(True)
        self.btn_zh.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_group_lang.addButton(self.btn_zh, 0)
        hbox_lang.addWidget(self.btn_zh)

        self.btn_en = QPushButton("English")
        self.btn_en.setCheckable(True)
        self.btn_en.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_group_lang.addButton(self.btn_en, 1)
        hbox_lang.addWidget(self.btn_en)

        config = ConfigManager.load()
        (self.btn_zh if Trans.get_language() == "zh_CN" else self.btn_en).setChecked(True)
        self.btn_group_lang.idClicked.connect(self._change_language_btn)
        layout.addLayout(hbox_lang)

        # 2. Monitor
        self.lbl_monitor = QLabel()
        self.lbl_monitor.setProperty("class", "sectionLbl")
        layout.addWidget(self.lbl_monitor)

        hbox_monitor = QHBoxLayout()
        hbox_monitor.setSpacing(8)
        self.btn_group_monitor = QButtonGroup(self)
        self._monitor_buttons = []

        screens = QGuiApplication.screens()
        cur_monitor = config.get("display_window", {}).get("monitor", 0)
        for i, _s in enumerate(screens):
            btn = QPushButton()
            btn.setCheckable(True)
            btn.setCursor(Qt.CursorShape.PointingHandCursor)
            if i == cur_monitor:
                btn.setChecked(True)
            self.btn_group_monitor.addButton(btn, i)
            self._monitor_buttons.append(btn)
            hbox_monitor.addWidget(btn)

        self.btn_group_monitor.idClicked.connect(self._change_monitor)
        layout.addLayout(hbox_monitor)

        # 3. Autostart
        self.chk_autostart = QCheckBox()
        self.chk_autostart.setChecked(config.get("autostart_enabled", False))
        self.chk_autostart.stateChanged.connect(self._toggle_autostart)
        layout.addWidget(self.chk_autostart)

        # 4. Associated Startup
        self.group_associated = QGroupBox()
        vbox_associated = QVBoxLayout(self.group_associated)
        vbox_associated.setSpacing(10)

        self.chk_associated = QCheckBox()
        self.chk_associated.setChecked(config.get("associated_startup_enabled", False))
        self.chk_associated.stateChanged.connect(self._toggle_associated_startup)
        vbox_associated.addWidget(self.chk_associated)

        self.list_apps = QListWidget()
        self.list_apps.setFixedHeight(120)
        vbox_associated.addWidget(self.list_apps)

        hbox_btn = QHBoxLayout()
        hbox_btn.setSpacing(8)
        self.btn_add_app = QPushButton()
        self.btn_add_app.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_add_app.clicked.connect(self._add_associated_app)
        hbox_btn.addWidget(self.btn_add_app)

        self.btn_remove_app = QPushButton()
        self.btn_remove_app.setObjectName("btn_delete")
        self.btn_remove_app.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_remove_app.clicked.connect(self._remove_associated_app)
        hbox_btn.addWidget(self.btn_remove_app)
        vbox_associated.addLayout(hbox_btn)

        self.app_paths = list(config.get("associated_app_paths", []))
        if not self.app_paths and config.get("associated_app_path"):
            self.app_paths = [config.get("associated_app_path")]
        self._populate_app_list()
        layout.addWidget(self.group_associated)

        layout.addStretch()

        self.lbl_power = QLabel("MercyKPS · Monochrome Edition")
        self.lbl_power.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.lbl_power.setStyleSheet("color: #52525B; font-size: 11px;")
        layout.addWidget(self.lbl_power)

        btn_layout = QHBoxLayout()
        btn_layout.addStretch()
        self.btn_close = QPushButton()
        self.btn_close.setProperty("primary", True)
        self.btn_close.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_close.setMinimumWidth(90)
        self.btn_close.clicked.connect(self.reject)
        btn_layout.addWidget(self.btn_close)
        layout.addLayout(btn_layout)

        self.retranslate_ui()

        app = QGuiApplication.instance()
        if app:
            app.installEventFilter(self)
            self._filter_installed = True

    def _remove_global_filter(self):
        if self._filter_installed:
            app = QGuiApplication.instance()
            if app:
                app.removeEventFilter(self)
            self._filter_installed = False

    def done(self, result):
        self._remove_global_filter()
        super().done(result)

    def closeEvent(self, event):
        self._remove_global_filter()
        super().closeEvent(event)

    def retranslate_ui(self):
        self.lbl_title.setText(Trans.t("settings", "设置"))
        self.lbl_lang.setText(Trans.t("language", "语言 / Language"))
        self.lbl_monitor.setText(Trans.t("select_monitor", "选择显示器"))
        for i, btn in enumerate(self._monitor_buttons):
            btn.setText(Trans.t("monitor_label", "Monitor {n}").format(n=i + 1))
        self.chk_autostart.setText(Trans.t("enable_autostart", "开机自启"))
        self.group_associated.setTitle(Trans.t("associated_startup", "关联启动"))
        self.chk_associated.setText(Trans.t("enable_associated", "启用关联启动（即时生效）"))
        self.btn_add_app.setText(Trans.t("add_app", "添加应用"))
        self.btn_remove_app.setText(Trans.t("remove_selected", "删除选中"))
        self.btn_close.setText(Trans.t("close", "关闭"))

    def eventFilter(self, obj, event):
        if isinstance(obj, QWidget) and obj.window() == self:
            if event.type() == QEvent.Type.MouseButtonPress and event.button() == Qt.MouseButton.LeftButton:
                pos = self.mapFromGlobal(event.globalPosition().toPoint())
                if self.main_wrapper.rect().contains(pos) and obj in (self.main_wrapper, self.lbl_title):
                    self._is_moving = True
                    self._drag_start_pos = event.globalPosition()
                    self._drag_start_geo = self.geometry()
                    return True
            elif event.type() == QEvent.Type.MouseMove and self._is_moving:
                delta = event.globalPosition() - self._drag_start_pos
                self.move(self._drag_start_geo.x() + int(delta.x()), self._drag_start_geo.y() + int(delta.y()))
                return True
            elif event.type() == QEvent.Type.MouseButtonRelease and event.button() == Qt.MouseButton.LeftButton:
                if self._is_moving:
                    self._is_moving = False
                    return True
        return super().eventFilter(obj, event)

    def _change_monitor(self, idx):
        screens = QGuiApplication.screens()
        if idx < len(screens):
            geo = screens[idx].geometry()
            self.display_win.move(geo.x() + 100, geo.y() + 100)
            cfg = ConfigManager.load()
            cfg.setdefault("display_window", {})["monitor"] = idx
            cfg["display_window"]["x"] = geo.x() + 100
            cfg["display_window"]["y"] = geo.y() + 100
            ConfigManager.save(cfg, save_profile=False)
            events.config_changed.emit(cfg)

    def _change_language_btn(self, btn_id):
        lang = "zh_CN" if btn_id == 0 else "en_US"
        Trans.set_language(lang)
        cfg = ConfigManager.load()
        cfg["language"] = lang
        ConfigManager.save(cfg, save_profile=False)

        self.retranslate_ui()
        if self.control_win:
            self.control_win.retranslate_ui()
            if hasattr(self.control_win, "grid_canvas") and self.control_win.grid_canvas:
                self.control_win.grid_canvas.update_keys_inplace()

    def _toggle_associated_startup(self, state):
        enabled = state == Qt.CheckState.Checked.value or state == 2
        cfg = ConfigManager.load()
        cfg["associated_startup_enabled"] = enabled
        ConfigManager.save(cfg, save_profile=False)

        autostart = cfg.get("autostart_enabled", False)
        from core.startup_helper import set_windows_startup
        set_windows_startup(autostart, silent=enabled)
        events.associated_startup_changed.emit()

    def _toggle_autostart(self, state):
        enabled = state == Qt.CheckState.Checked.value or state == 2
        cfg = ConfigManager.load()
        cfg["autostart_enabled"] = enabled
        ConfigManager.save(cfg, save_profile=False)

        associated = cfg.get("associated_startup_enabled", False)
        from core.startup_helper import set_windows_startup
        set_windows_startup(enabled, silent=associated)

    def _populate_app_list(self):
        self.list_apps.clear()
        for path in self.app_paths:
            item = QListWidgetItem(os.path.basename(path))
            item.setToolTip(path)
            item.setData(Qt.ItemDataRole.UserRole, path)
            self.list_apps.addItem(item)

    def _add_associated_app(self):
        file_path, _ = QFileDialog.getOpenFileName(
            self,
            Trans.t("select_exe_title", "选择关联启动程序"),
            "",
            "Executable Files (*.exe);;All Files (*)",
        )
        if file_path and file_path not in self.app_paths:
            self.app_paths.append(file_path)
            cfg = ConfigManager.load()
            cfg["associated_app_paths"] = list(self.app_paths)
            cfg["associated_app_path"] = self.app_paths[0]
            ConfigManager.save(cfg, save_profile=False)
            self._populate_app_list()
            events.associated_startup_changed.emit()

    def _remove_associated_app(self):
        current_item = self.list_apps.currentItem()
        if not current_item:
            return
        full_path = current_item.data(Qt.ItemDataRole.UserRole)
        if full_path in self.app_paths:
            self.app_paths.remove(full_path)
            cfg = ConfigManager.load()
            cfg["associated_app_paths"] = list(self.app_paths)
            cfg["associated_app_path"] = self.app_paths[0] if self.app_paths else ""
            ConfigManager.save(cfg, save_profile=False)
            self._populate_app_list()
            events.associated_startup_changed.emit()
