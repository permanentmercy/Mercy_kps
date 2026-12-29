from PyQt6.QtWidgets import (
    QDialog, QVBoxLayout, QHBoxLayout, QLabel, QSpinBox,
    QLineEdit, QPushButton, QWidget, QGridLayout
)
from PyQt6.QtCore import Qt, QPoint, QRect, pyqtSignal
from PyQt6.QtGui import QPainter, QColor, QLinearGradient, QPen, QFont, QMouseEvent
from core.i18n import Trans
from core.window_utils import clamp_to_screens


class SVSquare(QWidget):
    changed = pyqtSignal(float, float)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFixedSize(230, 200)
        self.setCursor(Qt.CursorShape.CrossCursor)
        self._hue = 0.0
        self._s = 1.0
        self._v = 1.0
        self._pressed = False

    def set_hsv(self, h, s, v):
        self._hue = h
        self._s = s
        self._v = v
        self.update()

    def _pos_to_sv(self, pos):
        s = max(0.0, min(1.0, pos.x() / max(1, self.width() - 1)))
        v = max(0.0, min(1.0, 1.0 - pos.y() / max(1, self.height() - 1)))
        return s, v

    def mousePressEvent(self, e: QMouseEvent):
        self._pressed = True
        s, v = self._pos_to_sv(e.position().toPoint())
        self._s, self._v = s, v
        self.changed.emit(s, v)
        self.update()

    def mouseMoveEvent(self, e: QMouseEvent):
        if self._pressed:
            s, v = self._pos_to_sv(e.position().toPoint())
            self._s, self._v = s, v
            self.changed.emit(s, v)
            self.update()

    def mouseReleaseEvent(self, _):
        self._pressed = False

    def paintEvent(self, _):
        p = QPainter(self)
        w, h = self.width(), self.height()
        base = QColor.fromHsvF(self._hue, 1.0, 1.0)

        grad_h = QLinearGradient(0, 0, w, 0)
        grad_h.setColorAt(0.0, QColor(255, 255, 255))
        grad_h.setColorAt(1.0, base)
        p.fillRect(0, 0, w, h, grad_h)

        grad_v = QLinearGradient(0, 0, 0, h)
        grad_v.setColorAt(0.0, QColor(0, 0, 0, 0))
        grad_v.setColorAt(1.0, QColor(0, 0, 0, 255))
        p.fillRect(0, 0, w, h, grad_v)

        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        cx = int(self._s * (w - 1))
        cy = int((1.0 - self._v) * (h - 1))
        p.setPen(QPen(QColor(255, 255, 255), 2))
        p.setBrush(Qt.BrushStyle.NoBrush)
        p.drawEllipse(QPoint(cx, cy), 6, 6)
        p.setPen(QPen(QColor(0, 0, 0), 1))
        p.drawEllipse(QPoint(cx, cy), 7, 7)


class HueStrip(QWidget):
    changed = pyqtSignal(float)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFixedSize(20, 200)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self._hue = 0.0
        self._pressed = False

    def set_hue(self, h):
        self._hue = max(0.0, min(1.0, h))
        self.update()

    def _pos_to_hue(self, y):
        return max(0.0, min(1.0, y / max(1, self.height() - 1)))

    def mousePressEvent(self, e):
        self._pressed = True
        self._hue = self._pos_to_hue(e.position().y())
        self.changed.emit(self._hue)
        self.update()

    def mouseMoveEvent(self, e):
        if self._pressed:
            self._hue = self._pos_to_hue(e.position().y())
            self.changed.emit(self._hue)
            self.update()

    def mouseReleaseEvent(self, _):
        self._pressed = False

    def paintEvent(self, _):
        p = QPainter(self)
        w, h = self.width(), self.height()
        grad = QLinearGradient(0, 0, 0, h)
        for i in range(7):
            grad.setColorAt(i / 6.0, QColor.fromHsvF(i / 6.0, 1.0, 1.0))
        p.fillRect(0, 0, w, h, grad)

        cy = int(self._hue * (h - 1))
        p.setPen(QPen(QColor(255, 255, 255), 2))
        p.drawLine(0, cy, w, cy)
        p.setPen(QPen(QColor(0, 0, 0), 1))
        p.drawLine(0, cy - 1, w, cy - 1)
        p.drawLine(0, cy + 1, w, cy + 1)


