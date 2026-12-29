"""
scripts/release.py
Standardized release automation CLI for MercyKPS.

Subcommands:
    prepare <version> [--dry-run] [--yes] [--push] [--allow-dirty] [--skip-checks]
    notes   <tag_or_version> [output_file]
    package <tag_or_version> [--out-dir release-packages]
    verify  <out_dir>
"""
from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import os
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PYPROJECT_PATH = ROOT / "pyproject.toml"
VERSION_PY_PATH = ROOT / "core" / "version.py"
CHANGELOG_PATH = ROOT / "CHANGELOG.md"

SEMVER_RE = re.compile(r"^(\d+)\.(\d+)\.(\d+)(?:-[0-9A-Za-z.-]+)?$")
PYPROJECT_VERSION_RE = re.compile(r'(?m)^version\s*=\s*"([^"]+)"\s*$')
VERSION_PY_RE = re.compile(r'(?m)^__version__\s*=\s*"([^"]+)"\s*$')
CMAKE_VERSION_RE = re.compile(r"(?m)^(project\(\s*MercyKPS_Native\s+VERSION\s+)([^\s)]+)(\s+LANGUAGES\s+CXX\s*\))\s*$")
NATIVE_MAX_EXE_BYTES = 5 * 1024 * 1024
RELEASE_BANNER_URL_TEMPLATE = (
    "https://raw.githubusercontent.com/permanentmercy/Mercy_kps/v{version}/docs/release-banner.png"
)

PYINSTALLER_EXCLUDES = (
    # Unused PyQt6 modules
    "PyQt6.QtBluetooth",
    "PyQt6.QtDBus",
    "PyQt6.QtDesigner",
    "PyQt6.QtHelp",
    "PyQt6.QtMultimedia",
    "PyQt6.QtMultimediaWidgets",
    "PyQt6.QtNfc",
    "PyQt6.QtOpenGL",
    "PyQt6.QtOpenGLWidgets",
    "PyQt6.QtPdf",
    "PyQt6.QtPdfWidgets",
    "PyQt6.QtPositioning",
    "PyQt6.QtPrintSupport",
    "PyQt6.QtQml",
    "PyQt6.QtQuick",
    "PyQt6.QtQuick3D",
    "PyQt6.QtQuickWidgets",
    "PyQt6.QtRemoteObjects",
    "PyQt6.QtSensors",
    "PyQt6.QtSerialPort",
    "PyQt6.QtSpatialAudio",
    "PyQt6.QtSql",
    "PyQt6.QtTest",
    "PyQt6.QtTextToSpeech",
    "PyQt6.QtWebChannel",
    "PyQt6.QtWebEngineCore",
    "PyQt6.QtWebEngineQuick",
    "PyQt6.QtWebEngineWidgets",
    "PyQt6.QtWebSockets",
    "PyQt6.QtXml",
    # Unused stdlib / dev / third-party packages
    "tkinter",
    "_tkinter",
    "unittest",
    "pydoc",
    "doctest",
    "pdb",
    "test",
    "lib2to3",
    "distutils",
    "setuptools",
    "pkg_resources",
    "pip",
    "wheel",
    "ensurepip",
    "PIL",
    "matplotlib",
    "scipy",
    "pandas",
    "pytest",
    "ruff",
    "win32com",
    "win32api",
    "win32gui",
    "win32con",
    "pywintypes",
    "pythoncom",
    "numpy",
    "numpy.testing",
    "numpy.f2py",
    "numpy.distutils",
    "numpy.doc",
)

_PRUNE_DLL_PREFIXES = (
    "opengl32sw",
    "d3dcompiler_47",
    "avcodec",
    "avformat",
    "avutil",
    "swscale",
    "swresample",
    "scipy_openblas",
    "qt6pdf",
    "qt6quick",
    "qt6qml",
    "qt6opengl",
    "qt6multimedia",
    "qt6sql",
    "qt6web",
    "qt6dbus",
    "qt6shadertools",
    "qt6virtualkeyboard",
    "qt6designer",
    "qt6test",
    "qt6printsupport",
    "qt6bluetooth",
    "qt6nfc",
    "qt6positioning",
    "qt6sensors",
    "qt6serialport",
    "qt6xml",
)

