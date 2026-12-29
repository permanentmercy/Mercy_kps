"""
scripts/check_standards.py
Automated coding, style-reuse, and UI smoke gate for MercyKPS.
Run locally or in CI:
    python scripts/check_standards.py
    python scripts/check_standards.py --with-ui
"""
from __future__ import annotations

import argparse
import ast
import os
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

PY_DIRS = ("core", "widgets", "windows", "scripts")
UI_DIRS = ("widgets", "windows")


def _iter_py_files(dirs: tuple[str, ...]) -> list[Path]:
    files: list[Path] = []
    for d in dirs:
        base = ROOT / d
        if base.exists():
            files.extend(sorted(base.rglob("*.py")))
    main_py = ROOT / "main.py"
    if "core" in dirs and main_py.exists():
        files.append(main_py)
    return files


def _load_theme_tokens() -> dict[str, str]:
    """Parse Theme.TOKENS from core/theme.py via AST so static checks need no PyQt6."""
    theme_path = ROOT / "core" / "theme.py"
    tree = ast.parse(theme_path.read_text(encoding="utf-8"), filename="core/theme.py")
    for node in ast.walk(tree):
        if isinstance(node, ast.ClassDef) and node.name == "Theme":
            for item in node.body:
                if isinstance(item, ast.AnnAssign) and isinstance(item.target, ast.Name) and item.target.id == "TOKENS":
                    return ast.literal_eval(item.value)
                if isinstance(item, ast.Assign):
                    for tgt in item.targets:
                        if isinstance(tgt, ast.Name) and tgt.id == "TOKENS":
                            return ast.literal_eval(item.value)
    raise RuntimeError("Could not parse Theme.TOKENS from core/theme.py")


def check_qss_tokens_and_rules(errors: list[str]) -> None:
    tokens = _load_theme_tokens()

    qss_path = ROOT / "assets" / "styles" / "dark_theme.qss"
    raw = qss_path.read_text(encoding="utf-8")

    # 1. No raw hex colors inside QSS
    for idx, line in enumerate(raw.splitlines(), 1):
        stripped = line.strip()
        if stripped.startswith("/*") or stripped.startswith("*"):
            continue
        if re.search(r"#[0-9a-fA-F]{6}\b", line):
            errors.append(f"dark_theme.qss:{idx}: raw hex color found; use a {{{{token}}}} from core/theme.py")

    # 2. No blanket `QGroupBox QWidget` rule that overrides child controls
    if re.search(r"QGroupBox\s+QWidget\b", raw):
        errors.append("dark_theme.qss: blanket 'QGroupBox QWidget' selector found; use 'QGroupBox .QWidget'")

    # 3. No unresolved {{token}} placeholders after build
    rendered = raw
    for key, value in tokens.items():
        rendered = rendered.replace(f"{{{{{key}}}}}", value)
    leftover = sorted(set(re.findall(r"\{\{[^}]+\}\}", rendered)))
    if leftover:
        errors.append(f"dark_theme.qss: unresolved Theme tokens: {', '.join(leftover)}")


def check_svg_palette(errors: list[str]) -> None:
    tokens = _load_theme_tokens()

    allowed = {
        v.upper()
        for v in tokens.values()
        if isinstance(v, str) and re.fullmatch(r"#[0-9a-fA-F]{6}", v)
    }
    svg_dir = ROOT / "assets" / "images"
    for svg in sorted(svg_dir.glob("*.svg")):
        text = svg.read_text(encoding="utf-8")
        for color in re.findall(r"#[0-9a-fA-F]{6}\b", text):
            if color.upper() not in allowed:
                errors.append(
                    f"{svg.relative_to(ROOT).as_posix()}: color {color} is not in Theme.TOKENS"
                )


