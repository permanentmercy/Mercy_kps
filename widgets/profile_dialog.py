import os
import json
import shutil
from pathlib import Path
from PyQt6.QtWidgets import (
    QDialog, QLabel, QListWidget, QListWidgetItem,
    QPushButton, QHBoxLayout, QWidget, QAbstractItemView, QMenu, QFileDialog
)
from PyQt6.QtCore import Qt, QEvent
from PyQt6.QtGui import QFont, QGuiApplication
from core.config_manager import ConfigManager
from core.events import events
from core.i18n import Trans
from core.logger import get_logger
from core.theme import Theme, set_style_props
from core.window_utils import clamp_to_screens, hit_resize_edges, cursor_for_resize_edges
from widgets.frameless_dialog import FramelessDialog
from widgets.toast import Toast

logger = get_logger("profile_dialog")


class _ConfirmDialog(FramelessDialog):
    """Minimal monochrome OLED confirmation dialog."""

    def __init__(self, title: str, message: str, confirm_text: str, cancel_text: str, parent=None):
        super().__init__(parent, margins=(20, 18, 20, 18), spacing=12)
        self.setModal(True)
        self.setFixedWidth(360)

        layout = self.content_layout
        self.add_dialog_header(title, show_close=False)

        lbl_m = QLabel(message)
        set_style_props(lbl_m, role="muted")
        lbl_m.setWordWrap(True)
        layout.addWidget(lbl_m)

        row = QHBoxLayout()
        row.addStretch()
        btn_c = QPushButton(cancel_text)
        btn_c.setCursor(Qt.CursorShape.PointingHandCursor)
        btn_c.clicked.connect(self.reject)
        row.addWidget(btn_c)

        btn_ok = QPushButton(confirm_text)
        set_style_props(btn_ok, variant="danger")
        btn_ok.setCursor(Qt.CursorShape.PointingHandCursor)
        btn_ok.clicked.connect(self.accept)
        row.addWidget(btn_ok)
        layout.addLayout(row)
        self.adjustSize()