_KEEP_QT_PLUGIN_DIRS = {"platforms", "styles", "imageformats", "iconengines"}
_KEEP_QT_IMAGEFORMATS = {"qsvg.dll", "qico.dll"}
_KEEP_QT_PLATFORMS = {"qwindows.dll"}
_KEEP_QT_ICONENGINES = {"qsvgicon.dll"}
_KEEP_QT_TRANSLATIONS = {"qtbase_zh_cn.qm"}


def _dir_size_bytes(root: Path) -> int:
    return sum(p.stat().st_size for p in root.rglob("*") if p.is_file())


def prune_pyinstaller_bundle(bundle_dir: Path) -> tuple[int, int]:
    """Remove unused Qt DLLs, plugins, translations, and dev files from a PyInstaller --onedir bundle."""
    before = _dir_size_bytes(bundle_dir)

    # 1. Remove heavy unused Qt/OpenGL/D3D DLLs and debug/header artifacts
    for path in list(bundle_dir.rglob("*")):
        if not path.is_file():
            continue
        lname = path.name.lower()
        if lname.endswith((".pdb", ".lib", ".a", ".h", ".hpp")):
            path.unlink(missing_ok=True)
            continue
        if lname.endswith(".dll") and any(lname.startswith(pref) for pref in _PRUNE_DLL_PREFIXES):
            path.unlink(missing_ok=True)

    # 2. Prune Qt6 translations & plugins inside _internal/PyQt6/Qt6 (or PyQt6/Qt6)
    for qt6_dir in list(bundle_dir.rglob("Qt6")):
        if not qt6_dir.is_dir():
            continue

        tr_dir = qt6_dir / "translations"
        if tr_dir.is_dir():
            for item in list(tr_dir.iterdir()):
                if item.is_file() and item.name.lower() not in _KEEP_QT_TRANSLATIONS:
                    item.unlink(missing_ok=True)

        plugins_dir = qt6_dir / "plugins"
        if plugins_dir.is_dir():
            for sub in list(plugins_dir.iterdir()):
                if not sub.is_dir():
                    continue
                sub_name = sub.name.lower()
                if sub_name not in _KEEP_QT_PLUGIN_DIRS:
                    shutil.rmtree(sub, ignore_errors=True)
                    continue
                if sub_name == "imageformats":
                    for f in list(sub.iterdir()):
                        if f.is_file() and f.name.lower() not in _KEEP_QT_IMAGEFORMATS:
                            f.unlink(missing_ok=True)
                elif sub_name == "platforms":
                    for f in list(sub.iterdir()):
                        if f.is_file() and f.name.lower() not in _KEEP_QT_PLATFORMS:
                            f.unlink(missing_ok=True)
                elif sub_name == "iconengines":
                    for f in list(sub.iterdir()):
                        if f.is_file() and f.name.lower() not in _KEEP_QT_ICONENGINES:
                            f.unlink(missing_ok=True)

    # 3. Prune unused numpy dev/test directories
    for numpy_dir in list(bundle_dir.rglob("numpy")):
        if not numpy_dir.is_dir():
            continue
        for sub_rel in ("tests", "testing", "f2py", "doc", "_core/include", "core/include"):
            target = numpy_dir / sub_rel
            if target.is_dir():
                shutil.rmtree(target, ignore_errors=True)

    after = _dir_size_bytes(bundle_dir)
    return before, after


def release_banner_markdown(version: str) -> str:
    ver = normalize_version(version)
    url = RELEASE_BANNER_URL_TEMPLATE.format(version=ver)
    return f"![MercyKPS v{ver}]({url})"


def normalize_version(raw: str) -> str:
    ver = raw.strip()
    if ver.startswith("v"):
        ver = ver[1:]
    if not SEMVER_RE.match(ver):
        raise ValueError(f"Invalid semantic version: {raw!r} (expected X.Y.Z)")
    return ver


