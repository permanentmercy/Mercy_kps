import copy
from PyQt6.QtWidgets import QWidget, QApplication
from PyQt6.QtGui import QPainter, QColor, QPen, QBrush, QMouseEvent
from PyQt6.QtCore import Qt, QRect, pyqtSignal
from widgets.key_widget import KeyWidget
from core.config_manager import ConfigManager
from core.coordinate_utils import get_canvas_cell_size, key_canvas_rect
from core.events import events
from core.i18n import Trans


class GridCanvas(QWidget):
    before_mutate = pyqtSignal()
    format_painter_state_changed = pyqtSignal(bool)

    def __init__(self, display_win, parent=None):
        super().__init__(parent)
        self.display_win = display_win
        self._config = ConfigManager.load()

        self.setObjectName("GridCanvas")
        self.setStyleSheet("""
            QWidget#GridCanvas {
                background-color: #0C0C0F;
                border: 1px solid #222226;
                border-radius: 10px;
            }
        """)

        self.setFocusPolicy(Qt.FocusPolicy.StrongFocus)
        self.format_painter_style = None

        self._key_widgets: list[KeyWidget] = []
        self._selection_start = None
        self._selection_rect = None

        self._init_keys()

    def push_undo_snapshot(self):
        self.before_mutate.emit()

    def get_selected_ids(self) -> list[str]:
        return [kw.key_id for kw in self._key_widgets if kw.is_selected]

    def set_selected_ids(self, key_ids: list[str]):
        id_set = set(key_ids)
        for kw in self._key_widgets:
            kw.is_selected = kw.key_id in id_set
            kw.update()
        self.notify_selection_changed()

    def notify_selection_changed(self):
        events.selection_changed.emit(self.get_selected_ids())

    def start_format_painter(self, style: dict):
        self.format_painter_style = style
        self.setCursor(Qt.CursorShape.CrossCursor)
        self.format_painter_state_changed.emit(True)

    def cancel_format_painter(self):
        if self.format_painter_style is not None:
            self.format_painter_style = None
            self.unsetCursor()
            self.format_painter_state_changed.emit(False)

    def _get_display_size(self):
        dw = self._config.get("display_window", {})
        return dw.get("width", 600), dw.get("height", 400)

    def _get_scale(self):
        # Fixed 1:1 grid cell scale — resizing the window reveals more cells instead of compressing them
        return 1.0, 1.0

    def mousePressEvent(self, e: QMouseEvent):
        if e.button() == Qt.MouseButton.LeftButton:
            events.edit_key_requested.emit("")
            for kw in self._key_widgets:
                kw.is_selected = False
                kw.update()
            self.notify_selection_changed()

            self._selection_start = e.position().toPoint()
            self._selection_rect = QRect()
            self.update()
        elif e.button() == Qt.MouseButton.RightButton and self.format_painter_style:
            self.cancel_format_painter()
        super().mousePressEvent(e)

    def mouseMoveEvent(self, e: QMouseEvent):
        if self._selection_start is not None and e.buttons() == Qt.MouseButton.LeftButton:
            current_pos = e.position().toPoint()
            self._selection_rect = QRect(self._selection_start, current_pos).normalized()
            changed = False
            for kw in self._key_widgets:
                is_sel = self._selection_rect.intersects(kw.geometry())
                if kw.is_selected != is_sel:
                    kw.is_selected = is_sel
                    kw.update()
                    changed = True
            if changed:
                self.notify_selection_changed()
            self.update()
        super().mouseMoveEvent(e)

    def mouseReleaseEvent(self, e: QMouseEvent):
        if e.button() == Qt.MouseButton.LeftButton:
            self._selection_start = None
            self._selection_rect = None
            self.update()
            if self.format_painter_style:
                if not (QApplication.keyboardModifiers() & Qt.KeyboardModifier.ControlModifier):
                    self.apply_format_painter()
        super().mouseReleaseEvent(e)

    def keyReleaseEvent(self, e):
        if e.key() == Qt.Key.Key_Control and self.format_painter_style:
            self.apply_format_painter()
        super().keyReleaseEvent(e)

    def apply_format_painter(self):
        style = self.format_painter_style
        if not style:
            return

        selected_kws = [kw for kw in self._key_widgets if kw.is_selected]
        if not selected_kws:
            return

        self.push_undo_snapshot()
        for kw in selected_kws:
            for k, v in style.items():
                kw.cfg[k] = copy.deepcopy(v)
        self.update_keys_inplace()

        self.cancel_format_painter()
        ConfigManager.save()
        events.config_changed.emit(ConfigManager.load())
        events.edit_key_requested.emit(selected_kws[0].key_id)

    def nudge_selected(self, dx: int, dy: int) -> bool:
        selected_kws = [kw for kw in self._key_widgets if kw.is_selected]
        if not selected_kws:
            return False
        self.push_undo_snapshot()
        for kw in selected_kws:
            kw.cfg["x"] = max(0, int(kw.cfg.get("x", 0)) + dx)
            kw.cfg["y"] = max(0, int(kw.cfg.get("y", 0)) + dy)
        self.update_keys_inplace()
        ConfigManager.save()
        events.config_changed.emit(ConfigManager.load())
        return True

    def update_keys_inplace(self):
        """Update existing preview widgets' geometry & appearance without destroying them."""
        self._config = ConfigManager.load()
        dw_cfg = self._config.get("display_window", {})
        grid_size = dw_cfg.get("grid_size", 2)
        editor_key_size = dw_cfg.get("editor_key_size", 60)
        scale_factor = (editor_key_size / 60.0) if editor_key_size > 0 else 1.0
        sx, sy = self._get_scale()

        key_map = {k.get("id"): k for k in self._config.get("keys", [])}
        if set(key_map.keys()) != {kw.key_id for kw in self._key_widgets}:
            self.reload_keys()
            return

        for kw in self._key_widgets:
            key_cfg = key_map[kw.key_id]
            kw.cfg = key_cfg
            kw.key_code = key_cfg.get("key_code", "").lower()
            kw.grid_size = grid_size
            kw.scale_x = sx * scale_factor
            kw.scale_y = sy * scale_factor
            x, y, w, h = key_canvas_rect(key_cfg, grid_size, editor_key_size, sx, sy)
            kw.setGeometry(x, y, w, h)
            kw.update()

    def reload_keys(self, preserve_selection: bool = True):
        prev_selected = set(self.get_selected_ids()) if preserve_selection else set()
        self._init_keys()
        if prev_selected:
            for kw in self._key_widgets:
                if kw.key_id in prev_selected:
                    kw.is_selected = True
                    kw.update()
        self.notify_selection_changed()
        self.update()

    def _init_keys(self):
        self._config = ConfigManager.load()
        for kw in self._key_widgets:
            kw.cleanup()
            kw.setParent(None)
            kw.deleteLater()
        self._key_widgets.clear()

        sx, sy = self._get_scale()
        dw_cfg = self._config.get("display_window", {})
        grid_size = dw_cfg.get("grid_size", 2)
        editor_key_size = dw_cfg.get("editor_key_size", 60)
        scale_factor = (editor_key_size / 60.0) if editor_key_size > 0 else 1.0

        for key_cfg in self._config.get("keys", []):
            kw = KeyWidget(
                key_cfg,
                is_preview=True,
                grid_size=grid_size,
                scale_x=sx * scale_factor,
                scale_y=sy * scale_factor,
                parent=self,
            )
            x, y, w, h = key_canvas_rect(key_cfg, grid_size, editor_key_size, sx, sy)
            kw.setGeometry(x, y, w, h)
            kw.show()
            self._key_widgets.append(kw)

    def resizeEvent(self, e):
        super().resizeEvent(e)
        # Grid cells stay fixed size; resizing simply reveals more/fewer cells
        self.update()

    def paintEvent(self, e):
        super().paintEvent(e)
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        p.setRenderHint(QPainter.RenderHint.TextAntialiasing)

        dw_cfg = self._config.get("display_window", {})
        grid_visible = dw_cfg.get("grid_visible", True)
        grid = dw_cfg.get("grid_size", 2)
        editor_key_size = dw_cfg.get("editor_key_size", 60)

        if grid_visible and grid > 0:
            cell_w, cell_h = get_canvas_cell_size(grid, editor_key_size)
            p.setPen(QPen(QColor(255, 255, 255, 16), 1))

            x = cell_w
            while x < self.width():
                p.drawLine(int(round(x)), 1, int(round(x)), self.height() - 1)
                x += cell_w
            y = cell_h
            while y < self.height():
                p.drawLine(1, int(round(y)), self.width() - 1, int(round(y)))
                y += cell_h

        # Empty canvas hint
        if not self._key_widgets:
            p.setPen(QColor("#52525B"))
            p.drawText(self.rect(), Qt.AlignmentFlag.AlignCenter, Trans.t("edit_hint"))

        # Monochrome white selection marquee
        if self._selection_rect is not None and not self._selection_rect.isEmpty():
            p.setPen(QPen(QColor(255, 255, 255, 180), 1, Qt.PenStyle.DashLine))
            p.setBrush(QBrush(QColor(255, 255, 255, 22)))
            p.drawRect(self._selection_rect)
