import os
import json
from pathlib import Path
from PyQt6.QtWidgets import (
    QDialog, QVBoxLayout, QLabel, QListWidget, QListWidgetItem,
    QPushButton, QHBoxLayout, QWidget, QAbstractItemView, QMenu
)
from PyQt6.QtCore import Qt, QEvent
from PyQt6.QtGui import QColor, QFont, QGuiApplication
from core.config_manager import ConfigManager
from core.events import events
from core.i18n import Trans
from core.window_utils import clamp_to_screens
from widgets.toast import Toast


class _ConfirmDialog(QDialog):
    """Minimal monochrome OLED confirmation dialog."""

    def __init__(self, title: str, message: str, confirm_text: str, cancel_text: str, parent=None):
        super().__init__(parent)
        self.setWindowFlags(Qt.WindowType.FramelessWindowHint | Qt.WindowType.Dialog)
        self.setAttribute(Qt.WidgetAttribute.WA_TranslucentBackground)
        self.setModal(True)
        self.setFixedWidth(360)
        self.setStyleSheet("""
            QDialog { background: transparent; }
            #ConfirmBg {
                background-color: #141417;
                border: 1px solid #3F3F46;
                border-radius: 12px;
            }
            QLabel#lbl_title { color: #FAFAFA; font-size: 14px; font-weight: 700; }
            QLabel#lbl_msg { color: #A1A1AA; font-size: 13px; }
            QPushButton#btn_cancel {
                background-color: #18181B; border: 1px solid #27272A;
                border-radius: 8px; color: #D4D4D8; padding: 7px 16px;
            }
            QPushButton#btn_cancel:hover { background-color: #222226; border-color: #52525B; }
            QPushButton#btn_confirm {
                background-color: #241214; border: 1px solid #EF4444;
                border-radius: 8px; color: #FCA5A5; padding: 7px 18px; font-weight: 600;
            }
            QPushButton#btn_confirm:hover { background-color: #3B1518; color: #FFFFFF; }
        """)
        outer = QVBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)
        bg = QWidget(self)
        bg.setObjectName("ConfirmBg")
        outer.addWidget(bg)

        layout = QVBoxLayout(bg)
        layout.setContentsMargins(20, 18, 20, 18)
        layout.setSpacing(12)

        lbl_t = QLabel(title)
        lbl_t.setObjectName("lbl_title")
        layout.addWidget(lbl_t)

        lbl_m = QLabel(message)
        lbl_m.setObjectName("lbl_msg")
        lbl_m.setWordWrap(True)
        layout.addWidget(lbl_m)

        row = QHBoxLayout()
        row.addStretch()
        btn_c = QPushButton(cancel_text)
        btn_c.setObjectName("btn_cancel")
        btn_c.setCursor(Qt.CursorShape.PointingHandCursor)
        btn_c.clicked.connect(self.reject)
        row.addWidget(btn_c)

        btn_ok = QPushButton(confirm_text)
        btn_ok.setObjectName("btn_confirm")
        btn_ok.setCursor(Qt.CursorShape.PointingHandCursor)
        btn_ok.clicked.connect(self.accept)
        row.addWidget(btn_ok)
        layout.addLayout(row)
        self.adjustSize()