def parse_semver_tuple(ver: str) -> tuple[int, int, int]:
    m = SEMVER_RE.match(normalize_version(ver))
    if not m:
        raise ValueError(f"Invalid semantic version: {ver!r}")
    return int(m.group(1)), int(m.group(2)), int(m.group(3))


def read_versions(root: Path = ROOT) -> dict[str, str]:
    pyproject = (root / "pyproject.toml").read_text(encoding="utf-8")
    version_py = (root / "core" / "version.py").read_text(encoding="utf-8")

    m_py = PYPROJECT_VERSION_RE.search(pyproject)
    m_ver = VERSION_PY_RE.search(version_py)
    if not m_py:
        raise RuntimeError("Could not locate version in pyproject.toml")
    if not m_ver:
        raise RuntimeError("Could not locate __version__ in core/version.py")
    versions = {
        "pyproject.toml": m_py.group(1),
        "core/version.py": m_ver.group(1),
    }
    cmake_path = root / "native" / "CMakeLists.txt"
    if cmake_path.is_file():
        m_cm = CMAKE_VERSION_RE.search(cmake_path.read_text(encoding="utf-8"))
        if not m_cm:
            raise RuntimeError("Could not locate PROJECT_VERSION in native/CMakeLists.txt")
        versions["native/CMakeLists.txt"] = m_cm.group(2)
    return versions


def write_versions(version: str, root: Path = ROOT) -> None:
    pyproject_path = root / "pyproject.toml"
    pyproject = pyproject_path.read_text(encoding="utf-8")
    updated_py, count_py = PYPROJECT_VERSION_RE.subn(f'version = "{version}"', pyproject, count=1)
    if count_py != 1:
        raise RuntimeError("Failed to update version in pyproject.toml")
    pyproject_path.write_text(updated_py, encoding="utf-8")

    version_py_path = root / "core" / "version.py"
    version_py = version_py_path.read_text(encoding="utf-8")
    updated_ver, count_ver = VERSION_PY_RE.subn(f'__version__ = "{version}"', version_py, count=1)
    if count_ver != 1:
        raise RuntimeError("Failed to update __version__ in core/version.py")
    if not updated_ver.endswith("\n"):
        updated_ver += "\n"
    version_py_path.write_text(updated_ver, encoding="utf-8")

    cmake_path = root / "native" / "CMakeLists.txt"
    if cmake_path.is_file():
        cmake_text = cmake_path.read_text(encoding="utf-8")
        updated_cm, count_cm = CMAKE_VERSION_RE.subn(rf"\g<1>{version}\g<3>", cmake_text, count=1)
        if count_cm != 1:
            raise RuntimeError("Failed to update version in native/CMakeLists.txt")
        cmake_path.write_text(updated_cm, encoding="utf-8")


def extract_changelog_section(changelog_text: str, version: str) -> str:
    """Extract the body of `## [<version>]` (or `## [Unreleased]`) from CHANGELOG.md."""
    escaped = re.escape(version)
    header_re = re.compile(rf"(?m)^## \[{escaped}\](?:\s*-\s*.*)?\s*$")
    match = header_re.search(changelog_text)
    if not match:
        raise ValueError(f"Section '## [{version}]' not found in CHANGELOG.md")

    start = match.end()
    next_header = re.search(r"(?m)^## \[", changelog_text[start:])
    end = start + next_header.start() if next_header else len(changelog_text)
    return changelog_text[start:end].strip()


