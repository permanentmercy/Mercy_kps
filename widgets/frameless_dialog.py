"""
widgets/frameless_dialog.py
Unified frameless monochrome OLED dialog base with DWM rounded corners,
consistent padding, optional header/close button, and header-drag support.
"""
from PyQt6.QtWidgets import QDialog, QVBoxLayout, QHBoxLayout, QLabel, QWidget, QPushButton
from PyQt6.QtCore import Qt
from PyQt6.QtGui import QMouseEvent
from core.theme import set_style_props
from core.window_utils import enable_win32_dwm_rounded_corners
from widgets.ui_kit import create_close_button


class FramelessDialog(QDialog):
    """Base dialog enforcing consistent MercyKPS Monochrome OLED dialog chrome."""

    def __init__(
        self,
        parent=None,
        *,
        margins: tuple[int, int, int, int] = (20, 16, 20, 18),
        spacing: int = 12,
        draggable: bool = False,
        drag_bar_height: int = 48,
    ):
        super().__init__(parent)
        self.setWindowFlags(Qt.WindowType.FramelessWindowHint | Qt.WindowType.Dialog)
        enable_win32_dwm_rounded_corners(self)

        self._draggable = draggable
        self._drag_bar_height = drag_bar_height
        self._drag_start_pos = None
        self._drag_win_pos = None

        outer = QVBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)

        self.dialog_bg = QWidget(self)
        set_style_props(self.dialog_bg, dialogBg=True)
        outer.addWidget(self.dialog_bg)

        self.content_layout = QVBoxLayout(self.dialog_bg)
        self.content_layout.setContentsMargins(*margins)
        self.content_layout.setSpacing(spacing)

        self.lbl_title: QLabel | None = None
        self.btn_dialog_close: QPushButton | None = None

    def add_dialog_header(
        self,
        title: str = "",
        *,
        show_title: bool = True,
        show_close: bool = True,
        close_focusable: bool = True,
    ) -> tuple[QLabel | None, QPushButton | None]:
        """Add a standardized dialog header row with optional title and close button."""
        header = QHBoxLayout()
        header.setContentsMargins(0, 0, 0, 0)

        if show_title:
            self.lbl_title = QLabel(title)
            set_style_props(self.lbl_title, role="title")
            if self._draggable:
                self.lbl_title.setCursor(Qt.CursorShape.SizeAllCursor)
            header.addWidget(self.lbl_title)

        header.addStretch()

        if show_close:
            self.btn_dialog_close = create_close_button(
                on_click=self.reject,
                focusable=close_focusable,
                parent=self.dialog_bg,
            )
            header.addWidget(self.btn_dialog_close)

        self.content_layout.addLayout(header)
        return self.lbl_title, self.btn_dialog_close

    def on_drag_finished(self) -> None:
        """Hook for subclasses that persist dialog position after dragging."""

    def mousePressEvent(self, e: QMouseEvent):
        if (
            self._draggable
            and e.button() == Qt.MouseButton.LeftButton
            and e.position().y() < self._drag_bar_height
        ):
            self._drag_start_pos = e.globalPosition().toPoint()
            self._drag_win_pos = self.pos()
            e.accept()
            return
        super().mousePressEvent(e)

    def mouseMoveEvent(self, e: QMouseEvent):
        if (
            self._draggable
            and self._drag_start_pos is not None
            and e.buttons() == Qt.MouseButton.LeftButton
        ):
            delta = e.globalPosition().toPoint() - self._drag_start_pos
            self.move(self._drag_win_pos + delta)
            e.accept()
            return
        super().mouseMoveEvent(e)

    def mouseReleaseEvent(self, e: QMouseEvent):
        if (
            self._draggable
            and e.button() == Qt.MouseButton.LeftButton
            and self._drag_start_pos is not None
        ):
            self._drag_start_pos = None
            self._drag_win_pos = None
            self.on_drag_finished()
            e.accept()
            return
        super().mouseReleaseEvent(e)
