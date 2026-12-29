import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import uuid

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PyQt6.QtWidgets import QApplication

from core.config_manager import ConfigManager
from core.events import events
from core.key_listener import KeyListener
from core.paths import get_data_dir, is_path_writable
from core.single_instance import SingleInstanceGuard
from core.startup_helper import get_running_process_names


class ReliabilityTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls._app = QApplication.instance() or QApplication([])

    def test_single_instance_blocks_second_and_signals_first(self):
        name = f"MercyKPS_Test_{uuid.uuid4().hex}"
        primary = SingleInstanceGuard(server_name=name)
        secondary = SingleInstanceGuard(server_name=name)
        activated = []
        primary.activation_requested.connect(lambda: activated.append(True))

        try:
            self.assertTrue(primary.try_acquire())
            self.assertFalse(secondary.try_acquire())
            self._app.processEvents()
            self.assertTrue(activated)
        finally:
            secondary.close()
            primary.close()

    def test_corrupt_config_is_backed_up_before_reset(self):
        orig_path = ConfigManager.PATH
        orig_dir = ConfigManager.SETTINGS_DIR
        orig_cfg = ConfigManager._config
        try:
            with tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                ConfigManager.PATH = root / "setting.json"
                ConfigManager.SETTINGS_DIR = root / "settings"
                ConfigManager._config = None
                ConfigManager.PATH.write_text("{corrupt-json", encoding="utf-8")

                cfg = ConfigManager.load(force=True)
                self.assertEqual(cfg["language"], "zh_CN")
                backups = list(root.glob("setting.json.corrupt.*"))
                self.assertEqual(len(backups), 1)
                self.assertEqual(backups[0].read_text(encoding="utf-8"), "{corrupt-json")
        finally:
            ConfigManager.PATH = orig_path
            ConfigManager.SETTINGS_DIR = orig_dir
            ConfigManager._config = orig_cfg

    def test_key_listener_reset_clears_stuck_keys_and_emits_release(self):
        listener = KeyListener()
        released = []
        events.key_released.connect(released.append)
        try:
            with listener._lock:
                listener.pressed_keys.update({"a", "d"})
            count = listener.reset_pressed_keys()
            self.assertEqual(count, 2)
            self.assertEqual(len(listener.pressed_keys), 0)
            self.assertEqual(set(released), {"a", "d"})
        finally:
            events.key_released.disconnect(released.append)

    def test_writable_path_check_and_readonly_fallback(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.assertTrue(is_path_writable(Path(tmp)))
            fallback_root = Path(tmp) / "local_app_data"
            with (
                patch("core.paths._cached_data_dir", None),
                patch("core.paths.is_path_writable", return_value=False),
                patch.dict(os.environ, {"LOCALAPPDATA": str(fallback_root)}),
            ):
                resolved = get_data_dir()
                self.assertEqual(resolved, fallback_root / "MercyKPS")

    @unittest.skipUnless(sys.platform == "win32", "Windows-only process snapshot")
    def test_single_snapshot_process_names_contains_current_exe(self):
        names = get_running_process_names()
        self.assertIn(os.path.basename(sys.executable).lower(), names)


if __name__ == "__main__":
    unittest.main()