def promote_unreleased_changelog(
    changelog_text: str,
    version: str,
    release_date: str,
    *,
    summary: str = "",
    override_notes: str = "",
    include_banner: bool = True,
) -> str:
    """Move `## [Unreleased]` (or override_notes) into `## [<version>] - <release_date>` with banner & summary."""
    if re.search(rf"(?m)^## \[{re.escape(version)}\]", changelog_text):
        raise ValueError(f"CHANGELOG.md already contains version {version}")

    unreleased_re = re.compile(r"(?m)^## \[Unreleased\]\s*$")
    match = unreleased_re.search(changelog_text)
    if not match:
        raise ValueError("CHANGELOG.md is missing a '## [Unreleased]' section")

    body = override_notes.strip() if override_notes.strip() else extract_changelog_section(changelog_text, "Unreleased")
    summary_clean = summary.strip()
    if summary_clean and body:
        combined_body = f"{summary_clean}\n\n{body}"
    elif summary_clean:
        combined_body = summary_clean
    elif body:
        combined_body = body
    else:
        raise ValueError(
            "CHANGELOG.md '## [Unreleased]' section is empty; write release notes or pass --summary / --notes-file"
        )

    if include_banner:
        banner_md = release_banner_markdown(version)
        if banner_md not in combined_body:
            combined_body = f"{banner_md}\n\n{combined_body}"

    start = match.end()
    next_header = re.search(r"(?m)^## \[", changelog_text[start:])
    rest = changelog_text[start + next_header.start() :] if next_header else ""

    prefix = changelog_text[: match.start()]
    new_block = f"## [Unreleased]\n\n## [{version}] - {release_date}\n\n{combined_body}\n"
    if rest:
        return f"{prefix}{new_block}\n{rest}"
    return f"{prefix}{new_block}"


def format_release_notes_markdown(version: str, notes: str) -> str:
    """Format standalone RELEASE_NOTES.md content for portable archives and artifacts."""
    return f"# MercyKPS v{version}\n\n{notes.strip()}\n"


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest().upper()


def write_sha256sums(out_dir: Path, files: list[Path]) -> Path:
    sums_path = out_dir / "SHA256SUMS.txt"
    lines = [f"{sha256_file(p)}  {p.name}" for p in files]
    sums_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return sums_path


def verify_sha256sums(out_dir: Path) -> list[tuple[str, str]]:
    sums_path = out_dir / "SHA256SUMS.txt"
    if not sums_path.exists():
        raise FileNotFoundError(f"Missing {sums_path}")

    verified: list[tuple[str, str]] = []
    for idx, line in enumerate(sums_path.read_text(encoding="utf-8").splitlines(), 1):
        stripped = line.strip()
        if not stripped:
            continue
        parts = stripped.split(None, 1)
        if len(parts) != 2:
            raise ValueError(f"Malformed line {idx} in {sums_path.name}: {line!r}")
        expected_hash, filename = parts[0].upper(), parts[1].strip()
        target = out_dir / filename
        if not target.exists():
            raise FileNotFoundError(f"Listed artifact not found: {target}")
        actual_hash = sha256_file(target)
        if actual_hash != expected_hash:
            raise ValueError(
                f"SHA-256 mismatch for {filename}: expected {expected_hash}, got {actual_hash}"
            )
        verified.append((filename, actual_hash))

    if not verified:
        raise ValueError(f"{sums_path.name} contains no entries")
    return verified


def _run(cmd: list[str], cwd: Path = ROOT, capture: bool = False) -> subprocess.CompletedProcess:
    return subprocess.run(
        cmd,
        cwd=str(cwd),
        check=True,
        text=True,
        capture_output=capture,
    )


def _ensure_clean_git() -> None:
    res = _run(["git", "status", "--porcelain"], capture=True)
    if res.stdout.strip():
        raise RuntimeError(
            "Working tree is not clean. Commit or stash changes first (or pass --allow-dirty):\n"
            + res.stdout.strip()
        )


def _ensure_tag_absent(tag: str) -> None:
    local = _run(["git", "tag", "--list", tag], capture=True).stdout.strip()
    if local:
        raise RuntimeError(f"Git tag {tag} already exists locally")
    try:
        remote = _run(["git", "ls-remote", "--tags", "origin", f"refs/tags/{tag}"], capture=True).stdout.strip()
        if remote:
            raise RuntimeError(f"Git tag {tag} already exists on origin")
    except subprocess.CalledProcessError:
        print(f"Warning: could not query origin for tag {tag}; continuing with local check only")


def _run_pre_release_checks() -> None:
    _run([sys.executable, "-m", "compileall", "-q", "main.py", "core", "widgets", "windows", "scripts", "tests"])
    _run([sys.executable, "scripts/check_standards.py", "--with-ui", "--audit-errors"])
    _run([sys.executable, "-m", "unittest", "discover", "-s", "tests"])
    _run([sys.executable, "-m", "unittest", "discover", "-s", "scripts/tests"])


