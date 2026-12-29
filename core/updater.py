"""
core/updater.py
GitHub Release update checker, SHA-256 verified downloader, and Windows portable self-updater.
"""
from __future__ import annotations

from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import urllib.error
import urllib.request
import zipfile

from PyQt6.QtCore import QThread, pyqtSignal

from core.logger import get_logger
from core.version import __version__

logger = get_logger("updater")

GITHUB_REPO = "permanentmercy/Mercy_kps"
GITHUB_LATEST_RELEASE_API = f"https://api.github.com/repos/{GITHUB_REPO}/releases/latest"
GITHUB_RELEASES_URL = f"https://github.com/{GITHUB_REPO}/releases"

_SEMVER_RE = re.compile(
    r"^\s*[vV]?(\d+(?:\.\d+)*)(?:-([0-9A-Za-z.-]+))?(?:\+[0-9A-Za-z.-]+)?\s*$"
)
_SHA256_LINE_RE = re.compile(r"^([0-9a-fA-F]{64})\s+\*?(.+?)\s*$")


class UpdateError(RuntimeError):
    """Raised when checking, downloading, or verifying a release fails."""


@dataclass(frozen=True)
class ReleaseInfo:
    version: str
    tag_name: str
    name: str
    body: str
    html_url: str
    published_at: str
    download_url: str = ""
    asset_name: str = ""
    asset_size: int = 0
    sha256_url: str = ""


def normalize_version(raw: str) -> str:
    text = (raw or "").strip()
    if text.startswith(("v", "V")):
        text = text[1:]
    return text.strip()


def parse_version(raw: str) -> tuple[tuple[int, ...], int, tuple[tuple[int, int | str], ...]]:
    """Parse a SemVer-like string into a comparable tuple.

    Stable releases sort after prereleases of the same numeric version:
    2.2.0 > 2.2.0-rc.1 > 2.1.1.
    """
    match = _SEMVER_RE.match(raw or "")
    if not match:
        return ((0, 0, 0), 0, ())
    core_parts = tuple(int(part) for part in match.group(1).split("."))
    while len(core_parts) < 3:
        core_parts = core_parts + (0,)
    prerelease_str = match.group(2)
    if not prerelease_str:
        return (core_parts, 1, ())
    pre_parts: list[tuple[int, int | str]] = []
    for token in prerelease_str.split("."):
        if token.isdigit():
            pre_parts.append((0, int(token)))
        else:
            pre_parts.append((1, token.lower()))
    return (core_parts, 0, tuple(pre_parts))


def is_newer_version(latest: str, current: str = __version__) -> bool:
    return parse_version(latest) > parse_version(current)


def should_notify_update(
    release_version: str,
    current_version: str = __version__,
    ignored_version: str = "",
    *,
    force: bool = False,
) -> bool:
    if not is_newer_version(release_version, current_version):
        return False
    if force:
        return True
    return normalize_version(ignored_version) != normalize_version(release_version)


def _select_release_assets(assets: list[dict]) -> tuple[dict | None, str]:
    best_asset: dict | None = None
    best_score = -1
    sha256_url = ""

    for asset in assets:
        if not isinstance(asset, dict):
            continue
        name = str(asset.get("name", ""))
        url = str(asset.get("browser_download_url", ""))
        lower = name.lower()
        if not name or not url:
            continue

        if lower in ("sha256sums.txt", "sha256sums", "checksums.txt"):
            sha256_url = url
            continue

        score = -1
        if lower.endswith(".zip"):
            score = 10
            if "windows" in lower or "win" in lower:
                score += 5
            if "portable" in lower:
                score += 5
            if "x64" in lower or "amd64" in lower:
                score += 2
        elif lower.endswith(".exe"):
            score = 5

        if score > best_score:
            best_score = score
            best_asset = asset

    return best_asset, sha256_url


