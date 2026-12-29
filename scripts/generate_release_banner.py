"""
scripts/generate_release_banner.py
Generate a crisp, flat 16:9 Monochrome OLED GitHub Release banner for MercyKPS
with a dynamically rendered version badge (defaults to core/version.py).

Usage:
    python scripts/generate_release_banner.py
    python scripts/generate_release_banner.py --version 2.2.0
    python scripts/generate_release_banner.py --version v2.2.0 --output docs/release-banner.png
"""
from __future__ import annotations

import argparse
import math
import os
import re
from pathlib import Path

# Allow running headless (CI / CLI) without a display server
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PyQt6.QtCore import QPointF, QRectF, Qt
from PyQt6.QtGui import (
    QBrush,
    QColor,
    QFont,
    QFontDatabase,
    QFontMetricsF,
    QGuiApplication,
    QImage,
    QPainter,
    QPainterPath,
    QPen,
)

ROOT = Path(__file__).resolve().parent.parent
VERSION_PY_PATH = ROOT / "core" / "version.py"
DEFAULT_OUTPUT = ROOT / "docs" / "release-banner.png"

# Palette — strictly 3 restrained colors matching the flat Variant D icon
BG_COLOR = QColor("#0C0C0E")
DOT_COLOR = QColor("#2A2A2E")
BEIGE_COLOR = QColor("#DBD4C4")
INK_COLOR = QColor("#18181A")
WHITE_COLOR = QColor("#F5F4F0")
SUBTITLE_COLOR = QColor("#A8A6A0")
BAR_DIM_COLOR = QColor("#6E6B65")
BAR_MID_COLOR = QColor("#A6A096")
BASELINE_COLOR = QColor("#3A3936")

_LOADED_FONT_FAMILY: str | None = None


def _ensure_sans_font_family() -> str:
    """Explicitly load system TrueType sans-serif fonts so offscreen Qt never renders tofu."""
    global _LOADED_FONT_FAMILY
    if _LOADED_FONT_FAMILY:
        return _LOADED_FONT_FAMILY

    candidates: list[list[Path]] = []
    windir_env = os.environ.get("WINDIR") or os.environ.get("SystemRoot")
    if windir_env:
        windir = Path(windir_env) / "Fonts"
        candidates.extend([
            [windir / "segoeui.ttf", windir / "segoeuib.ttf", windir / "seguisb.ttf"],
            [windir / "arial.ttf", windir / "arialbd.ttf"],
        ])
    candidates.extend([
        # Linux CI fallbacks
        [
            Path("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"),
            Path("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"),
        ],
        [
            Path("/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf"),
            Path("/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf"),
        ],
    ])

    for group in candidates:
        loaded_families: list[str] = []
        for font_path in group:
            if font_path.exists():
                fid = QFontDatabase.addApplicationFont(str(font_path))
                if fid >= 0:
                    loaded_families.extend(QFontDatabase.applicationFontFamilies(fid))
        if loaded_families:
            _LOADED_FONT_FAMILY = loaded_families[0]
            return _LOADED_FONT_FAMILY

    _LOADED_FONT_FAMILY = "Segoe UI"
    return _LOADED_FONT_FAMILY


def read_current_version() -> str:
    text = VERSION_PY_PATH.read_text(encoding="utf-8")
    m = re.search(r'(?m)^__version__\s*=\s*"([^"]+)"\s*$', text)
    if not m:
        raise RuntimeError(f"Could not find __version__ in {VERSION_PY_PATH}")
    return m.group(1)


def format_version_tag(raw: str) -> str:
    v = raw.strip()
    if not v:
        raise ValueError("Version string cannot be empty")
    return v if v.startswith(("v", "V")) else f"v{v}"


