"""
core/theme.py
Single source of truth for MercyKPS Monochrome OLED Dark design tokens,
QSS template rendering, and QColor helpers for custom QPainter widgets.
"""
from PyQt6.QtGui import QColor, QFont
from PyQt6.QtWidgets import QApplication
from core.paths import get_resource_path


class Theme:
    TOKENS: dict[str, str] = {
        # Surfaces
        "bg_base": "#09090B",
        "bg_canvas": "#0C0C0F",
        "bg_surface": "#111114",
        "bg_elevated": "#141417",
        "bg_control": "#18181B",
        "bg_hover": "#222226",
        "bg_pressed": "#0F0F12",
        "bg_floating": "rgba(14, 14, 17, 242)",
        "bg_floating_solid": "#0E0E11",
        "bg_toast": "rgba(24, 24, 27, 245)",
        "checker_light": "#48484C",
        "checker_dark": "#2A2A2E",

        # Borders
        "border_subtle": "#1E1E22",
        "border_card": "#222226",
        "border_default": "#27272A",
        "border_floating": "#2C2C32",
        "border_strong": "#3F3F46",
        "border_hover": "#52525B",
        "border_focus": "#FAFAFA",

        # Text
        "text_primary": "#FAFAFA",
        "text_secondary": "#E4E4E7",
        "text_soft": "#D4D4D8",
        "text_muted": "#A1A1AA",
        "text_dim": "#71717A",
        "text_subtle": "#52525B",

        # Semantic
        "accent": "#FAFAFA",
        "accent_hover": "#E4E4E7",
        "accent_pressed": "#D4D4D8",
        "accent_fg": "#09090B",

        "danger": "#EF4444",
        "danger_fg": "#F87171",
        "danger_fg_hover": "#FCA5A5",
        "danger_bg": "#141112",
        "danger_bg_hover": "#241214",
        "danger_bg_pressed": "#1A0D0E",
        "danger_border": "#3B1D1E",
        "close_hover": "#DC2626",
        "close_pressed": "#B91C1C",

        # Typography
        "font_ui": '"Segoe UI", "Microsoft YaHei UI", "Microsoft YaHei", sans-serif',
        "font_mono": 'Consolas, "Cascadia Mono", monospace',
        "font_size_base": "13px",
        "font_size_sm": "12px",
        "font_size_xs": "11px",
        "font_size_title": "15px",
        "font_size_icon": "16px",

        # Radii
        "radius_xs": "5px",
        "radius_sm": "6px",
        "radius_md": "8px",
        "radius_lg": "10px",
        "radius_xl": "12px",
        "radius_xl_inner": "11px",
        "radius_pill": "12px",
    }

    @classmethod
    def color(cls, token: str) -> str:
        return cls.TOKENS[token]

    @classmethod
    def qcolor(cls, token: str, alpha: int | None = None) -> QColor:
        c = QColor(cls.TOKENS[token])
        if alpha is not None:
            c.setAlpha(alpha)
        return c

    @classmethod
    def px(cls, token: str) -> int:
        val = cls.TOKENS[token].strip()
        return int(val[:-2]) if val.endswith("px") else int(val)

    @classmethod
    def colorref(cls, token: str) -> int:
        """Convert a #RRGGBB token into a Win32 COLORREF (0x00BBGGRR)."""
        c = QColor(cls.TOKENS[token])
        return (c.blue() << 16) | (c.green() << 8) | c.red()

    @classmethod
    def ui_font(cls, point_size: int = 10, bold: bool = False) -> QFont:
        font = QFont("Segoe UI", point_size)
        font.setBold(bold)
        font.setStyleStrategy(QFont.StyleStrategy.PreferAntialias)
        font.setHintingPreference(QFont.HintingPreference.PreferFullHinting)
        return font

    @classmethod
    def mono_font(cls, point_size: int = 9, bold: bool = False) -> QFont:
        family = "Consolas" if QFont("Consolas").exactMatch() else "monospace"
        font = QFont(family, point_size)
        font.setBold(bold)
        font.setStyleStrategy(QFont.StyleStrategy.PreferAntialias)
        font.setHintingPreference(QFont.HintingPreference.PreferFullHinting)
        return font

    @classmethod
    def build_stylesheet(cls) -> str:
        qss_path = get_resource_path("assets/styles/dark_theme.qss")
        if not qss_path.exists():
            return ""
        qss = qss_path.read_text(encoding="utf-8")
        for key, value in cls.TOKENS.items():
            qss = qss.replace(f"{{{{{key}}}}}", value)
        return qss

    @classmethod
    def apply(cls, app: QApplication) -> None:
        app_font = QFont("Microsoft YaHei UI", 10)
        app_font.setStyleStrategy(QFont.StyleStrategy.PreferAntialias)
        app_font.setHintingPreference(QFont.HintingPreference.PreferFullHinting)
        app.setFont(app_font)
        app.setStyleSheet(cls.build_stylesheet())


def set_style_props(widget, **props) -> None:
    """Attach semantic Qt properties (e.g. variant='primary', role='title') for QSS matching."""
    for key, val in props.items():
        widget.setProperty(key, val)
