from dataclasses import dataclass
from PyQt6.QtWidgets import QWidget
from PyQt6.QtGui import QPainter, QColor
from PyQt6.QtCore import Qt, QTimer
from core.events import events
from core.config_manager import ConfigManager
from core.coordinate_utils import key_display_rect
from core.key_listener import key_code_matches


@dataclass
class RainBar:
    key_id: str
    key_code: str
    cx: int
    width: int
    bottom_y: float
    height: float
    color: tuple
    corner_radius: int = 8
    border_width: int = 2
    growing: bool = True
    opacity: float = 1.0


class RainOverlay(QWidget):
    def __init__(self, rain_layer=0, parent=None):
        super().__init__(parent)
        self.rain_layer = rain_layer
        self.setAttribute(Qt.WidgetAttribute.WA_TransparentForMouseEvents)
        self.setAttribute(Qt.WidgetAttribute.WA_TranslucentBackground)

        self._bars: list[RainBar] = []
        self._cfg = ConfigManager.load()
        self._rain_cfg = self._cfg.get("rain", {})

        events.key_pressed.connect(self._on_key_press)
        events.key_released.connect(self._on_key_release)

        self._timer = QTimer(self)
        self._timer.timeout.connect(self._tick)
        if self._rain_cfg.get("enabled", True):
            self._timer.start(16)

    def cleanup(self):
        self._timer.stop()
        try:
            events.key_pressed.disconnect(self._on_key_press)
        except (TypeError, RuntimeError):
            pass
        try:
            events.key_released.disconnect(self._on_key_release)
        except (TypeError, RuntimeError):
            pass
        self._bars.clear()

    def reload_config(self):
        self._cfg = ConfigManager.load()
        self._rain_cfg = self._cfg.get("rain", {})
        if self._rain_cfg.get("enabled", True):
            if not self._timer.isActive():
                self._timer.start(16)
        else:
            self._timer.stop()
            self._bars.clear()
            self.update()

    def _get_matching_keys(self, key_code: str) -> list[dict]:
        matched = []
        for k in self._cfg.get("keys", []):
            if k.get("key_type", "normal") != "normal":
                continue
            if k.get("rain_layer", 0) != self.rain_layer:
                continue
            if key_code_matches(k.get("key_code", ""), key_code):
                matched.append(k)
        return matched

    def _on_key_press(self, key_code: str):
        if not self._rain_cfg.get("enabled", True):
            return

        matched_keys = self._get_matching_keys(key_code)
        if not matched_keys:
            return

        dw_cfg = self._cfg.get("display_window", {})
        grid_size = dw_cfg.get("grid_size", 2)
        key_spacing = dw_cfg.get("key_spacing", 0)
        color_link = self._rain_cfg.get("color_link", True)

        for key_cfg in matched_keys:
            kid = key_cfg.get("id", "")
            if any(b.key_id == kid and b.growing for b in self._bars):
                continue

            color = key_cfg.get("rain_color", [255, 255, 255, 160]) if color_link else [255, 255, 255, 160]
            mapped_x, mapped_y, kw_w, kw_h = key_display_rect(key_cfg, grid_size, key_spacing)
            rain_offset_y = key_cfg.get("rain_offset_y", 0)
            rain_thickness = key_cfg.get("rain_thickness", 0)

            bar = RainBar(
                key_id=kid,
                key_code=key_cfg.get("key_code", "").lower(),
                cx=mapped_x + kw_w // 2,
                width=max(1, kw_w + rain_thickness),
                bottom_y=mapped_y + kw_h + rain_offset_y,
                height=0.0,
                color=tuple(color),
                corner_radius=key_cfg.get("corner_radius", 10),
                border_width=key_cfg.get("border_width", 2),
            )
            self._bars.append(bar)

    def _on_key_release(self, key_code: str):
        for bar in self._bars:
            if bar.growing and key_code_matches(bar.key_code, key_code):
                bar.growing = False

    def _tick(self):
        if not self._bars:
            return
        speed = self._rain_cfg.get("speed_up", 6)
        grow_speed = self._rain_cfg.get("grow_speed", 6)
        fade_speed = self._rain_cfg.get("fade_speed", 0.018)
        fade_enabled = self._rain_cfg.get("fade_enabled", True)
        max_bar_height = max(400, self.height() + 200)

        alive = []
        for bar in self._bars:
            if bar.growing:
                bar.height = min(max_bar_height, bar.height + grow_speed)
                alive.append(bar)
            else:
                bar.bottom_y -= speed
                if fade_enabled:
                    bar.opacity = max(0.0, bar.opacity - fade_speed)
                else:
                    bar.opacity = 1.0
                if not ((fade_enabled and bar.opacity <= 0.0) or bar.bottom_y < 0):
                    alive.append(bar)
        self._bars = alive
        self.update()

    def paintEvent(self, _):
        if not self._bars:
            return
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)

        for bar in self._bars:
            alpha = max(0, min(255, int(bar.color[3] * bar.opacity)))
            color = QColor(bar.color[0], bar.color[1], bar.color[2], alpha)
            p.setBrush(color)
            p.setPen(Qt.PenStyle.NoPen)

            border_w = bar.border_width
            r = max(0, bar.corner_radius - border_w)
            draw_w = max(1, bar.width - 2 * border_w)
            draw_x = int(bar.cx - bar.width / 2 + border_w)

            draw_bottom_y = bar.bottom_y - border_w
            draw_top_y = draw_bottom_y - bar.height
            draw_h = max(0, int(bar.height))

            if draw_h > 0:
                p.drawRoundedRect(draw_x, int(draw_top_y), draw_w, draw_h, r, r)
