import datetime as dt
import json
import os
import shutil
import tempfile
from pathlib import Path
from core.logger import get_logger
from core.paths import get_data_path

logger = get_logger("config")


def _atomic_write_json(path: Path, payload: dict) -> None:
    """Write JSON atomically via temp file + fsync + os.replace to prevent corruption."""
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp_path: Path | None = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="w",
            encoding="utf-8",
            dir=path.parent,
            prefix=f".{path.name}.",
            suffix=".tmp",
            delete=False,
        ) as f:
            tmp_path = Path(f.name)
            json.dump(payload, f, indent=2, ensure_ascii=False)
            f.flush()
            os.fsync(f.fileno())
        os.replace(tmp_path, path)
    except Exception:
        if tmp_path is not None:
            tmp_path.unlink(missing_ok=True)
        raise


def _backup_corrupt_file(path: Path) -> Path | None:
    """Preserve a corrupted config file before falling back to defaults."""
    if not path.exists():
        return None
    stamp = dt.datetime.now().strftime("%Y%m%d_%H%M%S")
    backup = path.with_name(f"{path.name}.corrupt.{stamp}")
    try:
        shutil.copy2(path, backup)
        logger.warning("Backed up corrupted config '%s' to '%s'", path.name, backup.name)
        return backup
    except Exception as exc:
        logger.error("Failed to back up corrupted config '%s': %s", path.name, exc)
        return None