def cmd_prepare(args: argparse.Namespace) -> int:
    new_ver = normalize_version(args.version)
    tag = f"v{new_ver}"
    today = dt.date.today().isoformat()

    versions = read_versions()
    if len(set(versions.values())) != 1:
        raise RuntimeError(f"Version mismatch across files: {versions}")
    current_ver = versions["pyproject.toml"]

    if parse_semver_tuple(new_ver) <= parse_semver_tuple(current_ver):
        raise ValueError(f"New version {new_ver} must be greater than current version {current_ver}")

    if not args.dry_run and not args.allow_dirty:
        _ensure_clean_git()
    _ensure_tag_absent(tag)

    changelog_text = CHANGELOG_PATH.read_text(encoding="utf-8")
    override_notes = ""
    if args.notes_file:
        override_notes = Path(args.notes_file).read_text(encoding="utf-8").strip()

    summary = (args.summary or "").strip()
    if not summary and not args.yes and not args.dry_run:
        entered = input("Version summary (optional, press Enter to skip): ").strip()
        if entered:
            summary = entered

    updated_changelog = promote_unreleased_changelog(
        changelog_text,
        new_ver,
        today,
        summary=summary,
        override_notes=override_notes,
    )
    notes = extract_changelog_section(updated_changelog, new_ver)

    if not args.skip_checks:
        print("[1/4] Running pre-release standards & test gate...")
        _run_pre_release_checks()
    else:
        print("[1/4] Skipping pre-release checks (--skip-checks)")

    print(f"[2/4] Release plan: {current_ver} -> {new_ver} (tag {tag}, date {today})")
    print("Files to update: pyproject.toml, core/version.py, native/CMakeLists.txt, CHANGELOG.md, docs/release-banner.png")
    print("--- Release Notes Preview ---")
    print(notes)
    print("-----------------------------")

    if args.dry_run:
        print("[dry-run] No files modified, no commit or tag created.")
        return 0

    if not args.yes:
        reply = input(f"Proceed to update files, commit, and tag {tag}? [y/N]: ").strip().lower()
        if reply not in ("y", "yes"):
            print("Aborted.")
            return 1

    print("[3/4] Updating version files, CHANGELOG.md, and release banner...")
    write_versions(new_ver)
    CHANGELOG_PATH.write_text(updated_changelog, encoding="utf-8")
    _run([sys.executable, str(ROOT / "scripts" / "generate_release_banner.py"), "--version", new_ver])

    print(f"[4/4] Creating commit and tag {tag}...")
    stage_files = ["pyproject.toml", "core/version.py", "CHANGELOG.md", "docs/release-banner.png"]
    if (ROOT / "native" / "CMakeLists.txt").is_file():
        stage_files.append("native/CMakeLists.txt")
    _run(["git", "add", *stage_files])
    _run(["git", "commit", "-m", f"chore(release): release {tag}"])
    tag_message = f"Release {tag}\n\n{notes}"
    _run(["git", "tag", "-a", tag, "-m", tag_message])

    if args.push:
        branch = _run(["git", "rev-parse", "--abbrev-ref", "HEAD"], capture=True).stdout.strip()
        print(f"Pushing branch '{branch}' and tag '{tag}' to origin...")
        _run(["git", "push", "origin", branch])
        _run(["git", "push", "origin", tag])
    else:
        print(f"Release commit & tag {tag} created locally. Push when ready:")
        print(f"  git push origin HEAD && git push origin {tag}")
    return 0


def cmd_notes(args: argparse.Namespace) -> int:
    ver = normalize_version(args.tag)
    versions = read_versions()
    for fname, file_ver in versions.items():
        if file_ver != ver:
            raise RuntimeError(f"Version mismatch: {fname} has {file_ver}, expected {ver}")

    changelog_text = CHANGELOG_PATH.read_text(encoding="utf-8")
    notes = extract_changelog_section(changelog_text, ver)
    if not notes:
        raise ValueError(f"Release notes for {ver} in CHANGELOG.md are empty")

    if args.output:
        out_path = Path(args.output)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(notes + "\n", encoding="utf-8")
        print(f"Wrote release notes for v{ver} to {out_path}")
    else:
        print(notes)
    return 0


