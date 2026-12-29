import sys
from PyQt6.QtCore import Qt, QRect
from PyQt6.QtGui import QGuiApplication
from core.logger import get_logger
from core.theme import Theme

logger = get_logger("window")


def clamp_to_screens(x: int, y: int, w: int, h: int) -> tuple[int, int]:
    """Ensure a window rectangle intersects at least one active screen."""
    screens = QGuiApplication.screens()
    if not screens:
        return x, y
    win_rect = QRect(x, y, max(1, w), max(1, h))
    for screen in screens:
        if screen.availableGeometry().intersects(win_rect):
            return x, y
    primary = screens[0].availableGeometry()
    safe_x = primary.x() + max(20, (primary.width() - w) // 2)
    safe_y = primary.y() + max(20, (primary.height() - h) // 2)
    return safe_x, safe_y


def enable_win32_taskbar_minimize(widget) -> None:
    """Allow clicking the Windows taskbar icon to minimize/restore a frameless window."""
    if sys.platform != "win32":
        return
    try:
        import ctypes
        GWL_STYLE = -16
        WS_MINIMIZEBOX = 0x00020000
        WS_SYSMENU = 0x00080000
        hwnd = int(widget.winId())
        user32 = ctypes.windll.user32
        style = user32.GetWindowLongW(hwnd, GWL_STYLE)
        style |= WS_MINIMIZEBOX | WS_SYSMENU
        user32.SetWindowLongW(hwnd, GWL_STYLE, style)
    except Exception as e:
        logger.warning("Failed to enable taskbar minimize: %s", e)


def enable_win32_dwm_rounded_corners(widget) -> None:
    """Use native Windows 11 DWM rounded corners without WA_TranslucentBackground,
    preserving full native ClearType RGB subpixel text rendering."""
    if sys.platform != "win32":
        return
    try:
        import ctypes
        hwnd = int(widget.winId())
        DWMWA_WINDOW_CORNER_PREFERENCE = 33
        DWMWCP_ROUND = 2
        pref = ctypes.c_int(DWMWCP_ROUND)
        ctypes.windll.dwmapi.DwmSetWindowAttribute(
            hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, ctypes.byref(pref), ctypes.sizeof(pref)
        )
        # Subtle dark border matching Theme's border_card token
        DWMWA_BORDER_COLOR = 34
        border_color = ctypes.c_int(Theme.colorref("border_card"))
        ctypes.windll.dwmapi.DwmSetWindowAttribute(
            hwnd, DWMWA_BORDER_COLOR, ctypes.byref(border_color), ctypes.sizeof(border_color)
        )
    except Exception as exc:
        logger.debug("DWM rounded corners unavailable: %s", exc)


def hit_resize_edges(x: int, y: int, width: int, height: int, margin: int = 8) -> list[str]:
    """Return which edges of a frameless window a local (x, y) point hits."""
    edges = []
    if x <= margin:
        edges.append("left")
    elif x >= width - margin:
        edges.append("right")
    if y <= margin:
        edges.append("top")
    elif y >= height - margin:
        edges.append("bottom")
    return edges


def cursor_for_resize_edges(edges: list[str]) -> Qt.CursorShape:
    """Map edge names from hit_resize_edges to the corresponding resize cursor."""
    if ("left" in edges and "top" in edges) or ("right" in edges and "bottom" in edges):
        return Qt.CursorShape.SizeFDiagCursor
    if ("right" in edges and "top" in edges) or ("left" in edges and "bottom" in edges):
        return Qt.CursorShape.SizeBDiagCursor
    if "left" in edges or "right" in edges:
        return Qt.CursorShape.SizeHorCursor
    return Qt.CursorShape.SizeVerCursor
