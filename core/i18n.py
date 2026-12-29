"""
core/i18n.py
External JSON locale catalog loader with dynamic discovery, fallback resolution,
safe placeholder interpolation, and Qt system dialog translation.
"""
from __future__ import annotations

import json
from pathlib import Path
from typing import Any

from core.logger import get_logger
from core.paths import get_resource_path

logger = get_logger("i18n")

DEFAULT_LOCALE = "zh_CN"
FALLBACK_LOCALE = "en_US"


class Trans:
    LANGUAGES: list[str] = [DEFAULT_LOCALE, FALLBACK_LOCALE]

    _current_lang: str = DEFAULT_LOCALE
    _loaded: bool = False
    _catalogs: dict[str, dict[str, str]] = {}
    _meta: dict[str, dict[str, Any]] = {}
    _qt_translator: Any = None

    @classmethod
    def _locales_dir(cls) -> Path:
        return get_resource_path("assets/locales")

    @classmethod
    def reload(cls, locales_dir: Path | None = None) -> None:
        """Scan and load all JSON locale catalogs from assets/locales/."""
        base_dir = locales_dir or cls._locales_dir()
        catalogs: dict[str, dict[str, str]] = {}
        meta_map: dict[str, dict[str, Any]] = {}

        if base_dir.exists() and base_dir.is_dir():
            for path in sorted(base_dir.glob("*.json")):
                try:
                    raw = json.loads(path.read_text(encoding="utf-8"))
                except Exception as exc:
                    logger.error("Failed to load locale file '%s': %s", path.name, exc)
                    continue

                if not isinstance(raw, dict):
                    continue

                meta = raw.get("_meta") if isinstance(raw.get("_meta"), dict) else {}
                messages = raw.get("messages") if isinstance(raw.get("messages"), dict) else raw
                code = str(meta.get("code") or path.stem).strip()
                if not code:
                    continue

                catalogs[code] = {
                    str(k): str(v)
                    for k, v in messages.items()
                    if not str(k).startswith("_")
                }
                meta_map[code] = {
                    "code": code,
                    "name": str(meta.get("name") or code),
                    "native_name": str(meta.get("native_name") or code),
                    "qt_translator": str(meta.get("qt_translator") or ""),
                    "fallback": str(meta.get("fallback") or FALLBACK_LOCALE),
                    "order": int(meta.get("order", 100)),
                }

        ordered_codes = sorted(
            catalogs.keys(),
            key=lambda code: (meta_map[code]["order"], code),
        )
        cls._catalogs = catalogs
        cls._meta = meta_map
        cls.LANGUAGES = ordered_codes or [DEFAULT_LOCALE, FALLBACK_LOCALE]
        cls._loaded = True

        if cls._current_lang not in cls._catalogs and cls.LANGUAGES:
            cls._current_lang = cls.LANGUAGES[0]

    @classmethod
    def _ensure_loaded(cls) -> None:
        if not cls._loaded:
            cls.reload()

    @classmethod
    def available_languages(cls) -> list[str]:
        cls._ensure_loaded()
        return list(cls.LANGUAGES)

    @classmethod
    def all_catalogs(cls) -> dict[str, dict[str, str]]:
        cls._ensure_loaded()
        return {code: dict(msgs) for code, msgs in cls._catalogs.items()}

    @classmethod
    def get_locale_meta(cls, lang: str | None = None) -> dict[str, Any]:
        cls._ensure_loaded()
        code = lang or cls._current_lang
        return dict(cls._meta.get(code, {"code": code, "name": code, "native_name": code}))

    @classmethod
    def set_language(cls, lang: str) -> None:
        cls._ensure_loaded()
        if lang not in cls._catalogs:
            logger.warning("Unknown locale '%s', keeping '%s'", lang, cls._current_lang)
            return

        cls._current_lang = lang
        from PyQt6.QtCore import QLibraryInfo, QTranslator
        from PyQt6.QtWidgets import QApplication

        app = QApplication.instance()
        if app is None:
            return

        if cls._qt_translator is not None:
            app.removeTranslator(cls._qt_translator)
            cls._qt_translator = None

        qt_qm = cls._meta.get(lang, {}).get("qt_translator", "")
        if qt_qm:
            translator = QTranslator()
            qt_translations_path = QLibraryInfo.path(QLibraryInfo.LibraryPath.TranslationsPath)
            if translator.load(qt_qm, qt_translations_path):
                app.installTranslator(translator)
                cls._qt_translator = translator

    @classmethod
    def get_language(cls) -> str:
        cls._ensure_loaded()
        return cls._current_lang

    @classmethod
    def _resolve_chain(cls, lang: str) -> list[str]:
        chain: list[str] = []
        seen: set[str] = set()
        cursor: str | None = lang
        while cursor and cursor not in seen:
            seen.add(cursor)
            chain.append(cursor)
            cursor = cls._meta.get(cursor, {}).get("fallback") or None
        for extra in (FALLBACK_LOCALE, DEFAULT_LOCALE):
            if extra not in seen:
                chain.append(extra)
                seen.add(extra)
        return chain

    @classmethod
    def t(cls, key: str, default: str = "", **kwargs: Any) -> str:
        cls._ensure_loaded()
        template: str | None = None
        for code in cls._resolve_chain(cls._current_lang):
            catalog = cls._catalogs.get(code)
            if catalog and key in catalog:
                template = catalog[key]
                break

        if template is None:
            template = default or key

        if kwargs:
            try:
                return template.format(**kwargs)
            except Exception as exc:
                logger.warning("Failed to format i18n key '%s': %s", key, exc)
        return template
