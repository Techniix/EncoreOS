# SPDX-License-Identifier: GPL-2.0-or-later
from encoreos import maclocale


def test_regions():
    assert maclocale.locale_for(0) == "en_US.UTF-8"
    assert maclocale.locale_for("3\n") == "de_DE.UTF-8"
    assert maclocale.locale_for(14) == "ja_JP.UTF-8"
    assert maclocale.locale_for(2) == "en_GB.UTF-8"


def test_unknown_falls_back_to_us_english():
    assert maclocale.locale_for(-1) == "en_US.UTF-8"
    assert maclocale.locale_for("") == "en_US.UTF-8"
    assert maclocale.locale_for(None) == "en_US.UTF-8"
    assert maclocale.locale_for(999) == "en_US.UTF-8"


def test_flatpak_languages():
    assert maclocale.flatpak_languages("en_GB.UTF-8") == "en"
    assert maclocale.flatpak_languages("fr_CA.UTF-8") == "fr;en"


def test_current_reads_the_region_file(tmp_path, monkeypatch):
    f = tmp_path / "mac-region"
    f.write_text("1\n")
    monkeypatch.setattr(maclocale, "REGION_FILE", str(f))
    assert maclocale.current() == "fr_FR.UTF-8"
    monkeypatch.setattr(maclocale, "REGION_FILE", str(tmp_path / "none"))
    assert maclocale.current() == "en_US.UTF-8"
