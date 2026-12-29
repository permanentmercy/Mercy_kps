import logging
import tempfile
import unittest
from logging.handlers import RotatingFileHandler
from pathlib import Path

from core import logger as app_logger


class LoggerTests(unittest.TestCase):
    def tearDown(self):
        app_logger.shutdown_logging()

    def test_setup_logging_creates_rotating_file_and_formats_records(self):
        with tempfile.TemporaryDirectory() as tmp:
            log_dir = Path(tmp) / "logs"
            log_file = app_logger.setup_logging(log_dir=log_dir, level="INFO", force=True)

            self.assertTrue(log_file.exists())
            self.assertEqual(log_file.name, "mercy_kps.log")

            root = logging.getLogger(app_logger.ROOT_LOGGER_NAME)
            rotating = [h for h in root.handlers if isinstance(h, RotatingFileHandler)]
            self.assertEqual(len(rotating), 1)
            self.assertEqual(rotating[0].maxBytes, app_logger.MAX_LOG_BYTES)
            self.assertEqual(rotating[0].backupCount, app_logger.BACKUP_COUNT)

            log = app_logger.get_logger("unit_test")
            log.debug("debug-hidden")
            log.info("hello-structured-log")
            log.warning("warn-signal")

            app_logger.shutdown_logging()

            content = log_file.read_text(encoding="utf-8")
            self.assertNotIn("debug-hidden", content)
            self.assertIn("INFO", content)
            self.assertIn("mercy_kps.unit_test", content)
            self.assertIn("hello-structured-log", content)
            self.assertIn("WARNING", content)
            self.assertIn("warn-signal", content)

    def test_get_logger_namespace(self):
        self.assertEqual(app_logger.get_logger().name, app_logger.ROOT_LOGGER_NAME)
        self.assertEqual(app_logger.get_logger("audio").name, "mercy_kps.audio")
        self.assertEqual(app_logger.get_logger("mercy_kps.audio").name, "mercy_kps.audio")


if __name__ == "__main__":
    unittest.main()
