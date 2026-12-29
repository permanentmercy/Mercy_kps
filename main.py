import os
import sys
from PyQt6.QtWidgets import QApplication, QSystemTrayIcon, QMenu
from PyQt6.QtCore import Qt, QTimer
from PyQt6.QtGui import QIcon, QPixmap, QPainter, QColor, QGuiApplication

from core.paths import get_app_dir, get_resource_path
from core.version import __version__
from core.logger import (
    setup_logging,
    install_exception_hooks,
    install_qt_message_handler,
    write_crash_report,
    get_logger,
)
from core.theme import Theme
from core.config_manager import ConfigManager
from core.key_listener import KeyListener
from core.process_monitor import ProcessMonitor
from core.single_instance import SingleInstanceGuard
from core.updater import UpdateCheckWorker, should_notify_update
from core.i18n import Trans
from widgets.toast import Toast
from widgets.update_dialog import UpdateDialog
from windows.display_window import DisplayWindow
from windows.control_window import ControlWindow


def _build_app_icon() -> QIcon:
    for rel_path in ("assets/icons/mercy_kps.ico", "assets/icons/mercy_kps.png"):
        icon_path = get_resource_path(rel_path)
        if icon_path.exists():
            icon = QIcon(str(icon_path))
            if not icon.isNull():
                return icon

    pixmap = QPixmap(64, 64)
    pixmap.fill(QColor(0, 0, 0, 0))
    painter = QPainter(pixmap)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing)
    painter.setBrush(Theme.qcolor("bg_base"))
    painter.setPen(Qt.PenStyle.NoPen)
    painter.drawRoundedRect(4, 4, 56, 56, 14, 14)
    painter.setPen(Theme.qcolor("text_primary"))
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

    log_file = setup_logging()
    install_exception_hooks()
    logger = get_logger("app")
    logger.info("Starting MercyKPS v%s (Python %s, log=%s)", __version__, sys.version.split()[0], log_file.name)

    QGuiApplication.setHighDpiScaleFactorRoundingPolicy(
        Qt.HighDpiScaleFactorRoundingPolicy.PassThrough
    )

    app = QApplication(sys.argv)
    install_qt_message_handler()
    app.setQuitOnLastWindowClosed(False)

    single_instance = SingleInstanceGuard(parent=app)
    if not single_instance.try_acquire():
        logger.info("Another MercyKPS instance is already running; exiting duplicate process")
        sys.exit(0)

    if sys.platform == "win32":
        try:
            import ctypes
            ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID("mercy.kps_plus.editor.v1")
        except Exception as exc:
            logger.warning("Failed to set AppUserModelID: %s", exc)

    app.setWindowIcon(_build_app_icon())
    Theme.apply(app)

    config = ConfigManager.load()

    listener = KeyListener()
    if config.get("enable_listener", True):
        listener.start()

    display_win = DisplayWindow()
    control_win = ControlWindow(display_win, listener)
    single_instance.activation_requested.connect(
        lambda: (control_win.showNormal(), control_win.raise_(), control_win.activateWindow())
    )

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

    action_lock_overlay = tray_menu.addAction(Trans.t("tray_lock_overlay", "锁定浮窗穿透"))
    action_lock_overlay.setCheckable(True)
    action_lock_overlay.setChecked(bool(config.get("display_window", {}).get("click_through", False)))
    action_lock_overlay.toggled.connect(control_win._toggle_click_through)

    action_check_update = tray_menu.addAction(Trans.t("tray_check_update", "检查更新"))

    tray_menu.addSeparator()

    action_exit = tray_menu.addAction(Trans.t("tray_exit", "退出"))

    update_state: dict = {"worker": None}

    def on_exit():
        logger.info("Shutting down MercyKPS")
        worker = update_state.get("worker")
        if worker is not None and worker.isRunning():
            worker.wait(1500)
        single_instance.close()
        control_win._force_close = True
        display_win.close()
        control_win.close()
        try:
            from core.audio_capture import AudioCapture
            if AudioCapture._instance is not None:
                AudioCapture._instance.stop()
            AudioCapture.terminate_global_pa()
        except Exception as exc:
            logger.warning("Error while stopping audio capture on exit: %s", exc)
        app.quit()

    def check_for_updates(manual: bool = False):
        active_worker = update_state.get("worker")
        if active_worker is not None and active_worker.isRunning():
            return
        worker = UpdateCheckWorker(parent=control_win)
        update_state["worker"] = worker

        def _on_checked(release, error: str):
            update_state["worker"] = None
            if error:
                if manual:
                    if control_win.isVisible():
                        Toast(control_win, Trans.t("update_check_failed", "检查更新失败，请稍后重试"), 2500)
                    else:
                        tray_icon.showMessage(
                            "MercyKPS",
                            Trans.t("update_check_failed", "检查更新失败，请稍后重试"),
                            QSystemTrayIcon.MessageIcon.Warning,
                            3000,
                        )
                return

            cfg_now = ConfigManager.load()
            ignored = cfg_now.get("ignored_update_version", "")
            if release is None or not should_notify_update(
                release.version, __version__, ignored, force=manual
            ):
                if manual:
                    if control_win.isVisible():
                        Toast(control_win, Trans.t("update_up_to_date", "当前已是最新版本"), 2500)
                    else:
                        tray_icon.showMessage(
                            "MercyKPS",
                            Trans.t("update_up_to_date", "当前已是最新版本"),
                            QSystemTrayIcon.MessageIcon.Information,
                            3000,
                        )
                return

            parent_win = control_win if control_win.isVisible() else None
            dlg = UpdateDialog(release, parent=parent_win, on_apply_exit=on_exit)
            dlg.exec()

        worker.finished_check.connect(_on_checked)
        worker.start()

    action_check_update.triggered.connect(lambda: check_for_updates(manual=True))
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
    control_win.action_lock_overlay = action_lock_overlay
    control_win.action_check_update = action_check_update
    control_win.action_exit = action_exit
    control_win._request_app_exit = on_exit
    control_win.check_for_updates = check_for_updates

    if config.get("check_updates_on_startup", True):
        QTimer.singleShot(2500, lambda: check_for_updates(manual=False))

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
        logger.info("MercyKPS exited cleanly (code=%s)", exit_code)
        sys.exit(exit_code)
    except Exception as exc:
        write_crash_report(type(exc), exc, exc.__traceback__)
        raise


if __name__ == "__main__":
    main()
