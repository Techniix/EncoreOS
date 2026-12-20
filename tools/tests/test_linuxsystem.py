"""The Linux system for Linux apps: image choice, Flathub search, commands."""
import json

from encoreos import linuxsystem as ls


def test_latest_image():
    idx = ("debian;bookworm;amd64;default;20261218_05:24;/images/debian/bookworm/amd64/default/20261218_05:24/\n"
           "debian;trixie;amd64;default;20261217_05:24;/images/debian/trixie/amd64/default/20261217_05:24/\n"
           "debian;trixie;amd64;default;20261218_05:24;/images/debian/trixie/amd64/default/20261218_05:24/\n"
           "debian;trixie;arm64;default;20261219_05:24;/images/debian/trixie/arm64/default/20261219_05:24/\n"
           "debian;trixie;amd64;cloud;20261219_05:24;/x/\n")
    assert ls.latest_image(idx) == "/images/debian/trixie/amd64/default/20261218_05:24/"


def test_search(monkeypatch):
    hits = {"hits": [
        {"app_id": "org.mozilla.firefox", "name": "Firefox", "summary": "Fast, Private\tWeb\nBrowser",
         "type": "desktop-application"},
        {"app_id": "org.freedesktop.Platform", "name": "Runtime", "type": "runtime"},
        {"app_id": "bad id", "name": "x", "type": "desktop-application"},
    ]}
    monkeypatch.setattr(ls, "_get", lambda url, data=None, timeout=0: json.dumps(hits).encode())
    assert ls.search("firefox") == ["org.mozilla.firefox\tFirefox\tFast, Private Web Browser"]


def test_app_ids_and_commands(monkeypatch):
    assert ls.APP_ID.match("org.mozilla.firefox") and ls.APP_ID.match("com.github.tchx84.Flatseal")
    for bad in ("firefox", "org.x", "--help.a.b", "org.a.b; rm -rf /", "../a.b.c"):
        assert not ls.APP_ID.match(bad), bad
    monkeypatch.setattr(ls, "linux_ids", lambda: (1001, 1001))
    cmd = ls.bwrap(["flatpak", "list"], as_root=False, env={"LANG": "C.UTF-8"})
    assert cmd[:4] == ["bwrap", "--bind", ls.ROOT, "/"]
    assert "--setenv" in cmd and cmd[-3:] == ["--", "flatpak", "list"]
    assert "/run/user/1001" in cmd