def check_python_style_reuse(errors: list[str]) -> None:
    abs_drive_re = re.compile(r"""['"][A-Za-z]:\\""")

    for path in _iter_py_files(PY_DIRS):
        rel = path.relative_to(ROOT).as_posix()
        text = path.read_text(encoding="utf-8")
        lines = text.splitlines()

        # 1. No inline setStyleSheet outside core/theme.py
        if rel not in ("core/theme.py", "scripts/check_standards.py"):
            for idx, line in enumerate(lines, 1):
                if ".setStyleSheet(" in line:
                    errors.append(f"{rel}:{idx}: inline setStyleSheet() is forbidden; use dark_theme.qss + set_style_props()")

        # 2. No hardcoded absolute Windows drive paths
        if rel != "scripts/check_standards.py":
            for idx, line in enumerate(lines, 1):
                if abs_drive_re.search(line):
                    errors.append(f"{rel}:{idx}: hardcoded absolute drive path found; use core/paths.py")

        # 3. No raw print() in runtime application modules (use core/logger.py)
        if not rel.startswith("scripts/"):
            for idx, line in enumerate(lines, 1):
                if re.search(r"(?<!\w)print\s*\(", line):
                    errors.append(f"{rel}:{idx}: raw print() in runtime code; use core.logger.get_logger()")

    # 3. UI-layer checks (widgets/ & windows/)
    for path in _iter_py_files(UI_DIRS):
        rel = path.relative_to(ROOT).as_posix()
        text = path.read_text(encoding="utf-8")
        lines = text.splitlines()

        for idx, line in enumerate(lines, 1):
            if re.search(r"""QColor\(\s*['"]#[0-9a-fA-F]{6}['"]\s*\)""", line):
                errors.append(f"{rel}:{idx}: hardcoded QColor('#...') found; use Theme.qcolor(...)")
            if re.search(r"""QFont\(\s*['"](Segoe UI|Consolas|Microsoft YaHei UI)['"]""", line):
                errors.append(f"{rel}:{idx}: hardcoded QFont(...) found; use Theme.ui_font() or Theme.mono_font()")
            if re.search(r"""QPushButton\(\s*['"]×['"]""", line):
                errors.append(f"{rel}:{idx}: raw '×' close button found; reuse create_close_button() with close.svg")

        # 4. All QDialog subclasses in widgets/ must inherit from FramelessDialog
        if rel.startswith("widgets/") and rel != "widgets/frameless_dialog.py":
            for idx, line in enumerate(lines, 1):
                if re.match(r"^\s*class\s+\w+\s*\(\s*QDialog\s*\)", line):
                    errors.append(f"{rel}:{idx}: inherit from FramelessDialog instead of QDialog directly")


def check_module_boundaries(errors: list[str]) -> None:
    """Enforce unidirectional dependency: core/ must never import widgets/ or windows/."""
    for path in sorted((ROOT / "core").rglob("*.py")):
        rel = path.relative_to(ROOT).as_posix()
        tree = ast.parse(path.read_text(encoding="utf-8"), filename=rel)
        for node in ast.walk(tree):
            if isinstance(node, ast.Import):
                for alias in node.names:
                    top = alias.name.split(".")[0]
                    if top in ("widgets", "windows"):
                        errors.append(f"{rel}:{node.lineno}: core/ must not import '{alias.name}'")
            elif isinstance(node, ast.ImportFrom) and node.module:
                top = node.module.split(".")[0]
                if top in ("widgets", "windows"):
                    errors.append(f"{rel}:{node.lineno}: core/ must not import from '{node.module}'")


def check_version_sync(errors: list[str]) -> None:
    """Ensure pyproject.toml and core/version.py stay in sync."""
    from scripts.release import read_versions

    versions = read_versions(ROOT)
    if len(set(versions.values())) != 1:
        errors.append(f"Version mismatch across files: {versions}")


