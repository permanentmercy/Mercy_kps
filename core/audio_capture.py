"""
core/audio_capture.py
Singleton that captures Windows system audio (WASAPI loopback) in a background
thread using a 4096-sample sliding ring buffer (512-sample chunk push) for
high bass frequency resolution (~11 Hz/bin) and low latency (~10 ms), plus
WASAPI silence-timeout detection so spectrum bars fall cleanly when audio stops.
"""
import array
import threading
import time
from core.logger import get_logger

logger = get_logger("audio")

try:
    import numpy as np
    _HAS_NUMPY = True
except ImportError:
    _HAS_NUMPY = False

try:
    import pyaudiowpatch as pyaudio
    _HAS_PYAUDIO = True
except ImportError:
    _HAS_PYAUDIO = False


class AudioCapture:
    """Singleton WASAPI loopback capture with sliding ring buffer."""

    _instance = None
    _lock = threading.Lock()
    _global_pa = None
    _global_pa_lock = threading.Lock()

    FFT_SIZE = 4096
    CHUNK_SIZE = 512
    SILENCE_TIMEOUT_SEC = 0.14  # WASAPI loopback pauses callbacks during silence

    @classmethod
    def instance(cls) -> "AudioCapture":
        with cls._lock:
            if cls._instance is None:
                cls._instance = cls()
            return cls._instance

    @classmethod
    def get_pa(cls):
        with cls._global_pa_lock:
            if cls._global_pa is None and _HAS_PYAUDIO:
                try:
                    cls._global_pa = pyaudio.PyAudio()
                except Exception as exc:
                    logger.error("Failed to initialize PyAudio: %s", exc)
            return cls._global_pa

    @classmethod
    def terminate_global_pa(cls):
        """Called upon application exit to cleanly release PortAudio resources."""
        with cls._global_pa_lock:
            if cls._global_pa is not None:
                try:
                    cls._global_pa.terminate()
                except Exception as exc:
                    logger.warning("Failed to terminate PyAudio cleanly: %s", exc)
                cls._global_pa = None

    def __init__(self):
        self._running = False
        self._thread: threading.Thread | None = None
        self._stream = None
        self._device_name = None
        self._last_fail_time: float = 0.0
        self._retry_cooldown: float = 5.0

        self._buf_lock = threading.Lock()
        self._ring = (
            np.zeros(self.FFT_SIZE, dtype=np.float32)
            if _HAS_NUMPY
            else array.array("f", [0.0]) * self.FFT_SIZE
        )
        self._write_pos = 0
        self._last_audio_time: float = 0.0

        self._sample_rate = 48000
        self._channels = 2
        self.error: str = ""
        self.available: bool = False

    @classmethod
    def get_loopback_devices(cls) -> list:
        """Return list of dicts: [{'index': idx, 'name': name}] of all WASAPI loopback devices."""
        pa = cls.get_pa()
        if pa is None:
            return []
        devices = []
        try:
            for i in range(pa.get_device_count()):
                d = pa.get_device_info_by_index(i)
                if d.get("isLoopbackDevice"):
                    devices.append({"index": i, "name": d["name"]})
        except Exception as exc:
            logger.warning("Failed to enumerate WASAPI loopback devices: %s", exc)
        return devices

    def start(self, device_name=None, force_retry: bool = False):
        """Start background capture thread (idempotent, with failure cooldown)."""
        if self._running and self._device_name == device_name:
            return

        if not force_retry and self._device_name == device_name:
            if time.monotonic() - self._last_fail_time < self._retry_cooldown:
                return

        if self._running:
            self.stop()

        self._device_name = device_name
        self.error = ""
        self.available = False
        with self._buf_lock:
            if _HAS_NUMPY:
                self._ring.fill(0.0)
            else:
                self._ring = array.array("f", [0.0]) * self.FFT_SIZE
            self._write_pos = 0
            self._last_audio_time = 0.0
        self._running = True
        self._thread = threading.Thread(target=self._run, daemon=True, name="AudioCapture")
        self._thread.start()

    def stop(self):
        self._running = False
        if self._thread and self._thread.is_alive():
            self._thread.join(timeout=2.0)
        self._thread = None
        self._cleanup()

    def get_pcm_frame(self, out=None):
        """Return (samples_float32, sample_rate) or (None, sample_rate) on silence.

        If ``out`` (a float32 ndarray of length FFT_SIZE) is provided and NumPy is
        available, the linearized ring buffer is written into it with zero allocation.
        """
        if not self.available:
            return None, self._sample_rate
        now = time.monotonic()
        with self._buf_lock:
            if now - self._last_audio_time > self.SILENCE_TIMEOUT_SEC:
                return None, self._sample_rate
            wp = self._write_pos
            if _HAS_NUMPY:
                buf = (
                    out
                    if (out is not None and len(out) == self.FFT_SIZE)
                    else np.empty(self.FFT_SIZE, dtype=np.float32)
                )
                if wp == 0:
                    np.copyto(buf, self._ring)
                else:
                    tail = self.FFT_SIZE - wp
                    np.copyto(buf[:tail], self._ring[wp:])
                    np.copyto(buf[tail:], self._ring[:wp])
                return buf, self._sample_rate
            if wp == 0:
                return list(self._ring), self._sample_rate
            return list(self._ring[wp:]) + list(self._ring[:wp]), self._sample_rate

    def _resolve_loopback_device(self, pa):
        loopback_device = None

        if self._device_name and self._device_name != "default":
            for i in range(pa.get_device_count()):
                d = pa.get_device_info_by_index(i)
                if d.get("isLoopbackDevice") and d["name"] == self._device_name:
                    loopback_device = d
                    break

        if loopback_device is None and hasattr(pa, "get_default_wasapi_loopback"):
            try:
                loopback_device = pa.get_default_wasapi_loopback()
            except Exception as exc:
                logger.debug("Default WASAPI loopback unavailable, falling back to scan: %s", exc)
                loopback_device = None

        if loopback_device is None:
            wasapi_info = pa.get_host_api_info_by_type(pyaudio.paWASAPI)
            default_speakers_idx = wasapi_info["defaultOutputDevice"]
            device_info = pa.get_device_info_by_index(default_speakers_idx)
            base_name = device_info["name"]

            for i in range(pa.get_device_count()):
                d = pa.get_device_info_by_index(i)
                if d.get("isLoopbackDevice") and (
                    d["name"] == base_name or d["name"].startswith(base_name)
                ):
                    loopback_device = d
                    break

        return loopback_device

    def _sleep_interruptible(self, seconds: float) -> None:
        deadline = time.monotonic() + seconds
        while self._running and time.monotonic() < deadline:
            time.sleep(0.1)

    def _run(self):
        reconnect_delay = 2.0
        while self._running:
            pa = self.get_pa()
            if pa is None:
                self.error = "pyaudiowpatch not installed or failed to initialize"
                self._last_fail_time = time.monotonic()
                self._running = False
                return

            try:
                loopback_device = self._resolve_loopback_device(pa)
                if loopback_device is None:
                    self.error = "No WASAPI loopback device found"
                    logger.warning("No WASAPI loopback device found (requested=%s)", self._device_name)
                    self._last_fail_time = time.monotonic()
                    self._sleep_interruptible(reconnect_delay)
                    reconnect_delay = min(5.0, reconnect_delay * 1.5)
                    continue

                self._sample_rate = int(loopback_device["defaultSampleRate"])
                self._channels = max(1, min(2, int(loopback_device["maxInputChannels"])))

                self._stream = pa.open(
                    format=pyaudio.paFloat32,
                    channels=self._channels,
                    rate=self._sample_rate,
                    input=True,
                    input_device_index=loopback_device["index"],
                    frames_per_buffer=self.CHUNK_SIZE,
                )
                self.available = True
                self.error = ""
                reconnect_delay = 2.0
                logger.info(
                    "WASAPI loopback capture started: device='%s', rate=%dHz, channels=%d",
                    loopback_device["name"],
                    self._sample_rate,
                    self._channels,
                )

                consecutive_errors = 0
                while self._running:
                    try:
                        raw = self._stream.read(self.CHUNK_SIZE, exception_on_overflow=False)
                        self._push_pcm(raw)
                        consecutive_errors = 0
                    except Exception as read_exc:
                        consecutive_errors += 1
                        if consecutive_errors >= 8:
                            logger.warning(
                                "Audio stream interrupted (%s); reconnecting WASAPI loopback...",
                                read_exc,
                            )
                            break
                        time.sleep(0.02)

            except Exception as exc:
                self.error = str(exc)
                logger.error("Audio capture loop failed: %s", exc)
                self._last_fail_time = time.monotonic()
            finally:
                self.available = False
                self._cleanup()

            if self._running:
                self._sleep_interruptible(reconnect_delay)
                reconnect_delay = min(5.0, reconnect_delay * 1.5)

    def _push_pcm(self, raw: bytes):
        try:
            if _HAS_NUMPY:
                data = np.frombuffer(raw, dtype=np.float32)
                if self._channels == 2 and len(data) >= 2:
                    n_frames = len(data) // 2
                    data = data[: n_frames * 2].reshape(n_frames, 2).mean(axis=1)
                n = len(data)
                if n == 0:
                    return
                with self._buf_lock:
                    if n >= self.FFT_SIZE:
                        np.copyto(self._ring, data[-self.FFT_SIZE :])
                        self._write_pos = 0
                    else:
                        wp = self._write_pos
                        first = min(n, self.FFT_SIZE - wp)
                        self._ring[wp : wp + first] = data[:first]
                        rem = n - first
                        if rem > 0:
                            self._ring[:rem] = data[first:]
                        self._write_pos = (wp + n) % self.FFT_SIZE
                    self._last_audio_time = time.monotonic()
            else:
                samples = array.array("f")
                samples.frombytes(raw[: (len(raw) // 4) * 4])
                if self._channels == 2 and len(samples) >= 2:
                    n_frames = len(samples) // 2
                    mono = array.array(
                        "f",
                        (0.5 * (samples[2 * i] + samples[2 * i + 1]) for i in range(n_frames)),
                    )
                else:
                    mono = samples
                n = len(mono)
                if n == 0:
                    return
                with self._buf_lock:
                    if n >= self.FFT_SIZE:
                        self._ring[:] = mono[-self.FFT_SIZE :]
                        self._write_pos = 0
                    else:
                        wp = self._write_pos
                        first = min(n, self.FFT_SIZE - wp)
                        self._ring[wp : wp + first] = mono[:first]
                        rem = n - first
                        if rem > 0:
                            self._ring[:rem] = mono[first:]
                        self._write_pos = (wp + n) % self.FFT_SIZE
                    self._last_audio_time = time.monotonic()
        except Exception as exc:
            logger.debug("Dropped PCM chunk in audio capture: %s", exc)

    def _cleanup(self):
        try:
            if self._stream:
                self._stream.stop_stream()
                self._stream.close()
                self._stream = None
        except Exception as exc:
            logger.debug("Audio stream cleanup error: %s", exc)
