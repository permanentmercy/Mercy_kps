from PyQt6.QtWidgets import QWidget, QHBoxLayout, QLabel, QPushButton
from PyQt6.QtCore import Qt, QPoint, pyqtSignal
from PyQt6.QtGui import QMouseEvent
from core.i18n import Trans
from core.theme import set_style_props


class TitleBar(QWidget):
    settings_clicked = pyqtSignal()
    profile_clicked = pyqtSignal()
    toggle_overlay_clicked = pyqtSignal()

    def __init__(self, title="MercyKPS", parent=None):
        super().__init__(parent)
        self.setFixedHeight(44)
        self.setAttribute(Qt.WidgetAttribute.WA_StyledBackground, True)

        layout = QHBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(6)

        self.btn_settings = QPushButton("")
        self.btn_settings.setObjectName("btn_settings")
        self.btn_settings.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_settings.clicked.connect(self.settings_clicked.emit)
        layout.addWidget(self.btn_settings)

        self.lbl_title = QLabel(title)
        set_style_props(self.lbl_title, role="brand")
        layout.addWidget(self.lbl_title)

        self.btn_profile = QPushButton("")
        self.btn_profile.setObjectName("btn_profile_pill")
        set_style_props(self.btn_profile, variant="pill")
        self.btn_profile.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_profile.clicked.connect(self.profile_clicked.emit)
        layout.addWidget(self.btn_profile)

        layout.addStretch()

        self.btn_overlay = QPushButton("")
        self.btn_overlay.setObjectName("btn_overlay_toggle")
        set_style_props(self.btn_overlay, variant="pill")
        self.btn_overlay.setCheckable(True)
        self.btn_overlay.setChecked(True)
        self.btn_overlay.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_overlay.clicked.connect(self.toggle_overlay_clicked.emit)
        layout.addWidget(self.btn_overlay)

        layout.addSpacing(6)

        self.btn_min = QPushButton("")
        self.btn_min.setObjectName("btn_min")
        set_style_props(self.btn_min, winBtn=True)
        self.btn_min.clicked.connect(self._minimize)
        layout.addWidget(self.btn_min)

        self.btn_max = QPushButton("")
        self.btn_max.setObjectName("btn_max")
        set_style_props(self.btn_max, winBtn=True, state="normal")
        self.btn_max.clicked.connect(self._toggle_maximize)
        layout.addWidget(self.btn_max)

        self.btn_close = QPushButton("")
        self.btn_close.setObjectName("btn_close")
        set_style_props(self.btn_close, winBtn=True)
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
