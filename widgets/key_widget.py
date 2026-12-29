import copy
import math
import time
from PyQt6.QtWidgets import QWidget, QMenu, QApplication
from PyQt6.QtGui import QPainter, QColor, QPen, QBrush, QFont, QMouseEvent, QLinearGradient, QFontMetricsF, QPainterPath
from PyQt6.QtCore import Qt, QRectF, QPointF, QPropertyAnimation, QEasingCurve, pyqtProperty, QTimer
from core.events import events
from core.config_manager import ConfigManager
from core.coordinate_utils import get_display_window_mapped_size
from core.key_listener import key_code_matches
from core.spectrum_engine import SpectrumEngine
from core.i18n import Trans


class KeyWidget(QWidget):
    def __init__(self, key_config, is_preview=False, grid_size=20, scale_x=1.0, scale_y=1.0, parent=None):
        super().__init__(parent)
        self.cfg = key_config
        self.key_id = self.cfg.get("id", "unknown")
        self.key_code = self.cfg.get("key_code", "").lower()
        self.is_preview = is_preview
        self.grid_size = grid_size
        self.scale_x = scale_x
        self.scale_y = scale_y
        self._is_dragging = False
        self._drag_snapshot_pushed = False
        self.is_selected = False

        if not is_preview:
            self.setGeometry(
                self.cfg.get("x", 0),
                self.cfg.get("y", 0),
                self.cfg.get("display_width", self.cfg.get("width", 60)),
                self.cfg.get("display_height", self.cfg.get("height", 60)),
            )

        self.is_pressed = False
        self._current_scale = 1.0
        self._prev_val = None
        self._simulated_pressing = False
        self._kps_timer = None
        self._viz_timer = None
        self._click_timestamps: list[float] = []
        self._viz_bars: list[float] = []
        self._viz_peaks: list[float] = []
        self._spectrum_engine: SpectrumEngine | None = None
        self._connected_mode = None

        if not self.is_preview:
            key_type = self.cfg.get("key_type", "normal")
            if key_type == "normal":
                self._connected_mode = "normal"
                events.key_pressed.connect(self._on_global_key_press)
                events.key_released.connect(self._on_global_key_release)
            else:
                self._connected_mode = "special"
                events.key_pressed.connect(self._on_special_key_press_update)
                events.key_released.connect(self._on_special_key_release_update)

                if key_type == "kps":
                    self._kps_timer = QTimer(self)
                    self._kps_timer.timeout.connect(self._on_kps_timeout)
                    self._kps_timer.start(100)

                if key_type == "kps_visualizer":
                    self._spectrum_engine = SpectrumEngine()
                    self._viz_timer = QTimer(self)
                    self._viz_timer.timeout.connect(self._on_viz_timeout)
                    self._viz_timer.start(16)  # 60 FPS smooth physics
                    if self.cfg.get("viz_source", "kps") == "audio":
                        from core.audio_capture import AudioCapture
                        AudioCapture.instance().start(self.cfg.get("viz_device_name"))

    def cleanup(self):
        if self._kps_timer:
            self._kps_timer.stop()
        if self._viz_timer:
            self._viz_timer.stop()
        if self._connected_mode == "normal":
            try:
                events.key_pressed.disconnect(self._on_global_key_press)
                events.key_released.disconnect(self._on_global_key_release)
            except Exception:
                pass
        elif self._connected_mode == "special":
            try:
                events.key_pressed.disconnect(self._on_special_key_press_update)
                events.key_released.disconnect(self._on_special_key_release_update)
            except Exception:
                pass
        self._connected_mode = None

    @pyqtProperty(float)
    def current_scale(self):
        return self._current_scale

    @current_scale.setter
    def current_scale(self, value):
        self._current_scale = value
        self.update()

    def _on_global_key_press(self, key_code):
        if key_code_matches(self.key_code, key_code) and not self.is_pressed:
            self.is_pressed = True
            self._animate_scale(self.cfg.get("press_scale", 0.92))

    def _on_global_key_release(self, key_code):
        if key_code_matches(self.key_code, key_code) and self.is_pressed:
            self.is_pressed = False
            self._animate_scale(1.0)
            self.cfg["counter"] = self.cfg.get("counter", 0) + 1
            if self.cfg.get("show_counter", False):
                self.update()

    def _on_special_key_press_update(self, _key_code):
        key_type = self.cfg.get("key_type", "normal")
        if key_type in ("kps", "kps_visualizer"):
            self._click_timestamps.append(time.time())
        if key_type != "kps_visualizer":
            self._check_value_update()
            self.update()

    def _on_special_key_release_update(self, _key_code):
        if self.cfg.get("key_type", "normal") != "kps_visualizer":
            self._check_value_update()
            self.update()

    def _on_kps_timeout(self):
        self._check_value_update()
        self.update()

    # ── Visualizer (CAVA + audioMotion-analyzer 60 FPS engine) ─────────────

    def _on_viz_timeout(self):
        if self._spectrum_engine is None:
            self._spectrum_engine = SpectrumEngine()

        n_bars = max(4, int(self.cfg.get("viz_bar_count", 16)))
        smoothing = max(0.0, min(0.95, self.cfg.get("viz_smoothing", 60) / 100.0))
        monstercat = bool(self.cfg.get("viz_monstercat", True))
        source = self.cfg.get("viz_source", "kps")

        if source == "audio":
            pcm, sr = None, 48000
            try:
                from core.audio_capture import AudioCapture
                ac = AudioCapture.instance()
                ac.start(self.cfg.get("viz_device_name"))
                pcm, sr = ac.get_pcm_frame()
            except Exception:
                pass
            self._viz_bars, self._viz_peaks = self._spectrum_engine.process_pcm(
                pcm, sr, n_bars, smoothing=smoothing, monstercat=monstercat
            )
        else:
            now = time.time()
            self._click_timestamps = [t for t in self._click_timestamps if now - t <= 2.0]
            self._viz_bars, self._viz_peaks = self._spectrum_engine.process_kps_impulses(
                self._click_timestamps, now, n_bars, smoothing=smoothing, monstercat=monstercat
            )

        self.update()

    def _check_value_update(self):
        key_type = self.cfg.get("key_type", "normal")
        if key_type == "normal":
            return

        if key_type == "kps":
            now = time.time()
            self._click_timestamps = [t for t in self._click_timestamps if now - t <= 1.0]
            val = len(self._click_timestamps)
        elif key_type == "total_clicks":
            val = sum(
                k.get("counter", 0)
                for k in ConfigManager.load().get("keys", [])
                if k.get("key_type", "normal") == "normal"
            )
        elif key_type == "active_keys_count":
            parent_win = self.parent()
            if parent_win and hasattr(parent_win, "_key_widgets"):
                val = sum(
                    1
                    for kw in parent_win._key_widgets
                    if kw.cfg.get("key_type", "normal") == "normal" and getattr(kw, "is_pressed", False)
                )
            else:
                val = 0
        else:
            val = 0

        if self._prev_val is None:
            self._prev_val = val
        elif val > self._prev_val:
            self._prev_val = val
            if self.cfg.get("simulate_press", False):
                self._trigger_simulated_press()
        else:
            self._prev_val = val

    def _trigger_simulated_press(self):
        if self._simulated_pressing:
            return
        self._simulated_pressing = True
        self.is_pressed = True
        self._animate_scale(self.cfg.get("press_scale", 0.92))
        QTimer.singleShot(120, self._release_simulated_press)

    def _release_simulated_press(self):
        self.is_pressed = False
        self._animate_scale(1.0)
        self._simulated_pressing = False

    def _animate_scale(self, target):
        self.anim = QPropertyAnimation(self, b"current_scale")
        self.anim.setDuration(80)
        self.anim.setStartValue(self._current_scale)
        self.anim.setEndValue(target)
        self.anim.setEasingCurve(QEasingCurve.Type.OutQuad)
        self.anim.start()

    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        p.setRenderHint(QPainter.RenderHint.TextAntialiasing)

        w = self.width()
        h = self.height()
        scale = self._current_scale

        p.translate(w / 2, h / 2)
        p.scale(scale, scale)
        p.translate(-w / 2, -h / 2)

        bg_c = list(self.cfg.get("bg_color", [30, 30, 60, 180]))
        if len(bg_c) == 3:
            bg_c.append(255)
        if self.is_pressed and not self.is_preview:
            bg_c = [min(255, int(c * 1.25)) for c in bg_c[:3]] + [bg_c[3]]
        p.setBrush(QBrush(QColor(*bg_c)))

        border_c = list(self.cfg.get("border_color", [255, 255, 255, 255]))
        if len(border_c) == 3:
            border_c.append(255)
        border_w = self.cfg.get("border_width", 2)
        if self.is_preview and self.is_selected:
            border_c = [255, 255, 255, 255]
            border_w = 3

        radius = self.cfg.get("corner_radius", 10)
        font_size = self.cfg.get("font_size", 16)

        if self.is_preview:
            border_w = max(1, int(border_w * self.scale_x)) if (self.is_selected or self.cfg.get("border_width", 2) > 0) else 0
            radius = max(1, int(radius * self.scale_x))
            font_size = max(6, int(font_size * self.scale_x))

        if border_w == 0 and not (self.is_preview and self.is_selected):
            p.setPen(Qt.PenStyle.NoPen)
        else:
            p.setPen(QPen(QColor(*border_c), border_w))

        rect = QRectF(max(0.5, border_w / 2), max(0.5, border_w / 2), w - max(1, border_w), h - max(1, border_w))
        p.drawRoundedRect(rect, radius, radius)

        # Subtle dashed guide for transparent visualizer in preview mode so it's easy to grab
        key_type = self.cfg.get("key_type", "normal")
        if self.is_preview and key_type == "kps_visualizer" and not self.is_selected and border_c[3] == 0:
            p.setPen(QPen(QColor(255, 255, 255, 50), 1, Qt.PenStyle.DashLine))
            p.setBrush(Qt.BrushStyle.NoBrush)
            p.drawRoundedRect(rect, radius, radius)

        text_c = list(self.cfg.get("text_color", [255, 255, 255, 255]))
        if len(text_c) == 3:
            text_c.append(255)
        p.setPen(QColor(*text_c))

        font = QFont("Segoe UI", font_size)
        font.setBold(self.cfg.get("font_bold", True))
        font.setStyleStrategy(QFont.StyleStrategy.PreferAntialias)
        font.setHintingPreference(QFont.HintingPreference.PreferFullHinting)
        p.setFont(font)

        global_cfg = ConfigManager.load().get("display_window", {})
        toy = self.cfg.get("text_offset_y", global_cfg.get("text_offset_y", 0))
        coy = self.cfg.get("counter_offset_y", global_cfg.get("counter_offset_y", 20))
        if self.is_preview:
            toy = int(toy * self.scale_y)
            coy = int(coy * self.scale_y)

        if key_type == "kps_visualizer":
            self._paint_visualizer(p, w, h, border_w, radius)
            return

        if key_type == "normal":
            disp_name = self.cfg.get("nickname") or self.cfg.get("display_name", "")
            val = str(self.cfg.get("counter", 0))
        elif key_type == "kps":
            disp_name = self.cfg.get("nickname") or self.cfg.get("display_name", "KPS")
            now = time.time()
            self._click_timestamps = [t for t in self._click_timestamps if now - t <= 1.0]
            val = str(len(self._click_timestamps))
        elif key_type == "total_clicks":
            disp_name = self.cfg.get("nickname") or self.cfg.get("display_name", "TOTAL")
            val = str(
                sum(
                    k.get("counter", 0)
                    for k in ConfigManager.load().get("keys", [])
                    if k.get("key_type", "normal") == "normal"
                )
            )
        elif key_type == "active_keys_count":
            disp_name = self.cfg.get("nickname") or self.cfg.get("display_name", "ACTIVE")
            parent_win = self.parent()
            if parent_win and hasattr(parent_win, "_key_widgets"):
                val = str(
                    sum(
                        1
                        for kw in parent_win._key_widgets
                        if kw.cfg.get("key_type", "normal") == "normal" and getattr(kw, "is_pressed", False)
                    )
                )
            else:
                val = "0"
        else:
            disp_name = self.cfg.get("nickname") or self.cfg.get("display_name", "")
            val = ""

        show_counter = self.cfg.get("show_counter", False)
        if show_counter or key_type != "normal":
            p.drawText(QRectF(0, toy, w, h), Qt.AlignmentFlag.AlignCenter, disp_name)

            c_size = self.cfg.get("counter_size", 14)
            cox = self.cfg.get("counter_offset_x", 0)
            if self.is_preview:
                c_size = max(4, int(c_size * self.scale_x))
                cox = int(cox * self.scale_x)

            font.setPointSize(c_size)
            if self.cfg.get("counter_autofit", False):
                margin = int(8 * self.scale_x) if self.is_preview else 8
                target_w = max(4, w - margin)
                while c_size > 4:
                    font.setPointSize(c_size)
                    if QFontMetricsF(font).horizontalAdvance(val) <= target_w:
                        break
                    c_size -= 1
                font.setPointSize(c_size)

            p.setFont(font)
            p.drawText(QRectF(cox, coy, w, h), Qt.AlignmentFlag.AlignCenter, val)
        else:
            p.drawText(QRectF(0, toy, w, h), Qt.AlignmentFlag.AlignCenter, disp_name)

    def _paint_visualizer(self, p: QPainter, w: float, h: float, border_w: int, _radius: int):
        n_bars = max(4, int(self.cfg.get("viz_bar_count", 16)))
        bars = list(self._viz_bars)
        peaks = list(self._viz_peaks)

        if self.is_preview or not bars or len(bars) != n_bars:
            # Organic preview waveform
            bars = [
                0.22 + 0.62 * math.exp(-((i - n_bars * 0.35) ** 2) / max(1.0, (n_bars * 0.25) ** 2))
                + 0.16 * abs(math.sin(i * 0.85))
                for i in range(n_bars)
            ]
            bars = [min(0.95, v) for v in bars]
            peaks = [min(1.0, v + 0.08) for v in bars]

        max_h_pct = max(10, min(100, self.cfg.get("viz_max_height", 80))) / 100.0
        gap = max(0, int(self.cfg.get("viz_bar_gap", 2)))
        mirror = bool(self.cfg.get("viz_mirror", False))
        show_name = bool(self.cfg.get("viz_show_name", True))
        show_peaks = bool(self.cfg.get("viz_show_peaks", True))
        style = self.cfg.get("viz_style", "bars")

        c_start = self.cfg.get("viz_color_start", [108, 99, 255, 220])
        c_end = self.cfg.get("viz_color_end", [255, 80, 120, 220])

        if mirror:
            # Center-outward bass symmetry (Monstercat / NCS look)
            bars = bars[::-1] + bars
            peaks = peaks[::-1] + peaks

        actual_n = len(bars)
        margin = max(border_w, 2)
        draw_w = max(2.0, w - margin * 2)
        draw_h = max(2.0, h - margin * 2)

        def _color_at(t: float) -> tuple[int, int, int, int]:
            return (
                int(c_start[0] + (c_end[0] - c_start[0]) * t),
                int(c_start[1] + (c_end[1] - c_start[1]) * t),
                int(c_start[2] + (c_end[2] - c_start[2]) * t),
                int(c_start[3] + (c_end[3] - c_start[3]) * t),
            )

        p.save()
        p.setClipRect(QRectF(margin, margin, draw_w, draw_h))

        if style == "wave":
            # Smooth cubic Bezier curve area (Monstercat / audioMotion style)
            pts = []
            step_x = draw_w / max(1, actual_n - 1)
            for i, val in enumerate(bars):
                px = margin + i * step_x
                py = h - margin - draw_h * max_h_pct * max(0.0, min(1.0, val))
                pts.append(QPointF(px, py))

            if len(pts) >= 2:
                stroke_path = QPainterPath(pts[0])
                for i in range(len(pts) - 1):
                    mid_x = (pts[i].x() + pts[i + 1].x()) * 0.5
                    stroke_path.cubicTo(
                        QPointF(mid_x, pts[i].y()),
                        QPointF(mid_x, pts[i + 1].y()),
                        pts[i + 1],
                    )

                fill_path = QPainterPath(stroke_path)
                fill_path.lineTo(QPointF(pts[-1].x(), h - margin))
                fill_path.lineTo(QPointF(pts[0].x(), h - margin))
                fill_path.closeSubpath()

                # Horizontal gradient for area fill
                h_grad = QLinearGradient(margin, 0, margin + draw_w, 0)
                h_grad.setColorAt(0.0, QColor(c_start[0], c_start[1], c_start[2], int(c_start[3] * 0.65)))
                h_grad.setColorAt(1.0, QColor(c_end[0], c_end[1], c_end[2], int(c_end[3] * 0.65)))
                p.setPen(Qt.PenStyle.NoPen)
                p.setBrush(QBrush(h_grad))
                p.drawPath(fill_path)

                # Crisp luminous top stroke
                stroke_grad = QLinearGradient(margin, 0, margin + draw_w, 0)
                stroke_grad.setColorAt(0.0, QColor(min(255, c_start[0] + 50), min(255, c_start[1] + 50), min(255, c_start[2] + 50), min(255, c_start[3] + 35)))
                stroke_grad.setColorAt(1.0, QColor(min(255, c_end[0] + 50), min(255, c_end[1] + 50), min(255, c_end[2] + 50), min(255, c_end[3] + 35)))
                p.setBrush(Qt.BrushStyle.NoBrush)
                p.setPen(QPen(QBrush(stroke_grad), 2.0, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap))
                p.drawPath(stroke_path)

        elif style == "led":
            # Segmented LED blocks + peak-hold LED
            total_gap = gap * (actual_n - 1)
            bar_w = max(1.5, (draw_w - total_gap) / actual_n)
            seg_h = max(2.5, draw_h / 18.0)
            seg_gap = max(1.0, seg_h * 0.45)
            seg_step = seg_h + seg_gap
            max_segs = max(1, int((draw_h * max_h_pct) // seg_step))

            p.setPen(Qt.PenStyle.NoPen)
            for i, height_ratio in enumerate(bars):
                x = margin + i * (bar_w + gap)
                t = i / max(actual_n - 1, 1)
                r, g, b, a = _color_at(t)
                lit = int(round(max(0.0, min(1.0, height_ratio)) * max_segs))

                for s in range(lit):
                    sy = h - margin - (s + 1) * seg_step + seg_gap
                    bright = 0.72 + 0.28 * (s / max(1, max_segs - 1))
                    p.setBrush(QColor(min(255, int(r * bright + 25)), min(255, int(g * bright + 25)), min(255, int(b * bright + 25)), a))
                    p.drawRoundedRect(QRectF(x, sy, bar_w, seg_h), 1.5, 1.5)

                if show_peaks and i < len(peaks):
                    pk_seg = int(round(max(0.0, min(1.0, peaks[i])) * max_segs))
                    if pk_seg > lit and pk_seg > 0:
                        py = h - margin - pk_seg * seg_step + seg_gap
                        p.setBrush(QColor(min(255, r + 90), min(255, g + 90), min(255, b + 90), min(255, a + 35)))
                        p.drawRoundedRect(QRectF(x, py, bar_w, seg_h), 1.5, 1.5)

        else:
            # Classic Pro Bars with vertical gradient + floating Peak-Hold caps
            total_gap = gap * (actual_n - 1)
            bar_w = max(1.5, (draw_w - total_gap) / actual_n)
            cap_h = max(2.0, min(3.5, draw_h * 0.045))
            p.setPen(Qt.PenStyle.NoPen)

            for i, height_ratio in enumerate(bars):
                bar_h = draw_h * max_h_pct * max(0.0, min(1.0, height_ratio))
                x = margin + i * (bar_w + gap)
                y = h - margin - bar_h

                t = i / max(actual_n - 1, 1)
                r, g, b, a = _color_at(t)

                if bar_h > 0.5:
                    grad = QLinearGradient(x, y, x, y + bar_h)
                    grad.setColorAt(0.0, QColor(min(255, r + 45), min(255, g + 45), min(255, b + 45), a))
                    grad.setColorAt(1.0, QColor(max(0, r - 35), max(0, g - 35), max(0, b - 35), max(20, int(a * 0.55))))
                    p.setBrush(QBrush(grad))
                    bar_radius = min(bar_w / 2.0, 3.0)
                    p.drawRoundedRect(QRectF(x, y, bar_w, bar_h), bar_radius, bar_radius)

                if show_peaks and i < len(peaks) and peaks[i] > 0.02:
                    peak_y = h - margin - draw_h * max_h_pct * max(0.0, min(1.0, peaks[i])) - cap_h
                    peak_y = max(margin, min(h - margin - cap_h, peak_y))
                    p.setBrush(QColor(min(255, r + 95), min(255, g + 95), min(255, b + 95), min(255, a + 35)))
                    p.drawRoundedRect(QRectF(x, peak_y, bar_w, cap_h), min(bar_w / 2.0, 1.5), min(bar_w / 2.0, 1.5))

        p.restore()

        if show_name:
            disp_name = self.cfg.get("nickname") or self.cfg.get("display_name", "VIZ")
            text_c = self.cfg.get("text_color", [255, 255, 255, 200])
            p.setPen(QColor(*text_c))
            fs = self.cfg.get("font_size", 12)
            if self.is_preview:
                fs = max(5, int(fs * self.scale_x))
            font = QFont("Segoe UI", fs)
            font.setBold(self.cfg.get("font_bold", True))
            font.setStyleStrategy(QFont.StyleStrategy.PreferAntialias)
            font.setHintingPreference(QFont.HintingPreference.PreferFullHinting)
            p.setFont(font)
            toy = self.cfg.get("text_offset_y", 0)
            if self.is_preview:
                toy = int(toy * self.scale_y)
            p.drawText(QRectF(0, toy, w, h * 0.4), Qt.AlignmentFlag.AlignCenter, disp_name)

    # ── Preview Mouse Interaction ───────────────────────────────────────────

    def mousePressEvent(self, e: QMouseEvent):
        if not self.is_preview:
            e.ignore()
            return

        if e.button() == Qt.MouseButton.LeftButton:
            parent_canvas = self.parent()
            is_ctrl = bool(e.modifiers() & Qt.KeyboardModifier.ControlModifier)

            if is_ctrl:
                self.is_selected = not self.is_selected
                self.update()
            elif not self.is_selected:
                if parent_canvas:
                    for kw in parent_canvas._key_widgets:
                        kw.is_selected = False
                        kw.update()
                self.is_selected = True
                self.update()

            self._drag_start_pos = e.globalPosition().toPoint()
            self._is_dragging = False
            self._drag_snapshot_pushed = False

            if parent_canvas:
                for kw in parent_canvas._key_widgets:
                    if kw.is_selected:
                        kw._widget_start_pos = kw.pos()
                        kw.raise_()
                parent_canvas.notify_selection_changed()
            else:
                self._widget_start_pos = self.pos()
                self.raise_()
            e.accept()
        elif e.button() == Qt.MouseButton.RightButton:
            self._show_context_menu(e.globalPosition().toPoint())
            e.accept()
        else:
            e.ignore()

    def mouseMoveEvent(self, e: QMouseEvent):
        if not self.is_preview:
            e.ignore()
            return

        if e.buttons() == Qt.MouseButton.LeftButton and hasattr(self, "_drag_start_pos"):
            delta = e.globalPosition().toPoint() - self._drag_start_pos
            if not self._is_dragging and delta.manhattanLength() > 3:
                self._is_dragging = True
                parent = self.parent()
                if parent and hasattr(parent, "push_undo_snapshot") and not self._drag_snapshot_pushed:
                    parent.push_undo_snapshot()
                    self._drag_snapshot_pushed = True

            if not self._is_dragging:
                return

            parent = self.parent()
            if not parent:
                return

            selected_kws = [kw for kw in parent._key_widgets if kw.is_selected]
            if not selected_kws:
                return

            sx = max(0.01, self.scale_x)
            sy = max(0.01, self.scale_y)
            # Constrain within visible canvas area so expanding window lets keys use the new cells
            canvas_disp_w = parent.width() / sx
            canvas_disp_h = parent.height() / sy

            min_disp_dx = -min(kw._widget_start_pos.x() / sx for kw in selected_kws)
            max_disp_dx = canvas_disp_w - max(
                kw._widget_start_pos.x() / sx + kw.cfg.get("display_width", kw.cfg.get("width", 60))
                for kw in selected_kws
            )
            min_disp_dy = -min(kw._widget_start_pos.y() / sy for kw in selected_kws)
            max_disp_dy = canvas_disp_h - max(
                kw._widget_start_pos.y() / sy + kw.cfg.get("display_height", kw.cfg.get("height", 60))
                for kw in selected_kws
            )

            disp_dx = max(min_disp_dx, min(delta.x() / sx, max_disp_dx))
            disp_dy = max(min_disp_dy, min(delta.y() / sy, max_disp_dy))

            grid = self.grid_size
            if grid == 0:
                for kw in selected_kws:
                    disp_x = kw._widget_start_pos.x() / sx + disp_dx
                    disp_y = kw._widget_start_pos.y() / sy + disp_dy
                    kw.cfg["x"] = int(disp_x)
                    kw.cfg["y"] = int(disp_y)
                    kw.move(int(disp_x * sx), int(disp_y * sy))
            else:
                cell_w = max(4.0, sx * (60.0 / grid))
                cell_h = max(4.0, sy * (60.0 / grid))
                grid_unit = 60.0 / grid
                for kw in selected_kws:
                    disp_x = kw._widget_start_pos.x() / sx + disp_dx
                    disp_y = kw._widget_start_pos.y() / sy + disp_dy
                    snapped_x = round(disp_x / grid_unit)
                    snapped_y = round(disp_y / grid_unit)
                    kw.cfg["x"] = int(snapped_x)
                    kw.cfg["y"] = int(snapped_y)
                    kw.move(int(snapped_x * cell_w), int(snapped_y * cell_h))

            # Emit live update to DisplayWindow without hammering disk on every pixel
            events.config_changed.emit(ConfigManager.load())
            e.accept()

    def mouseReleaseEvent(self, e: QMouseEvent):
        if not self.is_preview:
            e.ignore()
            return

        if e.button() == Qt.MouseButton.LeftButton:
            parent_canvas = self.parent()
            if self._is_dragging:
                ConfigManager.save()
                events.config_changed.emit(ConfigManager.load())
            else:
                is_ctrl = bool(e.modifiers() & Qt.KeyboardModifier.ControlModifier)
                if not is_ctrl and parent_canvas:
                    for kw in parent_canvas._key_widgets:
                        if kw != self:
                            kw.is_selected = False
                            kw.update()
                    self.is_selected = True
                    self.update()
                    parent_canvas.notify_selection_changed()

            self._is_dragging = False
            self._drag_snapshot_pushed = False

            if parent_canvas and getattr(parent_canvas, "format_painter_style", None):
                if not (QApplication.keyboardModifiers() & Qt.KeyboardModifier.ControlModifier):
                    parent_canvas.apply_format_painter()
        e.accept()

    def mouseDoubleClickEvent(self, e: QMouseEvent):
        if not self.is_preview:
            e.ignore()
            return
        if e.button() == Qt.MouseButton.LeftButton:
            events.edit_key_requested.emit(self.key_id)
            e.accept()

    def _show_context_menu(self, pos):
        menu = QMenu(self)
        action_edit = menu.addAction(Trans.t("edit_key", "编辑此按键"))
        action_edit.triggered.connect(lambda: events.edit_key_requested.emit(self.key_id))

        action_painter = menu.addAction(Trans.t("format_painter", "格式刷"))
        action_painter.triggered.connect(self._trigger_format_painter)

        menu.exec(pos)

    def _trigger_format_painter(self):
        parent_canvas = self.parent()
        if not parent_canvas:
            return
        exclude_keys = {"id", "key_code", "display_name", "nickname", "x", "y", "counter", "key_type", "simulate_press"}
        parent_canvas.start_format_painter(
            {k: copy.deepcopy(v) for k, v in self.cfg.items() if k not in exclude_keys}
        )
