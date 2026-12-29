"""
widgets/ui_kit.py
Reusable UI helpers and painting primitives backed by core.theme.Theme.
"""
from PyQt6.QtWidgets import QVBoxLayout, QHBoxLayout, QLabel, QPushButton
from PyQt6.QtCore import Qt, QRect
from PyQt6.QtGui import QPainter
from core.theme import Theme, set_style_props
from widgets.smooth_slider import SmoothSlider


def draw_checkerboard(painter: QPainter, rect: QRect, cell: int = 6) -> None:
    """Paint a unified monochrome checkerboard pattern for alpha-transparent previews."""
    light = Theme.qcolor("checker_light")
    dark = Theme.qcolor("checker_dark")
    x0, y0 = rect.x(), rect.y()
    w, h = rect.width(), rect.height()
    for row in range(0, h, cell):
        cell_h = min(cell, h - row)
        for col in range(0, w, cell):
            cell_w = min(cell, w - col)
            is_light = ((row // cell) + (col // cell)) % 2 == 0
            painter.fillRect(x0 + col, y0 + row, cell_w, cell_h, light if is_light else dark)


def create_close_button(on_click=None, focusable: bool = True, parent=None) -> QPushButton:
    """Create the unified close button reusing the shared close.svg icon and close hover style."""
    btn = QPushButton("", parent)
    set_style_props(btn, variant="icon-close")
    btn.setFixedSize(28, 28)
    btn.setCursor(Qt.CursorShape.PointingHandCursor)
    if not focusable:
        btn.setFocusPolicy(Qt.FocusPolicy.NoFocus)
    if on_click is not None:
        btn.clicked.connect(on_click)
    return btn


def create_slider_row(
    parent_layout: QVBoxLayout,
    min_v: int,
    max_v: int,
    default_v: int,
    unit: str = "",
) -> tuple[QLabel, QLabel, SmoothSlider]:
    """Create a unified label + value + SmoothSlider block."""
    hdr = QHBoxLayout()
    hdr.setContentsMargins(0, 2, 0, 0)
    lbl = QLabel()
    set_style_props(lbl, role="muted")
    hdr.addWidget(lbl)
    hdr.addStretch()
    val_lbl = QLabel(f"{default_v}{unit}")
    set_style_props(val_lbl, role="value")
    hdr.addWidget(val_lbl)
    parent_layout.addLayout(hdr)

    slider = SmoothSlider(min_v, max_v, default_v)
    parent_layout.addWidget(slider)
    return lbl, val_lbl, slider
