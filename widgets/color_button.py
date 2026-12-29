from PyQt6.QtWidgets import QPushButton, QSizePolicy
from PyQt6.QtGui import QColor, QPainter, QFont, QPen, QPainterPath
from PyQt6.QtCore import pyqtSignal, Qt, QRectF
from core.theme import Theme, set_style_props


class ColorButton(QPushButton):
    colorChanged = pyqtSignal(list)  # RGBA list

    def __init__(self, color_rgba=None, parent=None):
        super().__init__(parent)
        self.setFixedHeight(30)
        self.setMinimumWidth(100)
        self.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        set_style_props(self, variant="color-swatch")
        self._color = [255, 255, 255, 255]
        self._hover = False
        self.set_color(color_rgba or [255, 255, 255, 255])
        self.clicked.connect(self._pick_color)

    def set_color(self, val):
        try:
            if isinstance(val, (list, tuple)):
                rgba = [max(0, min(255, int(x))) for x in val]
                if len(rgba) == 3:
                    rgba.append(255)
                self._color = rgba[:4] if len(rgba) >= 4 else [255, 255, 255, 255]
            else:
                self._color = [255, 255, 255, 255]
        except Exception:
            self._color = [255, 255, 255, 255]
        self.update()

    def _pick_color(self):
        from widgets.color_picker_dialog import ColorPickerDialog
        result = ColorPickerDialog.get_color(list(self._color), parent=self)
        if result is not None:
            self._color = result
            self.update()
            self.colorChanged.emit(list(self._color))

    def enterEvent(self, e):
        self._hover = True
        self.update()
        super().enterEvent(e)

    def leaveEvent(self, e):
        self._hover = False
        self.update()
        super().leaveEvent(e)

    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        p.setRenderHint(QPainter.RenderHint.TextAntialiasing)

        w, h = self.width(), self.height()
        swatch_w = 34
        radius = 7

        # Monochrome OLED Border
        border_color = Theme.qcolor("border_focus") if self._hover else Theme.qcolor("border_default")
        p.setPen(QPen(border_color, 1.2))
        p.setBrush(Theme.qcolor("bg_base"))
        p.drawRoundedRect(QRectF(0.6, 0.6, w - 1.2, h - 1.2), radius, radius)

        # Clip left swatch to rounded left corners
        swatch_path = QPainterPath()
        swatch_path.addRoundedRect(QRectF(1.2, 1.2, swatch_w + radius, h - 2.4), radius - 1, radius - 1)
        swatch_clip = QPainterPath()
        swatch_clip.addRect(QRectF(1.2, 1.2, swatch_w - 1.2, h - 2.4))
        p.save()
        p.setClipPath(swatch_clip.intersected(swatch_path))

        cell = 5
        for row in range(0, h, cell):
            for col in range(0, swatch_w, cell):
                is_light = (row // cell + col // cell) % 2 == 0
                c = QColor(68, 68, 72) if is_light else QColor(36, 36, 40)
                p.fillRect(col, row, cell, cell, c)

        p.fillRect(1, 1, swatch_w, h - 2, QColor(*self._color))
        p.restore()

        p.setPen(QPen(Theme.qcolor("border_default"), 1))
        p.drawLine(swatch_w, 2, swatch_w, h - 2)

        r, g, b, a = self._color
        text = f"#{r:02X}{g:02X}{b:02X} · {int(round(a / 255.0 * 100))}%"
        font = QFont("Consolas", 9) if QFont("Consolas").exactMatch() else QFont("monospace", 9)
        font.setStyleStrategy(QFont.StyleStrategy.PreferAntialias)
        font.setHintingPreference(QFont.HintingPreference.PreferFullHinting)
        p.setFont(font)
        p.setPen(Theme.qcolor("text_secondary") if self._hover else Theme.qcolor("text_muted"))
        text_rect = QRectF(swatch_w + 10, 0, w - swatch_w - 12, h)
        p.drawText(text_rect, Qt.AlignmentFlag.AlignVCenter | Qt.AlignmentFlag.AlignLeft, text)
