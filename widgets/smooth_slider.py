from PyQt6.QtWidgets import QWidget
from PyQt6.QtGui import QPainter, QMouseEvent
from PyQt6.QtCore import Qt, pyqtSignal, QRectF
from core.theme import Theme


class SmoothSlider(QWidget):
    valueChanged = pyqtSignal(int)
    sliderReleased = pyqtSignal()

    def __init__(self, min_val=0, max_val=100, default_val=50, parent=None):
        super().__init__(parent)
        self.setMinimumSize(90, 26)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self._min = min_val
        self._max = max_val
        self._val = max(self._min, min(self._max, default_val))
        self._hover = False
        self._pressed = False

        # Monochrome OLED style constants
        self.TRACK_H = 4
        self.THUMB_R = 7
        self.TRACK_COLOR = Theme.qcolor("border_default")
        self.FILL_COLOR = Theme.qcolor("accent")
        self.THUMB_COLOR = Theme.qcolor("text_primary")
        self.THUMB_RING = Theme.qcolor("bg_base")
        self.GLOW_COLOR = Theme.qcolor("accent", 36)

    def value(self) -> int:
        return self._val

    def setValue(self, val: int):
        clamped = max(self._min, min(self._max, int(val)))
        if clamped == self._val:
            return
        self._val = clamped
        self.update()
        self.valueChanged.emit(self._val)

    def setRange(self, min_val: int, max_val: int):
        self._min = min_val
        self._max = max_val
        self._val = max(self._min, min(self._max, self._val))
        self.update()

    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)

        w = self.width()
        h = self.height()
        span = self._max - self._min
        ratio = (self._val - self._min) / span if span > 0 else 0.0
        ratio = max(0.0, min(1.0, ratio))

        pad = self.THUMB_R + 2
        track_w = max(1.0, w - 2 * pad)
        track_y = h / 2.0 - self.TRACK_H / 2.0
        thumb_x = pad + track_w * ratio

        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(self.TRACK_COLOR)
        p.drawRoundedRect(QRectF(pad, track_y, track_w, self.TRACK_H), self.TRACK_H / 2.0, self.TRACK_H / 2.0)

        fill_w = max(0.0, thumb_x - pad)
        if fill_w > 0:
            p.setBrush(self.FILL_COLOR)
            p.drawRoundedRect(QRectF(pad, track_y, fill_w, self.TRACK_H), self.TRACK_H / 2.0, self.TRACK_H / 2.0)

        if self._hover or self._pressed:
            p.setBrush(self.GLOW_COLOR)
            r_glow = self.THUMB_R + 4
            p.drawEllipse(QRectF(thumb_x - r_glow, h / 2.0 - r_glow, r_glow * 2, r_glow * 2))

        p.setBrush(self.THUMB_RING)
        r_ring = self.THUMB_R + 1.2
        p.drawEllipse(QRectF(thumb_x - r_ring, h / 2.0 - r_ring, r_ring * 2, r_ring * 2))

        p.setBrush(self.THUMB_COLOR)
        p.drawEllipse(QRectF(thumb_x - self.THUMB_R, h / 2.0 - self.THUMB_R, self.THUMB_R * 2, self.THUMB_R * 2))

    def enterEvent(self, e):
        self._hover = True
        self.update()
        super().enterEvent(e)

    def leaveEvent(self, e):
        self._hover = False
        self.update()
        super().leaveEvent(e)

    def mousePressEvent(self, e: QMouseEvent):
        if e.button() == Qt.MouseButton.LeftButton:
            self._pressed = True
            self._update_val_from_pos(e.position().x())
            e.accept()

    def mouseMoveEvent(self, e: QMouseEvent):
        if e.buttons() & Qt.MouseButton.LeftButton:
            self._update_val_from_pos(e.position().x())
            e.accept()

    def mouseReleaseEvent(self, e: QMouseEvent):
        if e.button() == Qt.MouseButton.LeftButton:
            self._pressed = False
            self.update()
            self.sliderReleased.emit()
            e.accept()

    def _update_val_from_pos(self, x: float):
        pad = self.THUMB_R + 2
        track_w = self.width() - 2 * pad
        if track_w <= 0:
            return
        rel_x = max(0.0, min(float(track_w), x - pad))
        ratio = rel_x / track_w
        val = int(round(self._min + ratio * (self._max - self._min)))
        if val != self._val:
            self.setValue(val)
