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
