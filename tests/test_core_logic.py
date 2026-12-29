import time
import unittest

import numpy as np

from core.coordinate_utils import (
    get_canvas_cell_size,
    get_display_window_mapped_size,
    key_canvas_rect,
    key_display_rect,
)
from core.i18n import Trans
from core.key_listener import key_code_matches, mouse_button_to_code
from core.spectrum_engine import SpectrumEngine
from core.theme import Theme
from core.undo_manager import UndoManager


class CoordinateUtilsTests(unittest.TestCase):
    def test_grid_and_free_display_rect(self):
        cfg = {"x": 2, "y": 3, "width": 60, "height": 60}
        self.assertEqual(key_display_rect(cfg, grid_size=2, key_spacing=0), (60, 90, 60, 60))
        self.assertEqual(key_display_rect(cfg, grid_size=2, key_spacing=10), (70, 105, 60, 60))
        self.assertEqual(key_display_rect({"x": 45, "y": 80, "display_width": 120, "display_height": 50}, 0, 0), (45, 80, 120, 50))

    def test_canvas_cell_and_rect_scaling(self):
        self.assertEqual(get_canvas_cell_size(grid_size=2, editor_key_size=60), (30.0, 30.0))
        self.assertEqual(get_canvas_cell_size(grid_size=2, editor_key_size=120), (60.0, 60.0))
        rect = key_canvas_rect({"x": 2, "y": 1, "display_width": 120, "display_height": 60}, grid_size=2, editor_key_size=30)
        self.assertEqual(rect, (30, 15, 60, 30))

    def test_display_window_expands_for_distant_keys(self):
        dw = {"width": 400, "height": 300, "editor_key_size": 60, "grid_size": 2, "key_spacing": 0}
        keys = [{"x": 20, "y": 15, "display_width": 100, "display_height": 80}]
        w, h = get_display_window_mapped_size(dw, keys)
        self.assertGreaterEqual(w, 600 + 100 + 40)
        self.assertGreaterEqual(h, 450 + 80 + 40)


class KeyCodeMatchTests(unittest.TestCase):
    def test_exact_case_insensitive_and_modifier_aliases(self):
        self.assertTrue(key_code_matches("a", "A"))
        self.assertTrue(key_code_matches("ctrl", "ctrl_l"))
        self.assertTrue(key_code_matches("ctrl", "ctrl_r"))
        self.assertTrue(key_code_matches("shift", "shift_l"))
        self.assertTrue(key_code_matches("alt", "alt_gr"))
        self.assertFalse(key_code_matches("ctrl_l", "ctrl_r"))
        self.assertFalse(key_code_matches("", "a"))

    def test_mouse_button_mapping(self):
        class _FakeBtn:
            def __init__(self, name):
                self.name = name

        self.assertEqual(mouse_button_to_code(_FakeBtn("left")), "mouse_left")
        self.assertEqual(mouse_button_to_code(_FakeBtn("right")), "mouse_right")
        self.assertEqual(mouse_button_to_code(_FakeBtn("middle")), "mouse_middle")
        self.assertEqual(mouse_button_to_code(_FakeBtn("x1")), "mouse_x1")
        self.assertEqual(mouse_button_to_code(_FakeBtn("x2")), "mouse_x2")
        self.assertIsNone(mouse_button_to_code(_FakeBtn("unknown")))


class UndoManagerTests(unittest.TestCase):
    def test_undo_redo_and_deep_copy_isolation(self):
        mgr = UndoManager(max_history=3)
        s0 = [{"id": "k1", "x": 0}]
        s1 = [{"id": "k1", "x": 1}]
        s2 = [{"id": "k1", "x": 2}]

        mgr.push(s0)
        s0[0]["x"] = 999  # Mutating original must not corrupt snapshot
        mgr.push(s1)

        prev = mgr.undo(s2)
        self.assertEqual(prev, [{"id": "k1", "x": 1}])
        prev2 = mgr.undo(prev)
        self.assertEqual(prev2, [{"id": "k1", "x": 0}])
        self.assertIsNone(mgr.undo(prev2))

        redone = mgr.redo(prev2)
        self.assertEqual(redone, [{"id": "k1", "x": 1}])

    def test_max_history_cap(self):
        mgr = UndoManager(max_history=2)
        for i in range(5):
            mgr.push([{"id": "k1", "x": i}])
        cur = [{"id": "k1", "x": 99}]
        first = mgr.undo(cur)
        second = mgr.undo(first)
        self.assertEqual(first[0]["x"], 4)
        self.assertEqual(second[0]["x"], 3)
        self.assertIsNone(mgr.undo(second))


