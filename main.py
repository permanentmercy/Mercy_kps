import os
import sys
import traceback
from PyQt6.QtWidgets import QApplication, QSystemTrayIcon, QMenu
from PyQt6.QtCore import Qt
from PyQt6.QtGui import QIcon, QPixmap, QPainter, QColor, QFont, QGuiApplication

from core.paths import get_app_dir, get_resource_path, get_data_path
from core.config_manager import ConfigManager
from core.key_listener import KeyListener
from core.process_monitor import ProcessMonitor
from core.i18n import Trans
from windows.display_window import DisplayWindow
from windows.control_window import ControlWindow


def _build_app_icon() -> QIcon:
    pixmap = QPixmap(64, 64)
    pixmap.fill(QColor(0, 0, 0, 0))
    painter = QPainter(pixmap)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing)
    painter.setBrush(QColor(9, 9, 11))
    painter.setPen(Qt.PenStyle.NoPen)
    painter.drawRoundedRect(4, 4, 56, 56, 14, 14)
    painter.setPen(QColor(250, 250, 250))
    font = painter.font()
    font.setFamily("Century Gothic")
    font.setBold(True)
    font.setPointSize(24)
    painter.setFont(font)
    painter.drawText(pixmap.rect(), Qt.AlignmentFlag.AlignCenter, "M")
    painter.end()
    return QIcon(pixmap)


def main():
    # Ensure working directory is always the app root (fixes Windows autostart CWD issues)
    os.chdir(get_app_dir())

    def excepthook(exc_type, exc_value, exc_tb):
        try:
            with open(get_data_path("crash.txt"), "w", encoding="utf-8") as f:
                traceback.print_exception(exc_type, exc_value, exc_tb, file=f)
        except Exception:
            pass
        sys.__excepthook__(exc_type, exc_value, exc_tb)

    sys.excepthook = excepthook

    # Use FreeType font engine on Windows for crisp dark-theme antialiasing (no ClearType fringing)
    if sys.platform == "win32" and "QT_QPA_PLATFORM" not in os.environ:
        os.environ["QT_QPA_PLATFORM"] = "windows:fontengine=freetype"

    QGuiApplication.setHighDpiScaleFactorRoundingPolicy(
        Qt.HighDpiScaleFactorRoundingPolicy.PassThrough
    )

    app = QApplication(sys.argv)
    app.setQuitOnLastWindowClosed(False)

    # Configure smooth anti-aliased global font (PreferNoHinting avoids jagged GDI stem snapping)
    app_font = QFont("Microsoft YaHei UI", 10)
    app_font.setStyleStrategy(QFont.StyleStrategy.PreferAntialias)
    app_font.setHintingPreference(QFont.HintingPreference.PreferNoHinting)
    app.setFont(app_font)

    if sys.platform == "win32":
        try:
            import ctypes
            ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID("mercy.kps_plus.editor.v1")
        except Exception:
            pass

    app.setWindowIcon(_build_app_icon())

    style_path = get_resource_path("assets/styles/dark_theme.qss")
    if style_path.exists():
        app.setStyleSheet(style_path.read_text(encoding="utf-8"))

    config = ConfigManager.load()

    listener = KeyListener()
    if config.get("enable_listener", True):
        listener.start()

    display_win = DisplayWindow()
    control_win = ControlWindow(display_win, listener)

    # Dynamic associated-startup process monitor (instant reaction to SettingsDialog)
    monitor = ProcessMonitor(display_win, control_win, app)
    app._process_monitor = monitor

    # System Tray Icon
    tray_icon = QSystemTrayIcon(app.windowIcon(), app)
    tray_menu = QMenu()

    action_show_gui = tray_menu.addAction(Trans.t("tray_open_settings", "打开编辑器"))
    action_show_gui.triggered.connect(
        lambda: (control_win.show(), control_win.raise_(), control_win.activateWindow())
    )

    action_toggle_overlay = tray_menu.addAction(Trans.t("tray_toggle_overlay", "显示 / 隐藏浮窗"))
    action_toggle_overlay.triggered.connect(control_win._toggle_overlay_visibility)

    tray_menu.addSeparator()

    action_exit = tray_menu.addAction(Trans.t("tray_exit", "退出"))

    def on_exit():
        control_win._force_close = True
        display_win.close()
        control_win.close()
        try:
            from core.audio_capture import AudioCapture
            if AudioCapture._instance is not None:
                AudioCapture._instance.stop()
            AudioCapture.terminate_global_pa()
        except Exception:
            pass
        app.quit()

    action_exit.triggered.connect(on_exit)

    tray_icon.setContextMenu(tray_menu)
    tray_icon.activated.connect(
        lambda reason: (
            control_win.show(), control_win.raise_(), control_win.activateWindow()
        )
        if reason == QSystemTrayIcon.ActivationReason.DoubleClick
        else None
    )
    tray_icon.show()

    control_win.action_show_gui = action_show_gui
    control_win.action_toggle_overlay = action_toggle_overlay
    control_win.action_exit = action_exit

    is_silent = "--silent" in sys.argv
    if monitor.is_active():
        control_win.hide()
        display_win.hide()
        if not is_silent:
            tray_icon.showMessage(
                Trans.t("tray_running_title", "MercyKPS 关联启动"),
                Trans.t("tray_running_desc", "程序已在后台运行以监测关联应用。双击托盘图标可打开设置界面。"),
                QSystemTrayIcon.MessageIcon.Information,
                3000,
            )
    else:
        display_win.show()
        control_win.show()

    try:
        exit_code = app.exec()
        listener.stop()
        ConfigManager.save()
        sys.exit(exit_code)
    except Exception as e:
        with open(get_data_path("crash.txt"), "w", encoding="utf-8") as f:
            traceback.print_exc(file=f)
        raise e


if __name__ == "__main__":
    main()
