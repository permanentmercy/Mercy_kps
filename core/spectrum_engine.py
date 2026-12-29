"""
core/spectrum_engine.py
Real-time audio spectrum DSP engine inspired by CAVA (cavacore.c) and
audioMotion-analyzer:
  1. Hann-windowed rFFT on a 4096-sample sliding buffer
  2. Logarithmic frequency band mapping (50 Hz – 14 kHz) with sub-bin
     linear interpolation for crisp bass separation
  3. Perceptual pink-noise / treble-tilt equalization
  4. CAVA-style Automatic Gain Control (autosens) with silence noise gate
  5. Optional Monstercat lateral spatial smoothing
  6. 60 FPS asymmetric fast-attack / parabolic gravity falloff + integral blend
  7. audioMotion-analyzer style Peak-Hold caps with hold timer & gravity drop
"""
import math

try:
    import numpy as np
    _HAS_NUMPY = True
except ImportError:
    _HAS_NUMPY = False


class SpectrumEngine:
    LOWER_CUTOFF_HZ = 50.0
    UPPER_CUTOFF_HZ = 14000.0
    NOISE_FLOOR = 1.5e-4
    PEAK_HOLD_FRAMES = 12  # ~200ms at 60fps

    def __init__(self):
        self._n_bars = 0
        self._sample_rate = 0
        self._fft_size = 0
        self._window = None
        self._windowed_buf = None
        self._pure_window: list[float] | None = None
        self._pure_fft_rev: list[int] | None = None
        self._pure_fft_stages: list[tuple[int, int, list[float], list[float]]] | None = None
        self._band_plan = None  # list of (is_subbin, idx0, idx1_or_frac, eq_gain)
        self._kps_n_samples = 0
        self._kps_window = None
        self._kps_sig = None

        # CAVA autosens & physics state
        self._sens = 12.0
        self._bars: list[float] = []
        self._prev_peaks: list[float] = []
        self._fall_frames: list[int] = []

        # audioMotion peak-hold caps state
        self._cap_heights: list[float] = []
        self._cap_hold: list[int] = []
        self._cap_vel: list[float] = []

    def _ensure_state(self, n_bars: int):
        if len(self._bars) != n_bars:
            self._bars = [0.0] * n_bars
            self._prev_peaks = [0.0] * n_bars
            self._fall_frames = [0] * n_bars
            self._cap_heights = [0.0] * n_bars
            self._cap_hold = [0] * n_bars
            self._cap_vel = [0.0] * n_bars

    def _ensure_plan(self, n_bars: int, fft_size: int, sample_rate: int):
        if (
            self._n_bars == n_bars
            and self._fft_size == fft_size
            and self._sample_rate == sample_rate
            and self._band_plan is not None
        ):
            return

        self._n_bars = n_bars
        self._fft_size = fft_size
        self._sample_rate = sample_rate
        if _HAS_NUMPY:
            self._window = np.hanning(fft_size).astype(np.float32)
            self._windowed_buf = np.empty(fft_size, dtype=np.float32)
        else:
            self._pure_window = [
                0.5 - 0.5 * math.cos(2.0 * math.pi * i / max(1, fft_size - 1))
                for i in range(fft_size)
            ]
            bits = fft_size.bit_length() - 1
            self._pure_fft_rev = [int(f"{i:0{bits}b}"[::-1], 2) for i in range(fft_size)]
            stages = []
            size = 2
            while size <= fft_size:
                half = size >> 1
                angle = -2.0 * math.pi / size
                wr = [math.cos(angle * k) for k in range(half)]
                wi = [math.sin(angle * k) for k in range(half)]
                stages.append((size, half, wr, wi))
                size <<= 1
            self._pure_fft_stages = stages

        f_min = self.LOWER_CUTOFF_HZ
        f_max = min(self.UPPER_CUTOFF_HZ, sample_rate * 0.46)
        ratio = f_max / f_min
        bin_hz = sample_rate / float(fft_size)
        max_idx = fft_size // 2

        plan = []
        for i in range(n_bars):
            f_lo = f_min * (ratio ** (i / float(n_bars)))
            f_hi = f_min * (ratio ** ((i + 1) / float(n_bars)))
            f_mid = math.sqrt(f_lo * f_hi)

            # Pink-noise + perceptual treble compensation (CAVA eq curve)
            # Boosts mids/highs gently so treble isn't drowned out by bass
            eq_gain = ((f_mid / 120.0) ** 0.42) * 0.85
            lo_f = f_lo / bin_hz
            hi_f = f_hi / bin_hz
            if hi_f - lo_f < 1.0:
                mid_f = 0.5 * (lo_f + hi_f)
                idx0 = max(1, min(max_idx - 1, int(mid_f)))
                frac = mid_f - idx0
                plan.append((True, idx0, frac, eq_gain))
            else:
                i0 = max(1, min(max_idx, int(math.floor(lo_f))))
                i1 = max(i0 + 1, min(max_idx + 1, int(math.ceil(hi_f))))
                plan.append((False, i0, i1, eq_gain))

        self._band_plan = plan
        self._ensure_state(n_bars)

    def _pure_rfft_mag(self, samples) -> list[float]:
        n = self._fft_size
        win = self._pure_window
        rev = self._pure_fft_rev
        re = [float(samples[rev[i]]) * win[rev[i]] for i in range(n)]
        im = [0.0] * n
        for size, half, wr, wi in self._pure_fft_stages:
            for start in range(0, n, size):
                for k in range(half):
                    i = start + k
                    j = i + half
                    tr = re[j] * wr[k] - im[j] * wi[k]
                    ti = re[j] * wi[k] + im[j] * wr[k]
                    re[j] = re[i] - tr
                    im[j] = im[i] - ti
                    re[i] += tr
                    im[i] += ti
        scale = 2.0 / n
        return [math.hypot(re[i], im[i]) * scale for i in range(n // 2 + 1)]

    def process_pcm(
        self,
        pcm,
        sample_rate: int,
        n_bars: int,
        smoothing: float = 0.6,
        monstercat: bool = True,
    ) -> tuple[list[float], list[float]]:
        """Process a mono float32 PCM frame and return (bars[0..1], peak_caps[0..1])."""
        n_bars = max(4, int(n_bars))
        self._ensure_state(n_bars)

        if pcm is None or len(pcm) < 64:
            raw_bands = [0.0] * n_bars
        else:
            if _HAS_NUMPY:
                fft_size = len(pcm)
                self._ensure_plan(n_bars, fft_size, sample_rate)
                # 1. Hann window + rFFT magnitude (reusing pre-allocated buffer)
                np.multiply(pcm, self._window, out=self._windowed_buf)
                mag = np.abs(np.fft.rfft(self._windowed_buf)) * (2.0 / fft_size)
            else:
                # Use power-of-2 tail (1024 samples ~= 2.2 ms/frame in pure Python 3.12)
                fft_size = 1024 if len(pcm) >= 1024 else (1 << (len(pcm).bit_length() - 1))
                self._ensure_plan(n_bars, fft_size, sample_rate)
                mag = self._pure_rfft_mag(pcm[-fft_size:])

            # 2. Logarithmic band extraction with precomputed indices
            raw_bands = []
            for is_subbin, a, b, eq_gain in self._band_plan:
                if is_subbin:
                    val = float(mag[a] * (1.0 - b) + mag[a + 1] * b)
                elif _HAS_NUMPY:
                    band_slice = mag[a:b]
                    val = float(np.sqrt(np.mean(band_slice * band_slice)))
                else:
                    band_slice = mag[a:b]
                    val = math.sqrt(sum(x * x for x in band_slice) / max(1, len(band_slice)))
                raw_bands.append(val * eq_gain)

            # 3. CAVA Auto-Sensitivity (AGC) with noise floor gate
            frame_max = max(raw_bands) if raw_bands else 0.0
            if frame_max > self.NOISE_FLOOR:
                scaled_max = frame_max * self._sens
                if scaled_max > 1.05:
                    # Fast downward adaptation to prevent clipping on loud drops
                    self._sens *= 0.94
                elif scaled_max < 0.78:
                    # Gentle upward adaptation during quiet passages (capped so silence stays silent)
                    self._sens = min(85.0, self._sens * 1.012)
                self._sens = max(1.5, self._sens)

                # Soft perceptual compression (gamma 0.82) for rich visual dynamics
                raw_bands = [
                    min(1.0, (max(0.0, v * self._sens - 0.015)) ** 0.82)
                    for v in raw_bands
                ]
            else:
                raw_bands = [0.0] * n_bars

        return self._apply_physics(raw_bands, smoothing, monstercat)

    def process_kps_impulses(
        self,
        timestamps: list[float],
        now: float,
        n_bars: int,
        smoothing: float = 0.6,
        monstercat: bool = True,
    ) -> tuple[list[float], list[float]]:
        """Process KPS click timestamps through the same smooth physics & peak-hold engine."""
        n_bars = max(4, int(n_bars))
        self._ensure_state(n_bars)

        window = 1.5
        recent = [t for t in timestamps if now - t <= window]
        if not recent:
            raw_bands = [0.0] * n_bars
        elif _HAS_NUMPY:
            sample_rate = 256
            n_samples = int(window * sample_rate)
            if self._kps_n_samples != n_samples or self._kps_window is None or self._kps_sig is None:
                self._kps_n_samples = n_samples
                self._kps_window = np.hanning(n_samples).astype(np.float32)
                self._kps_sig = np.zeros(n_samples, dtype=np.float32)
            sig = self._kps_sig
            sig.fill(0.0)
            for t in recent:
                idx = int((now - t) * sample_rate)
                if 0 <= idx < n_samples:
                    sig[n_samples - 1 - idx] += 1.0
            spec = np.abs(np.fft.rfft(sig * self._kps_window))[1:]
            usable = max(1, len(spec) // 2)
            spec = spec[:usable]
            kps_scale = min(1.0, len(recent) / 14.0)
            raw_bands = []
            for i in range(n_bars):
                lo = int((i / float(n_bars)) ** 1.3 * usable)
                hi = max(lo + 1, int(((i + 1) / float(n_bars)) ** 1.3 * usable))
                val = float(np.mean(spec[lo:hi])) if lo < usable else 0.0
                raw_bands.append(val)
            mx = max(raw_bands) if raw_bands else 0.0
            if mx > 1e-6:
                raw_bands = [min(1.0, (v / mx) * kps_scale) for v in raw_bands]
        else:
            kps_scale = min(1.0, len(recent) / 14.0)
            raw_bands = [
                kps_scale * (0.4 + 0.6 * abs(math.sin(i * 0.65 + now * 4.0)))
                for i in range(n_bars)
            ]

        return self._apply_physics(raw_bands, smoothing, monstercat)

    def _apply_physics(
        self,
        target: list[float],
        smoothing: float,
        monstercat: bool,
    ) -> tuple[list[float], list[float]]:
        n = len(target)
        s = max(0.0, min(0.95, float(smoothing)))

        # 4. Monstercat lateral spatial smoothing (CAVA cavacore.c style)
        if monstercat and n > 2:
            mc = list(target)
            decay = 1.55
            for i in range(n):
                v = target[i]
                if v <= 0.01:
                    continue
                for j in range(1, min(4, n)):
                    spill = v / (decay ** j)
                    if i - j >= 0 and spill > mc[i - j]:
                        mc[i - j] = spill
                    if i + j < n and spill > mc[i + j]:
                        mc[i + j] = spill
            target = mc

        # 5. Asymmetric attack + CAVA parabolic gravity falloff
        # Higher smoothing = lower gravity (more floaty); lower smoothing = snappier drop
        gravity = 0.0022 + (1.0 - s) * 0.0055
        attack_blend = 0.22 + (1.0 - s) * 0.55  # snappy rise on beats

        for i in range(n):
            t_val = target[i]
            cur = self._bars[i]
            if t_val >= cur:
                # Fast attack
                cur = cur + (t_val - cur) * attack_blend
                self._prev_peaks[i] = cur
                self._fall_frames[i] = 0
            else:
                # Parabolic gravity falloff
                self._fall_frames[i] += 1
                drop = gravity * (self._fall_frames[i] ** 1.65)
                gravity_val = max(0.0, self._prev_peaks[i] - drop)
                # Never fall below the live target
                cur = max(t_val, min(cur, gravity_val))
                if cur <= t_val + 1e-4:
                    self._prev_peaks[i] = cur
                    self._fall_frames[i] = 0

            self._bars[i] = max(0.0, min(1.0, cur))

            # 6. Peak-hold cap physics (audioMotion-analyzer style)
            bar_v = self._bars[i]
            if bar_v >= self._cap_heights[i]:
                self._cap_heights[i] = bar_v
                self._cap_hold[i] = self.PEAK_HOLD_FRAMES
                self._cap_vel[i] = 0.0
            else:
                if self._cap_hold[i] > 0:
                    self._cap_hold[i] -= 1
                else:
                    self._cap_vel[i] += 0.0018
                    self._cap_heights[i] = max(bar_v, self._cap_heights[i] - self._cap_vel[i])

        return list(self._bars), list(self._cap_heights)
