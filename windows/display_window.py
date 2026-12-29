import ctypes
import sys
from PyQt6.QtWidgets import QWidget
from PyQt6.QtCore import Qt
from PyQt6.QtGui import QPainter, QColor, QMouseEvent
from core.config_manager import ConfigManager
from core.coordinate_utils import get_display_window_mapped_size, key_display_rect
from core.logger import get_logger
from core.window_utils import clamp_to_screens
from core.events import events
from widgets.key_widget import KeyWidget
from widgets.rain_overlay import RainOverlay

logger = get_logger("display_window")

_GWL_EXSTYLE = -20
_WS_EX_TRANSPARENT = 0x00000020
_WS_EX_NOACTIVATE = 0x08000000
_WS_EX_TOOLWINDOW = 0x00000080
_GWL_HWNDPARENT = -8


def _create_hidden_owner() -> int:
    """Create an invisible WS_EX_TOOLWINDOW helper window so Windows hides
    DisplayWindow from the taskbar while keeping it visible to OBS capture."""
    try:
        return ctypes.windll.user32.CreateWindowExW(
            _WS_EX_TOOLWINDOW,
            "STATIC",
            None,
            0,
            0, 0, 0, 0,
            0, 0, 0, None,
        )
    except Exception as exc:
        logger.debug("Failed to create hidden toolwindow owner: %s", exc)
        return 0


