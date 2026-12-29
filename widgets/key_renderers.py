"""
widgets/key_renderers.py
Pure QPainter rendering helpers extracted from KeyWidget so widget state/events
stay decoupled from key surface, counter, and audio-visualizer drawing.
"""
from __future__ import annotations

from functools import lru_cache
import math
from typing import Any

from PyQt6.QtCore import QPointF, QRectF, Qt
from PyQt6.QtGui import (
    QBrush,
    QColor,
    QFontMetricsF,
    QLinearGradient,
    QPainter,
    QPainterPath,
    QPen,
)

from core.theme import Theme


def _ensure_rgba(color: list[int] | tuple[int, ...], default: tuple[int, int, int, int]) -> list[int]:
    rgba = list(color) if color else list(default)
    if len(rgba) == 3:
        rgba.append(255)
    return rgba


def resolve_pressed_bg_color(cfg: dict[str, Any]) -> list[int]:
    """Return explicit pressed_bg_color if configured, else a high-contrast fallback."""
    explicit = cfg.get("pressed_bg_color")
    if isinstance(explicit, (list, tuple)) and len(explicit) >= 3:
        return _ensure_rgba(explicit, (255, 255, 255, 160))
    bg_c = _ensure_rgba(cfg.get("bg_color", [30, 30, 60, 180]), (30, 30, 60, 180))
    luminance = (bg_c[0] + bg_c[1] + bg_c[2]) / 3.0
    if luminance > 210:
        return [max(0, c - 45) for c in bg_c[:3]] + [min(255, max(bg_c[3], 180))]
    return [min(255, int(c * 1.25) + 45) for c in bg_c[:3]] + [min(255, max(bg_c[3], 180))]


def paint_key_frame(
    p: QPainter,
    cfg: dict[str, Any],
    w: float,
    h: float,
    *,
    is_preview: bool,
    is_pressed: bool,
    is_selected: bool,
    scale_x: float,
) -> tuple[int, int]:
    """Draw the rounded key background/border and return effective (border_w, radius)."""
    bg_c = _ensure_rgba(cfg.get("bg_color", [30, 30, 60, 180]), (30, 30, 60, 180))
    if is_pressed and not is_preview:
        bg_c = resolve_pressed_bg_color(cfg)
    p.setBrush(QBrush(QColor(*bg_c)))

    border_c = _ensure_rgba(cfg.get("border_color", [255, 255, 255, 255]), (255, 255, 255, 255))
    border_w = cfg.get("border_width", 2)
    if is_preview and is_selected:
        focus_c = Theme.qcolor("border_focus")
        border_c = [focus_c.red(), focus_c.green(), focus_c.blue(), focus_c.alpha()]
        border_w = 3

    radius = cfg.get("corner_radius", 10)
    if is_preview:
        border_w = max(1, int(border_w * scale_x)) if (is_selected or cfg.get("border_width", 2) > 0) else 0
        radius = max(1, int(radius * scale_x))

    if border_w == 0 and not (is_preview and is_selected):
        p.setPen(Qt.PenStyle.NoPen)
    else:
        p.setPen(QPen(QColor(*border_c), border_w))

    rect = QRectF(
        max(0.5, border_w / 2),
        max(0.5, border_w / 2),
        w - max(1, border_w),
        h - max(1, border_w),
    )
    p.drawRoundedRect(rect, radius, radius)

    # Subtle dashed guide for transparent visualizer in preview mode so it's easy to grab
    key_type = cfg.get("key_type", "normal")
    if is_preview and key_type == "kps_visualizer" and not is_selected and border_c[3] == 0:
        p.setPen(QPen(Theme.qcolor("accent", 50), 1, Qt.PenStyle.DashLine))
        p.setBrush(Qt.BrushStyle.NoBrush)
        p.drawRoundedRect(rect, radius, radius)

    return border_w, radius


