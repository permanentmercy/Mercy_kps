import hashlib
from pathlib import Path
import tempfile
import unittest
import zipfile

from core.updater import (
    UpdateError,
    extract_executable_from_zip,
    is_newer_version,
    parse_release_payload,
    parse_sha256sums,
    parse_version,
    should_notify_update,
    verify_file_sha256,
)


class UpdaterLogicTests(unittest.TestCase):
    def test_semver_comparison_and_prereleases(self):
        self.assertTrue(is_newer_version("2.2.0", "2.1.1"))
        self.assertTrue(is_newer_version("v2.1.2", "2.1.1"))
        self.assertTrue(is_newer_version("3.0.0", "2.9.9"))
        self.assertFalse(is_newer_version("2.1.1", "2.1.1"))
        self.assertFalse(is_newer_version("2.1.0", "2.1.1"))
        self.assertGreater(parse_version("2.2.0"), parse_version("2.2.0-rc.1"))
        self.assertGreater(parse_version("2.2.0-rc.2"), parse_version("2.2.0-rc.1"))

    def test_should_notify_update_respects_ignored_version(self):
        self.assertTrue(should_notify_update("2.2.0", "2.1.1", ignored_version=""))
        self.assertFalse(should_notify_update("2.2.0", "2.1.1", ignored_version="2.2.0"))
        self.assertFalse(should_notify_update("v2.2.0", "2.1.1", ignored_version="2.2.0"))
        self.assertTrue(should_notify_update("2.2.0", "2.1.1", ignored_version="2.2.0", force=True))
        self.assertTrue(should_notify_update("2.2.1", "2.1.1", ignored_version="2.2.0"))
        self.assertFalse(should_notify_update("2.1.1", "2.1.1", ignored_version="", force=True))

    def test_parse_release_payload_selects_portable_zip_and_sha256(self):
        payload = {
            "tag_name": "v2.2.0",
            "name": "MercyKPS v2.2.0",
            "body": "### Added\n- Auto update check",
            "html_url": "https://github.com/permanentmercy/Mercy_kps/releases/tag/v2.2.0",
            "published_at": "2026-12-29T00:00:00Z",
            "assets": [
                {
                    "name": "SHA256SUMS.txt",
                    "browser_download_url": "https://example.invalid/SHA256SUMS.txt",
                    "size": 120,
                },
                {
                    "name": "source_backup.zip",
                    "browser_download_url": "https://example.invalid/source_backup.zip",
                    "size": 1000,
                },
                {
                    "name": "MercyKPS_2.2.0_windows_x64_portable.zip",
                    "browser_download_url": "https://example.invalid/MercyKPS_2.2.0_windows_x64_portable.zip",
                    "size": 25000000,
                },
            ],
        }
        info = parse_release_payload(payload)
        self.assertEqual(info.version, "2.2.0")
        self.assertEqual(info.asset_name, "MercyKPS_2.2.0_windows_x64_portable.zip")
        self.assertEqual(info.asset_size, 25000000)
        self.assertEqual(info.sha256_url, "https://example.invalid/SHA256SUMS.txt")

    def test_sha256_parsing_and_verification(self):
        with tempfile.TemporaryDirectory() as tmp:
            sample = Path(tmp) / "MercyKPS_2.2.0_windows_x64_portable.zip"
            sample.write_bytes(b"mercy-kps-release-payload")
            expected = hashlib.sha256(b"mercy-kps-release-payload").hexdigest()
            sums = f"{expected}  MercyKPS_2.2.0_windows_x64_portable.zip\n"

            parsed = parse_sha256sums(sums, sample.name)
            self.assertEqual(parsed, expected)
            self.assertTrue(verify_file_sha256(sample, parsed))
            self.assertFalse(verify_file_sha256(sample, "0" * 64))

    def test_extract_executable_and_reject_zip_slip(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            good_zip = root / "good.zip"
            with zipfile.ZipFile(good_zip, "w") as zf:
                zf.writestr("MercyKPS/MercyKPS.exe", b"MZ-fake-exe")
                zf.writestr("MercyKPS/README.md", "hi")

            exe = extract_executable_from_zip(good_zip, root / "out")
            self.assertEqual(exe.name, "MercyKPS.exe")
            self.assertEqual(exe.read_bytes(), b"MZ-fake-exe")

            bad_zip = root / "bad.zip"
            with zipfile.ZipFile(bad_zip, "w") as zf:
                zf.writestr("../escape.exe", b"bad")

            with self.assertRaises(UpdateError):
                extract_executable_from_zip(bad_zip, root / "out_bad")


if __name__ == "__main__":
    unittest.main()
