# SPDX-License-Identifier: GPL-2.0-or-later
"""The native SDK's generator (toolboxgen) and packer (nativepack)."""

import os
import struct

import pytest
import yaml

from encoreos import nativepack, toolboxgen
from encoreos.mac import macbinary
from encoreos.mac.rsrc import ResourceFork, build_resource_fork

ROOT = os.path.join(os.path.dirname(__file__), "..", "..")
SDK = os.path.join(ROOT, "sdk")
DEFS = os.path.join(SDK, "third_party", "multiversal", "defs")
EXPORTS = os.path.join(SDK, "toolbox", "exports.txt")


@pytest.fixture(scope="module")
def model():
    notes = yaml.safe_load(open(os.path.join(SDK, "toolbox", "annotations.yaml")))
    return toolboxgen.Model(toolboxgen.load_defs(DEFS), notes)


def test_mac_layouts(model):
    # 68K alignment: EventRecord is 16 bytes with 'where' at 10
    fields, size = model.layout("EventRecord")
    assert size == 16
    assert [(f[0], f[2]) for f in fields] == [("what", 0), ("message", 2), ("when", 6),
                                             ("where", 10), ("modifiers", 14)]
    assert model.layout("Rect")[1] == 8
    assert model.layout("Pattern")[1] == 8


def test_argument_rules(model):
    def plan(name):
        f = next(f for f in model.functions if f["name"] == name)
        return [model.arg(name, dict(a, name=a.get("name", "a%d" % i)), model.notes)[0]
                for i, a in enumerate(f["args"])]
    assert plan("NewCWindow") == ["null", "sref", "pstr", "scalar", "scalar", "object", "scalar", "scalar"]
    assert plan("FindWindow") == ["sval", "oref"]
    assert plan("DrawText") == ["bufin", "scalar", "scalar"]
    assert plan("ModalDialog") == ["cb", "iref"]
    assert plan("ErrorSound") == ["upp"]          # not a listed callback type: NULL only


def test_callback_types(model):
    cbl = {n: plan for n, _, _, plan in model.callbacks()}
    assert [k[0] for _, k in cbl["ModalFilterUPP"]] == ["object", "sref", "iref"]
    assert [k[0] for _, k in cbl["ControlActionUPP"]] == ["object", "scalar"]
    # numbers are append-only: the frames carry them
    assert model.notes["callbacks"][:4] == ["ModalFilterUPP", "ControlActionUPP", "UserItemUPP",
                                            "DeviceLoopDrawingUPP"]


def test_annotations_name_real_arguments(model):
    """An annotation under a wrong argument name silently does nothing (NewDialog
    was left out that way), so every one must name a real argument."""
    funcs = {}
    for f in model.functions:
        if f:
            funcs.setdefault(f["name"], set()).update(
                a.get("name") or "a%d" % i for i, a in enumerate(f.get("args") or []))
    bad = [k for k in model.notes.get("args", {})
           if k.split(".")[0] not in funcs or k.split(".", 1)[1] not in funcs[k.split(".")[0]]]
    assert bad == []


def test_read_only_pointers_batch(model):
    plan = {f["name"]: p for f, _, p in model.callable(toolboxgen.load_exports(EXPORTS))}
    assert plan["RGBForeColor"][0][1][3] == "in"


def test_output_buffers_come_first():
    """The app host reserves an output buffer while reading the arguments, so
    it precedes the return value in the result; libencore must read it first
    (FSRead read its data as its result code before this was fixed)."""
    src = open(os.path.join(SDK, "generated", "toolbox_calls.c")).read()
    body = src[src.index("OSErr encore_whole_FSRead("):]
    body = body[:body.index("\n}\n")]
    assert body.index("buffp_src_ = encore_take") < body.index("OSErr r_ =")
    # and only what was read is copied back
    assert "*count < buffp_n_" in body


def test_unsafe_pointers_are_left_out(model):
    """Arrays and Mac memory never travel as one value or a raw address."""
    plan = {f["name"]: [p[0] for _, p in pl] for f, _, pl in model.callable(toolboxgen.load_exports(EXPORTS))}
    assert plan["GetKeys"] == ["bufout"]           # 16 bytes, not one
    assert plan["TESetText"][0] == "bufin"
    assert "Munger" not in plan and "OutlineMetrics" not in plan
    for name, kinds in plan.items():
        f = next(x for x in model.functions if x["name"] == name)
        for a, k in zip(f.get("args") or [], kinds):
            assert not (a["type"].strip() == "Ptr" and k == "object"), name