def _superellipse_path(cx: float, cy: float, half: float, n: float = 4.6, steps: int = 160) -> QPainterPath:
    path = QPainterPath()
    for i in range(steps):
        t = 2.0 * math.pi * i / steps
        ct, st = math.cos(t), math.sin(t)
        x = cx + half * math.copysign(abs(ct) ** (2.0 / n), ct)
        y = cy + half * math.copysign(abs(st) ** (2.0 / n), st)
        if i == 0:
            path.moveTo(x, y)
        else:
            path.lineTo(x, y)
    path.closeSubpath()
    return path


def _draw_dot_grid(painter: QPainter, width: int, height: int) -> None:
    step = width / 56.0
    cx, cy = width * 0.5, height * 0.5
    max_dist = math.hypot(cx, cy)
    painter.setPen(Qt.PenStyle.NoPen)

    y = step * 0.5
    while y < height:
        x = step * 0.5
        while x < width:
            dist = math.hypot(x - cx, y - cy) / max_dist
            alpha = int(max(36, min(145, 145 * (1.0 - 0.55 * dist))))
            c = QColor(DOT_COLOR)
            c.setAlpha(alpha)
            painter.setBrush(c)
            painter.drawEllipse(QPointF(x, y), 1.65, 1.65)
            x += step
        y += step


def _draw_brand_icon(painter: QPainter, cx: float, cy: float, size: float) -> None:
    """Draw the exact flat Variant D oatmeal-beige superellipse icon."""
    half = size / 2.0
    painter.setPen(Qt.PenStyle.NoPen)
    painter.setBrush(BEIGE_COLOR)
    painter.drawPath(_superellipse_path(cx, cy, half, n=4.6))

    bw = size * 0.199
    bh = size * 0.400
    gx = size * 0.063
    dy = size * 0.092
    br = bw * 0.28

    left_rect = QRectF(cx - gx / 2.0 - bw, cy - dy - bh / 2.0, bw, bh)
    right_rect = QRectF(cx + gx / 2.0, cy + dy - bh / 2.0, bw, bh)

    painter.setBrush(INK_COLOR)
    painter.drawRoundedRect(left_rect, br, br)
    painter.drawRoundedRect(right_rect, br, br)


