"""
core/single_instance.py
Local-socket single-instance guard that prevents duplicate MercyKPS processes
and forwards activation requests to the already-running instance.
"""
from __future__ import annotations

from PyQt6.QtCore import QObject, pyqtSignal
from PyQt6.QtNetwork import QLocalServer, QLocalSocket

from core.logger import get_logger

logger = get_logger("single_instance")

DEFAULT_SERVER_NAME = "MercyKPS_SingleInstance_v1"
_ACTIVATE_PAYLOAD = b"SHOW"


class SingleInstanceGuard(QObject):
    """Ensure only one MercyKPS instance runs per user session."""

    activation_requested = pyqtSignal()

    def __init__(self, server_name: str = DEFAULT_SERVER_NAME, parent=None):
        super().__init__(parent)
        self._server_name = server_name
        self._server: QLocalServer | None = None

    def try_acquire(self, connect_timeout_ms: int = 300) -> bool:
        """Acquire primary lock. Returns False if another instance is already active."""
        probe = QLocalSocket(self)
        probe.connectToServer(self._server_name)
        if probe.waitForConnected(connect_timeout_ms):
            try:
                probe.write(_ACTIVATE_PAYLOAD)
                probe.flush()
                probe.waitForBytesWritten(connect_timeout_ms)
            finally:
                probe.disconnectFromServer()
                probe.close()
            logger.info("Detected existing MercyKPS instance; activation signal sent")
            return False
        probe.abort()

        # Clear stale socket left over from an abnormal termination
        QLocalServer.removeServer(self._server_name)
        server = QLocalServer(self)
        server.newConnection.connect(self._on_new_connection)
        if not server.listen(self._server_name):
            logger.warning(
                "Failed to bind single-instance server '%s': %s",
                self._server_name,
                server.errorString(),
            )
            server.deleteLater()
            return True

        self._server = server
        return True

    def _on_new_connection(self) -> None:
        if self._server is None:
            return
        while self._server.hasPendingConnections():
            conn = self._server.nextPendingConnection()
            if conn is None:
                continue
            conn.waitForReadyRead(200)
            payload = bytes(conn.readAll()).strip()
            conn.close()
            conn.deleteLater()
            if not payload or payload == _ACTIVATE_PAYLOAD:
                self.activation_requested.emit()

    def close(self) -> None:
        if self._server is not None:
            try:
                self._server.close()
            except Exception as exc:
                logger.warning("Error closing single-instance server: %s", exc)
            self._server.deleteLater()
            self._server = None
            QLocalServer.removeServer(self._server_name)
