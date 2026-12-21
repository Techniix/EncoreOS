# SPDX-License-Identifier: GPL-2.0-or-later
"""The QMP key table that types into the guest for the keyboard probe."""
import pytest

from encoreos.oracle.qemu import key_chords


def test_letters_digits_and_shift():
    assert key_chords("aZ9") == [["a"], ["shift", "z"], ["9"]]


def test_punctuation_plain_and_shifted():
    assert key_chords("-_ ,<") == [["minus"], ["shift", "minus"], ["spc"], ["comma"], ["shift", "comma"]]
    assert key_chords('\\|"') == [["backslash"], ["shift", "backslash"], ["shift", "apostrophe"]]


def test_modifier_tokens_and_return():
    assert key_chords("{alt-g}{cmd-Q}{ctrl-c}{ret}") == [
        ["alt", "g"], ["meta_l", "shift", "q"], ["ctrl", "c"], ["ret"]]


def test_unknown_characters_are_refused():
    with pytest.raises(ValueError):
        key_chords("é")