def test_trap_bit_variants(model):
    names = {f["name"]: f for f in model.functions}
    assert "NewHandleClear" in names
    assert [a["name"] for a in names["NewHandleClear"]["args"]] == ["size"]


def test_generated_files_are_current(tmp_path):
    """sdk/generated matches what the generator writes now."""
    toolbox = tmp_path / "toolbox"
    toolbox.mkdir()
    for f in ("annotations.yaml", "pseudo.yaml", "exports.txt", "numbers.txt"):
        (toolbox / f).write_bytes(open(os.path.join(SDK, "toolbox", f), "rb").read())
    out = tmp_path / "gen"
    assert toolboxgen.main([DEFS, str(toolbox), str(out)]) == 0
    for f in ("Toolbox.h", "toolbox_calls.c", "dispatch.c", "callbacks.h"):
        assert (out / f).read_text() == open(os.path.join(SDK, "generated", f)).read(), f
    assert (toolbox / "numbers.txt").read_text() == open(os.path.join(SDK, "toolbox", "numbers.txt")).read()


def test_function_numbers_are_stable(tmp_path):
    reg = tmp_path / "numbers.txt"
    reg.write_text("300 DrawString\n")
    n = toolboxgen.numbers(str(reg), ["MoveTo", "DrawString", "LineTo"])
    assert n["DrawString"] == 300
    assert {n["MoveTo"], n["LineTo"]} == {301, 302}


def _elf():
    return b"\x7fELF\x02\x01" + b"\0" * 58


def test_pack():
    host_rsrc = build_resource_fork([("cfrg", 0, None, b"x"), ("SIZE", -1, None, b"host")])
    host = macbinary.encode("EncoreAppHost", b"APPL", b"EnNA", b"Joy!peffpwpc", host_rsrc)
    app_rsrc = build_resource_fork([("SIZE", -1, None, b"mine"), ("BNDL", 128, None, b"b")])
    out = macbinary.decode(nativepack.pack(host, _elf(), app_rsrc, "Hello", b"HeLo"))
    assert (out.name, out.file_type, out.creator) == ("Hello", b"APPL", b"HeLo")
    assert out.data == b"Joy!peffpwpc"
    fork = ResourceFork(out.rsrc)
    assert fork.get("ELF ", 128).data == _elf()
    assert fork.get("SIZE", -1).data == b"mine"        # the app's own wins
    assert fork.get("cfrg", 0).data == b"x"            # the host's code stays
    assert out.finder_flags & nativepack.HAS_BUNDLE


def test_pack_data():
    """The application's own data lies behind the app host, whose fragment
    then ends where it ends."""
    cfrg = bytes(28) + struct.pack(">I", 1) + b"pwpc" + bytes(18) + b"\x01\x01" + struct.pack(">II", 0, 0) + bytes(8)
    host = macbinary.encode("H", b"APPL", b"EnNA", b"Joy!peffpwpc", build_resource_fork([("cfrg", 0, None, cfrg)]))
    out = macbinary.decode(nativepack.pack(host, _elf(), b"", "X", b"XXXX", data=b"d" * 5000))
    at, size = struct.unpack(">II", out.data[-8:])
    assert out.data[-16:-8] == b"EncoreDT" and (at, size) == (4096, 5000) and out.data[at:at + size] == b"d" * 5000
    assert out.data.startswith(b"Joy!peffpwpc")
    got = ResourceFork(out.rsrc).get("cfrg", 0).data
    assert struct.unpack_from(">II", got, 56) == (0, 12) and len(got) == len(cfrg)


def test_pack_refuses():
    host = macbinary.encode("H", b"APPL", b"EnNA", b"pef", b"")
    with pytest.raises(ValueError):
        nativepack.pack(host, b"MZ" + b"\0" * 62, b"", "X", b"XXXX")      # not ELF
    with pytest.raises(ValueError):
        nativepack.pack(host, _elf(), build_resource_fork([("cfrg", 0, None, b"y")]), "X", b"XXXX")
    assert struct.calcsize(">I") == 4