def _build_native_bundle(prebuilt_exe: str = "") -> Path:
    """Build or stage the native C++20 single-file MercyKPS.exe into dist/MercyKPS."""
    bundle_dir = ROOT / "dist" / "MercyKPS"
    if bundle_dir.exists():
        shutil.rmtree(bundle_dir)
    bundle_dir.mkdir(parents=True, exist_ok=True)

    if prebuilt_exe:
        exe_src = Path(prebuilt_exe)
        if not exe_src.is_absolute():
            exe_src = ROOT / exe_src
    else:
        native_build = ROOT / "native" / "build"
        print("Building native C++20 Release binary with CMake...")
        _run(["cmake", "-S", "native", "-B", str(native_build), "-A", "x64"])
        _run(["cmake", "--build", str(native_build), "--config", "Release"])
        _run(["ctest", "--test-dir", str(native_build), "-C", "Release", "--output-on-failure"])
        candidates = (
            native_build / "Release" / "MercyKPS.exe",
            native_build / "MercyKPS.exe",
        )
        exe_src = next((p for p in candidates if p.is_file()), candidates[0])

    if not exe_src.is_file():
        raise FileNotFoundError(f"Expected native executable not found: {exe_src}")

    size_bytes = exe_src.stat().st_size
    size_mb = size_bytes / (1024 * 1024)
    print(f"Native C++20 MercyKPS.exe size: {size_bytes:,} bytes ({size_mb:.3f} MB)")
    if size_bytes > NATIVE_MAX_EXE_BYTES:
        raise RuntimeError(
            f"Native executable exceeds 5 MB budget: {size_mb:.2f} MB ({exe_src})"
        )

    shutil.copy2(exe_src, bundle_dir / "MercyKPS.exe")
    return bundle_dir