class AlphaStrip(QWidget):
    changed = pyqtSignal(int)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFixedHeight(18)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self._color = QColor(255, 255, 255)
        self._alpha = 255
        self._pressed = False

    def set_color(self, color: QColor, alpha: int):
        self._color = color
        self._alpha = max(0, min(255, alpha))
        self.update()

    def _pos_to_alpha(self, x):
        return max(0, min(255, int(round(x / max(1, self.width() - 1) * 255))))

    def mousePressEvent(self, e):
        self._pressed = True
        self._alpha = self._pos_to_alpha(e.position().x())
        self.changed.emit(self._alpha)
        self.update()

    def mouseMoveEvent(self, e):
        if self._pressed:
            self._alpha = self._pos_to_alpha(e.position().x())
            self.changed.emit(self._alpha)
            self.update()

    def mouseReleaseEvent(self, _):
        self._pressed = False

    def paintEvent(self, _):
        p = QPainter(self)
        w, h = self.width(), self.height()
        cell = 6
        for row in range(0, h, cell):
            for col in range(0, w, cell):
                c = QColor(120, 120, 124) if (row // cell + col // cell) % 2 == 0 else QColor(68, 68, 72)
                p.fillRect(col, row, cell, cell, c)

        c_trans = QColor(self._color)
        c_trans.setAlpha(0)
        c_opaque = QColor(self._color)
        c_opaque.setAlpha(255)
        grad = QLinearGradient(0, 0, w, 0)
        grad.setColorAt(0.0, c_trans)
        grad.setColorAt(1.0, c_opaque)
        p.fillRect(0, 0, w, h, grad)

        cx = int(self._alpha / 255.0 * (w - 1))
        p.setPen(QPen(QColor(255, 255, 255), 2))
        p.drawLine(cx, 0, cx, h)
        p.setPen(QPen(QColor(0, 0, 0), 1))
        p.drawLine(cx - 1, 0, cx - 1, h)
        p.drawLine(cx + 1, 0, cx + 1, h)


class ColorPreview(QWidget):
    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFixedHeight(36)
        self._old = QColor(255, 255, 255, 255)
        self._new = QColor(255, 255, 255, 255)

    def set_colors(self, old: QColor, new: QColor):
        self._old = old
        self._new = new
        self.update()

    def _draw_checker(self, p, rect):
        cell = 6
        for row in range(0, rect.height(), cell):
            for col in range(0, rect.width(), cell):
                c = QColor(72, 72, 76) if (row // cell + col // cell) % 2 == 0 else QColor(42, 42, 46)
                p.fillRect(rect.x() + col, rect.y() + row, cell, cell, c)

    def paintEvent(self, _):
        p = QPainter(self)
        w, h = self.width(), self.height()
        half = w // 2
        left = QRect(0, 0, half, h)
        right = QRect(half, 0, w - half, h)

        self._draw_checker(p, left)
        p.fillRect(left, self._old)
        self._draw_checker(p, right)
        p.fillRect(right, self._new)

        p.setPen(QPen(QColor("#27272A"), 1))
        p.drawLine(half, 0, half, h)

        p.setFont(QFont("Segoe UI", 8))
        p.setPen(QColor(220, 220, 220))
        p.drawText(left, Qt.AlignmentFlag.AlignCenter, Trans.t("old_color", "旧"))
        p.drawText(right, Qt.AlignmentFlag.AlignCenter, Trans.t("new_color", "新"))


PRESETS = [
    [255, 255, 255, 255], [200, 200, 200, 200], [0, 0, 0, 255], [0, 0, 0, 0],
    [108, 99, 255, 255], [72, 149, 239, 255], [67, 217, 173, 255], [39, 174, 96, 255],
    [255, 235, 59, 255], [255, 152, 0, 255], [244, 67, 54, 255], [233, 30, 99, 255],
    [240, 240, 245, 60], [255, 255, 255, 160], [108, 99, 255, 160], [0, 0, 0, 120],
]

DIALOG_STYLE = """
QDialog { background-color: transparent; }
#PickerBg {
    background-color: #111114;
    border: 1px solid #27272A;
    border-radius: 14px;
}
QLabel {
    color: #A1A1AA;
    font-size: 12px;
    background: transparent;
}
QSpinBox {
    background-color: #09090B;
    border: 1px solid #27272A;
    border-radius: 6px;
    color: #FAFAFA;
    padding: 4px 6px;
    font-size: 12px;
    min-width: 50px;
}
QSpinBox:focus { border-color: #FAFAFA; }
QSpinBox::up-button, QSpinBox::down-button { width: 0px; }
QLineEdit {
    background-color: #09090B;
    border: 1px solid #27272A;
    border-radius: 6px;
    color: #FAFAFA;
    padding: 4px 8px;
    font-size: 12px;
    font-family: Consolas, monospace;
}
QLineEdit:focus { border-color: #FAFAFA; }
QPushButton#btn_ok {
    background-color: #FAFAFA;
    border: none;
    border-radius: 8px;
    color: #09090B;
    padding: 7px 20px;
    font-size: 12px;
    font-weight: 700;
}
QPushButton#btn_ok:hover { background-color: #E4E4E7; }
QPushButton#btn_cancel {
    background-color: #18181B;
    border: 1px solid #27272A;
    border-radius: 8px;
    color: #D4D4D8;
    padding: 7px 18px;
    font-size: 12px;
}
QPushButton#btn_cancel:hover { background-color: #222226; border-color: #52525B; }
QPushButton#btn_dlg_close {
    background-color: transparent;
    border: none;
    border-radius: 6px;
    color: #71717A;
    font-size: 16px;
    padding: 0;
}
QPushButton#btn_dlg_close:hover { background-color: #27272A; color: #FAFAFA; }
"""


class ColorPickerDialog(QDialog):
    def __init__(self, initial_rgba=None, parent=None):
        super().__init__(parent)
        self.setWindowFlags(Qt.WindowType.FramelessWindowHint | Qt.WindowType.Dialog)
        self.setAttribute(Qt.WidgetAttribute.WA_TranslucentBackground)
        self.setStyleSheet(DIALOG_STYLE)

        rgba = initial_rgba or [255, 255, 255, 255]
        if len(rgba) == 3:
            rgba = list(rgba) + [255]
        self._old_color = QColor(*rgba[:4])
        self._r, self._g, self._b, self._a = rgba[0], rgba[1], rgba[2], rgba[3]
        self._updating = False
        self._drag_start_pos = None
        self._drag_win_pos = None

        self._build_ui()
        self._sync_from_rgb()
        self.preview.set_colors(self._old_color, self._current_qcolor())
        self.adjustSize()

        from core.config_manager import ConfigManager
        cfg = ConfigManager.load()
        px = cfg.get("display_window", {}).get("picker_x")
        py = cfg.get("display_window", {}).get("picker_y")
        if px is not None and py is not None:
            sx, sy = clamp_to_screens(px, py, self.width(), self.height())
            self.move(sx, sy)
        elif parent:
            center = parent.mapToGlobal(parent.rect().center())
            sx, sy = clamp_to_screens(
                center.x() - self.width() // 2,
                center.y() - self.height() // 2,
                self.width(),
                self.height(),
            )
            self.move(sx, sy)

    def mousePressEvent(self, e: QMouseEvent):
        if e.button() == Qt.MouseButton.LeftButton and e.position().y() < 46:
            self._drag_start_pos = e.globalPosition().toPoint()
            self._drag_win_pos = self.pos()
            e.accept()
            return
        super().mousePressEvent(e)

    def mouseMoveEvent(self, e: QMouseEvent):
        if self._drag_start_pos is not None and e.buttons() == Qt.MouseButton.LeftButton:
            delta = e.globalPosition().toPoint() - self._drag_start_pos
            self.move(self._drag_win_pos + delta)
            e.accept()
            return
        super().mouseMoveEvent(e)

    def mouseReleaseEvent(self, e: QMouseEvent):
        if e.button() == Qt.MouseButton.LeftButton and self._drag_start_pos is not None:
            try:
                from core.config_manager import ConfigManager
                cfg = ConfigManager.load()
                cfg.setdefault("display_window", {})["picker_x"] = self.x()
                cfg["display_window"]["picker_y"] = self.y()
                ConfigManager.save(cfg, save_profile=False)
            except Exception:
                pass
            self._drag_start_pos = None
            self._drag_win_pos = None
        super().mouseReleaseEvent(e)

    def _build_ui(self):
        outer = QVBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)

        bg = QWidget()
        bg.setObjectName("PickerBg")
        outer.addWidget(bg)

        root = QVBoxLayout(bg)
        root.setContentsMargins(18, 16, 18, 18)
        root.setSpacing(12)

        # Header
        header = QHBoxLayout()
        header.setContentsMargins(0, 0, 0, 0)
        self.lbl_title = QLabel(Trans.t("select_color", "选择颜色"))
        self.lbl_title.setStyleSheet("font-size: 14px; font-weight: 700; color: #FAFAFA;")
        self.lbl_title.setCursor(Qt.CursorShape.SizeAllCursor)
        header.addWidget(self.lbl_title)
        header.addStretch()
        btn_x = QPushButton("×")
        btn_x.setObjectName("btn_dlg_close")
        btn_x.setFixedSize(26, 26)
        btn_x.setCursor(Qt.CursorShape.PointingHandCursor)
        btn_x.clicked.connect(self.reject)
        header.addWidget(btn_x)
        root.addLayout(header)

        picker_row = QHBoxLayout()
        picker_row.setSpacing(10)
        self.sv_square = SVSquare()
        self.sv_square.changed.connect(self._on_sv_changed)
        picker_row.addWidget(self.sv_square)

        self.hue_strip = HueStrip()
        self.hue_strip.changed.connect(self._on_hue_changed)
        picker_row.addWidget(self.hue_strip)
        root.addLayout(picker_row)

        alpha_row = QHBoxLayout()
        alpha_row.setSpacing(8)
        lbl_a = QLabel("A")
        lbl_a.setFixedWidth(12)
        alpha_row.addWidget(lbl_a)
        self.alpha_strip = AlphaStrip()
        self.alpha_strip.changed.connect(self._on_alpha_strip_changed)
        alpha_row.addWidget(self.alpha_strip)
        root.addLayout(alpha_row)

        self.preview = ColorPreview()
        root.addWidget(self.preview)

        rgba_grid = QGridLayout()
        rgba_grid.setSpacing(6)
        for col, (ch, vmax) in enumerate([("R", 255), ("G", 255), ("B", 255), ("A", 255)]):
            lbl = QLabel(ch)
            lbl.setAlignment(Qt.AlignmentFlag.AlignCenter)
            rgba_grid.addWidget(lbl, 0, col)
            spin = QSpinBox()
            spin.setRange(0, vmax)
            spin.setAlignment(Qt.AlignmentFlag.AlignCenter)
            setattr(self, f"spin_{ch.lower()}", spin)
            rgba_grid.addWidget(spin, 1, col)

        self.spin_r.valueChanged.connect(lambda _: self._on_spin_changed())
        self.spin_g.valueChanged.connect(lambda _: self._on_spin_changed())
        self.spin_b.valueChanged.connect(lambda _: self._on_spin_changed())
        self.spin_a.valueChanged.connect(lambda _: self._on_spin_changed())
        root.addLayout(rgba_grid)

        hex_row = QHBoxLayout()
        hex_row.setSpacing(8)
        hex_row.addWidget(QLabel("#"))
        self.edit_hex = QLineEdit()
        self.edit_hex.setPlaceholderText("RRGGBBAA")
        self.edit_hex.setMaxLength(8)
        self.edit_hex.editingFinished.connect(self._on_hex_changed)
        hex_row.addWidget(self.edit_hex)
        root.addLayout(hex_row)

        self.lbl_palette = QLabel(Trans.t("color_presets", "快捷预设"))
        self.lbl_palette.setStyleSheet("color: #71717A; font-size: 11px;")
        root.addWidget(self.lbl_palette)

        palette_grid = QGridLayout()
        palette_grid.setSpacing(5)
        for idx, preset in enumerate(PRESETS):
            btn = _PresetSwatch(preset)
            btn.clicked_color.connect(self._apply_preset)
            palette_grid.addWidget(btn, idx // 8, idx % 8)
        root.addLayout(palette_grid)

        btn_row = QHBoxLayout()
        btn_row.addStretch()
        btn_cancel = QPushButton(Trans.t("cancel", "取消"))
        btn_cancel.setObjectName("btn_cancel")
        btn_cancel.setCursor(Qt.CursorShape.PointingHandCursor)
        btn_cancel.clicked.connect(self.reject)
        btn_row.addWidget(btn_cancel)
        btn_ok = QPushButton(Trans.t("ok", "确定"))
        btn_ok.setObjectName("btn_ok")
        btn_ok.setCursor(Qt.CursorShape.PointingHandCursor)
        btn_ok.clicked.connect(self.accept)
        btn_row.addWidget(btn_ok)
        root.addLayout(btn_row)

    def _current_qcolor(self):
        return QColor(self._r, self._g, self._b, self._a)

    def _sync_from_rgb(self):
        if self._updating:
            return
        self._updating = True
        try:
            qc = QColor(self._r, self._g, self._b)
            h, s, v, _ = qc.getHsvF()
            if h < 0:
                h = 0.0
            self.sv_square.set_hsv(h, s, v)
            self.hue_strip.set_hue(h)
            self.alpha_strip.set_color(qc, self._a)
            self.spin_r.setValue(self._r)
            self.spin_g.setValue(self._g)
            self.spin_b.setValue(self._b)
            self.spin_a.setValue(self._a)
            self.edit_hex.setText(f"{self._r:02X}{self._g:02X}{self._b:02X}{self._a:02X}")
            self.preview.set_colors(self._old_color, self._current_qcolor())
        finally:
            self._updating = False

    def _sync_from_hsv(self, h, s, v):
        qc = QColor.fromHsvF(h, s, v)
        self._r, self._g, self._b = qc.red(), qc.green(), qc.blue()
        self._sync_from_rgb()

    def _on_sv_changed(self, s, v):
        if not self._updating:
            self._sync_from_hsv(self.hue_strip._hue, s, v)

    def _on_hue_changed(self, h):
        if not self._updating:
            self._sync_from_hsv(h, self.sv_square._s, self.sv_square._v)

    def _on_alpha_strip_changed(self, a):
        if self._updating:
            return
        self._a = a
        self._updating = True
        try:
            self.spin_a.setValue(a)
            self.edit_hex.setText(f"{self._r:02X}{self._g:02X}{self._b:02X}{self._a:02X}")
            self.preview.set_colors(self._old_color, self._current_qcolor())
        finally:
            self._updating = False

    def _on_spin_changed(self):
        if self._updating:
            return
        self._r = self.spin_r.value()
        self._g = self.spin_g.value()
        self._b = self.spin_b.value()
        self._a = self.spin_a.value()
        self._sync_from_rgb()

    def _on_hex_changed(self):
        if self._updating:
            return
        text = self.edit_hex.text().strip().lstrip("#")
        try:
            if len(text) == 6:
                self._r, self._g, self._b = int(text[0:2], 16), int(text[2:4], 16), int(text[4:6], 16)
            elif len(text) == 8:
                self._r, self._g, self._b, self._a = (
                    int(text[0:2], 16), int(text[2:4], 16), int(text[4:6], 16), int(text[6:8], 16)
                )
            self._sync_from_rgb()
        except ValueError:
            pass

    def _apply_preset(self, rgba):
        self._r, self._g, self._b, self._a = rgba[0], rgba[1], rgba[2], rgba[3]
        self._sync_from_rgb()

    def get_rgba(self):
        return [self._r, self._g, self._b, self._a]

    @staticmethod
    def get_color(initial_rgba=None, parent=None):
        dlg = ColorPickerDialog(initial_rgba, parent)
        if dlg.exec() == QDialog.DialogCode.Accepted:
            return dlg.get_rgba()
        return None


class _PresetSwatch(QWidget):
    clicked_color = pyqtSignal(list)

    def __init__(self, rgba, parent=None):
        super().__init__(parent)
        self.rgba = rgba
        self.setFixedSize(22, 22)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self._hover = False

    def enterEvent(self, _):
        self._hover = True
        self.update()

    def leaveEvent(self, _):
        self._hover = False
        self.update()

    def mousePressEvent(self, e):
        if e.button() == Qt.MouseButton.LeftButton:
            self.clicked_color.emit(self.rgba)

    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        w, h = self.width(), self.height()
        cell = 5
        for row in range(0, h, cell):
            for col in range(0, w, cell):
                c = QColor(72, 72, 76) if (row // cell + col // cell) % 2 == 0 else QColor(42, 42, 46)
                p.fillRect(col, row, cell, cell, c)
        p.setBrush(QColor(*self.rgba))
        p.setPen(QPen(QColor("#FAFAFA") if self._hover else QColor("#3F3F46"), 1.3))
        p.drawRoundedRect(1, 1, w - 2, h - 2, 4, 4)
