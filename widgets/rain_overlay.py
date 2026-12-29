from dataclasses import dataclass
from PyQt6.QtWidgets import QWidget
from PyQt6.QtGui import QPainter, QColor
from PyQt6.QtCore import Qt, QRect, QTimer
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
    direction: str = "up"
    growing: bool = True
    opacity: float = 1.0


class RainOverlay(QWidget):
    def __init__(self, rain_layer=0, parent=None):
        super().__init__(parent)
        self.rain_layer = rain_layer
        self.setAttribute(Qt.WidgetAttribute.WA_TransparentForMouseEvents)
        self.setAttribute(Qt.WidgetAttribute.WA_TranslucentBackground)

        self._bars: list[RainBar] = []
        self._prev_dirty_rect: QRect | None = None
        self._cfg = ConfigManager.load()
        self._rain_cfg = self._cfg.get("rain", {})

        events.key_pressed.connect(self._on_key_press)
        events.key_released.connect(self._on_key_release)

        self._timer = QTimer(self)
        self._timer.timeout.connect(self._tick)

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
        self._prev_dirty_rect = None

    def reload_config(self):
        self._cfg = ConfigManager.load()
        self._rain_cfg = self._cfg.get("rain", {})
        if self._rain_cfg.get("enabled", True):
            if self._bars and not self._timer.isActive():
                self._timer.start(16)
        else:
            self._timer.stop()
            self._bars.clear()
            self._prev_dirty_rect = None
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

            direction = self._rain_cfg.get("direction", "up")
            anchor_y = (
                mapped_y + rain_offset_y
                if direction == "down"
                else mapped_y + kw_h + rain_offset_y
            )
            bar = RainBar(
                key_id=kid,
                key_code=key_cfg.get("key_code", "").lower(),
                cx=mapped_x + kw_w // 2,
                width=max(1, kw_w + rain_thickness),
                bottom_y=anchor_y,
                height=0.0,
                color=tuple(color),
                corner_radius=key_cfg.get("corner_radius", 10),
                border_width=key_cfg.get("border_width", 2),
                direction=direction,
            )
            self._bars.append(bar)
            if not self._timer.isActive():
                self._timer.start(16)

    def _on_key_release(self, key_code: str):
        for bar in self._bars:
            if bar.growing and key_code_matches(bar.key_code, key_code):
                bar.growing = False

    def _bars_bounding_rect(self) -> QRect | None:
        if not self._bars:
            return None
        min_x = None
        min_y = None
        max_x = None
        max_y = None
        for bar in self._bars:
            pad = max(2, int(bar.border_width) + 2)
            x1 = int(bar.cx - bar.width / 2) - pad
            x2 = int(bar.cx + bar.width / 2) + pad
            if bar.direction == "down":
                y1 = int(bar.bottom_y) - pad
                y2 = int(bar.bottom_y + bar.border_width + bar.height) + pad
            else:
                y1 = int(bar.bottom_y - bar.border_width - bar.height) - pad
                y2 = int(bar.bottom_y) + pad
            min_x = x1 if min_x is None else min(min_x, x1)
            min_y = y1 if min_y is None else min(min_y, y1)
            max_x = x2 if max_x is None else max(max_x, x2)
            max_y = y2 if max_y is None else max(max_y, y2)
        return QRect(min_x, min_y, max(1, max_x - min_x + 1), max(1, max_y - min_y + 1))

    def _tick(self):
        if not self._bars:
            if self._timer.isActive():
                self._timer.stop()
            if self._prev_dirty_rect is not None:
                dirty = self._prev_dirty_rect
                self._prev_dirty_rect = None
                self.update(dirty)
            return
        speed = self._rain_cfg.get("speed_up", 6)
        grow_speed = self._rain_cfg.get("grow_speed", 6)
        fade_speed = self._rain_cfg.get("fade_speed", 0.018)
        fade_enabled = self._rain_cfg.get("fade_enabled", True)
        max_bar_height = max(400, self.height() + 200)

        prev_rect = self._prev_dirty_rect
        alive = []
        for bar in self._bars:
            if bar.growing:
                bar.height = min(max_bar_height, bar.height + grow_speed)
                alive.append(bar)
            else:
                if bar.direction == "down":
                    bar.bottom_y += speed
                    offscreen = bar.bottom_y > self.height()
                else:
                    bar.bottom_y -= speed
                    offscreen = bar.bottom_y < 0
                if fade_enabled:
                    bar.opacity = max(0.0, bar.opacity - fade_speed)
                else:
                    bar.opacity = 1.0
                if not ((fade_enabled and bar.opacity <= 0.0) or offscreen):
                    alive.append(bar)
        self._bars = alive
        curr_rect = self._bars_bounding_rect()
        self._prev_dirty_rect = curr_rect
        if not self._bars:
            self._timer.stop()
        if prev_rect is not None and curr_rect is not None:
            self.update(prev_rect.united(curr_rect))
        elif curr_rect is not None:
            self.update(curr_rect)
        elif prev_rect is not None:
            self.update(prev_rect)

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

            if bar.direction == "down":
                draw_top_y = bar.bottom_y + border_w
            else:
                draw_bottom_y = bar.bottom_y - border_w
                draw_top_y = draw_bottom_y - bar.height
            draw_h = max(0, int(bar.height))

            if draw_h > 0:
                p.drawRoundedRect(draw_x, int(draw_top_y), draw_w, draw_h, r, r)