def cmd_package(args: argparse.Namespace) -> int:
    ver = normalize_version(args.tag)
    versions = read_versions()
    for fname, file_ver in versions.items():
        if file_ver != ver:
            raise RuntimeError(f"Version mismatch: {fname} has {file_ver}, expected {ver}")

    out_dir = Path(args.out_dir)
    if out_dir.exists() and any(out_dir.iterdir()):
        if not args.clean_out:
            raise RuntimeError(
                f"Output directory {out_dir} is not empty. Clean it or pass --clean-out."
            )
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    backend = getattr(args, "backend", "native")
    if backend == "native":
        bundle_dir = _build_native_bundle(getattr(args, "prebuilt_exe", ""))
    else:
        dist_dir = ROOT / "dist"
        build_dir = ROOT / "build"
        spec_file = ROOT / "MercyKPS.spec"
        for tmp in (dist_dir, build_dir):
            if tmp.exists():
                shutil.rmtree(tmp)
        if spec_file.exists():
            spec_file.unlink()

        data_sep = ";" if os.name == "nt" else ":"
        icon_file = ROOT / "assets" / "icons" / "mercy_kps.ico"
        exclude_args: list[str] = []
        for mod in PYINSTALLER_EXCLUDES:
            exclude_args.extend(["--exclude-module", mod])
        pyinstaller_cmd = [
            sys.executable,
            "-m",
            "PyInstaller",
            "--noconfirm",
            "--clean",
            "--noupx",
            "--optimize",
            "1",
            "--windowed",
            "--onedir",
            "--name",
            "MercyKPS",
            *(["--icon", str(icon_file)] if icon_file.exists() else []),
            "--add-data",
            f"assets{data_sep}assets",
            *exclude_args,
            "main.py",
        ]
        print("Building standalone portable directory with PyInstaller (--onedir)...")
        _run(pyinstaller_cmd)

        exe_name = "MercyKPS.exe" if os.name == "nt" else "MercyKPS"
        bundle_dir = dist_dir / "MercyKPS"
        exe_path = bundle_dir / exe_name
        if not exe_path.exists():
            raise FileNotFoundError(f"Expected built executable not found: {exe_path}")

        before_b, after_b = prune_pyinstaller_bundle(bundle_dir)
        saved_mb = (before_b - after_b) / (1024 * 1024)
        print(
            f"Pruned bundle: {before_b / (1024 * 1024):.2f} MB -> {after_b / (1024 * 1024):.2f} MB "
            f"(saved {saved_mb:.2f} MB)"
        )

    zip_name = f"MercyKPS_{ver}_windows_x64_portable.zip"
    zip_path = out_dir / zip_name
    changelog_text = CHANGELOG_PATH.read_text(encoding="utf-8")
    notes = extract_changelog_section(changelog_text, ver)
    if not notes:
        raise ValueError(f"Release notes for {ver} in CHANGELOG.md are empty")
    release_notes_md = format_release_notes_markdown(ver, notes)
    notes_out_path = out_dir / "RELEASE_NOTES.md"
    notes_out_path.write_text(release_notes_md, encoding="utf-8")

    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
        for item in sorted(bundle_dir.rglob("*")):
            if item.is_file():
                rel = item.relative_to(bundle_dir).as_posix()
                zf.write(item, arcname=f"MercyKPS/{rel}")
        zf.writestr("MercyKPS/RELEASE_NOTES.md", release_notes_md)
        for doc_name in ("README.md", "LICENSE", "CHANGELOG.md"):
            doc_path = ROOT / doc_name
            if doc_path.exists():
                zf.write(doc_path, arcname=f"MercyKPS/{doc_name}")

    # Smoke-check required bundled files inside the portable ZIP
    required_suffixes = (
        ("MercyKPS/MercyKPS.exe", "MercyKPS/RELEASE_NOTES.md")
        if backend == "native"
        else (
            "assets/styles/dark_theme.qss",
            "assets/locales/zh_CN.json",
            "assets/locales/en_US.json",
            "assets/icons/mercy_kps.ico",
        )
    )
    with zipfile.ZipFile(zip_path, "r") as zf:
        names = zf.namelist()
    missing = [req for req in required_suffixes if not any(n.endswith(req) for n in names)]
    if missing:
        raise RuntimeError(f"Packaged ZIP is missing required assets: {', '.join(missing)}")

    artifacts: list[Path] = [zip_path]

    if not args.skip_installer:
        iscc = find_iscc()
        if iscc is not None:
            setup_path = build_windows_installer(ver, bundle_dir, out_dir, iscc)
            artifacts.append(setup_path)
        elif args.require_installer:
            raise RuntimeError(
                "Inno Setup compiler (iscc.exe) not found, but --require-installer was specified"
            )
        else:
            print("Inno Setup (iscc.exe) not found; skipping Windows installer build.")

    sums_path = write_sha256sums(out_dir, artifacts)
    verified = verify_sha256sums(out_dir)
    for fname, digest in verified:
        print(f"Packaged: {fname} (SHA-256: {digest})")
    print(f"Checksums written to: {sums_path}")
    return 0


def find_iscc() -> Path | None:
    """Locate Inno Setup command-line compiler (iscc.exe) on Windows."""
    from_path = shutil.which("iscc") or shutil.which("ISCC")
    if from_path:
        return Path(from_path)
    candidates = (
        Path(os.environ.get("ProgramFiles(x86)", "")) / "Inno Setup 6" / "ISCC.exe",
        Path(os.environ.get("ProgramFiles", "")) / "Inno Setup 6" / "ISCC.exe",
        Path(os.environ.get("LOCALAPPDATA", "")) / "Programs" / "Inno Setup 6" / "ISCC.exe",
    )
    for cand in candidates:
        if cand.is_file():
            return cand
    return None


