import json
import tempfile
import unittest
from pathlib import Path

from core.config_manager import ConfigManager


class ConfigManagerTests(unittest.TestCase):
    def setUp(self):
        self._orig_path = ConfigManager.PATH
        self._orig_dir = ConfigManager.SETTINGS_DIR
        self._orig_cfg = ConfigManager._config
        self._orig_alert = ConfigManager._profile_missing_alert

    def tearDown(self):
        ConfigManager.PATH = self._orig_path
        ConfigManager.SETTINGS_DIR = self._orig_dir
        ConfigManager._config = self._orig_cfg
        ConfigManager._profile_missing_alert = self._orig_alert

    def test_load_creates_default_config_and_profile(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            ConfigManager.PATH = root / "setting.json"
            ConfigManager.SETTINGS_DIR = root / "settings"
            ConfigManager._config = None

            cfg = ConfigManager.load(force=True)
            self.assertTrue(ConfigManager.PATH.exists())
            self.assertTrue((ConfigManager.SETTINGS_DIR / "default.json").exists())
            self.assertEqual(cfg["language"], "zh_CN")
            self.assertGreaterEqual(len(cfg["keys"]), 1)
            self.assertEqual(ConfigManager.get_current_profile_name(), "default")

    def test_missing_profile_sets_alert_when_other_profiles_exist(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            ConfigManager.PATH = root / "setting.json"
            ConfigManager.SETTINGS_DIR = root / "settings"
            ConfigManager.SETTINGS_DIR.mkdir(parents=True)
            ConfigManager._config = None

            (ConfigManager.SETTINGS_DIR / "other.json").write_text(
                json.dumps({"version": 2, "keys": []}), encoding="utf-8"
            )
            ConfigManager.PATH.write_text(
                json.dumps({"last_profile": str(root / "settings" / "missing.json")}),
                encoding="utf-8",
            )

            cfg = ConfigManager.load(force=True)
            self.assertTrue(ConfigManager._profile_missing_alert)
            self.assertEqual(cfg["keys"], [])


if __name__ == "__main__":
    unittest.main()
