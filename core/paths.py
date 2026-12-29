import sys
from pathlib import Path


def get_app_dir() -> Path:
    """Return the writable application root directory (works in dev & PyInstaller)."""
    if getattr(sys, "frozen", False):
        return Path(sys.executable).resolve().parent
    return Path(__file__).resolve().parent.parent


def get_resource_path(rel_path: str) -> Path:
    """Resolve bundled read-only asset path (supports PyInstaller _MEIPASS)."""
    base = Path(getattr(sys, "_MEIPASS", get_app_dir()))
    candidate = base / rel_path
    if candidate.exists():
        return candidate
    return get_app_dir() / rel_path


def get_data_path(rel_path: str) -> Path:
    """Resolve mutable user data path relative to the app root."""
    return get_app_dir() / rel_path


def qss_asset_url(rel_path: str) -> str:
    """Return a forward-slash path string safe for Qt QSS url(...)."""
    return get_resource_path(rel_path).as_posix()
