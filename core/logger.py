"""
core/logger.py
Centralized, rotating file + console logging and crash/Qt diagnostics for MercyKPS.
"""
from __future__ import annotations

import logging
import os
import sys
import threading
import traceback
from logging.handlers import RotatingFileHandler
from pathlib import Path

from core.paths import get_data_path

ROOT_LOGGER_NAME = "mercy_kps"
LOG_FORMAT = "%(asctime)s.%(msecs)03d | %(levelname)-8s | %(name)s | %(message)s"
LOG_DATE_FORMAT = "%Y-%m-%d %H:%M:%S"
MAX_LOG_BYTES = 2 * 1024 * 1024  # 2 MiB per log file
BACKUP_COUNT = 5

_initialized = False
_log_file_path: Path | None = None
_qt_handler_installed = False


def _resolve_level(level: str | int | None) -> int:
    if isinstance(level, int):
        return level
    raw = (level or os.environ.get("MERCYKPS_LOG_LEVEL") or "INFO").strip().upper()
    return getattr(logging, raw, logging.INFO)


def get_logger(name: str = "") -> logging.Logger:
    """Return a namespaced MercyKPS logger (e.g. 'mercy_kps.config')."""
    if not name or name == ROOT_LOGGER_NAME:
        return logging.getLogger(ROOT_LOGGER_NAME)
    if name.startswith(f"{ROOT_LOGGER_NAME}."):
        return logging.getLogger(name)
    return logging.getLogger(f"{ROOT_LOGGER_NAME}.{name}")


def get_log_file_path() -> Path:
    return _log_file_path or (get_data_path("logs") / "mercy_kps.log")


def setup_logging(
    log_dir: Path | None = None,
    level: str | int | None = None,
    *,
    force: bool = False,
) -> Path:
    """Initialize rotating file logging and console output. Idempotent unless force=True."""
    global _initialized, _log_file_path

    root_logger = logging.getLogger(ROOT_LOGGER_NAME)
    if _initialized and not force:
        return get_log_file_path()

    for handler in list(root_logger.handlers):
        root_logger.removeHandler(handler)
        try:
            handler.close()
        except OSError as exc:
            if sys.stderr is not None:
                sys.stderr.write(f"mercy_kps.logger: failed to close handler: {exc}\n")

    target_dir = Path(log_dir) if log_dir is not None else get_data_path("logs")
    target_dir.mkdir(parents=True, exist_ok=True)
    log_file = target_dir / "mercy_kps.log"
    _log_file_path = log_file

    resolved_level = _resolve_level(level)
    root_logger.setLevel(logging.DEBUG)
    root_logger.propagate = False

    formatter = logging.Formatter(LOG_FORMAT, datefmt=LOG_DATE_FORMAT)

    file_handler = RotatingFileHandler(
        log_file,
        maxBytes=MAX_LOG_BYTES,
        backupCount=BACKUP_COUNT,
        encoding="utf-8",
    )
    file_handler.setLevel(resolved_level)
    file_handler.setFormatter(formatter)
    root_logger.addHandler(file_handler)

    if sys.stderr is not None:
        stream_handler = logging.StreamHandler(sys.stderr)
        stream_handler.setLevel(resolved_level)
        stream_handler.setFormatter(formatter)
        root_logger.addHandler(stream_handler)

    _initialized = True
    return log_file


def shutdown_logging() -> None:
    """Flush and close all handlers attached to the MercyKPS root logger."""
    global _initialized, _log_file_path
    root_logger = logging.getLogger(ROOT_LOGGER_NAME)
    for handler in list(root_logger.handlers):
        try:
            handler.flush()
            handler.close()
        except OSError as exc:
            if sys.stderr is not None:
                sys.stderr.write(f"mercy_kps.logger: failed to shutdown handler: {exc}\n")
        root_logger.removeHandler(handler)
    _initialized = False
    _log_file_path = None


def write_crash_report(exc_type, exc_value, exc_tb) -> None:
    """Log fatal exception and write a standalone crash.txt in the data directory."""
    logger = get_logger("crash")
    logger.critical("Unhandled exception", exc_info=(exc_type, exc_value, exc_tb))
    try:
        with open(get_data_path("crash.txt"), "w", encoding="utf-8") as f:
            traceback.print_exception(exc_type, exc_value, exc_tb, file=f)
    except OSError as exc:
        if sys.stderr is not None:
            sys.stderr.write(f"mercy_kps.logger: failed to write crash.txt: {exc}\n")


def install_exception_hooks() -> None:
    """Install global main-thread and background-thread exception hooks."""

    def _sys_excepthook(exc_type, exc_value, exc_tb):
        if issubclass(exc_type, KeyboardInterrupt):
            sys.__excepthook__(exc_type, exc_value, exc_tb)
            return
        write_crash_report(exc_type, exc_value, exc_tb)
        sys.__excepthook__(exc_type, exc_value, exc_tb)

    def _thread_excepthook(args: threading.ExceptHookArgs):
        if issubclass(args.exc_type, SystemExit):
            return
        logger = get_logger("thread")
        thread_name = args.thread.name if args.thread else "unknown"
        logger.error(
            "Unhandled exception in thread '%s'",
            thread_name,
            exc_info=(args.exc_type, args.exc_value, args.exc_traceback),
        )

    sys.excepthook = _sys_excepthook
    threading.excepthook = _thread_excepthook


def install_qt_message_handler() -> None:
    """Route Qt runtime warnings and errors into the unified logger."""
    global _qt_handler_installed
    if _qt_handler_installed:
        return
    try:
        from PyQt6.QtCore import QtMsgType, qInstallMessageHandler

        qt_logger = get_logger("qt")

        def _handler(msg_type, _context, message: str):
            if msg_type == QtMsgType.QtDebugMsg:
                qt_logger.debug("%s", message)
            elif msg_type == QtMsgType.QtInfoMsg:
                qt_logger.info("%s", message)
            elif msg_type == QtMsgType.QtWarningMsg:
                qt_logger.warning("%s", message)
            elif msg_type == QtMsgType.QtCriticalMsg:
                qt_logger.error("%s", message)
            elif msg_type == QtMsgType.QtFatalMsg:
                qt_logger.critical("%s", message)

        qInstallMessageHandler(_handler)
        _qt_handler_installed = True
    except Exception as exc:
        get_logger("logger").warning("Failed to install Qt message handler: %s", exc)