@lru_cache(maxsize=256)
def _fit_counter_font_size(val: str, target_w: int, base_size: int, font_bold: bool) -> int:
    font = Theme.ui_font(base_size, bold=font_bold)
    c_size = base_size
    while c_size > 4:
        font.setPointSize(c_size)
        if QFontMetricsF(font).horizontalAdvance(val) <= target_w:
            break
        c_size -= 1
    return c_size


def paint_key_text(
    p: QPainter,
    cfg: dict[str, Any],
    w: float,
    h: float,
    disp_name: str,
    val: str,
    *,
    is_preview: bool,
    scale_x: float,
    scale_y: float,
    default_toy: int,
    default_coy: int,
) -> None:
    """Draw the key label and optional press counter/stat readout."""
    text_c = _ensure_rgba(cfg.get("text_color", [255, 255, 255, 255]), (255, 255, 255, 255))
    p.setPen(QColor(*text_c))

    font_size = cfg.get("font_size", 16)
    if is_preview:
        font_size = max(6, int(font_size * scale_x))
    font = Theme.ui_font(font_size, bold=cfg.get("font_bold", True))
    p.setFont(font)

    toy = cfg.get("text_offset_y", default_toy)
    coy = cfg.get("counter_offset_y", default_coy)
    if is_preview:
        toy = int(toy * scale_y)
        coy = int(coy * scale_y)

    key_type = cfg.get("key_type", "normal")
    show_counter = cfg.get("show_counter", False)
    if show_counter or key_type != "normal":
        p.drawText(QRectF(0, toy, w, h), Qt.AlignmentFlag.AlignCenter, disp_name)

        c_size = cfg.get("counter_size", 14)
        cox = cfg.get("counter_offset_x", 0)
        if is_preview:
            c_size = max(4, int(c_size * scale_x))
            cox = int(cox * scale_x)

        if cfg.get("counter_autofit", False):
            margin = int(8 * scale_x) if is_preview else 8
            target_w = int(max(4, w - margin))
            c_size = _fit_counter_font_size(val, target_w, c_size, bool(cfg.get("font_bold", True)))

        font.setPointSize(c_size)
        p.setFont(font)
        p.drawText(QRectF(cox, coy, w, h), Qt.AlignmentFlag.AlignCenter, val)
    else:
        p.drawText(QRectF(0, toy, w, h), Qt.AlignmentFlag.AlignCenter, disp_name)


