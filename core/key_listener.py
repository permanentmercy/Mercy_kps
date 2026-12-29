import threading
from pynput import keyboard, mouse
from core.events import events
from core.logger import get_logger

_logger = get_logger("key_listener")

# Modifier aliases so binding generic "ctrl"/"shift"/"alt" matches left/right physical keys
_MODIFIER_ALIASES = {
    "ctrl": {"ctrl", "ctrl_l", "ctrl_r"},
    "shift": {"shift", "shift_l", "shift_r"},
    "alt": {"alt", "alt_l", "alt_r", "alt_gr"},
}

MOUSE_DISPLAY_NAMES = {
    "mouse_left": "LMB",
    "mouse_right": "RMB",
    "mouse_middle": "MMB",
    "mouse_x1": "MB4",
    "mouse_x2": "MB5",
}


def mouse_button_to_code(button) -> str | None:
    """Normalize a pynput mouse.Button (or button name) to a MercyKPS key_code."""
    name = getattr(button, "name", str(button)).lower()
    mapping = {
        "left": "mouse_left",
        "right": "mouse_right",
        "middle": "mouse_middle",
        "x1": "mouse_x1",
        "x2": "mouse_x2",
    }
    return mapping.get(name)


def key_code_matches(configured_code: str, pressed_code: str) -> bool:
    """Check whether an incoming key_code matches a key's configured key_code."""
    cfg = (configured_code or "").lower()
    prs = (pressed_code or "").lower()
    if not cfg or not prs:
        return False
    if cfg == prs:
        return True
    aliases = _MODIFIER_ALIASES.get(cfg)
    if aliases and prs in aliases:
        return True
    return False


class KeyListener:
    def __init__(self):
        self.listener = None
        self.mouse_listener = None
        self.is_running = False
        self._lock = threading.Lock()
        self.pressed_keys: set[str] = set()

    def start(self):
        if self.is_running:
            return
        with self._lock:
            self.pressed_keys.clear()
        self.listener = keyboard.Listener(
            on_press=self.on_press,
            on_release=self.on_release,
        )
        self.listener.start()
        try:
            self.mouse_listener = mouse.Listener(on_click=self._on_mouse_click)
            self.mouse_listener.start()
        except Exception as exc:
            _logger.warning("Failed to start mouse listener: %s", exc)
            self.mouse_listener = None
        self.is_running = True

    def stop(self):
        if not self.is_running:
            return
        self.reset_pressed_keys()
        if self.listener:
            self.listener.stop()
            self.listener = None
        if self.mouse_listener:
            self.mouse_listener.stop()
            self.mouse_listener = None
        self.is_running = False

    def _on_mouse_click(self, _x, _y, button, pressed: bool):
        key_str = mouse_button_to_code(button)
        if not key_str:
            return
        if pressed:
            with self._lock:
                if key_str in self.pressed_keys:
                    return
                self.pressed_keys.add(key_str)
            events.key_pressed.emit(key_str)
        else:
            with self._lock:
                self.pressed_keys.discard(key_str)
            events.key_released.emit(key_str)

    def reset_pressed_keys(self) -> int:
        """Clear any stuck pressed keys (e.g. after UAC/lockscreen) and emit release."""
        with self._lock:
            stuck = list(self.pressed_keys)
            self.pressed_keys.clear()
        for key_str in stuck:
            events.key_released.emit(key_str)
        return len(stuck)

    def on_press(self, key):
        key_str = self._get_key_str(key)
        if key_str:
            with self._lock:
                if key_str in self.pressed_keys:
                    return
                self.pressed_keys.add(key_str)
            events.key_pressed.emit(key_str)

    def on_release(self, key):
        key_str = self._get_key_str(key)
        if key_str:
            with self._lock:
                self.pressed_keys.discard(key_str)
            events.key_released.emit(key_str)

    def _get_key_str(self, key):
        try:
            # 1. Special keys (ctrl_l, shift, space, enter, f1..f12, etc.)
            if not hasattr(key, "char") and hasattr(key, "name"):
                return str(key.name).lower()

            # 2. Virtual key code mapping (physical key independent of Shift/IME)
            if hasattr(key, "vk") and key.vk is not None:
                vk = key.vk
                if 65 <= vk <= 90:
                    return chr(vk).lower()
                if 48 <= vk <= 57:
                    return chr(vk)
                if 96 <= vk <= 105:
                    return f"num_{vk - 96}"
                vk_map = {
                    186: ";", 187: "=", 188: ",", 189: "-", 190: ".", 191: "/",
                    192: "`", 219: "[", 220: "\\", 221: "]", 222: "'",
                }
                if vk in vk_map:
                    return vk_map[vk]

            # 3. Fallback via char
            if hasattr(key, "char") and key.char is not None:
                if len(key.char) == 1:
                    val = ord(key.char)
                    if 1 <= val <= 26:
                        return chr(val + 96)
                    elif val == 27:
                        return "["
                    elif val == 28:
                        return "\\"
                    elif val == 29:
                        return "]"
                return str(key.char).lower()

            return str(key).replace("'", "").lower()
        except Exception as exc:
            _logger.debug("Failed to map key event '%r': %s", key, exc)
            return None