def parse_release_payload(payload: dict) -> ReleaseInfo:
    if not isinstance(payload, dict):
        raise UpdateError("Invalid release metadata")

    tag_name = str(payload.get("tag_name") or "").strip()
    version = normalize_version(tag_name)
    if not version:
        raise UpdateError("Release tag is missing")

    name = str(payload.get("name") or tag_name).strip()
    body = str(payload.get("body") or "").strip()
    html_url = str(payload.get("html_url") or GITHUB_RELEASES_URL).strip()
    published_at = str(payload.get("published_at") or "").strip()

    assets = payload.get("assets") or []
    best_asset, sha256_url = _select_release_assets(assets if isinstance(assets, list) else [])

    download_url = ""
    asset_name = ""
    asset_size = 0
    if best_asset is not None:
        download_url = str(best_asset.get("browser_download_url") or "")
        asset_name = str(best_asset.get("name") or "")
        try:
            asset_size = int(best_asset.get("size") or 0)
        except (TypeError, ValueError):
            asset_size = 0

    return ReleaseInfo(
        version=version,
        tag_name=tag_name,
        name=name,
        body=body,
        html_url=html_url,
        published_at=published_at,
        download_url=download_url,
        asset_name=asset_name,
        asset_size=asset_size,
        sha256_url=sha256_url,
    )


def parse_sha256sums(content: str, asset_name: str) -> str | None:
    target = Path(asset_name).name.lower()
    for line in (content or "").splitlines():
        match = _SHA256_LINE_RE.match(line.strip())
        if not match:
            continue
        digest, fname = match.group(1).lower(), Path(match.group(2)).name.lower()
        if fname == target:
            return digest
    return None


def _build_request(url: str, accept: str = "application/vnd.github+json") -> urllib.request.Request:
    return urllib.request.Request(
        url,
        headers={
            "Accept": accept,
            "User-Agent": f"MercyKPS/{__version__}",
        },
    )


def fetch_latest_release(repo: str = GITHUB_REPO, timeout: float = 10.0) -> ReleaseInfo | None:
    """Fetch the latest published GitHub Release.

    Returns None if the repository has no published releases yet (HTTP 404).
    """
    api_url = f"https://api.github.com/repos/{repo}/releases/latest"
    req = _build_request(api_url)
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            raw = resp.read().decode("utf-8", errors="replace")
    except urllib.error.HTTPError as exc:
        if exc.code == 404:
            logger.info("No published GitHub release found for %s", repo)
            return None
        logger.warning("GitHub release check HTTP error: %s", exc.code)
        raise UpdateError(f"HTTP {exc.code}") from exc
    except urllib.error.URLError as exc:
        logger.warning("GitHub release check network error: %s", exc.reason)
        raise UpdateError(str(exc.reason)) from exc
    except TimeoutError as exc:
        logger.warning("GitHub release check timed out")
        raise UpdateError("Request timed out") from exc
    except Exception as exc:
        logger.warning("GitHub release check failed: %s", exc)
        raise UpdateError(str(exc)) from exc

    try:
        payload = json.loads(raw)
    except json.JSONDecodeError as exc:
        logger.warning("Invalid GitHub release JSON: %s", exc)
        raise UpdateError("Invalid JSON response") from exc

    if payload.get("draft") or payload.get("prerelease"):
        return None
    return parse_release_payload(payload)


