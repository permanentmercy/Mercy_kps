from PyQt6.QtWidgets import (
    QDialog, QVBoxLayout, QHBoxLayout, QGridLayout, QLabel, QPushButton, QFrame, QWidget
)
from PyQt6.QtCore import Qt, QEvent
from PyQt6.QtGui import QKeyEvent
from core.i18n import Trans


class AddKeyDialog(QDialog):
    def __init__(self, parent=None):
        super().__init__(parent)
        self.selected_key_code = None
        self.selected_key_type = "normal"

        self.setWindowFlags(Qt.WindowType.FramelessWindowHint | Qt.WindowType.Dialog)
        self.setAttribute(Qt.WidgetAttribute.WA_TranslucentBackground)
        self.setModal(True)
        self.setFocusPolicy(Qt.FocusPolicy.StrongFocus)
        self.setFixedWidth(440)

        self.setStyleSheet("""
            QDialog { background-color: transparent; }
            #AddKeyBg {
                background-color: #111114;
                border: 1px solid #27272A;
                border-radius: 14px;
            }
            QLabel#lbl_prompt {
                color: #FAFAFA;
                font-size: 15px;
                font-weight: 600;
            }
            QLabel#lbl_esc_hint {
                color: #71717A;
                font-size: 11px;
            }
            QLabel#lbl_special {
                color: #A1A1AA;
                font-size: 12px;
            }
            QPushButton.specialBtn {
                background-color: #18181B;
                border: 1px solid #27272A;
                border-radius: 8px;
                color: #E4E4E7;
                padding: 10px 12px;
                font-size: 12px;
                font-weight: 500;
            }
            QPushButton.specialBtn:hover {
                background-color: #222226;
                border-color: #FAFAFA;
                color: #FFFFFF;
            }
            QPushButton.specialBtn:pressed {
                background-color: #09090B;
            }
            QPushButton#btn_dlg_close {
                background-color: transparent;
                border: none;
                border-radius: 6px;
                color: #71717A;
                font-size: 16px;
                font-weight: 600;
                padding: 0;
            }
            QPushButton#btn_dlg_close:hover {
                background-color: #27272A;
                color: #FAFAFA;
            }
        """)

        outer = QVBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)

        bg = QWidget(self)
        bg.setObjectName("AddKeyBg")
        outer.addWidget(bg)

        layout = QVBoxLayout(bg)
        layout.setContentsMargins(20, 16, 20, 20)
        layout.setSpacing(14)

        # Top row with close button
        top_row = QHBoxLayout()
        top_row.setContentsMargins(0, 0, 0, 0)
        top_row.addStretch()
        btn_close = QPushButton("×")
        btn_close.setObjectName("btn_dlg_close")
        btn_close.setFixedSize(26, 26)
        btn_close.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        btn_close.setCursor(Qt.CursorShape.PointingHandCursor)
        btn_close.clicked.connect(self.reject)
        top_row.addWidget(btn_close)
        layout.addLayout(top_row)

        # Prompt badge
        self.lbl_prompt = QLabel()
        self.lbl_prompt.setObjectName("lbl_prompt")
        self.lbl_prompt.setAlignment(Qt.AlignmentFlag.AlignCenter)
        layout.addWidget(self.lbl_prompt)

        self.lbl_esc = QLabel()
        self.lbl_esc.setObjectName("lbl_esc_hint")
        self.lbl_esc.setAlignment(Qt.AlignmentFlag.AlignCenter)
        layout.addWidget(self.lbl_esc)

        line = QFrame()
        line.setFrameShape(QFrame.Shape.HLine)
        line.setStyleSheet("background-color: #222226; max-height: 1px; border: none;")
        layout.addWidget(line)

        self.lbl_special_prompt = QLabel()
        self.lbl_special_prompt.setObjectName("lbl_special")
        self.lbl_special_prompt.setAlignment(Qt.AlignmentFlag.AlignCenter)
        layout.addWidget(self.lbl_special_prompt)

        grid = QGridLayout()
        grid.setSpacing(8)

        self.btn_kps = QPushButton()
        self.btn_kps.setProperty("class", "specialBtn")
        self.btn_kps.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.btn_kps.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_kps.clicked.connect(lambda: self._select_special("kps"))
        grid.addWidget(self.btn_kps, 0, 0)

        self.btn_total = QPushButton()
        self.btn_total.setProperty("class", "specialBtn")
        self.btn_total.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.btn_total.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_total.clicked.connect(lambda: self._select_special("total_clicks"))
        grid.addWidget(self.btn_total, 0, 1)

        self.btn_active = QPushButton()
        self.btn_active.setProperty("class", "specialBtn")
        self.btn_active.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.btn_active.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_active.clicked.connect(lambda: self._select_special("active_keys_count"))
        grid.addWidget(self.btn_active, 1, 0)

        self.btn_visualizer = QPushButton()
        self.btn_visualizer.setProperty("class", "specialBtn")
        self.btn_visualizer.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.btn_visualizer.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_visualizer.clicked.connect(lambda: self._select_special("kps_visualizer"))
        grid.addWidget(self.btn_visualizer, 1, 1)

        layout.addLayout(grid)
        self.retranslate_ui()
        self.adjustSize()

    def _select_special(self, key_type: str):
        self.selected_key_type = key_type
        self.selected_key_code = ""
        self.accept()

    def retranslate_ui(self):
        self.lbl_prompt.setText(Trans.t("add_key_prompt", "请按下您想要添加的按键"))
        self.lbl_esc.setText(Trans.t("add_key_esc_hint", "按 Esc 取消"))
        self.lbl_special_prompt.setText(Trans.t("add_key_special_prompt", "或选择添加特殊功能组件"))
        self.btn_kps.setText(Trans.t("add_key_kps", "每秒点击 (KPS)"))
        self.btn_total.setText(Trans.t("add_key_total", "总点击数 (Total)"))
        self.btn_active.setText(Trans.t("add_key_active", "当前触发 (Active)"))
        self.btn_visualizer.setText(Trans.t("add_key_visualizer", "频谱可视化 (Visualizer)"))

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
