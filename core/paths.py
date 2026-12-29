import os
import sys
import tempfile
from pathlib import Path

_cached_data_dir: Path | None = None


def get_app_dir() -> Path:
    """Return the application root directory (works in dev & PyInstaller)."""
    if getattr(sys, "frozen", False):
        return Path(sys.executable).resolve().parent
    return Path(__file__).resolve().parent.parent


def is_path_writable(directory: Path) -> bool:
    """Probe whether a directory can be created and written to by the current user."""
    try:
        directory.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=directory, prefix=".mercykps_probe_", delete=True):
            return True
    except OSError:
        return False


def get_data_dir() -> Path:
    """Return writable user data directory (portable app dir, with LOCALAPPDATA fallback)."""
    global _cached_data_dir
    if _cached_data_dir is not None:
        return _cached_data_dir

    app_dir = get_app_dir()
    if is_path_writable(app_dir):
        _cached_data_dir = app_dir
        return _cached_data_dir

    local_app_data = os.environ.get("LOCALAPPDATA")
    fallback = (Path(local_app_data) / "MercyKPS") if local_app_data else (Path.home() / ".mercy_kps")
    fallback.mkdir(parents=True, exist_ok=True)
    _cached_data_dir = fallback
    return _cached_data_dir


def get_resource_path(rel_path: str) -> Path:
    """Resolve bundled read-only asset path (supports PyInstaller _MEIPASS)."""
    base = Path(getattr(sys, "_MEIPASS", get_app_dir()))
    candidate = base / rel_path
    if candidate.exists():
        return candidate
    return get_app_dir() / rel_path


def get_data_path(rel_path: str) -> Path:
    """Resolve mutable user data path (portable root or LOCALAPPDATA fallback)."""
    return get_data_dir() / rel_path


def qss_asset_url(rel_path: str) -> str:
    """Return a forward-slash path string safe for Qt QSS url(...)."""
    return get_resource_path(rel_path).as_posix()