def paint_visualizer(
    p: QPainter,
    cfg: dict[str, Any],
    w: float,
    h: float,
    border_w: int,
    bars: list[float],
    peaks: list[float],
    *,
    is_preview: bool,
    scale_x: float,
    scale_y: float,
) -> None:
    """Render bars, smooth wave, or segmented LED spectrum visualizer."""
    n_bars = max(4, int(cfg.get("viz_bar_count", 16)))
    render_bars = list(bars)
    render_peaks = list(peaks)

    if is_preview or not render_bars or len(render_bars) != n_bars:
        render_bars = [
            min(
                0.95,
                0.22
                + 0.62 * math.exp(-((i - n_bars * 0.35) ** 2) / max(1.0, (n_bars * 0.25) ** 2))
                + 0.16 * abs(math.sin(i * 0.85)),
            )
            for i in range(n_bars)
        ]
        render_peaks = [min(1.0, v + 0.08) for v in render_bars]

    max_h_pct = max(10, min(100, cfg.get("viz_max_height", 80))) / 100.0
    gap = max(0, int(cfg.get("viz_bar_gap", 2)))
    mirror = bool(cfg.get("viz_mirror", False))
    show_name = bool(cfg.get("viz_show_name", True))
    show_peaks = bool(cfg.get("viz_show_peaks", True))
    style = cfg.get("viz_style", "bars")

    c_start = cfg.get("viz_color_start", [108, 99, 255, 220])
    c_end = cfg.get("viz_color_end", [255, 80, 120, 220])

    if mirror:
        render_bars = render_bars[::-1] + render_bars
        render_peaks = render_peaks[::-1] + render_peaks

    margin = max(border_w, 2)
    draw_w = max(2.0, w - margin * 2)
    draw_h = max(2.0, h - margin * 2)

    def _color_at(t: float) -> tuple[int, int, int, int]:
        return (
            int(c_start[0] + (c_end[0] - c_start[0]) * t),
            int(c_start[1] + (c_end[1] - c_start[1]) * t),
            int(c_start[2] + (c_end[2] - c_start[2]) * t),
            int(c_start[3] + (c_end[3] - c_start[3]) * t),
        )

    p.save()
    p.setClipRect(QRectF(margin, margin, draw_w, draw_h))

    if style == "wave":
        _paint_wave(p, render_bars, margin, h, draw_w, draw_h, max_h_pct, c_start, c_end)
    elif style == "led":
        _paint_led(p, render_bars, render_peaks, margin, h, draw_w, draw_h, max_h_pct, gap, show_peaks, _color_at)
    else:
        _paint_bars(p, render_bars, render_peaks, margin, h, draw_w, draw_h, max_h_pct, gap, show_peaks, _color_at)

    p.restore()

    if show_name:
        disp_name = cfg.get("nickname") or cfg.get("display_name", "VIZ")
        text_c = cfg.get("text_color", [255, 255, 255, 200])
        p.setPen(QColor(*text_c))
        fs = cfg.get("font_size", 12)
        if is_preview:
            fs = max(5, int(fs * scale_x))
        p.setFont(Theme.ui_font(fs, bold=cfg.get("font_bold", True)))
        toy = cfg.get("text_offset_y", 0)
        if is_preview:
            toy = int(toy * scale_y)
        p.drawText(QRectF(0, toy, w, h * 0.4), Qt.AlignmentFlag.AlignCenter, disp_name)


def _paint_wave(p, bars, margin, h, draw_w, draw_h, max_h_pct, c_start, c_end) -> None:
    step_x = draw_w / max(1, len(bars) - 1)
    pts = [
        QPointF(margin + i * step_x, h - margin - draw_h * max_h_pct * max(0.0, min(1.0, val)))
        for i, val in enumerate(bars)
    ]
    if len(pts) < 2:
        return

    stroke_path = QPainterPath(pts[0])
    for i in range(len(pts) - 1):
        mid_x = (pts[i].x() + pts[i + 1].x()) * 0.5
        stroke_path.cubicTo(
            QPointF(mid_x, pts[i].y()),
            QPointF(mid_x, pts[i + 1].y()),
            pts[i + 1],
        )

    fill_path = QPainterPath(stroke_path)
    fill_path.lineTo(QPointF(pts[-1].x(), h - margin))
    fill_path.lineTo(QPointF(pts[0].x(), h - margin))
    fill_path.closeSubpath()

    h_grad = QLinearGradient(margin, 0, margin + draw_w, 0)
    h_grad.setColorAt(0.0, QColor(c_start[0], c_start[1], c_start[2], int(c_start[3] * 0.65)))
    h_grad.setColorAt(1.0, QColor(c_end[0], c_end[1], c_end[2], int(c_end[3] * 0.65)))
    p.setPen(Qt.PenStyle.NoPen)
    p.setBrush(QBrush(h_grad))
    p.drawPath(fill_path)

    stroke_grad = QLinearGradient(margin, 0, margin + draw_w, 0)
    stroke_grad.setColorAt(
        0.0,
        QColor(
            min(255, c_start[0] + 50),
            min(255, c_start[1] + 50),
            min(255, c_start[2] + 50),
            min(255, c_start[3] + 35),
        ),
    )
    stroke_grad.setColorAt(
        1.0,
        QColor(
            min(255, c_end[0] + 50),
            min(255, c_end[1] + 50),
            min(255, c_end[2] + 50),
            min(255, c_end[3] + 35),
        ),
    )
    p.setBrush(Qt.BrushStyle.NoBrush)
    p.setPen(QPen(QBrush(stroke_grad), 2.0, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap))
    p.drawPath(stroke_path)


