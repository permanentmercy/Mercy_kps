import tempfile
import unittest
from pathlib import Path

from scripts import release


SAMPLE_CHANGELOG = """# Changelog

## [Unreleased]

### 新增

- 支持自动发布脚本。

## [2.0.0] - 2026-12-29

### 修复

- 统一全局样式。
"""


class ReleaseScriptTests(unittest.TestCase):
    def test_normalize_and_compare_semver(self):
        self.assertEqual(release.normalize_version("v2.1.0"), "2.1.0")
        self.assertEqual(release.normalize_version("2.0.1"), "2.0.1")
        self.assertGreater(release.parse_semver_tuple("2.1.0"), release.parse_semver_tuple("2.0.9"))
        with self.assertRaises(ValueError):
            release.normalize_version("invalid")

    def test_extract_and_promote_changelog(self):
        notes_200 = release.extract_changelog_section(SAMPLE_CHANGELOG, "2.0.0")
        self.assertIn("统一全局样式", notes_200)

        promoted = release.promote_unreleased_changelog(SAMPLE_CHANGELOG, "2.1.0", "2026-12-30")
        self.assertEqual(release.extract_changelog_section(promoted, "Unreleased"), "")
        notes_210 = release.extract_changelog_section(promoted, "2.1.0")
        self.assertIn("支持自动发布脚本", notes_210)
        self.assertIn("## [2.0.0] - 2026-12-29", promoted)

    def test_promote_with_summary_and_override_notes(self):
        empty = "# Changelog\n\n## [Unreleased]\n\n## [2.0.0] - 2026-12-29\n\n- Init\n"
        promoted = release.promote_unreleased_changelog(
            empty,
            "2.0.1",
            "2026-12-30",
            summary="稳定性与日志增强版本。",
            override_notes="### 修复\n\n- 修复路径解析问题。",
        )
        notes = release.extract_changelog_section(promoted, "2.0.1")
        expected_banner = release.release_banner_markdown("2.0.1")
        self.assertTrue(notes.startswith(f"{expected_banner}\n\n稳定性与日志增强版本。"))
        self.assertIn("修复路径解析问题", notes)

        md = release.format_release_notes_markdown("2.0.1", notes)
        self.assertTrue(md.startswith(f"# MercyKPS v2.0.1\n\n{expected_banner}\n\n稳定性与日志增强版本。"))

    def test_promote_rejects_empty_unreleased(self):
        empty = "# Changelog\n\n## [Unreleased]\n\n## [2.0.0] - 2026-12-29\n\n- Init\n"
        with self.assertRaises(ValueError):
            release.promote_unreleased_changelog(empty, "2.0.1", "2026-12-30")

    def test_read_write_versions_and_sha256(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "core").mkdir()
            (root / "native").mkdir()
            (root / "pyproject.toml").write_text('[project]\nname = "x"\nversion = "2.0.0"\n', encoding="utf-8")
            (root / "core" / "version.py").write_text('__version__ = "2.0.0"\n', encoding="utf-8")
            (root / "native" / "CMakeLists.txt").write_text(
                "cmake_minimum_required(VERSION 3.20)\nproject(MercyKPS_Native VERSION 2.0.0 LANGUAGES CXX)\n",
                encoding="utf-8",
            )

            self.assertEqual(release.read_versions(root), {
                "pyproject.toml": "2.0.0",
                "core/version.py": "2.0.0",
                "native/CMakeLists.txt": "2.0.0",
            })
            release.write_versions("2.1.0", root)
            self.assertEqual(release.read_versions(root), {
                "pyproject.toml": "2.1.0",
                "core/version.py": "2.1.0",
                "native/CMakeLists.txt": "2.1.0",
            })

            artifact = root / "sample.zip"
            artifact.write_bytes(b"mercy-kps-release-payload")
            release.write_sha256sums(root, [artifact])
            verified = release.verify_sha256sums(root)
            self.assertEqual(len(verified), 1)
            self.assertEqual(verified[0][0], "sample.zip")

            artifact.write_bytes(b"tampered")
            with self.assertRaises(ValueError):
                release.verify_sha256sums(root)

    def test_prune_pyinstaller_bundle_removes_bloat_and_keeps_required_runtime(self):
        with tempfile.TemporaryDirectory() as tmp:
            bundle = Path(tmp) / "MercyKPS"
            qt6 = bundle / "_internal" / "PyQt6" / "Qt6"
            (qt6 / "bin").mkdir(parents=True)
            (qt6 / "translations").mkdir(parents=True)
            (qt6 / "plugins" / "platforms").mkdir(parents=True)
            (qt6 / "plugins" / "imageformats").mkdir(parents=True)
            (qt6 / "plugins" / "iconengines").mkdir(parents=True)
            (qt6 / "plugins" / "sqldrivers").mkdir(parents=True)
            (bundle / "_internal" / "numpy" / "tests").mkdir(parents=True)

            # Files that MUST be kept
            keep = [
                bundle / "MercyKPS.exe",
                qt6 / "bin" / "Qt6Core.dll",
                qt6 / "translations" / "qtbase_zh_CN.qm",
                qt6 / "plugins" / "platforms" / "qwindows.dll",
                qt6 / "plugins" / "imageformats" / "qsvg.dll",
                qt6 / "plugins" / "imageformats" / "qico.dll",
                qt6 / "plugins" / "iconengines" / "qsvgicon.dll",
            ]
            # Files that MUST be pruned
            drop = [
                qt6 / "bin" / "opengl32sw.dll",
                qt6 / "bin" / "d3dcompiler_47.dll",
                qt6 / "bin" / "Qt6Pdf.dll",
                qt6 / "translations" / "qtbase_fr.qm",
                qt6 / "plugins" / "platforms" / "qoffscreen.dll",
                qt6 / "plugins" / "imageformats" / "qtiff.dll",
                qt6 / "plugins" / "sqldrivers" / "qsqlite.dll",
                bundle / "_internal" / "numpy" / "tests" / "test_dummy.py",
            ]
            for f in keep + drop:
                f.write_bytes(b"x" * 1024)

            before, after = release.prune_pyinstaller_bundle(bundle)
            self.assertGreater(before, after)
            for f in keep:
                self.assertTrue(f.exists(), f"Expected required file to remain: {f}")
            for f in drop:
                self.assertFalse(f.exists(), f"Expected bloat file to be pruned: {f}")


if __name__ == "__main__":
    unittest.main()
