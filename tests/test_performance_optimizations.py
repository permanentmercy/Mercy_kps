import os
import time
import unittest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PyQt6.QtWidgets import QApplication

from core.audio_capture import AudioCapture, _HAS_NUMPY
from core.spectrum_engine import SpectrumEngine
from widgets.rain_overlay import RainOverlay

if _HAS_NUMPY:
    import numpy as np


class PerformanceOptimizationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls._app = QApplication.instance() or QApplication([])

    @unittest.skipUnless(_HAS_NUMPY, "numpy not installed")
    def test_audio_ring_buffer_wraparound_order_and_zero_alloc_out(self):
        ac = AudioCapture()
        ac.available = True
        ac._channels = 1

        # Push chunks totaling > FFT_SIZE so the write pointer wraps around
        chunk_len = 1000
        total_chunks = 6
        stream = np.arange(chunk_len * total_chunks, dtype=np.float32)
        for i in range(total_chunks):
            chunk = stream[i * chunk_len : (i + 1) * chunk_len]
            ac._push_pcm(chunk.tobytes())

        expected = stream[-ac.FFT_SIZE :]
        copied, sr = ac.get_pcm_frame()
        self.assertEqual(sr, ac._sample_rate)
        np.testing.assert_array_equal(copied, expected)

        ac._last_audio_time = time.monotonic()
        out = np.empty(ac.FFT_SIZE, dtype=np.float32)
        reused, _ = ac.get_pcm_frame(out=out)
        self.assertIs(reused, out)
        np.testing.assert_array_equal(out, expected)

    @unittest.skipUnless(_HAS_NUMPY, "numpy not installed")
    def test_spectrum_engine_reuses_buffers(self):
        eng = SpectrumEngine()
        now = time.time()
        ts = [now - 0.1, now - 0.3, now - 0.5]
        b1, p1 = eng.process_kps_impulses(ts, now, 16)
        kps_win_id = id(eng._kps_window)
        kps_sig_id = id(eng._kps_sig)
        b2, p2 = eng.process_kps_impulses(ts, now + 0.016, 16)
        self.assertEqual(id(eng._kps_window), kps_win_id)
        self.assertEqual(id(eng._kps_sig), kps_sig_id)
        self.assertEqual(len(b1), 16)
        self.assertEqual(len(b2), 16)
        self.assertEqual(len(p1), 16)
        self.assertEqual(len(p2), 16)

        t = np.arange(4096, dtype=np.float32) / 48000.0
        pcm = (0.5 * np.sin(2.0 * np.pi * 440.0 * t)).astype(np.float32)
        eng.process_pcm(pcm, 48000, 16)
        win_buf_id = id(eng._windowed_buf)
        eng.process_pcm(pcm, 48000, 16)
        self.assertEqual(id(eng._windowed_buf), win_buf_id)

    def test_rain_overlay_timer_starts_on_demand_and_stops_when_empty(self):
        overlay = RainOverlay(rain_layer=0)
        overlay._cfg = {
            "display_window": {"grid_size": 2, "key_spacing": 0},
            "rain": {"enabled": True, "speed_up": 1000, "grow_speed": 10, "fade_enabled": True, "fade_speed": 1.0},
            "keys": [{"id": "k1", "key_type": "normal", "key_code": "a", "rain_layer": 0, "x": 0, "y": 0}],
        }
        overlay._rain_cfg = overlay._cfg["rain"]

        self.assertFalse(overlay._timer.isActive())
        overlay._on_key_press("a")
        self.assertTrue(overlay._timer.isActive())
        self.assertEqual(len(overlay._bars), 1)

        overlay._on_key_release("a")
        overlay._tick()
        self.assertEqual(len(overlay._bars), 0)
        self.assertFalse(overlay._timer.isActive())
        overlay.cleanup()


if __name__ == "__main__":
    unittest.main()