def _draw_right_visual(painter: QPainter, x0: float, cy: float, total_w: float, font_family: str) -> None:
    """Draw abstract 4K key-rain lanes + organic CAVA-style spectrum with peak caps."""
    del font_family  # Pure geometric visual; zero text clutter

    # --- Top section: 4K Key-Rain lanes & minimalist key receptor pads ---
    lanes = 4
    lane_gap = total_w * 0.055
    lane_w = (total_w - lane_gap * (lanes - 1)) / lanes
    rain_top = cy - total_w * 0.34
    rain_h = total_w * 0.27
    pad_h = total_w * 0.046
    pad_y = rain_top + rain_h + total_w * 0.022
    note_w = lane_w * 0.44

    # Subtle vertical lane guide tracks + organic staggered key-rain notes:
    # Each tuple: (y_start_ratio, length_ratio, color)
    lane_notes: list[list[tuple[float, float, QColor]]] = [
        [(0.12, 0.24, BAR_DIM_COLOR), (0.62, 0.34, BAR_MID_COLOR)],
        [(0.04, 0.18, BAR_MID_COLOR), (0.42, 0.58, BEIGE_COLOR)],   # Active hit on lane 2
        [(0.28, 0.40, BAR_MID_COLOR)],
        [(0.08, 0.30, BAR_DIM_COLOR), (0.58, 0.22, BAR_MID_COLOR)],
    ]

    for idx in range(lanes):
        lx = x0 + idx * (lane_w + lane_gap)
        lcx = lx + lane_w * 0.5
        is_active = idx == 1

        # Whisper-thin vertical guide line
        painter.setPen(QPen(QColor("#1E1E22"), 1.5))
        painter.drawLine(QPointF(lcx, rain_top), QPointF(lcx, rain_top + rain_h))

        # Falling rounded key-rain pills
        painter.setPen(Qt.PenStyle.NoPen)
        for y_ratio, len_ratio, color in lane_notes[idx]:
            ny = rain_top + rain_h * y_ratio
            nh = rain_h * len_ratio
            painter.setBrush(color)
            painter.drawRoundedRect(
                QRectF(lcx - note_w * 0.5, ny, note_w, nh),
                note_w * 0.36,
                note_w * 0.36,
            )

        # Low-profile flat receptor key pad at bottom of lane
        pad_rect = QRectF(lx, pad_y, lane_w, pad_h)
        pad_r = pad_h * 0.34
        if is_active:
            painter.setPen(Qt.PenStyle.NoPen)
            painter.setBrush(BEIGE_COLOR)
            painter.drawRoundedRect(pad_rect, pad_r, pad_r)
        else:
            painter.setPen(QPen(QColor("#3E3D3A"), 1.8))
            painter.setBrush(QColor("#141417"))
            painter.drawRoundedRect(pad_rect, pad_r, pad_r)

    # --- Bottom section: Organic CAVA-style audio spectrum with floating peak caps ---
    # Natural musical FFT energy contour: bass punch -> mid groove -> upper-mid spike -> soft roll-off
    bar_heights = [
        0.38, 0.62, 0.86, 0.96, 0.74, 0.52, 0.64, 0.41, 0.29, 0.48,
        0.72, 0.83, 0.61, 0.35, 0.24, 0.42, 0.57, 0.79, 0.91, 0.68,
        0.44, 0.31, 0.53, 0.66, 0.49, 0.28, 0.36, 0.45, 0.33, 0.21,
        0.26, 0.18, 0.14, 0.11,
    ]
    # Select bars with subtle floating peak-hold markers
    peak_caps: dict[int, float] = {
        3: 1.00,
        6: 0.76,
        11: 0.92,
        18: 0.98,
        23: 0.76,
        27: 0.56,
    }

    n_bars = len(bar_heights)
    bar_area_top = pad_y + pad_h + total_w * 0.085
    bar_max_h = total_w * 0.19
    baseline_y = bar_area_top + bar_max_h + 6.0

    painter.setPen(QPen(BASELINE_COLOR, 1.5))
    painter.drawLine(QPointF(x0, baseline_y), QPointF(x0 + total_w, baseline_y))

    bar_pitch = total_w / n_bars
    bar_w = bar_pitch * 0.48
    painter.setPen(Qt.PenStyle.NoPen)

    for i, ratio in enumerate(bar_heights):
        bh = max(5.0, bar_max_h * ratio)
        bx = x0 + i * bar_pitch + (bar_pitch - bar_w) * 0.5
        by = baseline_y - 6.0 - bh
        if ratio >= 0.76:
            painter.setBrush(BEIGE_COLOR)
        elif ratio >= 0.46:
            painter.setBrush(BAR_MID_COLOR)
        else:
            painter.setBrush(BAR_DIM_COLOR)
        painter.drawRoundedRect(QRectF(bx, by, bar_w, bh), bar_w * 0.32, bar_w * 0.32)

        if i in peak_caps:
            cap_h = 3.2
            cap_y = baseline_y - 6.0 - bar_max_h * peak_caps[i] - cap_h - 4.0
            painter.setBrush(WHITE_COLOR)
            painter.drawRoundedRect(QRectF(bx, cap_y, bar_w, cap_h), 1.4, 1.4)


