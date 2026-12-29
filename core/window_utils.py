import sys
from PyQt6.QtCore import QRect
from PyQt6.QtGui import QGuiApplication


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
        print(f"Failed to enable taskbar minimize: {e}")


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
        # Subtle dark border matching #222226 (COLORREF is 0x00BBGGRR)
        DWMWA_BORDER_COLOR = 34
        border_color = ctypes.c_int(0x00262222)
        ctypes.windll.dwmapi.DwmSetWindowAttribute(
            hwnd, DWMWA_BORDER_COLOR, ctypes.byref(border_color), ctypes.sizeof(border_color)
        )
    except Exception:
        pass