class ProfileSelectionDialog(QDialog):
    def __init__(self, parent=None):
        super().__init__(parent)
        self.setWindowTitle(Trans.t("select_profile", "配置文件管理"))
        self.setWindowFlags(Qt.WindowType.FramelessWindowHint | Qt.WindowType.Dialog)
        self.setAttribute(Qt.WidgetAttribute.WA_TranslucentBackground)

        self.setStyleSheet("""
            QDialog { background-color: transparent; }
            #DialogBg {
                background-color: #111114;
                border: 1px solid #27272A;
                border-radius: 14px;
            }
            QListWidget {
                background-color: #09090B;
                border: 1px solid #1E1E22;
                border-radius: 10px;
                color: #E4E4E7;
                padding: 6px;
                outline: none;
            }
            QListWidget::item {
                background-color: #111114;
                border: 1px solid #1E1E22;
                border-radius: 8px;
                padding: 10px 12px;
                margin-bottom: 5px;
                color: #A1A1AA;
                outline: none;
            }
            QListWidget::item:hover {
                background-color: #18181B;
                border-color: #3F3F46;
                color: #FAFAFA;
            }
            QListWidget::item:selected {
                background-color: #222226;
                border: 1px solid #FAFAFA;
                color: #FFFFFF;
            }
            QPushButton#btn_dlg_close {
                background-color: transparent;
                border: none;
                border-radius: 6px;
                color: #71717A;
                font-size: 16px;
                padding: 0;
            }
            QPushButton#btn_dlg_close:hover {
                background-color: #27272A;
                color: #FAFAFA;
            }
        """)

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

        outer_layout = QVBoxLayout(self)
        outer_layout.setContentsMargins(0, 0, 0, 0)

        self.main_wrapper = QWidget(self)
        self.main_wrapper.setObjectName("DialogBg")
        outer_layout.addWidget(self.main_wrapper)

        layout = QVBoxLayout(self.main_wrapper)
        layout.setContentsMargins(20, 16, 20, 18)
        layout.setSpacing(12)

        # Header
        header = QHBoxLayout()
        header.setContentsMargins(0, 0, 0, 0)
        self.lbl_title = QLabel(Trans.t("select_profile", "配置文件管理"))
        self.lbl_title.setStyleSheet("font-size: 15px; font-weight: 700; color: #FAFAFA;")
        header.addWidget(self.lbl_title)
        header.addStretch()
        btn_x = QPushButton("×")
        btn_x.setObjectName("btn_dlg_close")
        btn_x.setFixedSize(26, 26)
        btn_x.setCursor(Qt.CursorShape.PointingHandCursor)
        btn_x.clicked.connect(self.reject)
        header.addWidget(btn_x)
        layout.addLayout(header)

        # List
        self.list_widget = QListWidget()
        self.list_widget.setEditTriggers(QAbstractItemView.EditTrigger.NoEditTriggers)
        self.list_widget.itemDoubleClicked.connect(self._on_item_double_clicked)
        self.list_widget.itemChanged.connect(self._on_item_changed)
        self.list_widget.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.list_widget.customContextMenuRequested.connect(self._show_context_menu)
        self.list_widget.installEventFilter(self)
        layout.addWidget(self.list_widget)

        # Footer
        btn_layout = QHBoxLayout()
        btn_layout.addStretch()
        btn_close = QPushButton(Trans.t("close", "关闭"))
        btn_close.setProperty("primary", True)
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
                    edges = self._hit_edges(pos.x(), pos.y())
                    if edges:
                        self.setCursor(self._cursor_for_edges(edges))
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
                edges = self._hit_edges(pos.x(), pos.y())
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

    def _hit_edges(self, x: int, y: int) -> list[str]:
        m = self._resize_margin
        edges = []
        if x <= m:
            edges.append("left")
        elif x >= self.width() - m:
            edges.append("right")
        if y <= m:
            edges.append("top")
        elif y >= self.height() - m:
            edges.append("bottom")
        return edges

    @staticmethod
    def _cursor_for_edges(edges: list[str]):
        if ("left" in edges and "top" in edges) or ("right" in edges and "bottom" in edges):
            return Qt.CursorShape.SizeFDiagCursor
        if ("right" in edges and "top" in edges) or ("left" in edges and "bottom" in edges):
            return Qt.CursorShape.SizeBDiagCursor
        if "left" in edges or "right" in edges:
            return Qt.CursorShape.SizeHorCursor
        return Qt.CursorShape.SizeVerCursor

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
            print(f"Error deleting profile: {e}")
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
        item_create.setForeground(QColor("#D4D4D8"))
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
                item.setForeground(QColor("#FFFFFF"))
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
            print(f"Failed to rename: {e}")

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

            menu.addSeparator()
            action_delete = menu.addAction(Trans.t("delete_profile_menu", "删除此配置"))
            action_delete.triggered.connect(self._handle_delete)
        else:
            action_create = menu.addAction(Trans.t("create_profile_menu", "创建新默认模板"))
            action_create.triggered.connect(self._create_new_profile)

        menu.exec(self.list_widget.mapToGlobal(pos))

    def _begin_rename(self, item):
        raw_stem = item.data(Qt.ItemDataRole.UserRole + 1)
        if raw_stem:
            self.list_widget.blockSignals(True)
            item.setText(raw_stem)
            self.list_widget.blockSignals(False)
        self.list_widget.editItem(item)