def generate_release_banner(
    version: str | None = None,
    output_path: Path = DEFAULT_OUTPUT,
    subtitle: str = "Monochrome OLED Key-Per-Second Overlay",
    width: int = 1600,
    height: int = 900,
) -> Path:
    """Render the MercyKPS release banner PNG for the specified version."""
    ver_tag = format_version_tag(version if version is not None else read_current_version())

    app = QGuiApplication.instance()
    if app is None:
        app = QGuiApplication([])

    font_family = _ensure_sans_font_family()

    image = QImage(width, height, QImage.Format.Format_ARGB32_Premultiplied)
    image.fill(BG_COLOR)

    painter = QPainter(image)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
    painter.setRenderHint(QPainter.RenderHint.TextAntialiasing, True)
    painter.setRenderHint(QPainter.RenderHint.SmoothPixmapTransform, True)

    _draw_dot_grid(painter, width, height)

    cy = height * 0.50

    # Left: Brand Icon (Variant D)
    icon_size = height * 0.235
    icon_cx = width * 0.118
    _draw_brand_icon(painter, icon_cx, cy, icon_size)

    # Center-left: Title + Dynamic Version Pill + Subtitle
    text_x = icon_cx + icon_size * 0.5 + width * 0.028

    title_font = QFont(font_family)
    title_font.setPixelSize(int(round(height * 0.088)))
    title_font.setWeight(QFont.Weight.Bold)
    title_font.setLetterSpacing(QFont.SpacingType.PercentageSpacing, 98.0)
    painter.setFont(title_font)
    title_fm = QFontMetricsF(title_font)
    title_text = "MercyKPS"
    title_w = title_fm.horizontalAdvance(title_text)
    title_baseline = cy + height * 0.008

    painter.setPen(WHITE_COLOR)
    painter.drawText(QPointF(text_x, title_baseline), title_text)

    # Version pill badge right beside title (auto-fits any SemVer tag)
    ver_font = QFont(font_family)
    ver_font.setPixelSize(int(round(height * 0.038)))
    ver_font.setWeight(QFont.Weight.Bold)
    painter.setFont(ver_font)
    ver_fm = QFontMetricsF(ver_font)
    ver_text_w = ver_fm.horizontalAdvance(ver_tag)

    pill_pad_x = height * 0.020
    pill_w = ver_text_w + pill_pad_x * 2.0
    pill_h = height * 0.068
    pill_x = text_x + title_w + width * 0.014
    pill_y = title_baseline - title_fm.capHeight() * 0.96
    pill_rect = QRectF(pill_x, pill_y, pill_w, pill_h)

    painter.setPen(Qt.PenStyle.NoPen)
    painter.setBrush(QBrush(BEIGE_COLOR))
    painter.drawRoundedRect(pill_rect, pill_h * 0.24, pill_h * 0.24)
    painter.setPen(INK_COLOR)
    painter.drawText(pill_rect, Qt.AlignmentFlag.AlignCenter, ver_tag)

    # Subtitle
    sub_font = QFont(font_family)
    sub_font.setPixelSize(int(round(height * 0.028)))
    sub_font.setWeight(QFont.Weight.Normal)
    painter.setFont(sub_font)
    painter.setPen(SUBTITLE_COLOR)
    painter.drawText(QPointF(text_x + 2.0, title_baseline + height * 0.064), subtitle)

    # Right: 4-key overlay + spectrum bars
    right_w = width * 0.285
    right_x = width * 0.655
    _draw_right_visual(painter, right_x, cy, right_w, font_family)

    painter.end()

    output_path = Path(output_path)
    output_path.parent.mkdir(parents=True, exist_ok=True)
    if not image.save(str(output_path), "PNG"):
        raise RuntimeError(f"Failed to save release banner to {output_path}")

    return output_path


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Generate MercyKPS dynamic-version release banner PNG")
    parser.add_argument("--version", default=None, help="Version string (defaults to core/version.py)")
    parser.add_argument("--output", default=str(DEFAULT_OUTPUT), help="Output PNG path")
    parser.add_argument(
        "--subtitle",
        default="Monochrome OLED Key-Per-Second Overlay",
        help="Subtitle line below MercyKPS title",
    )
    parser.add_argument("--width", type=int, default=1600, help="Banner width in pixels")
    parser.add_argument("--height", type=int, default=900, help="Banner height in pixels")
    args = parser.parse_args(argv)

    out = generate_release_banner(
        version=args.version,
        output_path=Path(args.output),
        subtitle=args.subtitle,
        width=args.width,
        height=args.height,
    )
    ver_display = format_version_tag(args.version if args.version is not None else read_current_version())
    print(f"Generated release banner ({ver_display}): {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