def _paint_led(p, bars, peaks, margin, h, draw_w, draw_h, max_h_pct, gap, show_peaks, color_at) -> None:
    actual_n = len(bars)
    total_gap = gap * (actual_n - 1)
    bar_w = max(1.5, (draw_w - total_gap) / actual_n)
    seg_h = max(2.5, draw_h / 18.0)
    seg_gap = max(1.0, seg_h * 0.45)
    seg_step = seg_h + seg_gap
    max_segs = max(1, int((draw_h * max_h_pct) // seg_step))

    p.setPen(Qt.PenStyle.NoPen)
    for i, height_ratio in enumerate(bars):
        x = margin + i * (bar_w + gap)
        t = i / max(actual_n - 1, 1)
        r, g, b, a = color_at(t)
        lit = int(round(max(0.0, min(1.0, height_ratio)) * max_segs))

        for s in range(lit):
            sy = h - margin - (s + 1) * seg_step + seg_gap
            bright = 0.72 + 0.28 * (s / max(1, max_segs - 1))
            p.setBrush(
                QColor(
                    min(255, int(r * bright + 25)),
                    min(255, int(g * bright + 25)),
                    min(255, int(b * bright + 25)),
                    a,
                )
            )
            p.drawRoundedRect(QRectF(x, sy, bar_w, seg_h), 1.5, 1.5)

        if show_peaks and i < len(peaks):
            pk_seg = int(round(max(0.0, min(1.0, peaks[i])) * max_segs))
            if pk_seg > lit and pk_seg > 0:
                py = h - margin - pk_seg * seg_step + seg_gap
                p.setBrush(
                    QColor(min(255, r + 90), min(255, g + 90), min(255, b + 90), min(255, a + 35))
                )
                p.drawRoundedRect(QRectF(x, py, bar_w, seg_h), 1.5, 1.5)


def _paint_bars(p, bars, peaks, margin, h, draw_w, draw_h, max_h_pct, gap, show_peaks, color_at) -> None:
    actual_n = len(bars)
    total_gap = gap * (actual_n - 1)
    bar_w = max(1.5, (draw_w - total_gap) / actual_n)
    cap_h = max(2.0, min(3.5, draw_h * 0.045))
    grad = QLinearGradient(0, 0, 0, 1)
    p.setPen(Qt.PenStyle.NoPen)

    for i, height_ratio in enumerate(bars):
        bar_h = draw_h * max_h_pct * max(0.0, min(1.0, height_ratio))
        x = margin + i * (bar_w + gap)
        y = h - margin - bar_h

        t = i / max(actual_n - 1, 1)
        r, g, b, a = color_at(t)

        if bar_h > 0.5:
            grad.setStart(x, y)
            grad.setFinalStop(x, y + bar_h)
            grad.setColorAt(0.0, QColor(min(255, r + 45), min(255, g + 45), min(255, b + 45), a))
            grad.setColorAt(
                1.0,
                QColor(max(0, r - 35), max(0, g - 35), max(0, b - 35), max(20, int(a * 0.55))),
            )
            p.setBrush(QBrush(grad))
            bar_radius = min(bar_w / 2.0, 3.0)
            p.drawRoundedRect(QRectF(x, y, bar_w, bar_h), bar_radius, bar_radius)

        if show_peaks and i < len(peaks) and peaks[i] > 0.02:
            peak_y = h - margin - draw_h * max_h_pct * max(0.0, min(1.0, peaks[i])) - cap_h
            peak_y = max(margin, min(h - margin - cap_h, peak_y))
            p.setBrush(QColor(min(255, r + 95), min(255, g + 95), min(255, b + 95), min(255, a + 35)))
            p.drawRoundedRect(QRectF(x, peak_y, bar_w, cap_h), min(bar_w / 2.0, 1.5), min(bar_w / 2.0, 1.5))
