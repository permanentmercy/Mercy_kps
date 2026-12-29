import os
import tempfile
import unittest
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PyQt6.QtWidgets import QApplication

from core.config_manager import ConfigManager
from core.key_listener import KeyListener
from core.theme import Theme
from widgets.add_key_dialog import AddKeyDialog
from widgets.color_picker_dialog import ColorPickerDialog
from widgets.profile_dialog import ProfileSelectionDialog, _ConfirmDialog
from widgets.settings_dialog import SettingsDialog
from widgets.toast import Toast
from windows.control_window import ControlWindow
from windows.display_window import DisplayWindow


class OffscreenUIBehaviorTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls._app = QApplication.instance() or QApplication([])
        Theme.apply(cls._app)

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        root = Path(self._tmp.name)
        self._orig_path = ConfigManager.PATH
        self._orig_dir = ConfigManager.SETTINGS_DIR
        self._orig_cfg = ConfigManager._config
        ConfigManager.PATH = root / "setting.json"
        ConfigManager.SETTINGS_DIR = root / "settings"
        ConfigManager._config = None
        ConfigManager.load(force=True)

    def tearDown(self):
        ConfigManager.PATH = self._orig_path
        ConfigManager.SETTINGS_DIR = self._orig_dir
        ConfigManager._config = self._orig_cfg
        self._tmp.cleanup()

    def test_windows_dialogs_and_cleanup_lifecycle(self):
        listener = KeyListener()
        dw = DisplayWindow()
        cw = ControlWindow(dw, listener)

        sd = SettingsDialog(cw, dw, cw)
        pd = ProfileSelectionDialog(cw)
        cd = _ConfirmDialog("Delete", "Confirm?", "Delete", "Cancel", cw)
        ad = AddKeyDialog(cw)
        cp = ColorPickerDialog([100, 150, 200, 255], cw)
        toast = Toast(cw, "Saved", 20)

        # Verify property panel loads and mutates key config with undo support
        keys = ConfigManager.load().get("keys", [])
        self.assertTrue(keys)
        first_id = keys[0]["id"]
        cw.floating_panel.load_keys([first_id])
        cw.floating_panel._apply_field("corner_radius", 18, save=True, push_undo=True)
        self.assertEqual(ConfigManager.load()["keys"][0]["corner_radius"], 18)

        cw._perform_undo()
        self.assertEqual(ConfigManager.load()["keys"][0]["corner_radius"], 10)

        # Clean shutdown releases event filters and timers without errors
        for dlg in (sd, pd, cd, ad, cp):
            dlg.close()
        toast.close()
        cw._force_close = True
        cw.close()
        dw.close()


if __name__ == "__main__":
    unittest.main()
