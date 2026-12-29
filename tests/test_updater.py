import hashlib
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

from core.updater import (
    ReleaseInfo,
    UpdateError,
    download_release_asset,
    extract_executable_from_zip,
    is_newer_version,
    launch_windows_self_update,
    parse_release_payload,
    parse_sha256sums,
    parse_version,
    should_notify_update,
    verify_file_sha256,
)


class _FakeResponse(io.BytesIO):
    def __init__(self, data: bytes):
        super().__init__(data)
        self.headers = {"Content-Length": str(len(data))}

    def __enter__(self):
        return self

    def __exit__(self, exc_type, exc, tb):
        return False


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

    def test_download_rejects_insecure_url_and_fails_closed_on_sha256(self):
        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp)
            insecure = ReleaseInfo(
                version="2.2.0",
                tag_name="v2.2.0",
                name="MercyKPS v2.2.0",
                body="",
                html_url="https://example.invalid/release",
                published_at="",
                download_url="http://example.invalid/app.zip",
                asset_name="app.zip",
            )
            with self.assertRaises(UpdateError):
                download_release_asset(insecure, dest)

            missing_sum = ReleaseInfo(
                version="2.2.0",
                tag_name="v2.2.0",
                name="MercyKPS v2.2.0",
                body="",
                html_url="https://example.invalid/release",
                published_at="",
                download_url="https://example.invalid/app.zip",
                asset_name="app.zip",
                sha256_url="https://example.invalid/SHA256SUMS.txt",
            )

            def fake_urlopen(req, timeout=20.0):
                if req.full_url.endswith("app.zip"):
                    return _FakeResponse(b"fake-zip-bytes")
                return _FakeResponse(b"deadbeef  other.zip\n")

            with patch("core.updater.urllib.request.urlopen", side_effect=fake_urlopen):
                with self.assertRaises(UpdateError):
                    download_release_asset(missing_sum, dest)
            self.assertFalse((dest / "app.zip").exists())

    def test_windows_update_script_uses_utf8_and_restarts_on_error(self):
        if sys.platform != "win32":
            self.skipTest("Windows-only helper script test")
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            staged_dir = root / "staged"
            (staged_dir / "_internal").mkdir(parents=True)
            staged_exe = staged_dir / "MercyKPS.exe"
            staged_exe.write_bytes(b"new")
            target_exe = root / "中文目录" / "MercyKPS.exe"

            with patch("core.updater.subprocess.Popen"):
                script_path = launch_windows_self_update(staged_exe, target_exe, pid=999999, staging_root=root / "stage")
            try:
                content = script_path.read_text(encoding="utf-8")
                self.assertIn("chcp 65001 >nul", content)
                self.assertIn("if %ERRORLEVEL% GEQ 8 goto :restart", content)
                self.assertIn(":restart", content)
                self.assertIn('start "" "%DST%"', content)
            finally:
                script_path.unlink(missing_ok=True)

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
