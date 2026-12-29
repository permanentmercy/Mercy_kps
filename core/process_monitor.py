import os
from PyQt6.QtCore import QObject, QTimer
from core.config_manager import ConfigManager
from core.startup_helper import get_running_process_names
from core.events import events


class ProcessMonitor(QObject):
    """Monitors associated target applications and auto-shows/hides DisplayWindow.
    Dynamically reacts to SettingsDialog changes without requiring an app restart.
    """

    def __init__(self, display_win, control_win, parent=None):
        super().__init__(parent)
        self.display_win = display_win
        self.control_win = control_win
        self._timer = QTimer(self)
        self._timer.timeout.connect(self._check)
        self._process_names: list[str] = []
        self._enabled = False

        events.associated_startup_changed.connect(self.reload)
        self.reload()

    def reload(self):
        cfg = ConfigManager.load()
        enabled = cfg.get("associated_startup_enabled", False)
        paths = cfg.get("associated_app_paths", [])
        if not paths and cfg.get("associated_app_path"):
            paths = [cfg.get("associated_app_path")]

        self._process_names: set[str] = {os.path.basename(p).lower() for p in paths if p}
        self._enabled = bool(enabled and self._process_names)

        if self._enabled:
            if not self._timer.isActive():
                self._timer.start(1000)
            self._check()
        else:
            if self._timer.isActive():
                self._timer.stop()

    def is_active(self) -> bool:
        return self._enabled

    def _check(self):
        if not self._enabled:
            return
        # Always keep display window visible while user is editing in ControlWindow
        if self.control_win.isVisible():
            if not self.display_win.isVisible() and not getattr(self.display_win, "_user_hidden", False):
                self.display_win.show()
                self.display_win.raise_()
                events.display_visibility_changed.emit(True)
            return

        running_names = get_running_process_names()
        running = bool(self._process_names & running_names)
        if running:
            if not self.display_win.isVisible():
                self.display_win.show()
                events.display_visibility_changed.emit(True)
            self.display_win.raise_()
        else:
            if self.display_win.isVisible():
                self.display_win.hide()
                events.display_visibility_changed.emit(False)
