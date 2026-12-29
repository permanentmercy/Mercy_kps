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
RELEASE_BANNER_URL_TEMPLATE = (
    "https://raw.githubusercontent.com/permanentmercy/Mercy_kps/v{version}/docs/release-banner.png"
)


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
    return {
        "pyproject.toml": m_py.group(1),
        "core/version.py": m_ver.group(1),
    }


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
    print("Files to update: pyproject.toml, core/version.py, CHANGELOG.md, docs/release-banner.png")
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
    _run(["git", "add", "pyproject.toml", "core/version.py", "CHANGELOG.md", "docs/release-banner.png"])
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
    pyinstaller_cmd = [
        sys.executable,
        "-m",
        "PyInstaller",
        "--noconfirm",
        "--clean",
        "--windowed",
        "--onedir",
        "--name",
        "MercyKPS",
        *(["--icon", str(icon_file)] if icon_file.exists() else []),
        "--add-data",
        f"assets{data_sep}assets",
        "main.py",
    ]
    print("Building standalone portable directory with PyInstaller (--onedir)...")
    _run(pyinstaller_cmd)

    exe_name = "MercyKPS.exe" if os.name == "nt" else "MercyKPS"
    bundle_dir = dist_dir / "MercyKPS"
    exe_path = bundle_dir / exe_name
    if not exe_path.exists():
        raise FileNotFoundError(f"Expected built executable not found: {exe_path}")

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

    # Smoke-check required bundled runtime assets inside the portable ZIP
    required_suffixes = (
        "assets/styles/dark_theme.qss",
        "assets/locales/zh_CN.json",
        "assets/locales/en_US.json",
        "assets/icons/mercy_kps.ico",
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
    p_pkg.add_argument("tag", help="Version or tag (e.g. v2.0.0)")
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
