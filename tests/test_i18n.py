import json
from pathlib import Path
import string
import tempfile
import unittest

from core.i18n import Trans


def _extract_format_fields(text: str) -> set[str]:
    formatter = string.Formatter()
    return {field_name for _, field_name, _, _ in formatter.parse(text) if field_name is not None}


class I18nCatalogTests(unittest.TestCase):
    def setUp(self):
        self._orig_lang = Trans.get_language()
        Trans.reload()

    def tearDown(self):
        Trans.reload()
        Trans.set_language(self._orig_lang)

    def test_locale_files_have_identical_keys_and_placeholders(self):
        locales_dir = Path("assets/locales")
        locale_files = sorted(locales_dir.glob("*.json"))
        self.assertGreaterEqual(len(locale_files), 2)

        catalogs = {}
        for path in locale_files:
            data = json.loads(path.read_text(encoding="utf-8"))
            self.assertIn("_meta", data)
            self.assertIn("messages", data)
            self.assertEqual(data["_meta"]["code"], path.stem)
            self.assertTrue(data["_meta"]["native_name"])
            catalogs[path.stem] = data["messages"]

        base_code = "zh_CN"
        base_msgs = catalogs[base_code]
        for code, msgs in catalogs.items():
            self.assertEqual(
                set(msgs.keys()),
                set(base_msgs.keys()),
                f"Key mismatch between {base_code} and {code}",
            )
            for key, base_val in base_msgs.items():
                self.assertEqual(
                    _extract_format_fields(msgs[key]),
                    _extract_format_fields(base_val),
                    f"Placeholder mismatch for key '{key}' in {code}",
                )

    def test_dynamic_discovery_and_fallback_chain(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "en_US.json").write_text(
                json.dumps(
                    {
                        "_meta": {"code": "en_US", "native_name": "English", "order": 1},
                        "messages": {"hello": "Hello {name}", "only_en": "English Only"},
                    }
                ),
                encoding="utf-8",
            )
            (root / "ja_JP.json").write_text(
                json.dumps(
                    {
                        "_meta": {
                            "code": "ja_JP",
                            "native_name": "日本語",
                            "fallback": "en_US",
                            "order": 2,
                        },
                        "messages": {"hello": "こんにちは {name}"},
                    },
                    ensure_ascii=False,
                ),
                encoding="utf-8",
            )

            Trans.reload(locales_dir=root)
            self.assertEqual(Trans.available_languages(), ["en_US", "ja_JP"])
            Trans.set_language("ja_JP")
            self.assertEqual(Trans.t("hello", name="Mercy"), "こんにちは Mercy")
            self.assertEqual(Trans.t("only_en"), "English Only")
            self.assertEqual(Trans.t("missing_key", "Fallback"), "Fallback")


if __name__ == "__main__":
    unittest.main()
