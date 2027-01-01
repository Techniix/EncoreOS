"""The Linux system for Linux apps: image choice, Flathub search, commands."""
import json

import pytest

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


def test_size_and_remove_system(tmp_path, monkeypatch):
    root = tmp_path / "linux-system"
    (root / "etc").mkdir(parents=True)
    (root / "etc/encoreos-linux-system").write_text("x\n")
    (root / "big").write_bytes(b"\0" * 100000)
    (root / "link").symlink_to("/etc")            # never followed
    home = tmp_path / "linux-home"
    home.mkdir()
    (home / "notes.txt").write_text("mine")
    monkeypatch.setattr(ls, "ROOT", str(root))
    monkeypatch.setattr(ls, "HOME", str(home))
    monkeypatch.setattr(ls, "STATE", str(tmp_path / "status.json"))
    assert ls.is_set_up()
    assert 100000 <= ls.size() < 1000000
    calls = []
    real_run = ls.subprocess.run
    monkeypatch.setattr(ls.subprocess, "run", lambda args, **kw: calls.append(args) or
                        (real_run(args, **kw) if args[0] == "rm" else None))
    ls.remove_system()
    assert not root.exists() and not ls.is_set_up()
    assert (home / "notes.txt").read_text() == "mine"   # the person's files stay
    assert ["systemctl", "restart", "encoreos-linux-apps.service"] in calls
    assert ls.read_status()["state"] == "removed-system"


def test_set_theme_only_when_the_theme_is_there(tmp_path, monkeypatch):
    calls = []
    monkeypatch.setattr(ls, "HOME", str(tmp_path))
    monkeypatch.setattr(ls, "_run", lambda args, **kw: calls.append(args))
    ls.set_theme()
    assert calls == []
    css = tmp_path / ".themes" / ls.THEME / "gtk-3.0"
    css.mkdir(parents=True)
    (css / "gtk.css").write_text("/* theme */")
    ls.set_theme()
    assert calls == [["flatpak", "override", "--system", "--filesystem=~/.themes:ro", "--env=GTK_THEME=EncoreOS-Platinum"]]
    qt = tmp_path / ".config/Kvantum" / ls.THEME
    qt.mkdir(parents=True)
    (qt / f"{ls.THEME}.svg").write_text("<svg/>")
    ls.set_theme()
    assert calls[1][-2:] == ["--filesystem=xdg-config/Kvantum:ro", "--env=QT_STYLE_OVERRIDE=kvantum"]
    pointers = tmp_path / ".local/share/icons/EncoreOS"
    pointers.mkdir(parents=True)
    (pointers / "index.theme").write_text("")
    ls.set_theme()
    assert calls[2][-1] == "--env=XCURSOR_THEME=EncoreOS"


def test_qt_style_for_the_runtimes_in_use(tmp_path, monkeypatch):
    calls = []

    def run(args, progress=None, **kw):
        calls.append(args)
        if args[:2] == ["flatpak", "list"]:
            for ln in ("org.kde.Platform/x86_64/6.9\n", "org.gnome.Platform/x86_64/48\n", "org.kde.Platform/x86_64/5.15-24.08\n",
                       "org.kde.Platform/x86_64/6.9\n", "\n"):
                progress(ln)
        if args[-1].endswith("/6.9"):
            raise RuntimeError("no such version")
    monkeypatch.setattr(ls, "ROOT", str(tmp_path))
    monkeypatch.setattr(ls, "_run", run)
    ls.add_qt_style()
    assert [a[-1] for a in calls[1:]] == ["runtime/org.kde.KStyle.Kvantum/x86_64/5.15-24.08", "runtime/org.kde.KStyle.Kvantum/x86_64/6.9"]
    calls.clear()
    info = tmp_path / "var/lib/dpkg/info"
    info.mkdir(parents=True)
    (info / "libqt6widgets6.list").write_text("")
    ls.add_qt_style()
    assert [c[-1] for c in calls[:2]] == ["qt-style-kvantum", "qt6-xdgdesktopportal-platformtheme"]
    for done in ("qt-style-kvantum", "qt6-xdgdesktopportal-platformtheme"):
        (info / f"{done}.list").write_text("")
    calls.clear()
    ls.add_qt_style()
    assert calls[0][:2] == ["flatpak", "list"]


def test_qt_theme_has_every_part_its_settings_name(tmp_path):
    import re
    import subprocess
    import sys
    from pathlib import Path
    make = Path(__file__).resolve().parents[2] / "os/buildroot/package/encoreos-qt-theme/make-theme.py"
    subprocess.run([sys.executable, str(make), str(tmp_path)], check=True)
    ids = re.findall(r'<g id="([^"]+)"', (tmp_path / "EncoreOS-Platinum.svg").read_text())
    assert len(ids) == len(set(ids)) > 400
    for el in set(re.findall(r"element=(\S+)", (tmp_path / "EncoreOS-Platinum.kvconfig").read_text())):
        assert any(i.startswith(el) for i in ids), el


