# SPDX-License-Identifier: GPL-2.0-or-later
"""End to end: fake install disc -> inspect -> extract -> Finder audit."""

import json

import pytest

import fake_disc
from fixtures import have, make_hfs_image
from hfsplus_writer import Entry, build_image
from encoreos.cli import main
from encoreos.disk import open_image
from encoreos.pipeline.extract import extract, iter_extracted, linux_name
from encoreos.pipeline.inspect import inspect_image

FILES = fake_disc.files()


@pytest.fixture(params=["hfsplus", "hfs"])
def disc(request, tmp_path):
    if request.param == "hfsplus":
        entries = [Entry(p, ftype=t, creator=c, data=d, rsrc=r)
                   for p, (t, c, d, r) in FILES.items() if "/" not in p]
        path = tmp_path / "disc.img"
        path.write_bytes(fake_disc.wrap_apm(
            build_image("Mac OS 9", entries, blessed="System Folder"), 2048, 512, 512))
        return path
    if not have("hformat"):
        pytest.skip("hfsutils not installed")
    return make_hfs_image(tmp_path / "disc.hfs", FILES, volume="Mac OS 9",
                          bless="System Folder", workdir=tmp_path)


def test_inspect(disc):
    with open_image(disc) as image:
        report = inspect_image(image)
    assert report.system_folder == "System Folder"
    assert report.system_version == "9.2.2"
    roles = {k.role: k for k in report.key_files}
    assert roles["finder"].version == "9.2"
    assert roles["rom"].version == "9.6.1"
    assert "Mac OS 9 Install:Install Mac OS" in report.installer_items
    assert not [n for n in report.notes if "not found" in n]


def test_extract_and_audit(disc, tmp_path, capsys):
    out = tmp_path / "extract"
    with open_image(disc) as image:
        result = extract(image, out)
    manifest = json.loads((out / "manifest.json").read_text())
    paths = {i["mac_path"]: i for i in manifest["items"]}
    finder = paths["System Folder:Finder"]
    assert finder["type"] == "FNDR" and finder["version"] == "9.2"
    assert finder["fragments"][0]["name"] == "Finder"
    assert finder["rsrc_sha256"] and finder["data_sha256"]
    assert (out / "files/System Folder/._Finder").exists()
    # forks survive the trip through AppleDouble
    got = {e["mac_path"]: (d, r) for e, d, r in iter_extracted(out)}
    t, c, data, rsrc = FILES["System Folder:Finder"]
    assert got["System Folder:Finder"] == (data, rsrc)
    assert result.items == len(manifest["items"])

    # Multiversal-shaped interface definitions
    defs = tmp_path / "defs"
    defs.mkdir()
    for name, text in fake_disc.INTERFACES_YAML.items():
        (defs / name).write_text(text)

    assert main(["audit", str(out), "--interfaces", str(defs)]) == 0
    report = json.loads((out / "audit/Finder.imports.json").read_text())
    s = report["summary"]
    assert s["imported_symbols"] == 5
    assert s["weak_symbols"] == 1
    assert s["unresolved_libraries"] == ["FinderSecretLib"]
    assert s["documented_symbols"] == 3        # NewHandle, DisposeHandle, DrawThemeWindowFrame
    libs = {l["name"]: l for l in report["libraries"]}
    assert libs["InterfaceLib"]["missing_from_provider"] == 1   # FinderPrivateCall
    assert libs["AppearanceLib"]["weak"] is True
    traps = {t["trap"]: t for t in report["m68k"]["traps"]}
    assert traps["0xA122"]["names"] == ["NewHandle"]
    assert traps["0xA122"]["count_upper_bound"] == 2
    assert "Import audit: Finder" in capsys.readouterr().out


def test_extract_whole_volume_maps_names(tmp_path):
    entries = [Entry(p, ftype=t, creator=c, data=d, rsrc=r)
               for p, (t, c, d, r) in FILES.items() if "/" not in p]
    path = tmp_path / "disc.img"
    path.write_bytes(build_image("Mac OS 9", entries, blessed="System Folder"))
    with open_image(path) as image:
        extract(image, tmp_path / "all", whole_volume=True)
    assert (tmp_path / "all/files/Mac OS 9 Install/Install Mac OS").exists()


def test_linux_name():
    assert linux_name("Read Me/Help") == "Read Me:Help"
    assert linux_name("Icon\r") == "Icon\u240d"
    assert linux_name("..") == "\u2024\u2024"


def test_cli_inspect_and_ls(disc, capsys):
    assert main(["inspect", str(disc)]) == 0
    out = capsys.readouterr().out
    assert "System Folder" in out and "9.2.2" in out
    assert main(["ls", str(disc), "System Folder"]) == 0
    out = capsys.readouterr().out
    assert "FNDR MACS  Finder" in out


