import os
from PyQt6.QtWidgets import (
    QFrame, QVBoxLayout, QHBoxLayout, QLabel, QPushButton,
    QButtonGroup, QCheckBox, QListWidget, QListWidgetItem,
    QFileDialog, QScrollArea, QWidget,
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


def _make_divider() -> QFrame:
    line = QFrame()
    line.setFrameShape(QFrame.Shape.HLine)
    set_style_props(line, divider=True)
    return line


def _make_card() -> tuple[QFrame, QVBoxLayout]:
    card = QFrame()
    set_style_props(card, card=True)
    vbox = QVBoxLayout(card)
    vbox.setContentsMargins(16, 12, 16, 12)
    vbox.setSpacing(10)
    return card, vbox


def _make_section(title_label: QLabel, card: QFrame) -> QVBoxLayout:
    box = QVBoxLayout()
    box.setContentsMargins(0, 0, 0, 0)
    box.setSpacing(6)
    box.addWidget(title_label)
    box.addWidget(card)
    return box


class SettingsDialog(FramelessDialog):
    def __init__(self, control_win, display_win, parent=None):
        super().__init__(parent, margins=(22, 18, 22, 18), spacing=14, draggable=True)
        self.control_win = control_win
        self.display_win = display_win
        self._update_worker: UpdateCheckWorker | None = None

        self.setWindowTitle(Trans.t("settings", "设置"))
        self.resize(560, 630)
        self.setMinimumSize(480, 480)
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

        # Scrollable cards area
        scroll = QScrollArea()
        scroll.setWidgetResizable(True)
        scroll.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)

        body = QWidget()
        body_layout = QVBoxLayout(body)
        body_layout.setContentsMargins(0, 0, 0, 0)
        body_layout.setSpacing(14)

        config = ConfigManager.load()

        # ── 1. General Card ──────────────────────────────────────────────
        self.lbl_general = QLabel()
        set_style_props(self.lbl_general, role="section")

        card_general, vb_general = _make_card()

        # Language row
        row_lang = QHBoxLayout()
        row_lang.setSpacing(12)
        self.lbl_lang = QLabel()
        set_style_props(self.lbl_lang, role="muted")
        row_lang.addWidget(self.lbl_lang)
        row_lang.addStretch()

        self.btn_group_lang = QButtonGroup(self)
        self._lang_codes = list(Trans.available_languages())
        current_lang = Trans.get_language()
        hbox_lang = QHBoxLayout()
        hbox_lang.setSpacing(6)
        for idx, code in enumerate(self._lang_codes):
            meta = Trans.get_locale_meta(code)
            btn = QPushButton(meta.get("native_name", code))
            btn.setCheckable(True)
            set_style_props(btn, size="sm")
            btn.setCursor(Qt.CursorShape.PointingHandCursor)
            if code == current_lang:
                btn.setChecked(True)
            self.btn_group_lang.addButton(btn, idx)
            hbox_lang.addWidget(btn)
        self.btn_group_lang.idClicked.connect(self._change_language_btn)
        row_lang.addLayout(hbox_lang)
        vb_general.addLayout(row_lang)

        vb_general.addWidget(_make_divider())

        # Monitor row
        row_monitor = QHBoxLayout()
        row_monitor.setSpacing(12)
        self.lbl_monitor = QLabel()
        set_style_props(self.lbl_monitor, role="muted")
        row_monitor.addWidget(self.lbl_monitor)
        row_monitor.addStretch()

        self.btn_group_monitor = QButtonGroup(self)
        self._monitor_buttons = []
        hbox_monitor = QHBoxLayout()
        hbox_monitor.setSpacing(6)
        screens = QGuiApplication.screens()
        cur_monitor = config.get("display_window", {}).get("monitor", 0)
        for i, _s in enumerate(screens):
            btn = QPushButton()
            btn.setCheckable(True)
            set_style_props(btn, size="sm")
            btn.setCursor(Qt.CursorShape.PointingHandCursor)
            if i == cur_monitor:
                btn.setChecked(True)
            self.btn_group_monitor.addButton(btn, i)
            self._monitor_buttons.append(btn)
            hbox_monitor.addWidget(btn)
        self.btn_group_monitor.idClicked.connect(self._change_monitor)
        row_monitor.addLayout(hbox_monitor)
        vb_general.addLayout(row_monitor)

        vb_general.addWidget(_make_divider())

        # Autostart row
        self.chk_autostart = QCheckBox()
        self.chk_autostart.setChecked(config.get("autostart_enabled", False))
        self.chk_autostart.stateChanged.connect(self._toggle_autostart)
        vb_general.addWidget(self.chk_autostart)

        body_layout.addLayout(_make_section(self.lbl_general, card_general))

        # ── 2. Associated Startup Card ───────────────────────────────────
        self.lbl_associated = QLabel()
        set_style_props(self.lbl_associated, role="section")

        card_assoc, vb_assoc = _make_card()

        row_assoc_hdr = QHBoxLayout()
        row_assoc_hdr.setSpacing(8)
        self.chk_associated = QCheckBox()
        self.chk_associated.setChecked(config.get("associated_startup_enabled", False))
        self.chk_associated.stateChanged.connect(self._toggle_associated_startup)
        row_assoc_hdr.addWidget(self.chk_associated)
        row_assoc_hdr.addStretch()

        self.btn_add_app = QPushButton()
        set_style_props(self.btn_add_app, size="sm")
        self.btn_add_app.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_add_app.clicked.connect(self._add_associated_app)
        row_assoc_hdr.addWidget(self.btn_add_app)

        self.btn_remove_app = QPushButton()
        set_style_props(self.btn_remove_app, variant="danger", size="sm")
        self.btn_remove_app.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_remove_app.clicked.connect(self._remove_associated_app)
        row_assoc_hdr.addWidget(self.btn_remove_app)
        vb_assoc.addLayout(row_assoc_hdr)

        self.list_apps = QListWidget()
        self.list_apps.setFixedHeight(92)
        vb_assoc.addWidget(self.list_apps)

        self.app_paths = list(config.get("associated_app_paths", []))
        if not self.app_paths and config.get("associated_app_path"):
            self.app_paths = [config.get("associated_app_path")]
        self._populate_app_list()
        body_layout.addLayout(_make_section(self.lbl_associated, card_assoc))

        # ── 3. Software Updates Card ─────────────────────────────────────
        self.lbl_updates = QLabel()
        set_style_props(self.lbl_updates, role="section")

        card_updates, vb_updates = _make_card()

        self.chk_auto_update = QCheckBox()
        self.chk_auto_update.setChecked(config.get("check_updates_on_startup", True))
        self.chk_auto_update.stateChanged.connect(self._toggle_auto_update)
        vb_updates.addWidget(self.chk_auto_update)

        vb_updates.addWidget(_make_divider())

        row_update = QHBoxLayout()
        row_update.setSpacing(12)
        self.lbl_update_status = QLabel(f"v{__version__}")
        set_style_props(self.lbl_update_status, role="muted")
        row_update.addWidget(self.lbl_update_status)
        row_update.addStretch()

        self.btn_check_update = QPushButton()
        set_style_props(self.btn_check_update, size="sm")
        self.btn_check_update.setMinimumWidth(88)
        self.btn_check_update.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_check_update.clicked.connect(self._check_for_updates)
        row_update.addWidget(self.btn_check_update)
        vb_updates.addLayout(row_update)

        body_layout.addLayout(_make_section(self.lbl_updates, card_updates))
        body_layout.addStretch()

        scroll.setWidget(body)
        layout.addWidget(scroll, 1)

        # ── Footer ───────────────────────────────────────────────────────
        layout.addWidget(_make_divider())

        footer = QHBoxLayout()
        footer.setContentsMargins(0, 2, 0, 0)
        self.lbl_power = QLabel(f"MercyKPS v{__version__} · Monochrome Edition")
        set_style_props(self.lbl_power, role="subtle")
        footer.addWidget(self.lbl_power)
        footer.addStretch()

        self.btn_close = QPushButton()
        set_style_props(self.btn_close, variant="primary")
        self.btn_close.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_close.setMinimumWidth(88)
        self.btn_close.clicked.connect(self.reject)
        footer.addWidget(self.btn_close)
        layout.addLayout(footer)

        self.retranslate_ui()

    def retranslate_ui(self):
        self.lbl_title.setText(Trans.t("settings", "设置"))
        self.lbl_general.setText(Trans.t("general_settings", "常规设置"))
        self.lbl_lang.setText(Trans.t("language", "语言 / Language"))
        self.lbl_monitor.setText(Trans.t("select_monitor", "选择显示器"))
        for i, btn in enumerate(self._monitor_buttons):
            btn.setText(Trans.t("monitor_label", "Monitor {n}").format(n=i + 1))
        self.chk_autostart.setText(Trans.t("enable_autostart", "开机自启"))
        self.lbl_associated.setText(Trans.t("associated_startup", "关联启动"))
        self.chk_associated.setText(Trans.t("enable_associated", "启用关联启动"))
        self.btn_add_app.setText(Trans.t("add_app", "添加应用"))
        self.btn_remove_app.setText(Trans.t("remove_selected", "删除选中"))
        self.lbl_updates.setText(Trans.t("update_section", "软件更新"))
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