def verify_file_sha256(file_path: Path, expected_digest: str) -> bool:
    hasher = hashlib.sha256()
    with open(file_path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            hasher.update(chunk)
    return hasher.hexdigest().lower() == expected_digest.strip().lower()


def download_release_asset(
    release: ReleaseInfo,
    dest_dir: Path,
    progress_cb=None,
    status_cb=None,
    cancel_event: threading.Event | None = None,
    timeout: float = 20.0,
) -> Path:
    """Download a release asset and verify SHA-256 when SHA256SUMS.txt is published."""
    if not release.download_url:
        raise UpdateError("No downloadable asset in this release")
    if not release.download_url.lower().startswith("https://"):
        raise UpdateError("Update asset URL must use HTTPS")

    dest_dir.mkdir(parents=True, exist_ok=True)
    filename = Path(release.asset_name or "MercyKPS_update.zip").name
    dest_path = dest_dir / filename

    if status_cb:
        status_cb("downloading")

    req = _build_request(release.download_url, accept="application/octet-stream")
    downloaded = 0
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            total = release.asset_size
            header_len = resp.headers.get("Content-Length")
            if header_len and header_len.isdigit():
                total = int(header_len)

            with open(dest_path, "wb") as out:
                while True:
                    if cancel_event is not None and cancel_event.is_set():
                        raise UpdateError("cancelled")
                    chunk = resp.read(65536)
                    if not chunk:
                        break
                    out.write(chunk)
                    downloaded += len(chunk)
                    if progress_cb:
                        progress_cb(downloaded, total)
    except UpdateError:
        dest_path.unlink(missing_ok=True)
        raise
    except Exception as exc:
        dest_path.unlink(missing_ok=True)
        logger.warning("Update download failed: %s", exc)
        raise UpdateError(str(exc)) from exc

    if release.sha256_url:
        if status_cb:
            status_cb("verifying")
        if not release.sha256_url.lower().startswith("https://"):
            dest_path.unlink(missing_ok=True)
            raise UpdateError("Checksum URL must use HTTPS")
        try:
            sum_req = _build_request(release.sha256_url, accept="text/plain")
            with urllib.request.urlopen(sum_req, timeout=timeout) as resp:
                sums_text = resp.read().decode("utf-8", errors="replace")
        except Exception as exc:
            dest_path.unlink(missing_ok=True)
            logger.warning("SHA-256 verification fetch failed: %s", exc)
            raise UpdateError(f"Failed to verify SHA-256 checksum: {exc}") from exc

        expected = parse_sha256sums(sums_text, filename)
        if not expected:
            dest_path.unlink(missing_ok=True)
            logger.warning("SHA-256 entry missing for %s", filename)
            raise UpdateError(f"SHA-256 checksum entry missing for {filename}")
        if not verify_file_sha256(dest_path, expected):
            dest_path.unlink(missing_ok=True)
            raise UpdateError("SHA-256 checksum mismatch")

    return dest_path


def extract_executable_from_zip(
    zip_path: Path,
    extract_dir: Path,
    exe_name: str = "MercyKPS.exe",
) -> Path:
    """Safely extract a portable release ZIP and locate the main executable."""
    extract_dir.mkdir(parents=True, exist_ok=True)
    root_resolved = extract_dir.resolve()
    exe_target = exe_name.lower()
    found_exact: Path | None = None
    found_fallback: Path | None = None

    with zipfile.ZipFile(zip_path, "r") as zf:
        for member in zf.infolist():
            member_path = (extract_dir / member.filename).resolve()
            try:
                member_path.relative_to(root_resolved)
            except ValueError as exc:
                logger.warning("Blocked unsafe archive member: %s", member.filename)
                raise UpdateError("Unsafe archive path detected") from exc

            if member.is_dir():
                member_path.mkdir(parents=True, exist_ok=True)
                continue

            member_path.parent.mkdir(parents=True, exist_ok=True)
            with zf.open(member, "r") as src, open(member_path, "wb") as dst:
                shutil.copyfileobj(src, dst)

            lower_name = member_path.name.lower()
            if lower_name == exe_target:
                found_exact = member_path
            elif lower_name.endswith(".exe") and found_fallback is None:
                found_fallback = member_path

    exe_path = found_exact or found_fallback
    if exe_path is None or not exe_path.exists():
        raise UpdateError("Executable not found in update archive")
    return exe_path


def is_frozen_app() -> bool:
    return bool(getattr(sys, "frozen", False))


def launch_windows_self_update(
    staged_exe: Path,
    target_exe: Path,
    pid: int,
    staging_root: Path | None = None,
) -> Path:
    """Spawn a detached Windows batch helper that replaces target_exe after pid exits."""
    if sys.platform != "win32":
        raise UpdateError("Self-update is only supported on Windows")

    script_dir = Path(tempfile.gettempdir())
    script_path = script_dir / f"mercykps_update_{pid}.cmd"
    cleanup_dir = str(staging_root) if staging_root is not None else ""
    src_dir = staged_exe.parent
    dst_dir = target_exe.parent
    is_onedir = (src_dir / "_internal").is_dir()

    lines = [
        "@echo off",
        "chcp 65001 >nul",
        "setlocal enableextensions",
        f'set "PID={pid}"',
        f'set "SRC={staged_exe}"',
        f'set "SRC_DIR={src_dir}"',
        f'set "DST={target_exe}"',
        f'set "DST_DIR={dst_dir}"',
        f'set "BAK={target_exe}.bak"',
        f'set "STAGE={cleanup_dir}"',
        "set /a TRIES=0",
        ":waitloop",
        'tasklist /FI "PID eq %PID%" 2>nul | find "%PID%" >nul',
        "if not errorlevel 1 (",
        "  set /a TRIES+=1",
        "  if %TRIES% GEQ 60 goto :end",
        "  timeout /t 1 /nobreak >nul",
        "  goto :waitloop",
        ")",
        "timeout /t 1 /nobreak >nul",
    ]
    if is_onedir:
        # Preserve mutable user data files while updating the portable directory
        lines += [
            'robocopy "%SRC_DIR%" "%DST_DIR%" /E /R:3 /W:1 /XF "setting.json" "mercy_kps.log" "crash.txt" /XD "settings" "logs" >nul 2>&1',
            "if %ERRORLEVEL% GEQ 8 goto :restart",
        ]
    else:
        lines += [
            'if exist "%BAK%" del /f /q "%BAK%" >nul 2>&1',
            'move /y "%DST%" "%BAK%" >nul 2>&1',
            'copy /y "%SRC%" "%DST%" >nul 2>&1',
            "if errorlevel 1 (",
            '  if exist "%BAK%" move /y "%BAK%" "%DST%" >nul 2>&1',
            "  goto :restart",
            ")",
            'if exist "%BAK%" del /f /q "%BAK%" >nul 2>&1',
        ]
    lines += [
        ":restart",
        'start "" "%DST%"',
        ":end",
        'if not "%STAGE%"=="" rmdir /s /q "%STAGE%" >nul 2>&1',
        'del /f /q "%~f0" >nul 2>&1',
    ]
    script_path.write_text("\r\n".join(lines) + "\r\n", encoding="utf-8")

    creation_flags = (
        getattr(subprocess, "CREATE_NO_WINDOW", 0x08000000)
        | getattr(subprocess, "DETACHED_PROCESS", 0x00000008)
    )
    subprocess.Popen(
        ["cmd.exe", "/c", str(script_path)],
        creationflags=creation_flags,
        close_fds=True,
    )
    logger.info("Launched Windows self-update helper: %s", script_path)
    return script_path


class UpdateCheckWorker(QThread):
    finished_check = pyqtSignal(object, str)

    def __init__(self, repo: str = GITHUB_REPO, timeout: float = 10.0, parent=None):
        super().__init__(parent)
        self._repo = repo
        self._timeout = timeout

    def run(self):
        try:
            release = fetch_latest_release(repo=self._repo, timeout=self._timeout)
            self.finished_check.emit(release, "")
        except Exception as exc:
            logger.warning("Update check failed: %s", exc)
            self.finished_check.emit(None, str(exc))


class UpdateDownloadWorker(QThread):
    progress = pyqtSignal(int, int)
    status_changed = pyqtSignal(str)
    finished_download = pyqtSignal(str, str, str)

    def __init__(self, release: ReleaseInfo, parent=None):
        super().__init__(parent)
        self._release = release
        self._cancel_event = threading.Event()

    def request_cancel(self) -> None:
        self._cancel_event.set()

    def run(self):
        staging_root = Path(tempfile.mkdtemp(prefix="mercykps_update_"))
        try:
            asset_path = download_release_asset(
                self._release,
                staging_root,
                progress_cb=lambda done, total: self.progress.emit(done, total),
                status_cb=lambda phase: self.status_changed.emit(phase),
                cancel_event=self._cancel_event,
            )

            if is_frozen_app() and asset_path.suffix.lower() == ".zip":
                self.status_changed.emit("extracting")
                exe_path = extract_executable_from_zip(asset_path, staging_root / "extracted")
                self.finished_download.emit(str(exe_path), str(staging_root), "")
            else:
                self.finished_download.emit(str(asset_path), str(staging_root), "")
        except UpdateError as exc:
            logger.warning("Update aborted: %s", exc)
            shutil.rmtree(staging_root, ignore_errors=True)
            self.finished_download.emit("", "", str(exc))
        except Exception as exc:
            shutil.rmtree(staging_root, ignore_errors=True)
            logger.error("Unexpected update download error: %s", exc)
            self.finished_download.emit("", "", str(exc))
