import os
import tempfile
import unittest
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PyQt6.QtWidgets import QApplication

from core.config_manager import ConfigManager
from core.i18n import Trans
from core.key_listener import KeyListener
from core.theme import Theme
from core.updater import ReleaseInfo
from widgets.add_key_dialog import AddKeyDialog
from widgets.color_picker_dialog import ColorPickerDialog
from widgets.profile_dialog import ProfileSelectionDialog, _ConfirmDialog
from widgets.settings_dialog import SettingsDialog
from widgets.toast import Toast
from widgets.update_dialog import UpdateDialog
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
        self._orig_lang = Trans.get_language()
        ConfigManager.PATH = root / "setting.json"
        ConfigManager.SETTINGS_DIR = root / "settings"
        ConfigManager._config = None
        ConfigManager.load(force=True)

    def tearDown(self):
        Trans.set_language(self._orig_lang)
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
        ud = UpdateDialog(
            ReleaseInfo(
                version="9.9.9",
                tag_name="v9.9.9",
                name="MercyKPS v9.9.9",
                body="- Added update checker",
                html_url="https://github.com/permanentmercy/Mercy_kps/releases/tag/v9.9.9",
                published_at="2026-12-29T00:00:00Z",
            ),
            cw,
        )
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

        # Verify overlay click-through toggle syncs config and DisplayWindow state
        self.assertFalse(dw.is_click_through())
        cw._toggle_click_through(True)
        self.assertTrue(dw.is_click_through())
        self.assertTrue(ConfigManager.load()["display_window"]["click_through"])
        cw._toggle_click_through(False)
        self.assertFalse(dw.is_click_through())

        # Clean shutdown releases event filters and timers without errors
        for dlg in (sd, pd, cd, ad, cp, ud):
            dlg.close()
        toast.close()
        cw._force_close = True
        cw.close()
        dw.close()

    def test_property_panel_visibility_mutation_and_retranslate(self):
        listener = KeyListener()
        dw = DisplayWindow()
        cw = ControlWindow(dw, listener)
        panel = cw.floating_panel

        cfg = ConfigManager.load()
        keys = cfg.get("keys", [])
        normal_ids = [k["id"] for k in keys if k.get("key_type", "normal") == "normal"]
        self.assertGreaterEqual(len(normal_ids), 1)

        if len(normal_ids) < 2:
            keys.append(
                {
                    "id": "normal_test_key_2",
                    "key_type": "normal",
                    "key_code": "d",
                    "display_name": "D",
                    "nickname": "",
                }
            )
            normal_ids.append("normal_test_key_2")

        keys.append(
            {
                "id": "viz_test_key",
                "key_type": "kps_visualizer",
                "key_code": "",
                "display_name": "VIZ",
                "viz_source": "kps",
                "viz_style": "bars",
            }
        )
        ConfigManager.save()

        # Single normal key
        panel.load_keys([normal_ids[0]])
        self.assertFalse(panel.group_basic.isHidden())
        self.assertFalse(panel.widget_key_code.isHidden())
        self.assertFalse(panel.group_rain_effect.isHidden())
        self.assertTrue(panel.group_visualizer.isHidden())

        # Batch selection of two normal keys
        panel.load_keys(normal_ids[:2])
        self.assertTrue(panel.group_basic.isHidden())
        self.assertFalse(panel.group_rain_effect.isHidden())
        self.assertTrue(panel.group_visualizer.isHidden())

        # Single visualizer key
        panel.load_keys(["viz_test_key"])
        self.assertFalse(panel.group_basic.isHidden())
        self.assertTrue(panel.widget_key_code.isHidden())
        self.assertTrue(panel.group_rain_effect.isHidden())
        self.assertFalse(panel.group_visualizer.isHidden())

        # Nickname and checkbox mutations with undo
        panel.load_keys([normal_ids[0]])
        panel.edit_nickname.setText("MainA")
        self.assertEqual(ConfigManager.load()["keys"][0]["nickname"], "MainA")
        panel.chk_show_counter.setChecked(True)
        self.assertTrue(ConfigManager.load()["keys"][0]["show_counter"])

        cw._perform_undo()
        self.assertFalse(ConfigManager.load()["keys"][0].get("show_counter", False))

        # Retranslate zh_CN <-> en_US
        Trans.set_language("zh_CN")
        panel.retranslate_ui()
        zh_title = panel.group_shape.title()
        Trans.set_language("en_US")
        panel.retranslate_ui()
        en_title = panel.group_shape.title()
        self.assertTrue(zh_title)
        self.assertTrue(en_title)
        self.assertNotEqual(zh_title, en_title)

        panel.close_panel()
        cw._force_close = True
        cw.close()
        dw.close()


if __name__ == "__main__":
    unittest.main()
