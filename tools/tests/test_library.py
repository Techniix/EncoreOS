"""The Software Library's catalogue handling (tools/encoreos/library.py)."""
import json

import pytest

from encoreos import library as L


def test_js_literal():
    s = '{apps:[[`Marathon`,[`Bungie`],1994,[7,8,9],[0,1],[21]],[`It\\u2019s`,,2e3]],games:[[`A "b"`]]}'
    v, end = L.parse_js_literal(s, 0)
    assert end == len(s)
    assert v["apps"][0] == ["Marathon", ["Bungie"], 1994, [7, 8, 9], [0, 1], [21]]
    assert v["apps"][1] == ["It\u2019s", None, 2000]
    assert v["games"][0][0] == 'A "b"'
    assert L.parse_js_literal("[8.5,!0,void 0]", 0)[0] == [8.5, True, None]
    with pytest.raises(L.LibraryError):
        L.parse_js_literal("`a${x}b`", 0)


def test_find_index():
    script = ('let x={apps:[[`One`]],games:[[`Two`]]},S=`/assets/0/Library-details-AbC_1.json`;')
    index, details = L.find_index(script)
    assert index == {"apps": [["One"]], "games": [["Two"]]}
    assert details == "/assets/0/Library-details-AbC_1.json"


def test_names_and_filters():
    assert L.safe_name("../x/Some Very Long Game Name Deluxe Edition.sit") .endswith(".sit")
    assert len(L.safe_name("Some Very Long Game Name Deluxe Edition 2000.sit")) <= 31
    assert ":" not in L.safe_name("a:b.sit")
    assert L.runs_on_mac_os_9(["x", [], 1995, [7, 9], [1]])
    assert not L.runs_on_mac_os_9(["x", [], 2005, [10], [3]])
    assert not L.runs_on_mac_os_9(["x", [], 2005, [9], [5]])
    assert L.runs_on_mac_os_9(["x"])                      # unknown: shown


def test_search_and_details(tmp_path, monkeypatch):
    monkeypatch.setattr(L, "DIR", str(tmp_path))
    (tmp_path / "index.json").write_text(json.dumps({
        "apps": [["StuffIt Expander 5.5", ["Aladdin"], 1999, [7, 8, 9], [0, 1], [10]]],
        "games": [["Marathon", ["Bungie"], 1994, [7, 9], [0, 1], [21]],
                  ["Marathon X", [], 2004, [10], [3]]]}))
    (tmp_path / "details.json").write_text(json.dumps({
        "apps": [["apps/stuffit", {"SE55.sit": 100}, "<p>Expands &amp; more</p>"]],
        "games": [["games/marathon", {"Marathon.sit": 2000}, "<p>Doom<br>beater</p>"], ["g", {}]]}))
    hits = L.search("marathon")
    assert hits == ["games/0\tMarathon\t1994\tSystem 7, Mac OS 9\tFPS"]     # the OS X one is left out
    d = L.details("games/0")
    assert "title\tMarathon" in d and "file\tMarathon.sit\t2000" in d
    assert "text\tDoom" in d and "text\tbeater" in d
    assert "text\tExpands & more" in L.details("apps/0")
    with pytest.raises(L.LibraryError):
        L.details("games/9")
    with pytest.raises(L.LibraryError):
        L.download("games/0", "../../etc/passwd")
