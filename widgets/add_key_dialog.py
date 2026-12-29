from PyQt6.QtWidgets import QGridLayout, QHBoxLayout, QLabel, QPushButton, QFrame
from PyQt6.QtCore import Qt, QEvent
from PyQt6.QtGui import QKeyEvent
from core.i18n import Trans
from core.theme import set_style_props
from widgets.frameless_dialog import FramelessDialog


class AddKeyDialog(FramelessDialog):
    def __init__(self, parent=None):
        super().__init__(parent, margins=(20, 16, 20, 20), spacing=14)
        self.selected_key_code = None
        self.selected_key_type = "normal"

        self.setModal(True)
        self.setFocusPolicy(Qt.FocusPolicy.StrongFocus)
        self.setFixedWidth(440)

        layout = self.content_layout
        self.add_dialog_header(show_title=False, show_close=True, close_focusable=False)

        # Prompt badge
        self.lbl_prompt = QLabel()
        set_style_props(self.lbl_prompt, role="prompt")
        self.lbl_prompt.setAlignment(Qt.AlignmentFlag.AlignCenter)
        layout.addWidget(self.lbl_prompt)

        self.lbl_esc = QLabel()
        set_style_props(self.lbl_esc, role="dim")
        self.lbl_esc.setAlignment(Qt.AlignmentFlag.AlignCenter)
        layout.addWidget(self.lbl_esc)

        line = QFrame()
        line.setFrameShape(QFrame.Shape.HLine)
        set_style_props(line, divider=True)
        layout.addWidget(line)

        self.lbl_special_prompt = QLabel()
        set_style_props(self.lbl_special_prompt, role="muted")
        self.lbl_special_prompt.setAlignment(Qt.AlignmentFlag.AlignCenter)
        layout.addWidget(self.lbl_special_prompt)

        grid = QGridLayout()
        grid.setSpacing(8)

        self.btn_kps = QPushButton()
        set_style_props(self.btn_kps, variant="tile")
        self.btn_kps.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.btn_kps.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_kps.clicked.connect(lambda: self._select_special("kps"))
        grid.addWidget(self.btn_kps, 0, 0)

        self.btn_total = QPushButton()
        set_style_props(self.btn_total, variant="tile")
        self.btn_total.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.btn_total.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_total.clicked.connect(lambda: self._select_special("total_clicks"))
        grid.addWidget(self.btn_total, 0, 1)

        self.btn_active = QPushButton()
        set_style_props(self.btn_active, variant="tile")
        self.btn_active.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.btn_active.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_active.clicked.connect(lambda: self._select_special("active_keys_count"))
        grid.addWidget(self.btn_active, 1, 0)

        self.btn_visualizer = QPushButton()
        set_style_props(self.btn_visualizer, variant="tile")
        self.btn_visualizer.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.btn_visualizer.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_visualizer.clicked.connect(lambda: self._select_special("kps_visualizer"))
        grid.addWidget(self.btn_visualizer, 1, 1)

        self.btn_max_kps = QPushButton()
        set_style_props(self.btn_max_kps, variant="tile")
        self.btn_max_kps.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.btn_max_kps.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_max_kps.clicked.connect(lambda: self._select_special("max_kps"))
        grid.addWidget(self.btn_max_kps, 2, 0)

        self.btn_bpm = QPushButton()
        set_style_props(self.btn_bpm, variant="tile")
        self.btn_bpm.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.btn_bpm.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_bpm.clicked.connect(lambda: self._select_special("bpm"))
        grid.addWidget(self.btn_bpm, 2, 1)

        layout.addLayout(grid)

        line_mouse = QFrame()
        line_mouse.setFrameShape(QFrame.Shape.HLine)
        set_style_props(line_mouse, divider=True)
        layout.addWidget(line_mouse)

        self.lbl_mouse_prompt = QLabel()
        set_style_props(self.lbl_mouse_prompt, role="muted")
        self.lbl_mouse_prompt.setAlignment(Qt.AlignmentFlag.AlignCenter)
        layout.addWidget(self.lbl_mouse_prompt)

        mouse_row = QHBoxLayout()
        mouse_row.setSpacing(6)
        self._mouse_buttons: list[tuple[str, QPushButton]] = []
        for code in ("mouse_left", "mouse_right", "mouse_middle", "mouse_x1", "mouse_x2"):
            btn = QPushButton()
            set_style_props(btn, variant="tile", size="sm")
            btn.setFocusPolicy(Qt.FocusPolicy.NoFocus)
            btn.setCursor(Qt.CursorShape.PointingHandCursor)
            btn.clicked.connect(lambda _checked=False, c=code: self._select_mouse(c))
            mouse_row.addWidget(btn)
            self._mouse_buttons.append((code, btn))
        layout.addLayout(mouse_row)

        self.retranslate_ui()
        self.adjustSize()

    def _select_special(self, key_type: str):
        self.selected_key_type = key_type
        self.selected_key_code = ""
        self.accept()

    def _select_mouse(self, mouse_code: str):
        self.selected_key_type = "normal"
        self.selected_key_code = mouse_code
        self.accept()

    def retranslate_ui(self):
        self.lbl_prompt.setText(Trans.t("add_key_prompt", "请按下您想要添加的按键"))
        self.lbl_esc.setText(Trans.t("add_key_esc_hint", "按 Esc 取消"))
        self.lbl_special_prompt.setText(Trans.t("add_key_special_prompt", "或选择添加特殊功能组件"))
        self.btn_kps.setText(Trans.t("add_key_kps", "每秒点击"))
        self.btn_total.setText(Trans.t("add_key_total", "总点击数"))
        self.btn_active.setText(Trans.t("add_key_active", "当前触发"))
        self.btn_visualizer.setText(Trans.t("add_key_visualizer", "频谱可视化"))
        self.btn_max_kps.setText(Trans.t("add_key_max_kps", "峰值 KPS"))
        self.btn_bpm.setText(Trans.t("add_key_bpm", "实时 BPM"))
        self.lbl_mouse_prompt.setText(Trans.t("add_key_mouse_prompt", "或选择添加鼠标按键"))
        fallbacks = {
            "mouse_left": "左键",
            "mouse_right": "右键",
            "mouse_middle": "中键",
            "mouse_x1": "侧键 1",
            "mouse_x2": "侧键 2",
        }
        for code, btn in self._mouse_buttons:
            btn.setText(Trans.t(code, fallbacks[code]))

    def showEvent(self, event):
        super().showEvent(event)
        self.activateWindow()
        self.raise_()
        self.setFocus()

    def changeEvent(self, event):
        if event.type() == QEvent.Type.ActivationChange and not self.isActiveWindow():
            self.reject()
        super().changeEvent(event)

    def keyPressEvent(self, event: QKeyEvent):
        key = event.key()
        if key == Qt.Key.Key_Escape:
            self.reject()
            return

        key_name = self._map_qt_key(key, event.modifiers())
        if key_name:
            self.selected_key_code = key_name
            self.selected_key_type = "normal"
            self.accept()
        else:
            event.ignore()

    def _map_qt_key(self, key, modifiers):
        is_keypad = bool(modifiers & Qt.KeyboardModifier.KeypadModifier)
        if is_keypad and Qt.Key.Key_0 <= key <= Qt.Key.Key_9:
            return f"num_{key - Qt.Key.Key_0}"

        mapping = {
            Qt.Key.Key_Space: "space",
            Qt.Key.Key_Return: "enter",
            Qt.Key.Key_Enter: "enter",
            Qt.Key.Key_Shift: "shift",
            Qt.Key.Key_Control: "ctrl",
            Qt.Key.Key_Alt: "alt",
            Qt.Key.Key_Backspace: "backspace",
            Qt.Key.Key_Tab: "tab",
            Qt.Key.Key_Up: "up",
            Qt.Key.Key_Down: "down",
            Qt.Key.Key_Left: "left",
            Qt.Key.Key_Right: "right",
            Qt.Key.Key_CapsLock: "caps_lock",
            Qt.Key.Key_PageUp: "page_up",
            Qt.Key.Key_PageDown: "page_down",
            Qt.Key.Key_Insert: "insert",
            Qt.Key.Key_Delete: "delete",
            Qt.Key.Key_Home: "home",
            Qt.Key.Key_End: "end",
        }
        if key in mapping:
            return mapping[key]

        if Qt.Key.Key_F1 <= key <= Qt.Key.Key_F12:
            return f"f{key - Qt.Key.Key_F1 + 1}"

        symbol_mapping = {
            Qt.Key.Key_BracketLeft: "[",
            Qt.Key.Key_BracketRight: "]",
            Qt.Key.Key_Backslash: "\\",
            Qt.Key.Key_Semicolon: ";",
            Qt.Key.Key_Equal: "=",
            Qt.Key.Key_Comma: ",",
            Qt.Key.Key_Minus: "-",
            Qt.Key.Key_Period: ".",
            Qt.Key.Key_Slash: "/",
            Qt.Key.Key_QuoteLeft: "`",
            Qt.Key.Key_Apostrophe: "'",
        }
        if key in symbol_mapping:
            return symbol_mapping[key]

        if Qt.Key.Key_A <= key <= Qt.Key.Key_Z:
            return chr(key).lower()
        if Qt.Key.Key_0 <= key <= Qt.Key.Key_9:
            return chr(key)

        return None