def test_audit_with_c_headers(disc, tmp_path):
    out = tmp_path / "extract"
    with open_image(disc) as image:
        extract(image, out)
    headers = tmp_path / "CIncludes"
    headers.mkdir()
    (headers / "Appearance.h").write_text(
        "EXTERN_API( OSStatus )\nDrawThemeWindowFrame(\n  ThemeWindowType flavor);\n"
        "EXTERN_API_C( void ) NotAnImport(void);\n")
    assert main(["audit", str(out), "--headers", str(headers)]) == 0
    report = json.loads((out / "audit/Finder.imports.json").read_text())
    sym = {s["name"]: s for s in report["symbols"]}
    assert sym["DrawThemeWindowFrame"]["documented"] is True
    assert sym["DrawThemeWindowFrame"]["header"] == "Appearance"
    assert sym["FinderPrivateCall"]["documented"] is False


def test_verify_clean_and_damaged(tmp_path):
    from encoreos.pipeline.verify import verify_image

    def image_with(files):
        entries = [Entry(p, ftype=t, creator=c, data=d, rsrc=r)
                   for p, (t, c, d, r) in files.items() if "/" not in p]
        path = tmp_path / f"v{len(list(tmp_path.iterdir()))}.img"
        path.write_bytes(build_image("Mac OS 9", entries, blessed="System Folder"))
        return path

    good = dict(FILES)
    t, c, _d, r = good["System Folder:Mac OS ROM"]
    good["System Folder:Mac OS ROM"] = (t, c, b"<CHRP-BOOT>\n" + b"x" * 100, r)
    with open_image(image_with(good)) as image:
        report = verify_image(image)
    assert report.usable, report.problems

    bad = dict(good)
    bad["System Folder:Mac OS ROM"] = (t, c, b"\0" * 4096, r)          # zeroed ROM
    ft, fc, fd, fr = bad["System Folder:Finder"]
    bad["System Folder:Finder"] = (ft, fc, b"\0\0\x33\x33" * 64, fr)   # not PEF
    with open_image(image_with(bad)) as image:
        report = verify_image(image)
    assert not report.usable
    issues = {(p.key_file, p.issue.split(" (")[0]) for p in report.key_problems}
    assert ("rom", "all 4096 bytes are zero") in issues
    assert ("finder", "Finder: data is not PEF") in issues
    assert main(["verify", str(image_with(bad))]) == 2


def test_verify_ignores_cfrg_in_resource_only_files(tmp_path):
    """Installer resource pools carry a 'cfrg' for another file's data fork."""
    from encoreos.mac.rsrc import build_resource_fork
    from encoreos.pipeline.verify import verify_image
    from pef_builder import build_cfrg

    files = dict(FILES)
    t, c, _d, r = files["System Folder:Mac OS ROM"]
    files["System Folder:Mac OS ROM"] = (t, c, b"<CHRP-BOOT>\n", r)
    pool = build_resource_fork([("cfrg", 0, None, build_cfrg("some-driver", 0, 100, 5000))])
    files["Installer:Big System Morsels"] = (b"rsrc", b"RSED", b"", pool)
    entries = [Entry(p, ftype=t, creator=c, data=d, rsrc=r)
               for p, (t, c, d, r) in files.items() if "/" not in p]
    path = tmp_path / "pool.img"
    path.write_bytes(build_image("Mac OS 9", entries, blessed="System Folder"))
    with open_image(path) as image:
        report = verify_image(image)
    assert report.problems == []


def test_audit_finds_system_style_libraries(tmp_path):
    """Mac OS 9 keeps libraries in the System file's data fork under
    'cfrg' IDs other than 0, and ROM overrides as named 'fovr' resources."""
    from encoreos.audit.fragments import fragments_in_file, FragmentSet
    from encoreos.mac.rsrc import build_resource_fork
    from pef_builder import build_cfrg, build_pef

    appearance = build_pef(exports=[("DrawThemeWindowFrame", 2)])
    windows = build_pef(exports=[("NewCWindow", 2)])
    pad = b"\0" * 64
    data = pad + appearance + windows
    rsrc = build_resource_fork([
        ("cfrg", 49, None, build_cfrg("AppearanceLib", 0, len(appearance), len(pad))),
        ("cfrg", 52, None, build_cfrg("WindowsLib", 0, len(windows), len(pad) + len(appearance))),
        ("fovr", 35, "InterfaceLib", build_pef(exports=[("NewHandle", 2)])),
        ("nlib", -16417, "UnicodeConverter", build_pef(exports=[("ConvertFromTextToUnicode", 2)])),
        ("fovr", 36, None, build_pef()),          # unnamed: ignored
    ])
    out = FragmentSet()
    fragments_in_file("System Folder:System", "zsys", data, rsrc, out)
    names = {f.name: f for f in out.fragments}
    assert set(names) == {"AppearanceLib", "WindowsLib", "InterfaceLib", "UnicodeConverter"}
    assert names["WindowsLib"].container.exports[0].name == "NewCWindow"
    assert "'fovr' 35" in names["InterfaceLib"].source
    assert out.errors == []
