#!/usr/bin/env python3
import argparse
import json
import re
from pathlib import Path


LANGUAGES = (
    ("zh-CN", "zh_cn", "BROSTU_LANGUAGE_ZH_CN"),
    ("zh-TW", "zh_tw", "BROSTU_LANGUAGE_ZH_TW"),
    ("en-US", "en_us", "BROSTU_LANGUAGE_EN_US"),
)


def text_id_from_key(key: str) -> str:
    if not re.fullmatch(r"[A-Za-z][A-Za-z0-9]*", key):
        raise ValueError(f"Invalid localization key: {key}")
    return key[0].upper() + key[1:]


def cpp_string(value: str) -> str:
    return json.dumps(value, ensure_ascii=False)


def load_entries(path: Path):
    with path.open("r", encoding="utf-8") as f:
        data = json.load(f)

    missing_languages = [lang for lang, _, _ in LANGUAGES if lang not in data]
    if missing_languages:
        raise ValueError(
            "Missing localization language(s): " + ", ".join(missing_languages)
        )

    first_language = LANGUAGES[0][0]
    keys = list(data[first_language].keys())
    expected_keys = set(keys)
    for lang, _, _ in LANGUAGES:
        lang_keys = set(data[lang].keys())
        missing = sorted(expected_keys - lang_keys)
        extra = sorted(lang_keys - expected_keys)
        if missing or extra:
            detail = []
            if missing:
                detail.append("missing: " + ", ".join(missing))
            if extra:
                detail.append("extra: " + ", ".join(extra))
            raise ValueError(f"{lang} keys do not match {first_language}: " + "; ".join(detail))

    seen_ids = set()
    entries = []
    for key in keys:
        text_id = text_id_from_key(key)
        if text_id in seen_ids:
            raise ValueError(f"Duplicate generated text id: {text_id}")
        seen_ids.add(text_id)
        entries.append((text_id, [data[lang][key] for lang, _, _ in LANGUAGES]))
    return entries


def build_header(entries, source_name: str) -> str:
    lines = [
        "// Generated from " + source_name + ". Do not edit by hand.",
        "#pragma once",
        "",
        "#include <libwxui.hpp>",
        "#include <string_view>",
        "",
    ]

    for index, (_, _, macro_name) in enumerate(LANGUAGES, start=1):
        lines.append(f"#define {macro_name} {index}")
    lines.extend(
        [
            "",
            "#ifndef BROSTU_LANGUAGE",
            "#define BROSTU_LANGUAGE BROSTU_LANGUAGE_ZH_CN",
            "#endif",
            "",
            "#if BROSTU_LANGUAGE != BROSTU_LANGUAGE_ZH_CN && \\",
            "    BROSTU_LANGUAGE != BROSTU_LANGUAGE_ZH_TW && \\",
            "    BROSTU_LANGUAGE != BROSTU_LANGUAGE_EN_US",
            '#error "Unsupported BROSTU_LANGUAGE"',
            "#endif",
            "",
            "namespace brostu::Localization {",
            "",
            "enum class Language {",
            "  ZhCN,",
            "  ZhTW,",
            "  EnUS,",
            "};",
            "",
            "namespace detail {",
            "",
            "#if BROSTU_LANGUAGE == BROSTU_LANGUAGE_ZH_CN",
            "inline constexpr Language kDefaultLanguage = Language::ZhCN;",
            "#elif BROSTU_LANGUAGE == BROSTU_LANGUAGE_ZH_TW",
            "inline constexpr Language kDefaultLanguage = Language::ZhTW;",
            "#elif BROSTU_LANGUAGE == BROSTU_LANGUAGE_EN_US",
            "inline constexpr Language kDefaultLanguage = Language::EnUS;",
            "#endif",
            "inline Language gLanguage = kDefaultLanguage;",
            "",
            "} // namespace detail",
            "",
            "#define BROSTU_TEXT_MAP(XX) \\",
        ]
    )

    for index, (text_id, values) in enumerate(entries):
        suffix = " \\" if index + 1 < len(entries) else ""
        zh_cn, zh_tw, en_us = values
        lines.append(
            f"  XX({text_id}, {cpp_string(zh_cn)}, {cpp_string(zh_tw)}, "
            f"{cpp_string(en_us)}){suffix}"
        )

    lines.extend(
        [
            "",
            "enum class TextId {",
            "#define BROSTU_DECLARE_TEXT_ID(id, zh_cn, zh_tw, en_us) id,",
            "  BROSTU_TEXT_MAP(BROSTU_DECLARE_TEXT_ID)",
            "#undef BROSTU_DECLARE_TEXT_ID",
            "};",
            "",
            "inline Language CurrentLanguage();",
            "inline void SetLanguage(Language language);",
            "inline Language LanguageFromCode(std::string_view code);",
            "inline const char *LanguageCode();",
            "inline const char *TextUtf8(TextId id);",
            "inline wxui::String Text(TextId id);",
            "",
            "inline Language CurrentLanguage() {",
            "  return detail::gLanguage;",
            "}",
            "",
            "inline void SetLanguage(Language language) {",
            "  detail::gLanguage = language;",
            "}",
            "",
            "inline Language LanguageFromCode(std::string_view code) {",
            '  if (code == "zh-TW") return Language::ZhTW;',
            '  if (code == "en-US") return Language::EnUS;',
            "  return Language::ZhCN;",
            "}",
            "",
            "inline const char *LanguageCode() {",
            "  switch (CurrentLanguage()) {",
            '  case Language::ZhCN: return "zh-CN";',
            '  case Language::ZhTW: return "zh-TW";',
            '  case Language::EnUS: return "en-US";',
            "  }",
            '  return "zh-CN";',
            "}",
            "",
            "inline const char *TextUtf8(TextId id) {",
            "  switch (id) {",
            "#define BROSTU_TEXT_CASE(text_id, zh_cn, zh_tw, en_us) \\",
            "  case TextId::text_id: \\",
            "    switch (CurrentLanguage()) { \\",
            "    case Language::ZhCN: return zh_cn; \\",
            "    case Language::ZhTW: return zh_tw; \\",
            "    case Language::EnUS: return en_us; \\",
            "    }",
            "    BROSTU_TEXT_MAP(BROSTU_TEXT_CASE)",
            "#undef BROSTU_TEXT_CASE",
            "  }",
            "",
            '  return "";',
            "}",
            "",
            "inline wxui::String Text(TextId id) {",
            "  return wxui::StringFromUtf8(TextUtf8(id));",
            "}",
            "",
            "} // namespace brostu::Localization",
            "",
        ]
    )
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()

    entries = load_entries(args.input)
    content = build_header(entries, args.input.name)

    args.output.parent.mkdir(parents=True, exist_ok=True)
    old_content = None
    if args.output.exists():
        old_content = args.output.read_text(encoding="utf-8")
    if old_content != content:
        with args.output.open("w", encoding="utf-8", newline="\n") as f:
            f.write(content)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
