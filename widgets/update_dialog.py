"""
widgets/update_dialog.py
Frameless Monochrome OLED update notification and download dialog.
"""
from __future__ import annotations

import os
from pathlib import Path
import subprocess
import sys

from PyQt6.QtCore import Qt, QUrl
from PyQt6.QtGui import QDesktopServices
from PyQt6.QtWidgets import (
    QHBoxLayout,
    QLabel,
    QPlainTextEdit,
    QProgressBar,
    QPushButton,
)

from core.config_manager import ConfigManager
from core.i18n import Trans
from core.logger import get_logger
from core.paths import is_path_writable
from core.theme import set_style_props
from core.updater import (
    ReleaseInfo,
    UpdateDownloadWorker,
    is_frozen_app,
    launch_windows_self_update,
)
from core.version import __version__
from core.window_utils import clamp_to_screens
from widgets.frameless_dialog import FramelessDialog

logger = get_logger("update_dialog")


class UpdateDialog(FramelessDialog):
    def __init__(
        self,
        release: ReleaseInfo,
        parent=None,
        *,
        on_apply_exit=None,
    ):
        super().__init__(parent, margins=(20, 16, 20, 18), spacing=12, draggable=True)
        self._release = release
        self._on_apply_exit = on_apply_exit
        self._worker: UpdateDownloadWorker | None = None
        self._downloading = False

        self.setWindowTitle(Trans.t("update_available_title", "发现新版本"))
        self.resize(480, 420)
        if parent is not None:
            center = parent.geometry().center()
            sx, sy = clamp_to_screens(
                center.x() - self.width() // 2,
                center.y() - self.height() // 2,
                self.width(),
                self.height(),
            )
            self.move(sx, sy)

        layout = self.content_layout
        self.add_dialog_header(Trans.t("update_available_title", "发现新版本"))

        # Version summary
        ver_row = QHBoxLayout()
        ver_row.setSpacing(8)
        self.lbl_version = QLabel(
            Trans.t("update_version_transition", "当前版本 v{current}  →  最新版本 v{latest}").format(
                current=__version__,
                latest=release.version,
            )
        )
        set_style_props(self.lbl_version, role="value")
        ver_row.addWidget(self.lbl_version)
        ver_row.addStretch()
        layout.addLayout(ver_row)

        # Release notes
        self.lbl_notes = QLabel(Trans.t("update_release_notes", "更新内容"))
        set_style_props(self.lbl_notes, role="section")
        layout.addWidget(self.lbl_notes)

        self.txt_notes = QPlainTextEdit()
        self.txt_notes.setReadOnly(True)
        notes_text = release.body or Trans.t("update_no_notes", "暂无更新说明")
        self.txt_notes.setPlainText(notes_text)
        layout.addWidget(self.txt_notes, 1)

        # Progress & status (shown on demand)
        self.progress_bar = QProgressBar()
        self.progress_bar.setRange(0, 100)
        self.progress_bar.setValue(0)
        self.progress_bar.setTextVisible(False)
        self.progress_bar.hide()
        layout.addWidget(self.progress_bar)

        self.lbl_status = QLabel("")
        set_style_props(self.lbl_status, role="muted")
        self.lbl_status.setWordWrap(True)
        self.lbl_status.hide()
        layout.addWidget(self.lbl_status)

        # Action row
        btn_row = QHBoxLayout()
        btn_row.setSpacing(8)

        self.btn_skip = QPushButton(Trans.t("update_skip_version", "跳过此版本"))
        self.btn_skip.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_skip.clicked.connect(self._on_skip_version)
        btn_row.addWidget(self.btn_skip)

        self.btn_open_page = QPushButton(Trans.t("update_open_release_page", "前往发布页"))
        self.btn_open_page.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_open_page.clicked.connect(self._on_open_release_page)
        btn_row.addWidget(self.btn_open_page)

        btn_row.addStretch()

        self.btn_later = QPushButton(Trans.t("update_later", "稍后再说"))
        self.btn_later.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_later.clicked.connect(self._on_later_or_cancel)
        btn_row.addWidget(self.btn_later)

        update_label = (
            Trans.t("update_now", "立即更新")
            if is_frozen_app() or not release.download_url
            else Trans.t("update_download_pkg", "下载更新包")
        )
        self.btn_update = QPushButton(update_label)
        set_style_props(self.btn_update, variant="primary")
        self.btn_update.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_update.setMinimumWidth(96)
        self.btn_update.clicked.connect(self._on_start_update)
        btn_row.addWidget(self.btn_update)

        layout.addLayout(btn_row)

    def _set_busy(self, busy: bool) -> None:
        self._downloading = busy
        self.btn_update.setEnabled(not busy)
        self.btn_skip.setEnabled(not busy)
        self.btn_open_page.setEnabled(not busy)
        self.btn_later.setText(
            Trans.t("cancel", "取消") if busy else Trans.t("update_later", "稍后再说")
        )

    def _on_skip_version(self) -> None:
        cfg = ConfigManager.load()
        cfg["ignored_update_version"] = self._release.version
        ConfigManager.save(cfg, save_profile=False)
        self.reject()

    def _on_open_release_page(self) -> None:
        if self._release.html_url:
            QDesktopServices.openUrl(QUrl(self._release.html_url))

    def _on_later_or_cancel(self) -> None:
        if self._downloading and self._worker is not None:
            self._worker.request_cancel()
            self.lbl_status.setText(Trans.t("update_cancelling", "正在取消下载..."))
            self.lbl_status.show()
            return
        self.reject()

    def _on_start_update(self) -> None:
        if not self._release.download_url:
            self._on_open_release_page()
            return

        self._set_busy(True)
        self.progress_bar.setRange(0, 100)
        self.progress_bar.setValue(0)
        self.progress_bar.show()
        self.lbl_status.setText(Trans.t("update_downloading", "正在下载更新..."))
        self.lbl_status.show()

        self._worker = UpdateDownloadWorker(self._release, self)
        self._worker.progress.connect(self._on_progress)
        self._worker.status_changed.connect(self._on_status_changed)
        self._worker.finished_download.connect(self._on_download_finished)
        self._worker.start()

    def _on_progress(self, downloaded: int, total: int) -> None:
        if total > 0:
            pct = max(0, min(100, int(downloaded * 100 / total)))
            self.progress_bar.setRange(0, 100)
            self.progress_bar.setValue(pct)
            done_mb = downloaded / (1024 * 1024)
            total_mb = total / (1024 * 1024)
            self.lbl_status.setText(
                Trans.t("update_downloading_progress", "正在下载更新 {pct}% · {done:.1f} / {total:.1f} MB").format(
                    pct=pct,
                    done=done_mb,
                    total=total_mb,
                )
            )
        else:
            self.progress_bar.setRange(0, 0)

    def _on_status_changed(self, phase: str) -> None:
        if phase == "verifying":
            self.progress_bar.setRange(0, 0)
            self.lbl_status.setText(Trans.t("update_verifying", "正在校验文件完整性..."))
        elif phase == "extracting":
            self.progress_bar.setRange(0, 0)
            self.lbl_status.setText(Trans.t("update_extracting", "正在解压更新包..."))

    def _on_download_finished(self, artifact_path: str, staging_root: str, error: str) -> None:
        self._set_busy(False)
        if error:
            self.progress_bar.hide()
            if error == "cancelled":
                self.lbl_status.setText(Trans.t("update_cancelled", "已取消更新"))
            else:
                self.lbl_status.setText(
                    Trans.t("update_failed", "更新失败：{err}").format(err=error)
                )
            self.lbl_status.show()
            return

        path = Path(artifact_path)
        stage = Path(staging_root) if staging_root else None

        target_exe = Path(sys.executable).resolve()
        if is_frozen_app() and sys.platform == "win32" and is_path_writable(target_exe.parent):
            try:
                self.lbl_status.setText(Trans.t("update_restarting", "更新已就绪，正在重启应用..."))
                launch_windows_self_update(
                    staged_exe=path,
                    target_exe=target_exe,
                    pid=os.getpid(),
                    staging_root=stage,
                )
                self.accept()
                if callable(self._on_apply_exit):
                    self._on_apply_exit()
                return
            except Exception as exc:
                logger.error("Failed to launch self-updater: %s", exc)
                self.lbl_status.setText(
                    Trans.t("update_failed", "更新失败：{err}").format(err=str(exc))
                )
                self.lbl_status.show()
                return

        # Source / non-frozen mode: reveal downloaded archive in file manager
        self.progress_bar.setRange(0, 100)
        self.progress_bar.setValue(100)
        self.lbl_status.setText(
            Trans.t("update_downloaded_dev", "更新包已下载至：{path}").format(path=str(path))
        )
        self.lbl_status.show()
        self._reveal_file(path)

    def _reveal_file(self, file_path: Path) -> None:
        try:
            if sys.platform == "win32":
                subprocess.Popen(["explorer", "/select,", str(file_path)])
            else:
                QDesktopServices.openUrl(QUrl.fromLocalFile(str(file_path.parent)))
        except Exception as exc:
            logger.warning("Failed to reveal downloaded update file: %s", exc)

    def _stop_worker(self) -> None:
        if self._worker is not None and self._worker.isRunning():
            self._worker.request_cancel()
            self._worker.wait(3000)
        self._worker = None

    def done(self, result: int) -> None:
        self._stop_worker()
        super().done(result)

    def closeEvent(self, event) -> None:
        self._stop_worker()
        super().closeEvent(event)
