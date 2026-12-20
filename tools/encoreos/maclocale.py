# SPDX-License-Identifier: GPL-2.0-or-later
"""The language Linux apps use, from the Mac OS the person installed.

Mac OS discs carry a region code (Script Manager region, the System's
'vers' resource; `macdisc` prints it). The session records it in
/var/lib/encoreos/mac-region when Mac OS is installed; this module turns
it into a POSIX locale for Linux apps (LANG), the Debian locale to
generate in the Linux system, and the languages Flatpak downloads
translations for (docs/design/languages.md).

    python3 -m encoreos.maclocale REGION   # prints the locale, e.g. de_DE.UTF-8
"""

from __future__ import annotations

import os
import sys

REGION_FILE = os.environ.get("ENCOREOS_MAC_REGION", "/var/lib/encoreos/mac-region")

# Inside Macintosh: Text, region codes (verUS = 0 ...), the ones Apple
# shipped Mac OS 9 for. Anything else falls back to US English.
REGIONS = {
    0: "en_US", 1: "fr_FR", 2: "en_GB", 3: "de_DE", 4: "it_IT", 5: "nl_NL",
    6: "nl_BE", 7: "sv_SE", 8: "es_ES", 9: "da_DK", 10: "pt_PT", 11: "fr_CA",
    12: "nb_NO", 13: "he_IL", 14: "ja_JP", 15: "en_AU", 16: "ar_EG", 17: "fi_FI",
    18: "fr_CH", 19: "de_CH", 20: "el_GR", 21: "is_IS", 22: "mt_MT", 24: "tr_TR",
    25: "hr_HR", 33: "ko_KR", 41: "lt_LT", 42: "pl_PL", 43: "hu_HU", 44: "et_EE",
    45: "lv_LV", 49: "ru_RU", 50: "ga_IE", 52: "zh_CN", 53: "zh_TW", 54: "th_TH",
    56: "cs_CZ", 57: "sk_SK", 61: "ru_RU", 62: "uk_UA", 65: "ro_RO", 68: "fr_BE",
}


def locale_for(region: int | str | None) -> str:
    """The POSIX locale (with UTF-8) for a Mac region code."""
    try:
        code = int(str(region).strip())
    except (TypeError, ValueError):
        code = 0
    return REGIONS.get(code, "en_US") + ".UTF-8"


def flatpak_languages(locale: str) -> str:
    """Flatpak's languages setting: the locale's language, and English
    as the fallback every app has."""
    lang = locale.split("_")[0]
    return "en" if lang == "en" else f"{lang};en"


def current() -> str:
    """The locale for the installed Mac OS (US English when unknown)."""
    try:
        with open(REGION_FILE) as f:
            return locale_for(f.read())
    except OSError:
        return locale_for(None)


def main(argv: list[str]) -> int:
    print(locale_for(argv[0]) if argv else current())
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