class ConfigManager:
    PATH = get_data_path("setting.json")
    SETTINGS_DIR = get_data_path("settings")

    _config = None
    _profile_missing_alert = False

    @classmethod
    def resolve_profile_path(cls, profile_str: str) -> Path:
        p = Path(profile_str)
        if p.is_absolute():
            return p
        return cls.PATH.parent / p

    @classmethod
    def load(cls, force=False) -> dict:
        if cls._config is None or force:
            cls._profile_missing_alert = False

            if not cls.SETTINGS_DIR.exists():
                cls.SETTINGS_DIR.mkdir(parents=True, exist_ok=True)
            if cls.PATH.exists():
                try:
                    with open(cls.PATH, "r", encoding="utf-8") as f:
                        cls._config = json.load(f)
                except Exception as e:
                    logger.error("Failed to load app config: %s", e)
                    _backup_corrupt_file(cls.PATH)
                    cls._config = cls.default_app_config()
            else:
                cls._config = cls.default_app_config()

            # Ensure essential defaults exist
            defaults = cls.default_app_config()
            for k, v in defaults.items():
                if k not in cls._config:
                    cls._config[k] = v
                elif isinstance(v, dict) and isinstance(cls._config[k], dict):
                    for sub_k, sub_v in v.items():
                        cls._config[k].setdefault(sub_k, sub_v)

            # Handle Profile / Keys
            last_profile = cls._config.get("last_profile", "settings/default.json")
            profile_path = cls.resolve_profile_path(last_profile)

            profile_version = 1
            if profile_path.exists():
                try:
                    with open(profile_path, "r", encoding="utf-8") as f:
                        profile_data = json.load(f)
                        cls._config["keys"] = profile_data.get("keys", [])
                        profile_version = profile_data.get("version", 1)
                except Exception as e:
                    logger.error("Failed to load profile '%s': %s", profile_path.name, e)
                    _backup_corrupt_file(profile_path)
                    cls._config["keys"] = cls.default_keys()
            else:
                available_profiles = list(cls.SETTINGS_DIR.glob("*.json"))
                if not available_profiles:
                    default_profile = cls.SETTINGS_DIR / "default.json"
                    cls._config["last_profile"] = "settings/default.json"
                    cls._config["keys"] = cls.default_keys()
                    profile_version = 2
                    _atomic_write_json(default_profile, {"version": 2, "keys": cls._config["keys"]})
                else:
                    cls._profile_missing_alert = True
                    cls._config["keys"] = []

            # Convert pixel coordinates to grid index if needed
            grid_size = cls._config.setdefault("display_window", {}).setdefault("grid_size", 2)
            if grid_size > 50:
                grid_size = 2
                cls._config["display_window"]["grid_size"] = 2

            if profile_version < 2:
                for k in cls._config.get("keys", []):
                    if grid_size > 0 and (k.get("x", 0) > 30 or k.get("y", 0) > 30):
                        k["x"] = int(round(k.get("x", 0) / (60 / grid_size)))
                        k["y"] = int(round(k.get("y", 0) / (60 / grid_size)))
            else:
                for k in cls._config.get("keys", []):
                    if grid_size > 0 and k.get("x", 0) == 50 and k.get("y", 0) == 200:
                        k["x"] = int(round(50 / (60 / grid_size)))
                        k["y"] = int(round(200 / (60 / grid_size)))

            cls._config["profile_version"] = 2

            # Persist only if profile wasn't missing (avoid overwriting a missing profile path)
            cls.save(cls._config, save_profile=not cls._profile_missing_alert)

            from core.i18n import Trans
            Trans.set_language(cls._config.get("language", "zh_CN"))

        return cls._config

    @classmethod
    def save(cls, config: dict = None, save_profile: bool = True):
        if config is not None:
            cls._config = config
        if cls._config is None:
            cls._config = cls.default_app_config()
            cls._config["keys"] = cls.default_keys()

        app_config = {k: v for k, v in cls._config.items() if k not in ("keys", "profile_version")}
        keys_config = {
            "version": cls._config.get("profile_version", 2),
            "keys": cls._config.get("keys", []),
        }

        try:
            _atomic_write_json(cls.PATH, app_config)
        except Exception as e:
            logger.error("Failed to save app config: %s", e)

        if save_profile:
            profile_path = cls.resolve_profile_path(app_config.get("last_profile", "settings/default.json"))
            try:
                _atomic_write_json(profile_path, keys_config)
            except Exception as e:
                logger.error("Failed to save profile config '%s': %s", profile_path.name, e)

    @classmethod
    def get_current_profile_name(cls) -> str:
        cfg = cls.load()
        last_profile = cfg.get("last_profile", "settings/default.json")
        return Path(last_profile).stem

    @classmethod
    def default_app_config(cls) -> dict:
        return {
            "version": "1.0",
            "language": "zh_CN",
            "enable_listener": True,
            "display_window": {
                "x": 100, "y": 100,
                "width": 1000, "height": 600,
                "monitor": 0,
                "background_color": [0, 0, 0, 0],
                "grid_visible": True,
                "grid_size": 2,
                "grid_color": [255, 255, 255, 26],
                "click_through": False,
                "text_offset_y": 0,
                "counter_offset_y": 20,
                "editor_key_size": 60,
                "key_spacing": 0,
            },
            "rain": {
                "enabled": True,
                "direction": "up",
                "speed_up": 6,
                "grow_speed": 6,
                "fade_speed": 0.018,
                "fade_enabled": True,
                "color_link": True,
            },
            "associated_startup_enabled": False,
            "associated_app_path": "",
            "associated_app_paths": [],
            "autostart_enabled": False,
            "check_updates_on_startup": True,
            "ignored_update_version": "",
            "last_profile": "settings/default.json",
        }

    @classmethod
    def default_keys(cls) -> list:
        return [
            {
                "id": "key_001",
                "key_code": "a",
                "display_name": "A",
                "x": 2, "y": 7,
                "width": 60, "height": 60,
                "bg_color": [240, 240, 245, 60],
                "border_color": [255, 255, 255, 255],
                "border_width": 2,
                "text_color": [255, 255, 255, 220],
                "font_size": 16,
                "font_bold": True,
                "corner_radius": 10,
                "press_scale": 0.92,
                "show_counter": False,
                "counter_size": 14,
                "counter_offset_x": 0,
                "counter_offset_y": 20,
                "text_offset_y": 0,
                "counter": 0,
                "counter_autofit": False,
                "rain_color": [255, 255, 255, 160],
            }
        ]