class ProfileSelectionDialog(FramelessDialog):
    def __init__(self, parent=None):
        super().__init__(parent, margins=(20, 16, 20, 18), spacing=12)
        self.setWindowTitle(Trans.t("select_profile", "配置文件管理"))

        self._config = ConfigManager.load()
        pd_cfg = self._config.get("profile_dialog", {})
        w = max(320, pd_cfg.get("width", 420))
        h = max(400, pd_cfg.get("height", 520))

        if "x" in pd_cfg and "y" in pd_cfg:
            sx, sy = clamp_to_screens(pd_cfg["x"], pd_cfg["y"], w, h)
            self.setGeometry(sx, sy, w, h)
        else:
            self.resize(w, h)
            if parent:
                center = parent.geometry().center()
                sx, sy = clamp_to_screens(center.x() - w // 2, center.y() - h // 2, w, h)
                self.move(sx, sy)

        self.setMinimumSize(320, 400)
        self.setMouseTracking(True)
        self._is_resizing = False
        self._is_moving = False
        self._resize_edge = []
        self._drag_start_pos = None
        self._drag_start_geo = None
        self._resize_margin = 8
        self._filter_installed = False

        self.main_wrapper = self.dialog_bg
        layout = self.content_layout
        self.add_dialog_header(Trans.t("select_profile", "配置文件管理"))

        # List
        self.list_widget = QListWidget()
        set_style_props(self.list_widget, variant="cards")
        self.list_widget.setEditTriggers(QAbstractItemView.EditTrigger.NoEditTriggers)
        self.list_widget.itemDoubleClicked.connect(self._on_item_double_clicked)
        self.list_widget.itemChanged.connect(self._on_item_changed)
        self.list_widget.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.list_widget.customContextMenuRequested.connect(self._show_context_menu)
        self.list_widget.installEventFilter(self)
        layout.addWidget(self.list_widget)

        # Footer
        btn_layout = QHBoxLayout()
        btn_layout.setSpacing(8)
        btn_import = QPushButton(Trans.t("import_profile", "导入配置"))
        set_style_props(btn_import, size="sm")
        btn_import.setCursor(Qt.CursorShape.PointingHandCursor)
        btn_import.clicked.connect(self._import_profile)
        btn_layout.addWidget(btn_import)

        btn_export = QPushButton(Trans.t("export_profile", "导出配置"))
        set_style_props(btn_export, size="sm")
        btn_export.setCursor(Qt.CursorShape.PointingHandCursor)
        btn_export.clicked.connect(self._export_selected_profile)
        btn_layout.addWidget(btn_export)

        btn_layout.addStretch()
        btn_close = QPushButton(Trans.t("close", "关闭"))
        set_style_props(btn_close, variant="primary")
        btn_close.setCursor(Qt.CursorShape.PointingHandCursor)
        btn_close.setMinimumWidth(90)
        btn_close.clicked.connect(self.reject)
        btn_layout.addWidget(btn_close)
        layout.addLayout(btn_layout)

        self._refresh_list()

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

    def _save_geometry(self):
        geo = self.geometry()
        cfg = ConfigManager.load()
        cfg["profile_dialog"] = {
            "x": geo.x(),
            "y": geo.y(),
            "width": geo.width(),
            "height": geo.height(),
        }
        ConfigManager.save(cfg, save_profile=False)

    def eventFilter(self, obj, event):
        if obj == self.list_widget and event.type() == QEvent.Type.KeyPress:
            if event.key() in (Qt.Key.Key_Delete, Qt.Key.Key_Backspace):
                self._handle_delete()
                return True

        if isinstance(obj, QWidget) and obj.window() == self:
            if event.type() == QEvent.Type.MouseMove:
                if not self._is_resizing and not self._is_moving:
                    pos = self.mapFromGlobal(event.globalPosition().toPoint())
                    edges = hit_resize_edges(pos.x(), pos.y(), self.width(), self.height(), self._resize_margin)
                    if edges:
                        self.setCursor(cursor_for_resize_edges(edges))
                        return True
                    self.unsetCursor()
                elif self._is_resizing:
                    delta = event.globalPosition() - self._drag_start_pos
                    dx, dy = int(delta.x()), int(delta.y())
                    geo = self._drag_start_geo
                    new_x, new_y, new_w, new_h = geo.x(), geo.y(), geo.width(), geo.height()

                    if "left" in self._resize_edge:
                        new_x += dx
                        new_w -= dx
                    elif "right" in self._resize_edge:
                        new_w += dx
                    if "top" in self._resize_edge:
                        new_y += dy
                        new_h -= dy
                    elif "bottom" in self._resize_edge:
                        new_h += dy

                    if new_w < self.minimumWidth():
                        if "left" in self._resize_edge:
                            new_x = geo.x() + geo.width() - self.minimumWidth()
                        new_w = self.minimumWidth()
                    if new_h < self.minimumHeight():
                        if "top" in self._resize_edge:
                            new_y = geo.y() + geo.height() - self.minimumHeight()
                        new_h = self.minimumHeight()

                    self.setGeometry(new_x, new_y, new_w, new_h)
                    return True
                elif self._is_moving:
                    delta = event.globalPosition() - self._drag_start_pos
                    geo = self._drag_start_geo
                    self.move(geo.x() + int(delta.x()), geo.y() + int(delta.y()))
                    return True

            elif event.type() == QEvent.Type.MouseButtonPress and event.button() == Qt.MouseButton.LeftButton:
                pos = self.mapFromGlobal(event.globalPosition().toPoint())
                edges = hit_resize_edges(pos.x(), pos.y(), self.width(), self.height(), self._resize_margin)
                if edges:
                    self._is_resizing = True
                    self._resize_edge = edges
                    self._drag_start_pos = event.globalPosition()
                    self._drag_start_geo = self.geometry()
                    return True
                if obj in (self.main_wrapper, self.lbl_title):
                    self._is_moving = True
                    self._drag_start_pos = event.globalPosition()
                    self._drag_start_geo = self.geometry()
                    return True

            elif event.type() == QEvent.Type.MouseButtonRelease and event.button() == Qt.MouseButton.LeftButton:
                if self._is_resizing or self._is_moving:
                    self._is_resizing = False
                    self._is_moving = False
                    self._resize_edge = []
                    self.unsetCursor()
                    self._save_geometry()
                    return True

        return super().eventFilter(obj, event)

    def _handle_delete(self):
        selected_items = self.list_widget.selectedItems()
        if not selected_items:
            return
        item = selected_items[0]
        data = item.data(Qt.ItemDataRole.UserRole)
        if data == "CREATE_NEW":
            return

        profiles = list(ConfigManager.SETTINGS_DIR.glob("*.json"))
        if len(profiles) <= 1:
            Toast(self, Trans.t("cannot_delete_last_profile", "至少需要保留一个配置文件"), 2000)
            return

        name = Path(data).stem
        confirm = _ConfirmDialog(
            Trans.t("confirm_delete_profile_title", "删除配置文件"),
            Trans.t("confirm_delete_profile_msg", '确定要删除配置文件 "{name}" 吗？').format(name=name),
            Trans.t("delete", "删除"),
            Trans.t("cancel", "取消"),
            parent=self,
        )
        if confirm.exec() != QDialog.DialogCode.Accepted:
            return

        target_path = Path(data)
        cfg = ConfigManager.load()
        was_current = target_path.resolve() == ConfigManager.resolve_profile_path(cfg.get("last_profile", "")).resolve()

        try:
            os.remove(target_path)
        except Exception as e:
            logger.error("Error deleting profile '%s': %s", target_path.name, e)
            return

        if was_current:
            remaining = list(ConfigManager.SETTINGS_DIR.glob("*.json"))
            if remaining:
                rel = f"settings/{remaining[0].name}"
                cfg["last_profile"] = rel
                ConfigManager.save(cfg, save_profile=False)
                ConfigManager.load(force=True)
                events.config_changed.emit(ConfigManager.load())

        self._refresh_list()

    def _refresh_list(self):
        self.list_widget.clear()

        item_create = QListWidgetItem(Trans.t("create_profile_item", "＋ 创建新默认模板"))
        item_create.setTextAlignment(Qt.AlignmentFlag.AlignCenter)
        item_create.setData(Qt.ItemDataRole.UserRole, "CREATE_NEW")
        font_create = QFont()
        font_create.setBold(True)
        item_create.setFont(font_create)
        item_create.setForeground(Theme.qcolor("text_soft"))
        self.list_widget.addItem(item_create)

        current_profile = ConfigManager.resolve_profile_path(ConfigManager.load().get("last_profile", ""))
        profiles = sorted(ConfigManager.SETTINGS_DIR.glob("*.json"), key=lambda p: p.name.lower())
        for p in profiles:
            is_active = p.resolve() == current_profile.resolve()
            label = f"●  {p.stem}" if is_active else p.stem
            item = QListWidgetItem(label)
            item.setData(Qt.ItemDataRole.UserRole, f"settings/{p.name}")
            item.setData(Qt.ItemDataRole.UserRole + 1, p.stem)
            item.setFlags(item.flags() | Qt.ItemFlag.ItemIsEditable)
            if is_active:
                font = item.font()
                font.setBold(True)
                item.setFont(font)
                item.setForeground(Theme.qcolor("text_primary"))
                item.setToolTip(Trans.t("current_profile_tooltip", "当前使用的配置文件"))
            self.list_widget.addItem(item)

    def _on_item_double_clicked(self, item):
        data = item.data(Qt.ItemDataRole.UserRole)
        if data == "CREATE_NEW":
            self._create_new_profile()
        else:
            self._apply_profile(data)

    def _on_item_changed(self, item):
        data = item.data(Qt.ItemDataRole.UserRole)
        if data == "CREATE_NEW":
            return

        old_path = ConfigManager.resolve_profile_path(data)
        if not old_path.exists():
            return

        new_name = item.text().strip().lstrip("●").strip()
        if not new_name:
            self.list_widget.blockSignals(True)
            self._refresh_list()
            self.list_widget.blockSignals(False)
            return

        if not new_name.endswith(".json"):
            new_name += ".json"
        new_path = old_path.parent / new_name

        if new_path == old_path or new_path.exists():
            self.list_widget.blockSignals(True)
            self._refresh_list()
            self.list_widget.blockSignals(False)
            return

        try:
            os.rename(old_path, new_path)
            new_rel = f"settings/{new_path.name}"
            cfg = ConfigManager.load()
            current_profile = ConfigManager.resolve_profile_path(cfg.get("last_profile", ""))
            if old_path.resolve() == current_profile.resolve():
                cfg["last_profile"] = new_rel
                ConfigManager.save(cfg, save_profile=False)

            item.setData(Qt.ItemDataRole.UserRole, new_rel)
            self.list_widget.blockSignals(True)
            self._refresh_list()
            self.list_widget.blockSignals(False)
        except Exception as e:
            logger.error("Failed to rename profile '%s': %s", old_path.name, e)

    def _create_new_profile(self):
        counter = 1
        while True:
            new_path = ConfigManager.SETTINGS_DIR / f"profile_{counter}.json"
            if not new_path.exists():
                break
            counter += 1

        with open(new_path, "w", encoding="utf-8") as f:
            json.dump({"version": 2, "keys": ConfigManager.default_keys()}, f, indent=2, ensure_ascii=False)

        self._apply_profile(f"settings/{new_path.name}")

    def _apply_profile(self, rel_path_str: str):
        cfg = ConfigManager.load()
        cfg["last_profile"] = rel_path_str
        ConfigManager.save(cfg, save_profile=False)
        ConfigManager.load(force=True)
        events.config_changed.emit(ConfigManager.load())
        self.accept()

    def _show_context_menu(self, pos):
        item = self.list_widget.itemAt(pos)
        menu = QMenu(self)

        if item is not None and item.data(Qt.ItemDataRole.UserRole) != "CREATE_NEW":
            self.list_widget.setCurrentItem(item)
            data = item.data(Qt.ItemDataRole.UserRole)

            action_apply = menu.addAction(Trans.t("apply_profile_menu", "应用此配置"))
            action_apply.triggered.connect(lambda: self._apply_profile(data))

            action_rename = menu.addAction(Trans.t("rename_profile_menu", "重命名"))
            action_rename.triggered.connect(lambda: self._begin_rename(item))

            action_export = menu.addAction(Trans.t("export_profile", "导出配置"))
            action_export.triggered.connect(lambda: self._export_profile(data))

            menu.addSeparator()
            action_delete = menu.addAction(Trans.t("delete_profile_menu", "删除此配置"))
            action_delete.triggered.connect(self._handle_delete)
        else:
            action_create = menu.addAction(Trans.t("create_profile_menu", "创建新默认模板"))
            action_create.triggered.connect(self._create_new_profile)

            action_import = menu.addAction(Trans.t("import_profile", "导入配置"))
            action_import.triggered.connect(self._import_profile)

        menu.exec(self.list_widget.mapToGlobal(pos))

    def _import_profile(self):
        file_path, _ = QFileDialog.getOpenFileName(
            self,
            Trans.t("import_profile", "导入配置"),
            "",
            "JSON Files (*.json);;All Files (*)",
        )
        if not file_path:
            return
        try:
            raw = json.loads(Path(file_path).read_text(encoding="utf-8"))
            if not isinstance(raw, dict) or not isinstance(raw.get("keys"), list):
                raise ValueError("Missing 'keys' list")
        except Exception as exc:
            logger.warning("Failed to import profile '%s': %s", Path(file_path).name, exc)
            Toast(self, Trans.t("import_profile_failed", "配置文件格式无效"), 2200)
            return

        stem = Path(file_path).stem or "imported"
        dest = ConfigManager.SETTINGS_DIR / f"{stem}.json"
        counter = 1
        while dest.exists():
            dest = ConfigManager.SETTINGS_DIR / f"{stem}_{counter}.json"
            counter += 1
        try:
            ConfigManager.SETTINGS_DIR.mkdir(parents=True, exist_ok=True)
            dest.write_text(json.dumps(raw, indent=2, ensure_ascii=False), encoding="utf-8")
        except OSError as exc:
            logger.error("Failed to write imported profile '%s': %s", dest.name, exc)
            Toast(self, Trans.t("import_profile_failed", "配置文件格式无效"), 2200)
            return

        self._refresh_list()
        Toast(self, Trans.t("import_profile_success", "已导入配置"), 1800)

    def _export_selected_profile(self):
        selected = self.list_widget.selectedItems()
        if selected:
            data = selected[0].data(Qt.ItemDataRole.UserRole)
            if data and data != "CREATE_NEW":
                self._export_profile(data)
                return
        cfg = ConfigManager.load()
        self._export_profile(cfg.get("last_profile", "settings/default.json"))

    def _export_profile(self, rel_path_str: str):
        src = ConfigManager.resolve_profile_path(rel_path_str)
        if not src.exists():
            Toast(self, Trans.t("export_profile_failed", "导出配置失败"), 2000)
            return
        dest_path, _ = QFileDialog.getSaveFileName(
            self,
            Trans.t("export_profile", "导出配置"),
            src.name,
            "JSON Files (*.json);;All Files (*)",
        )
        if not dest_path:
            return
        try:
            shutil.copyfile(src, dest_path)
            Toast(self, Trans.t("export_profile_success", "已导出配置"), 1800)
        except OSError as exc:
            logger.error("Failed to export profile '%s': %s", src.name, exc)
            Toast(self, Trans.t("export_profile_failed", "导出配置失败"), 2200)

    def _begin_rename(self, item):
        raw_stem = item.data(Qt.ItemDataRole.UserRole + 1)
        if raw_stem:
            self.list_widget.blockSignals(True)
            item.setText(raw_stem)
            self.list_widget.blockSignals(False)
        self.list_widget.editItem(item)