def test_notification_packages_added_once(tmp_path, monkeypatch):
    monkeypatch.setattr(ls, "ROOT", str(tmp_path))
    ran = []
    monkeypatch.setattr(ls, "_run", lambda cmd, **k: ran.append(cmd))
    ls.add_notifications()
    assert ran and ran[0][:2] == ["apt-get", "install"] and "python3-dbus" in ran[0] and "python3-gi" in ran[0]
    (tmp_path / "usr/lib/python3/dist-packages/dbus").mkdir(parents=True)
    (tmp_path / "usr/lib/python3/dist-packages/dbus/__init__.py").write_text("")
    (tmp_path / "usr/lib/python3/dist-packages/gi").mkdir()
    ran.clear()
    ls.add_notifications()
    assert "xdg-utils" in ran[0]                # set up before links came
    (tmp_path / "usr/bin").mkdir()
    (tmp_path / "usr/bin/xdg-open").write_text("")
    ran.clear()
    ls.add_notifications()
    assert "appmenu-gtk3-module" in ran[0]      # before menus came
    (tmp_path / "var/lib/dpkg/info").mkdir(parents=True)
    (tmp_path / "var/lib/dpkg/info/appmenu-gtk3-module.list").write_text("")
    ran.clear()
    ls.add_notifications()
    assert "libdbusmenu-gtk3-4" in ran[0]       # before Firefox's came
    (tmp_path / "var/lib/dpkg/info/libdbusmenu-gtk3-4:amd64.list").write_text("")
    policy = tmp_path / "etc/firefox/policies/policies.json"
    assert "global-menu" in policy.read_text()
    policy.write_text("{}")                     # the person's own
    ran.clear()
    ls.add_notifications()
    assert ran == [] and policy.read_text() == "{}"


def test_fonts_added_once_and_by_language(tmp_path, monkeypatch):
    from encoreos import maclocale
    monkeypatch.setattr(ls, "ROOT", str(tmp_path))
    monkeypatch.setattr(ls, "status", lambda *a, **k: None)
    monkeypatch.setattr(maclocale, "current", lambda: "en_US.UTF-8")
    ran = []
    monkeypatch.setattr(ls, "_run", lambda cmd, **k: ran.append(cmd))
    info = tmp_path / "var/lib/dpkg/info"
    info.mkdir(parents=True)
    (info / "fonts-liberation.list").write_text("")
    ls.add_fonts()
    assert ran[0][4:] == ["fonts-noto-color-emoji", "fonts-droid-fallback"]
    for p in ls.FONTS:
        (info / f"{p}.list").write_text("")
    ran.clear()
    ls.add_fonts()
    assert ran == []
    monkeypatch.setattr(maclocale, "current", lambda: "ja_JP.UTF-8")
    ls.add_fonts()
    assert ran[0][4:] == ["fonts-noto-cjk"]


def test_resolv_conf_can_be_mounted_over(tmp_path):
    (tmp_path / "etc").mkdir()
    f = tmp_path / "etc/resolv.conf"
    f.symlink_to("../run/systemd/resolve/stub-resolv.conf")
    ls.own_resolv_conf(str(tmp_path))
    assert f.is_file() and not f.is_symlink() and f.read_text() == ""
    f.write_text("nameserver 1.1.1.1\n")
    ls.own_resolv_conf(str(tmp_path))
    assert f.read_text() == "nameserver 1.1.1.1\n"


def test_installed_and_update(tmp_path, monkeypatch):
    monkeypatch.setattr(ls, "ROOT", str(tmp_path / "linux-system"))
    said, ran = [], []
    monkeypatch.setattr(ls, "status", lambda *a: said.append(a[:2]))
    assert ls.installed() == []
    with pytest.raises(RuntimeError, match="no Linux applications"):
        ls.update()
    base = tmp_path / "linux-system/var/lib/flatpak/app"
    for app, name in (("org.gimp.GIMP", "GNU Image Manipulation Program"), ("org.b.App", "aardvark"), ("org.c.Broken", None)):
        d = base / app / "current/active/export/share/applications"
        d.mkdir(parents=True)
        if name:
            (d / f"{app}.desktop").write_text(f"[Desktop Entry]\nName[de]=nein\nName={name}\n")
    assert ls.installed() == ["org.b.App\taardvark", "org.gimp.GIMP\tGNU Image Manipulation Program", "org.c.Broken\torg.c.Broken"]
    (tmp_path / "linux-system/etc").mkdir()
    (tmp_path / "linux-system/etc/encoreos-linux-system").write_text("x")

    def run(args, as_root=True, progress=None):
        ran.append(args[:2])
        if progress:
            progress("Unpacking libc6 (2.41) ...")
            progress("Updating 1/2... 50%")
    monkeypatch.setattr(ls, "_run", run)
    ls.update()
    assert ran == [["apt-get", "update"], ["apt-get", "-y"], ["apt-get", "clean"], ["flatpak", "update"], ["flatpak", "list"],
                   ["flatpak", "uninstall"]]
    assert said[-1] == ("updated", 100)
    assert [p for _, p in said] == sorted(p for _, p in said)


def test_text_of_the_mac_s_size(tmp_path, monkeypatch):
    monkeypatch.setattr(ls, "ROOT", str(tmp_path))
    ran = []
    monkeypatch.setattr(ls, "_run", lambda args, **k: ran.append(args))
    ls.set_font_size()                          # no desktop schemas: nothing to change
    assert ran == []
    d = tmp_path / "usr/share/glib-2.0/schemas"
    d.mkdir(parents=True)
    (d / "org.gnome.desktop.interface.gschema.xml").write_text("")
    ls.set_font_size()
    ls.set_font_size()
    assert ran == [["glib-compile-schemas", "/usr/share/glib-2.0/schemas"]]
    assert "'Charcoal UI 9'" in (d / "90_encoreos.gschema.override").read_text()