def build_windows_installer(version: str, bundle_dir: Path, out_dir: Path, iscc: Path) -> Path:
    """Compile the Windows x64 Inno Setup installer from the PyInstaller --onedir bundle."""
    iss_path = ROOT / "scripts" / "installer.iss"
    if not iss_path.exists():
        raise FileNotFoundError(f"Missing Inno Setup script: {iss_path}")
    print("Building Windows x64 installer with Inno Setup...")
    _run(
        [
            str(iscc),
            f"/DMyAppVersion={version}",
            f"/DMySourceDir={bundle_dir.resolve()}",
            f"/DMyOutputDir={out_dir.resolve()}",
            f"/DMyRepoRoot={ROOT.resolve()}",
            str(iss_path),
        ]
    )
    setup_path = out_dir / f"MercyKPS_{version}_windows_x64_setup.exe"
    if not setup_path.exists():
        raise FileNotFoundError(f"Expected installer not found: {setup_path}")
    return setup_path


def cmd_verify(args: argparse.Namespace) -> int:
    verified = verify_sha256sums(Path(args.out_dir))
    for fname, digest in verified:
        print(f"OK  {digest}  {fname}")
    return 0


def cmd_banner(args: argparse.Namespace) -> int:
    cmd = [sys.executable, str(ROOT / "scripts" / "generate_release_banner.py")]
    if args.version:
        cmd.extend(["--version", normalize_version(args.version)])
    if args.output:
        cmd.extend(["--output", args.output])
    _run(cmd)
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="MercyKPS standardized release tool")
    sub = parser.add_subparsers(dest="command", required=True)

    p_prep = sub.add_parser("prepare", help="Validate, bump version, update CHANGELOG, commit & tag")
    p_prep.add_argument("version", help="Target SemVer version (e.g. 2.1.0)")
    p_prep.add_argument("--summary", default="", help="One-paragraph version overview inserted at top of release notes")
    p_prep.add_argument("--notes-file", default="", help="Optional Markdown file supplying release notes body")
    p_prep.add_argument("--dry-run", action="store_true", help="Preview release plan without writing files")
    p_prep.add_argument("--yes", action="store_true", help="Skip interactive confirmation")
    p_prep.add_argument("--push", action="store_true", help="Push branch and tag to origin after tagging")
    p_prep.add_argument("--allow-dirty", action="store_true", help="Allow uncommitted changes in working tree")
    p_prep.add_argument("--skip-checks", action="store_true", help="Skip pre-release standards & test gate")
    p_prep.set_defaults(func=cmd_prepare)

    p_notes = sub.add_parser("notes", help="Validate version match and extract CHANGELOG release notes")
    p_notes.add_argument("tag", help="Version or tag (e.g. v2.0.0 or 2.0.0)")
    p_notes.add_argument("output", nargs="?", help="Optional output markdown file path")
    p_notes.set_defaults(func=cmd_notes)

    p_pkg = sub.add_parser("package", help="Build Windows portable ZIP, installer EXE, and SHA256SUMS.txt")
    p_pkg.add_argument("tag", help="Version or tag (e.g. v3.0.0)")
    p_pkg.add_argument("--backend", choices=("native", "python"), default="native", help="Build backend (default: native C++20)")
    p_pkg.add_argument("--prebuilt-exe", default="", help="Optional path to a prebuilt native MercyKPS.exe")
    p_pkg.add_argument("--out-dir", default="release-packages", help="Output directory for release artifacts")
    p_pkg.add_argument("--clean-out", action="store_true", help="Clean output directory if non-empty")
    p_pkg.add_argument("--require-installer", action="store_true", help="Fail if Inno Setup is unavailable")
    p_pkg.add_argument("--skip-installer", action="store_true", help="Build portable ZIP only")
    p_pkg.set_defaults(func=cmd_package)

    p_ver = sub.add_parser("verify", help="Verify SHA256SUMS.txt inside an artifact directory")
    p_ver.add_argument("out_dir", help="Directory containing SHA256SUMS.txt and artifacts")
    p_ver.set_defaults(func=cmd_verify)

    p_ban = sub.add_parser("banner", help="Generate dynamic-version Release banner PNG")
    p_ban.add_argument("version", nargs="?", default="", help="Optional SemVer version (defaults to core/version.py)")
    p_ban.add_argument("--output", default="", help="Optional output PNG path (defaults to docs/release-banner.png)")
    p_ban.set_defaults(func=cmd_banner)

    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        return args.func(args)
    except Exception as exc:
        print(f"Release error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