class SpectrumEngineTests(unittest.TestCase):
    def test_pcm_signal_produces_normalized_bars_and_decays_on_silence(self):
        engine = SpectrumEngine()
        sr = 48000
        t = np.arange(4096, dtype=np.float32) / sr
        tone = (0.5 * np.sin(2.0 * np.pi * 440.0 * t)).astype(np.float32)

        bars, peaks = engine.process_pcm(tone, sr, n_bars=16, smoothing=0.3, monstercat=True)
        self.assertEqual(len(bars), 16)
        self.assertEqual(len(peaks), 16)
        self.assertTrue(all(0.0 <= v <= 1.0 for v in bars))
        self.assertTrue(all(0.0 <= p <= 1.0 for p in peaks))
        self.assertGreater(max(bars), 0.1)

        # Feed silence repeatedly and confirm bars decay toward zero
        peak_before = max(bars)
        for _ in range(30):
            bars, peaks = engine.process_pcm(None, sr, n_bars=16, smoothing=0.3, monstercat=True)
        self.assertLess(max(bars), peak_before)

    def test_kps_impulses_response(self):
        engine = SpectrumEngine()
        now = time.time()
        timestamps = [now - 0.05 * i for i in range(6)]
        bars, peaks = engine.process_kps_impulses(timestamps, now, n_bars=12)
        self.assertEqual(len(bars), 12)
        self.assertEqual(len(peaks), 12)
        self.assertGreater(max(bars), 0.0)

    def test_pure_python_pcm_fallback_without_numpy(self):
        import math
        from core import spectrum_engine

        orig = spectrum_engine._HAS_NUMPY
        try:
            spectrum_engine._HAS_NUMPY = False
            engine = SpectrumEngine()
            sr = 48000
            tone = [0.5 * math.sin(2.0 * math.pi * 440.0 * i / sr) for i in range(1024)]
            bars, peaks = engine.process_pcm(tone, sr, n_bars=16, smoothing=0.3, monstercat=True)
            self.assertEqual(len(bars), 16)
            self.assertEqual(len(peaks), 16)
            self.assertGreater(max(bars), 0.1)
        finally:
            spectrum_engine._HAS_NUMPY = orig


class ThemeAndI18nTests(unittest.TestCase):
    def test_theme_helpers_and_stylesheet(self):
        self.assertEqual(Theme.px("radius_md"), 8)
        # #222226 -> COLORREF 0x00262222
        self.assertEqual(Theme.colorref("border_card"), 0x00262222)
        qss = Theme.build_stylesheet()
        self.assertGreater(len(qss), 1000)
        self.assertNotIn("{{", qss)

    def test_i18n_key_parity_between_languages(self):
        catalogs = Trans.all_catalogs()
        zh_keys = set(catalogs["zh_CN"].keys())
        en_keys = set(catalogs["en_US"].keys())
        self.assertEqual(zh_keys, en_keys)

    def test_pressed_bg_color_explicit_and_black_white_contrast(self):
        from widgets.key_renderers import resolve_pressed_bg_color

        self.assertEqual(
            resolve_pressed_bg_color({"bg_color": [0, 0, 0, 200], "pressed_bg_color": [80, 120, 255, 220]}),
            [80, 120, 255, 220],
        )
        black_pressed = resolve_pressed_bg_color({"bg_color": [0, 0, 0, 200]})
        self.assertGreater(black_pressed[0], 0)
        white_pressed = resolve_pressed_bg_color({"bg_color": [255, 255, 255, 255]})
        self.assertLess(white_pressed[0], 255)


if __name__ == "__main__":
    unittest.main()