def audit_error_logging() -> list[str]:
    """Review aid (modeled on NonsPlayer check-error-logging): report silent exception blocks."""
    warnings: list[str] = []
    log_names = {"debug", "info", "warning", "error", "critical", "exception", "write_crash_report"}
    for path in _iter_py_files(("core", "widgets", "windows")):
        rel = path.relative_to(ROOT).as_posix()
        tree = ast.parse(path.read_text(encoding="utf-8"), filename=rel)
        for node in ast.walk(tree):
            if not isinstance(node, ast.ExceptHandler):
                continue
            has_log = False
            has_raise = False
            for sub in ast.walk(node):
                if isinstance(sub, ast.Raise):
                    has_raise = True
                if isinstance(sub, ast.Call):
                    fn = sub.func
                    if isinstance(fn, ast.Attribute) and fn.attr in log_names:
                        has_log = True
                        break
                    if isinstance(fn, ast.Name) and fn.id in log_names:
                        has_log = True
                        break
            if has_log or has_raise:
                continue
            if node.name is not None:
                warnings.append(
                    f"{rel}:{node.lineno}: except handler binds '{node.name}' without logging"
                )
            elif node.type is None or (
                isinstance(node.type, ast.Name) and node.type.id in ("Exception", "BaseException")
            ):
                warnings.append(
                    f"{rel}:{node.lineno}: broad unnamed except handler swallows errors without logging"
                )
    return warnings


def check_i18n_labels(errors: list[str]) -> None:
    from core.i18n import Trans

    paren_re = re.compile(r"[（(][^）)]+[）)]")
    for lang, mapping in Trans.all_catalogs().items():
        for key, text in mapping.items():
            if paren_re.search(text):
                errors.append(
                    f"assets/locales/{lang}.json [{key}]: parenthetical description '{text}' is forbidden in UI labels"
                )


def check_ui_smoke(errors: list[str]) -> None:
    os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
    try:
        from PyQt6.QtWidgets import QApplication
        from core.config_manager import ConfigManager
        from core.key_listener import KeyListener
        from core.theme import Theme
        from widgets.add_key_dialog import AddKeyDialog
        from widgets.color_picker_dialog import ColorPickerDialog
        from widgets.profile_dialog import ProfileSelectionDialog, _ConfirmDialog
        from widgets.settings_dialog import SettingsDialog
        from widgets.toast import Toast
        from windows.control_window import ControlWindow
        from windows.display_window import DisplayWindow

        app = QApplication.instance() or QApplication([])
        Theme.apply(app)
        cfg = ConfigManager.load()
        listener = KeyListener()

        dw = DisplayWindow()
        cw = ControlWindow(dw, listener)
        SettingsDialog(cw, dw, cw)
        ProfileSelectionDialog(cw)
        _ConfirmDialog("Title", "Message", "OK", "Cancel", cw)
        AddKeyDialog(cw)
        ColorPickerDialog([255, 100, 50, 200], cw)
        keys = cfg.get("keys", [])
        if keys:
            cw.floating_panel.load_keys([keys[0]["id"]])
        Toast(cw, "Smoke", 50)
    except Exception as exc:
        errors.append(f"UI smoke test failed: {exc!r}")


def main() -> int:
    parser = argparse.ArgumentParser(description="MercyKPS coding & style standards gate")
    parser.add_argument("--with-ui", action="store_true", help="Also run offscreen PyQt6 UI smoke test")
    parser.add_argument(
        "--audit-errors",
        action="store_true",
        help="Print review warnings for caught exceptions without logging",
    )
    args = parser.parse_args()

    errors: list[str] = []
    check_qss_tokens_and_rules(errors)
    check_svg_palette(errors)
    check_python_style_reuse(errors)
    check_module_boundaries(errors)
    check_version_sync(errors)
    check_i18n_labels(errors)
    if args.with_ui:
        check_ui_smoke(errors)

    if args.audit_errors:
        warnings = audit_error_logging()
        if warnings:
            print("Error-logging review warnings:")
            for w in warnings:
                print(f"  [warn] {w}")
        else:
            print("Error-logging audit: no unlogged named exception handlers found")

    if errors:
        print("Standards check FAILED:")
        for err in errors:
            print(f"  - {err}")
        return 1

    print("Standards check PASSED" + (" (including offscreen UI smoke)" if args.with_ui else ""))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