def test_pack_icon(tmp_path):
    pytest.importorskip("PIL")
    from PIL import Image
    png = tmp_path / "icon.png"
    Image.new("RGBA", (256, 256), (40, 80, 200, 255)).save(png)
    host = macbinary.encode("H", b"APPL", b"EnNA", b"pef", b"")
    out = macbinary.decode(nativepack.pack(host, _elf(), b"", "Demo", b"DeMo", icon=str(png)))
    fork = ResourceFork(out.rsrc)
    for t in ("icns", "ICN#", "ics#", "icl8", "ics8", "FREF", "BNDL"):
        assert fork.get(t, 128) is not None, t
    assert fork.get("DeMo", 0).data == b"\x04Demo"          # the signature resource
    bndl = fork.get("BNDL", 128).data
    assert bndl[:4] == b"DeMo" and b"ICN#" in bndl and b"FREF" in bndl
    assert fork.get("FREF", 128).data[:4] == b"APPL"
    assert out.finder_flags & nativepack.HAS_BUNDLE


def test_pack_opens():
    """Document types become FREFs 129... listed in the BNDL, icon or not."""
    import struct
    host = macbinary.encode("H", b"APPL", b"EnNA", b"pef", b"")
    out = macbinary.decode(nativepack.pack(host, _elf(), b"", "Demo", b"DeMo", opens=[b"TEXT", b"PICT"]))
    fork = ResourceFork(out.rsrc)
    assert [fork.get("FREF", 128 + i).data[:4] for i in range(3)] == [b"APPL", b"TEXT", b"PICT"]
    bndl = fork.get("BNDL", 128).data
    i = bndl.index(b"FREF")
    assert struct.unpack(">h", bndl[i + 4:i + 6])[0] == 2       # three mappings, minus one
    assert out.finder_flags & nativepack.HAS_BUNDLE


def test_pack_doc_icon(tmp_path):
    """Documents get the second icon, the application keeps the first."""
    pytest.importorskip("PIL")
    import struct
    from PIL import Image
    a, b = tmp_path / "a.png", tmp_path / "b.png"
    Image.new("RGBA", (256, 256), (200, 40, 40, 255)).save(a)
    Image.new("RGBA", (256, 256), (40, 40, 200, 255)).save(b)
    host = macbinary.encode("H", b"APPL", b"EnNA", b"pef", b"")
    out = macbinary.decode(nativepack.pack(host, _elf(), b"", "Demo", b"DeMo", icon=str(a), opens=[b"DmDo"], doc_icon=str(b)))
    fork = ResourceFork(out.rsrc)
    assert fork.get("FREF", 128).data[:6] == b"APPL\0\0"
    assert fork.get("FREF", 129).data[:6] == b"DmDo\0\1"
    assert fork.get("icl8", 128).data != fork.get("icl8", 129).data
    bndl = fork.get("BNDL", 128).data
    i = bndl.index(b"ICN#")
    assert struct.unpack(">hhhhh", bndl[i + 4:i + 14]) == (1, 0, 128, 1, 129)
    with pytest.raises(ValueError):
        nativepack.pack(host, _elf(), b"", "Demo", b"DeMo", doc_icon=str(b))


def test_addicon(tmp_path):
    pytest.importorskip("PIL")
    from PIL import Image
    from encoreos import addicon
    png = tmp_path / "i.png"
    Image.new("RGBA", (256, 256), (200, 40, 40, 255)).save(png)
    app = macbinary.encode("PC Monitor", b"APPL", b"EnPM", b"pef",
                           build_resource_fork([("cfrg", 0, None, b"c"), ("ICN#", 128, None, b"mine")]))
    out = macbinary.decode(addicon.add_icon(app, str(png)))
    fork = ResourceFork(out.rsrc)
    assert fork.get("ICN#", 128).data == b"mine"          # its own icon wins
    assert fork.get("icns", 128) is not None and fork.get("BNDL", 128).data[:4] == b"EnPM"
    assert fork.get("cfrg", 0).data == b"c"
    assert out.finder_flags & nativepack.HAS_BUNDLE
    # the image build's map names programs that exist
    root = os.path.join(ROOT, "os", "icons")
    for line in open(os.path.join(root, "icons.txt")):
        if line.strip() and not line.startswith("#"):
            assert os.path.exists(os.path.join(root, line.rstrip("\n").split("\t")[1])), line
