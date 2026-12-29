import os
from PyQt6.QtWidgets import (
    QVBoxLayout, QHBoxLayout, QLabel, QPushButton,
    QButtonGroup, QCheckBox, QGroupBox, QListWidget, QListWidgetItem, QFileDialog
)
from PyQt6.QtCore import Qt
from PyQt6.QtGui import QGuiApplication
from core.config_manager import ConfigManager
from core.events import events
from core.i18n import Trans
from core.theme import set_style_props
from core.updater import UpdateCheckWorker, is_newer_version
from core.version import __version__
from core.window_utils import clamp_to_screens
from widgets.frameless_dialog import FramelessDialog
from widgets.update_dialog import UpdateDialog


class SettingsDialog(FramelessDialog):
    def __init__(self, control_win, display_win, parent=None):
        super().__init__(parent, margins=(20, 16, 20, 18), spacing=14, draggable=True)
        self.control_win = control_win
        self.display_win = display_win
        self._update_worker: UpdateCheckWorker | None = None

        self.setWindowTitle(Trans.t("settings", "设置"))

        self.resize(500, 640)
        if parent:
            center = parent.geometry().center()
            sx, sy = clamp_to_screens(
                center.x() - self.width() // 2,
                center.y() - self.height() // 2,
                self.width(),
                self.height(),
            )
            self.move(sx, sy)

        layout = self.content_layout
        self.add_dialog_header()

        # 1. Language
        self.lbl_lang = QLabel()
        set_style_props(self.lbl_lang, role="section")
        layout.addWidget(self.lbl_lang)

        hbox_lang = QHBoxLayout()
        hbox_lang.setSpacing(8)
        self.btn_group_lang = QButtonGroup(self)
        self._lang_codes = list(Trans.available_languages())
        current_lang = Trans.get_language()

        for idx, code in enumerate(self._lang_codes):
            meta = Trans.get_locale_meta(code)
            btn = QPushButton(meta.get("native_name", code))
            btn.setCheckable(True)
            btn.setCursor(Qt.CursorShape.PointingHandCursor)
            if code == current_lang:
                btn.setChecked(True)
            self.btn_group_lang.addButton(btn, idx)
            hbox_lang.addWidget(btn)

        config = ConfigManager.load()
        self.btn_group_lang.idClicked.connect(self._change_language_btn)
        layout.addLayout(hbox_lang)

        # 2. Monitor
        self.lbl_monitor = QLabel()
        set_style_props(self.lbl_monitor, role="section")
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
        set_style_props(self.btn_remove_app, variant="danger")
        self.btn_remove_app.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_remove_app.clicked.connect(self._remove_associated_app)
        hbox_btn.addWidget(self.btn_remove_app)
        vbox_associated.addLayout(hbox_btn)

        self.app_paths = list(config.get("associated_app_paths", []))
        if not self.app_paths and config.get("associated_app_path"):
            self.app_paths = [config.get("associated_app_path")]
        self._populate_app_list()
        layout.addWidget(self.group_associated)

        # 5. Software Updates
        self.group_updates = QGroupBox()
        vbox_updates = QVBoxLayout(self.group_updates)
        vbox_updates.setSpacing(8)

        self.chk_auto_update = QCheckBox()
        self.chk_auto_update.setChecked(config.get("check_updates_on_startup", True))
        self.chk_auto_update.stateChanged.connect(self._toggle_auto_update)
        vbox_updates.addWidget(self.chk_auto_update)

        hbox_update = QHBoxLayout()
        hbox_update.setSpacing(8)
        self.lbl_update_status = QLabel(f"v{__version__}")
        set_style_props(self.lbl_update_status, role="muted")
        hbox_update.addWidget(self.lbl_update_status)
        hbox_update.addStretch()

        self.btn_check_update = QPushButton()
        self.btn_check_update.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_check_update.clicked.connect(self._check_for_updates)
        hbox_update.addWidget(self.btn_check_update)
        vbox_updates.addLayout(hbox_update)
        layout.addWidget(self.group_updates)

        layout.addStretch()

        self.lbl_power = QLabel(f"MercyKPS v{__version__} · Monochrome Edition")
        self.lbl_power.setAlignment(Qt.AlignmentFlag.AlignCenter)
        set_style_props(self.lbl_power, role="subtle")
        layout.addWidget(self.lbl_power)

        btn_layout = QHBoxLayout()
        btn_layout.addStretch()
        self.btn_close = QPushButton()
        set_style_props(self.btn_close, variant="primary")
        self.btn_close.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_close.setMinimumWidth(90)
        self.btn_close.clicked.connect(self.reject)
        btn_layout.addWidget(self.btn_close)
        layout.addLayout(btn_layout)

        self.retranslate_ui()

    def retranslate_ui(self):
        self.lbl_title.setText(Trans.t("settings", "设置"))
        self.lbl_lang.setText(Trans.t("language", "语言 / Language"))
        self.lbl_monitor.setText(Trans.t("select_monitor", "选择显示器"))
        for i, btn in enumerate(self._monitor_buttons):
            btn.setText(Trans.t("monitor_label", "Monitor {n}").format(n=i + 1))
        self.chk_autostart.setText(Trans.t("enable_autostart", "开机自启"))
        self.group_associated.setTitle(Trans.t("associated_startup", "关联启动"))
        self.chk_associated.setText(Trans.t("enable_associated", "启用关联启动"))
        self.btn_add_app.setText(Trans.t("add_app", "添加应用"))
        self.btn_remove_app.setText(Trans.t("remove_selected", "删除选中"))
        self.group_updates.setTitle(Trans.t("update_section", "软件更新"))
        self.chk_auto_update.setText(Trans.t("update_auto_check", "启动时自动检查更新"))
        self.btn_check_update.setText(Trans.t("update_check_btn", "检查更新"))
        self.btn_close.setText(Trans.t("close", "关闭"))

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
        if not (0 <= btn_id < len(self._lang_codes)):
            return
        lang = self._lang_codes[btn_id]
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

    def _toggle_auto_update(self, state):
        enabled = state == Qt.CheckState.Checked.value or state == 2
        cfg = ConfigManager.load()
        cfg["check_updates_on_startup"] = enabled
        ConfigManager.save(cfg, save_profile=False)

    def _check_for_updates(self):
        if self._update_worker is not None and self._update_worker.isRunning():
            return
        self.btn_check_update.setEnabled(False)
        self.lbl_update_status.setText(Trans.t("update_checking", "正在检查更新..."))
        self._update_worker = UpdateCheckWorker(parent=self)
        self._update_worker.finished_check.connect(self._on_update_check_finished)
        self._update_worker.start()

    def _on_update_check_finished(self, release, error: str):
        self.btn_check_update.setEnabled(True)
        if error:
            self.lbl_update_status.setText(Trans.t("update_check_failed", "检查更新失败，请稍后重试"))
            return
        if release is None or not is_newer_version(release.version, __version__):
            self.lbl_update_status.setText(Trans.t("update_up_to_date", "当前已是最新版本"))
            return

        self.lbl_update_status.setText(f"v{__version__} → v{release.version}")
        on_exit = getattr(self.control_win, "_request_app_exit", None)
        dlg = UpdateDialog(release, parent=self, on_apply_exit=on_exit)
        dlg.exec()

    def _stop_update_worker(self):
        if self._update_worker is not None and self._update_worker.isRunning():
            self._update_worker.wait(2000)
        self._update_worker = None

    def done(self, result):
        self._stop_update_worker()
        super().done(result)

    def closeEvent(self, event):
        self._stop_update_worker()
        super().closeEvent(event)
