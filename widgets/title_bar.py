from PyQt6.QtWidgets import QWidget, QHBoxLayout, QLabel, QPushButton
from PyQt6.QtCore import Qt, QPoint, pyqtSignal
from PyQt6.QtGui import QMouseEvent
from core.i18n import Trans


class TitleBar(QWidget):
    settings_clicked = pyqtSignal()
    profile_clicked = pyqtSignal()
    toggle_overlay_clicked = pyqtSignal()

    def __init__(self, title="MercyKPS", parent=None):
        super().__init__(parent)
        self.setFixedHeight(44)
        self.setStyleSheet("""
            TitleBar {
                background-color: #09090B;
                border-bottom: 1px solid #1E1E22;
                border-top-left-radius: 12px;
                border-top-right-radius: 12px;
            }
            QLabel#lbl_brand {
                color: #FAFAFA;
                font-size: 13px;
                font-weight: 700;
                letter-spacing: 0.5px;
                padding-left: 4px;
                border: none;
            }
            QPushButton#btn_profile_pill {
                background-color: #141417;
                border: 1px solid #27272A;
                border-radius: 12px;
                color: #D4D4D8;
                font-size: 12px;
                font-weight: 500;
                padding: 3px 12px;
                min-height: 24px;
                max-height: 24px;
            }
            QPushButton#btn_profile_pill:hover {
                background-color: #1F1F23;
                border-color: #52525B;
                color: #FFFFFF;
            }
            QPushButton#btn_overlay_toggle {
                background-color: #141417;
                border: 1px solid #27272A;
                border-radius: 12px;
                color: #A1A1AA;
                font-size: 11px;
                font-weight: 600;
                padding: 3px 11px;
                min-height: 24px;
                max-height: 24px;
            }
            QPushButton#btn_overlay_toggle:hover {
                border-color: #52525B;
                color: #FAFAFA;
            }
            QPushButton#btn_overlay_toggle:checked {
                background-color: #FAFAFA;
                border-color: #FAFAFA;
                color: #09090B;
            }
            QPushButton[winBtn="true"] {
                background-color: transparent;
                border: none;
                border-radius: 0px;
                min-width: 46px;
                max-width: 46px;
                min-height: 44px;
                max-height: 44px;
                padding: 0;
            }
            QPushButton[winBtn="true"]:hover {
                background-color: #1F1F23;
            }
            QPushButton#btn_min {
                background-image: url('assets/images/min.svg');
                background-position: center;
                background-repeat: no-repeat;
            }
            QPushButton#btn_max[state="normal"] {
                background-image: url('assets/images/max.svg');
                background-position: center;
                background-repeat: no-repeat;
            }
            QPushButton#btn_max[state="maximized"] {
                background-image: url('assets/images/restore.svg');
                background-position: center;
                background-repeat: no-repeat;
            }
            QPushButton#btn_close {
                background-image: url('assets/images/close.svg');
                background-position: center;
                background-repeat: no-repeat;
                border-top-right-radius: 12px;
            }
            QPushButton#btn_close:hover {
                background-color: #DC2626;
            }
            QPushButton#btn_close:pressed {
                background-color: #B91C1C;
            }
        """)

        layout = QHBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(6)

        # Settings button (Gear icon)
        self.btn_settings = QPushButton("")
        self.btn_settings.setObjectName("btn_settings")
        self.btn_settings.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_settings.setStyleSheet("""
            QPushButton#btn_settings {
                background-image: url('assets/images/settings_normal.svg');
                background-position: center;
                background-repeat: no-repeat;
                background-color: transparent;
                border: none;
                border-top-left-radius: 12px;
                min-width: 48px;
                max-width: 48px;
                min-height: 44px;
                max-height: 44px;
                padding: 0;
            }
            QPushButton#btn_settings:hover {
                background-image: url('assets/images/settings_hover.svg');
                background-color: #1F1F23;
            }
            QPushButton#btn_settings:pressed {
                background-image: url('assets/images/settings_pressed.svg');
                background-color: #141417;
            }
        """)
        self.btn_settings.clicked.connect(self.settings_clicked.emit)
        layout.addWidget(self.btn_settings)

        # Brand title
        self.lbl_title = QLabel(title)
        self.lbl_title.setObjectName("lbl_brand")
        layout.addWidget(self.lbl_title)

        # Current profile pill button
        self.btn_profile = QPushButton("")
        self.btn_profile.setObjectName("btn_profile_pill")
        self.btn_profile.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_profile.clicked.connect(self.profile_clicked.emit)
        layout.addWidget(self.btn_profile)

        layout.addStretch()

        # Overlay visibility toggle pill
        self.btn_overlay = QPushButton("")
        self.btn_overlay.setObjectName("btn_overlay_toggle")
        self.btn_overlay.setCheckable(True)
        self.btn_overlay.setChecked(True)
        self.btn_overlay.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_overlay.clicked.connect(self.toggle_overlay_clicked.emit)
        layout.addWidget(self.btn_overlay)

        layout.addSpacing(6)

        # Window control buttons
        self.btn_min = QPushButton("")
        self.btn_min.setObjectName("btn_min")
        self.btn_min.setProperty("winBtn", True)
        self.btn_min.clicked.connect(self._minimize)
        layout.addWidget(self.btn_min)

        self.btn_max = QPushButton("")
        self.btn_max.setObjectName("btn_max")
        self.btn_max.setProperty("winBtn", True)
        self.btn_max.setProperty("state", "normal")
        self.btn_max.clicked.connect(self._toggle_maximize)
        layout.addWidget(self.btn_max)

        self.btn_close = QPushButton("")
        self.btn_close.setObjectName("btn_close")
        self.btn_close.setProperty("winBtn", True)
        self.btn_close.clicked.connect(self._close)
        layout.addWidget(self.btn_close)

        self._drag_pos = None

    def set_profile_name(self, name: str):
        self.btn_profile.setText(f"● {name}")
        self.btn_profile.setToolTip(Trans.t("current_profile_tooltip", "当前使用的配置文件"))

    def set_overlay_visible(self, visible: bool):
        self.btn_overlay.blockSignals(True)
        self.btn_overlay.setChecked(visible)
        self.btn_overlay.setText(
            Trans.t("overlay_visible", "浮窗已显示") if visible else Trans.t("overlay_hidden", "浮窗已隐藏")
        )
        self.btn_overlay.blockSignals(False)

    def retranslate_ui(self, profile_name: str, overlay_visible: bool):
        self.lbl_title.setText("MercyKPS")
        self.btn_settings.setToolTip(Trans.t("settings", "设置"))
        self.set_profile_name(profile_name)
        self.set_overlay_visible(overlay_visible)

    def _minimize(self):
        if self.window():
            self.window().showMinimized()

    def _toggle_maximize(self):
        if self.window():
            if self.window().isMaximized():
                self.window().showNormal()
                self.btn_max.setProperty("state", "normal")
            else:
                self.window().showMaximized()
                self.btn_max.setProperty("state", "maximized")
            self.btn_max.style().unpolish(self.btn_max)
            self.btn_max.style().polish(self.btn_max)

    def _close(self):
        if self.window():
            self.window().close()

    def mousePressEvent(self, e: QMouseEvent):
        if e.button() == Qt.MouseButton.LeftButton:
            self._drag_pos = e.globalPosition().toPoint() - self.window().frameGeometry().topLeft()

    def mouseMoveEvent(self, e: QMouseEvent):
        if e.buttons() == Qt.MouseButton.LeftButton and self._drag_pos is not None:
            if self.window().isMaximized():
                self.window().showNormal()
                self.btn_max.setProperty("state", "normal")
                self.btn_max.style().unpolish(self.btn_max)
                self.btn_max.style().polish(self.btn_max)
                new_x = int(e.globalPosition().toPoint().x() - self.window().width() / 2)
                self.window().move(new_x, e.globalPosition().toPoint().y() - self._drag_pos.y())
                self._drag_pos = QPoint(self.window().width() // 2, self._drag_pos.y())
            else:
                self.window().move(e.globalPosition().toPoint() - self._drag_pos)

    def mouseDoubleClickEvent(self, e: QMouseEvent):
        if e.button() == Qt.MouseButton.LeftButton:
            self._toggle_maximize()