class DisplayWindow(QWidget):
    def __init__(self, parent=None):
        super().__init__(parent)
        self._config = ConfigManager.load()
        self._cfg = self._config.get("display_window", {})
        self._hidden_owner = 0
        self._user_hidden = False
        self._dragging = False
        self._click_through = bool(self._cfg.get("click_through", False))

        self.setWindowTitle("MercyKPS Overlay")
        self.setWindowFlags(
            Qt.WindowType.FramelessWindowHint
            | Qt.WindowType.WindowStaysOnTopHint
        )
        self.setAttribute(Qt.WidgetAttribute.WA_TranslucentBackground)
        self.setAttribute(Qt.WidgetAttribute.WA_TransparentForMouseEvents, self._click_through)

        mapped_win_w, mapped_win_h = get_display_window_mapped_size(self._cfg, self._config.get("keys", []))
        x = self._cfg.get("x", 100)
        y = self._cfg.get("y", 100)
        safe_x, safe_y = clamp_to_screens(x, y, mapped_win_w, mapped_win_h)
        if (safe_x, safe_y) != (x, y):
            self._cfg["x"] = safe_x
            self._cfg["y"] = safe_y
            self._cfg["monitor"] = 0
            ConfigManager.save(save_profile=False)

        self.setGeometry(safe_x, safe_y, mapped_win_w, mapped_win_h)

        self.rain_overlays: dict[int, RainOverlay] = {}
        self._key_widgets: list[KeyWidget] = []
        self._init_keys()

        events.config_changed.connect(self._on_config_changed)

    def is_click_through(self) -> bool:
        return self._click_through

    def set_click_through(self, enabled: bool) -> None:
        self._click_through = bool(enabled)
        if self._click_through:
            self._dragging = False
        self.setAttribute(Qt.WidgetAttribute.WA_TransparentForMouseEvents, self._click_through)
        self._apply_win32_click_through()

    def _apply_win32_click_through(self) -> None:
        if sys.platform != "win32":
            return
        try:
            hwnd = int(self.winId())
            ex = ctypes.windll.user32.GetWindowLongW(hwnd, _GWL_EXSTYLE)
            if self._click_through:
                ex |= _WS_EX_TRANSPARENT | _WS_EX_NOACTIVATE
            else:
                ex = (ex & ~_WS_EX_TRANSPARENT) | _WS_EX_NOACTIVATE
            ctypes.windll.user32.SetWindowLongW(hwnd, _GWL_EXSTYLE, ex)
        except Exception as exc:
            logger.warning("Failed to update click-through window style: %s", exc)

    def showEvent(self, event):
        super().showEvent(event)
        if sys.platform == "win32" and not getattr(self, "_owner_hwnd_set", False):
            self._owner_hwnd_set = True
            try:
                hwnd = int(self.winId())
                owner = _create_hidden_owner()
                if owner:
                    self._hidden_owner = owner
                    ctypes.windll.user32.SetWindowLongPtrW(hwnd, _GWL_HWNDPARENT, owner)
                    ex = ctypes.windll.user32.GetWindowLongW(hwnd, _GWL_EXSTYLE)
                    ctypes.windll.user32.SetWindowLongW(hwnd, _GWL_EXSTYLE, ex | _WS_EX_NOACTIVATE)
            except Exception as exc:
                logger.warning("Failed to attach hidden owner window: %s", exc)
        self._apply_win32_click_through()

    def closeEvent(self, event):
        self._clear_children()
        if sys.platform == "win32" and self._hidden_owner:
            try:
                ctypes.windll.user32.DestroyWindow(self._hidden_owner)
            except Exception as exc:
                logger.warning("Failed to destroy hidden owner window: %s", exc)
            self._hidden_owner = 0
        super().closeEvent(event)

    def resizeEvent(self, e):
        super().resizeEvent(e)
        for overlay in self.rain_overlays.values():
            overlay.resize(self.size())

    def _clear_children(self):
        for w in self._key_widgets:
            w.cleanup()
            w.setParent(None)
            w.deleteLater()
        self._key_widgets.clear()

        for overlay in self.rain_overlays.values():
            overlay.cleanup()
            overlay.setParent(None)
            overlay.deleteLater()
        self.rain_overlays.clear()

    def _init_keys(self):
        self._config = ConfigManager.load()
        self._clear_children()

        dw_cfg = self._config.get("display_window", {})
        grid_size = dw_cfg.get("grid_size", 2)
        key_spacing = dw_cfg.get("key_spacing", 0)

        rain_layers = {k.get("rain_layer", 0) for k in self._config.get("keys", [])}
        for r_layer in rain_layers:
            overlay = RainOverlay(r_layer, self)
            overlay.resize(self.size())
            overlay.show()
            self.rain_overlays[r_layer] = overlay

        for key_cfg in self._config.get("keys", []):
            kw = KeyWidget(key_cfg, is_preview=False, grid_size=grid_size, parent=self)
            x, y, w, h = key_display_rect(key_cfg, grid_size, key_spacing)
            kw.setGeometry(x, y, w, h)
            kw.show()
            self._key_widgets.append(kw)

        self._update_z_order()

    def _update_z_order(self):
        items = []
        for r_layer, overlay in self.rain_overlays.items():
            items.append((r_layer, 1, overlay))
        for kw in self._key_widgets:
            k_layer = kw.cfg.get("key_layer", 0)
            items.append((k_layer, 0, kw))

        items.sort(key=lambda item: (item[0], item[1]), reverse=True)
        for _, _, widget in items:
            widget.raise_()

    def _on_config_changed(self, new_config):
        self._config = new_config
        self._cfg = self._config.get("display_window", {})
        click_through = bool(self._cfg.get("click_through", False))
        if click_through != self._click_through:
            self.set_click_through(click_through)

        mapped_win_w, mapped_win_h = get_display_window_mapped_size(self._cfg, self._config.get("keys", []))
        if self.width() != mapped_win_w or self.height() != mapped_win_h:
            self.resize(mapped_win_w, mapped_win_h)

        keys = self._config.get("keys", [])
        current_ids = {kw.key_id for kw in self._key_widgets}
        new_ids = {k.get("id") for k in keys}
        current_types = {kw.key_id: kw.cfg.get("key_type", "normal") for kw in self._key_widgets}
        new_types = {k.get("id"): k.get("key_type", "normal") for k in keys}
        new_rain_layers = {k.get("rain_layer", 0) for k in keys}

        if (
            current_ids != new_ids
            or current_types != new_types
            or set(self.rain_overlays.keys()) != new_rain_layers
        ):
            self._init_keys()
        else:
            key_map = {k.get("id"): k for k in keys}
            grid_size = self._cfg.get("grid_size", 2)
            key_spacing = self._cfg.get("key_spacing", 0)
            for kw in self._key_widgets:
                key_cfg = key_map.get(kw.key_id)
                if key_cfg is not None:
                    kw.cfg = key_cfg
                    kw.key_code = key_cfg.get("key_code", "").lower()
                    kw.grid_size = grid_size
                    x, y, w, h = key_display_rect(key_cfg, grid_size, key_spacing)
                    kw.setGeometry(x, y, w, h)
                    kw.update()
            self._update_z_order()

        for overlay in self.rain_overlays.values():
            overlay.reload_config()
        self.update()

    def paintEvent(self, _):
        p = QPainter(self)
        bg = self._cfg.get("background_color", [0, 0, 0, 0])
        if len(bg) >= 4 and bg[3] > 0:
            p.fillRect(self.rect(), QColor(*bg[:4]))

    def mousePressEvent(self, e: QMouseEvent):
        if self._click_through:
            e.ignore()
            return
        if e.button() == Qt.MouseButton.LeftButton:
            self._dragging = True
            self._drag_start = e.globalPosition().toPoint()
            self._win_start = self.pos()
            e.accept()

    def mouseMoveEvent(self, e: QMouseEvent):
        self.update()
        if self._dragging and e.buttons() == Qt.MouseButton.LeftButton and hasattr(self, "_drag_start"):
            delta = e.globalPosition().toPoint() - self._drag_start
            new_pos = self._win_start + delta
            self.move(new_pos)
            self._cfg["x"] = new_pos.x()
            self._cfg["y"] = new_pos.y()
            e.accept()

    def mouseReleaseEvent(self, e: QMouseEvent):
        if e.button() == Qt.MouseButton.LeftButton and self._dragging:
            self._dragging = False
            ConfigManager.save(save_profile=False)
            e.accept()
