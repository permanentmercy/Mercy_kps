import copy
import time
from PyQt6.QtWidgets import QWidget, QMenu, QApplication
from PyQt6.QtGui import QPainter, QMouseEvent
from PyQt6.QtCore import Qt, QPropertyAnimation, QEasingCurve, pyqtProperty, QTimer
from core.events import events
from core.config_manager import ConfigManager
from core.key_listener import key_code_matches
from core.spectrum_engine import SpectrumEngine
from core.i18n import Trans
from core.logger import get_logger
from widgets.key_renderers import paint_key_frame, paint_key_text, paint_visualizer

_logger = get_logger("key_widget")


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
        self._peak_kps = 0
        self._viz_bars: list[float] = []
        self._viz_peaks: list[float] = []
        self._spectrum_engine: SpectrumEngine | None = None
        self._connected_mode = None
        self._audio_error_logged = False
        self._audio_capture = None
        self._viz_device_name = None
        self._pcm_buf = None
        self._viz_drawn_idle = False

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

                if key_type in ("kps", "max_kps", "bpm"):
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
                        self._audio_capture = AudioCapture.instance()
                        self._viz_device_name = self.cfg.get("viz_device_name")
                        self._audio_capture.start(self._viz_device_name)

    def cleanup(self):
        if self._kps_timer:
            self._kps_timer.stop()
        if self._viz_timer:
            self._viz_timer.stop()
        if self._connected_mode == "normal":
            try:
                events.key_pressed.disconnect(self._on_global_key_press)
                events.key_released.disconnect(self._on_global_key_release)
            except (TypeError, RuntimeError):
                pass
        elif self._connected_mode == "special":
            try:
                events.key_pressed.disconnect(self._on_special_key_press_update)
                events.key_released.disconnect(self._on_special_key_release_update)
            except (TypeError, RuntimeError):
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
        if key_type in ("kps", "max_kps", "bpm", "kps_visualizer"):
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
                if self._audio_capture is None:
                    from core.audio_capture import AudioCapture
                    self._audio_capture = AudioCapture.instance()
                dev_name = self.cfg.get("viz_device_name")
                if self._viz_device_name != dev_name:
                    self._viz_device_name = dev_name
                    self._audio_capture.start(dev_name)
                if self._pcm_buf is None:
                    try:
                        import numpy as np
                        self._pcm_buf = np.zeros(self._audio_capture.FFT_SIZE, dtype=np.float32)
                    except ImportError:
                        self._pcm_buf = False
                out_buf = self._pcm_buf if self._pcm_buf is not False else None
                pcm, sr = self._audio_capture.get_pcm_frame(out=out_buf)
                self._audio_error_logged = False
            except Exception as exc:
                if not self._audio_error_logged:
                    _logger.warning("Audio visualizer frame read failed: %s", exc)
                    self._audio_error_logged = True
            self._viz_bars, self._viz_peaks = self._spectrum_engine.process_pcm(
                pcm, sr, n_bars, smoothing=smoothing, monstercat=monstercat
            )
        else:
            now = time.time()
            self._click_timestamps = [t for t in self._click_timestamps if now - t <= 2.0]
            self._viz_bars, self._viz_peaks = self._spectrum_engine.process_kps_impulses(
                self._click_timestamps, now, n_bars, smoothing=smoothing, monstercat=monstercat
            )

        is_idle = (
            all(v <= 1e-4 for v in self._viz_bars)
            and all(v <= 1e-4 for v in self._viz_peaks)
        )
        if is_idle and self._viz_drawn_idle:
            return
        self._viz_drawn_idle = is_idle
        self.update()

    def _check_value_update(self):
        key_type = self.cfg.get("key_type", "normal")
        if key_type == "normal":
            return

        if key_type == "kps":
            now = time.time()
            self._click_timestamps = [t for t in self._click_timestamps if now - t <= 1.0]
            val = len(self._click_timestamps)
        elif key_type == "max_kps":
            now = time.time()
            self._click_timestamps = [t for t in self._click_timestamps if now - t <= 1.0]
            cur = len(self._click_timestamps)
            if cur > self._peak_kps:
                self._peak_kps = cur
            val = self._peak_kps
        elif key_type == "bpm":
            now = time.time()
            self._click_timestamps = [t for t in self._click_timestamps if now - t <= 1.0]
            val = int(round(len(self._click_timestamps) * 15))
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

        border_w, _radius = paint_key_frame(
            p,
            self.cfg,
            w,
            h,
            is_preview=self.is_preview,
            is_pressed=self.is_pressed,
            is_selected=self.is_selected,
            scale_x=self.scale_x,
        )

        key_type = self.cfg.get("key_type", "normal")
        if key_type == "kps_visualizer":
            paint_visualizer(
                p,
                self.cfg,
                w,
                h,
                border_w,
                self._viz_bars,
                self._viz_peaks,
                is_preview=self.is_preview,
                scale_x=self.scale_x,
                scale_y=self.scale_y,
            )
            return

        disp_name, val = self._resolve_label_and_value(key_type)
        global_cfg = ConfigManager.load().get("display_window", {})
        paint_key_text(
            p,
            self.cfg,
            w,
            h,
            disp_name,
            val,
            is_preview=self.is_preview,
            scale_x=self.scale_x,
            scale_y=self.scale_y,
            default_toy=global_cfg.get("text_offset_y", 0),
            default_coy=global_cfg.get("counter_offset_y", 20),
        )

    def _resolve_label_and_value(self, key_type: str) -> tuple[str, str]:
        if key_type == "normal":
            return (
                self.cfg.get("nickname") or self.cfg.get("display_name", ""),
                str(self.cfg.get("counter", 0)),
            )
        if key_type == "kps":
            now = time.time()
            self._click_timestamps = [t for t in self._click_timestamps if now - t <= 1.0]
            return (
                self.cfg.get("nickname") or self.cfg.get("display_name", "KPS"),
                str(len(self._click_timestamps)),
            )
        if key_type == "max_kps":
            now = time.time()
            self._click_timestamps = [t for t in self._click_timestamps if now - t <= 1.0]
            cur = len(self._click_timestamps)
            if cur > self._peak_kps:
                self._peak_kps = cur
            return (
                self.cfg.get("nickname") or self.cfg.get("display_name", "MAX"),
                str(self._peak_kps),
            )
        if key_type == "bpm":
            now = time.time()
            self._click_timestamps = [t for t in self._click_timestamps if now - t <= 1.0]
            return (
                self.cfg.get("nickname") or self.cfg.get("display_name", "BPM"),
                str(int(round(len(self._click_timestamps) * 15))),
            )
        if key_type == "total_clicks":
            total = sum(
                k.get("counter", 0)
                for k in ConfigManager.load().get("keys", [])
                if k.get("key_type", "normal") == "normal"
            )
            return (
                self.cfg.get("nickname") or self.cfg.get("display_name", "TOTAL"),
                str(total),
            )
        if key_type == "active_keys_count":
            parent_win = self.parent()
            if parent_win and hasattr(parent_win, "_key_widgets"):
                active = sum(
                    1
                    for kw in parent_win._key_widgets
                    if kw.cfg.get("key_type", "normal") == "normal" and getattr(kw, "is_pressed", False)
                )
            else:
                active = 0
            return (
                self.cfg.get("nickname") or self.cfg.get("display_name", "ACTIVE"),
                str(active),
            )
        return (self.cfg.get("nickname") or self.cfg.get("display_name", ""), "")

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
