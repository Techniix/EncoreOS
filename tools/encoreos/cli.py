# SPDX-License-Identifier: GPL-2.0-or-later
"""``encoreos`` command line.

  encoreos inspect IMAGE                  what's on the disc
  encoreos ls IMAGE [MACPATH]             list a folder
  encoreos verify IMAGE                   find damaged files (bad rips)
  encoreos extract IMAGE OUT [--all]      System Folder (or volume) to OUT
  encoreos pef FILE                       dump a PEF container's imports/exports
  encoreos oracle mkboot DISC OUT [--drivers-from DISC2]
  encoreos oracle install DISC OUT.hfs --ndrvloader LOADER --agree-license
                                        run Apple's installer onto a virtio disk
  encoreos oracle snapshot BOOT LAUNCHER.bin OUT
                                          boot once, save a booted snapshot
  encoreos oracle run BOOT APP.bin... --expect FILE
  encoreos oracle run --snapshot OUT APP.bin... --expect FILE
                                          real Mac OS 9 under QEMU, run apps
  encoreos probe gen SUITE.yaml... -o DIR  generate probe app sources
  encoreos probe diff EXPECTED.jsonl ACTUAL.jsonl
  encoreos audit EXTRACT_DIR [--target Finder] [--interfaces DEFS]
                              [--headers DIR] [--rom]
                                          Finder dependency report
  encoreos fpcensus EXTRACT_DIR [--rom] [--json OUT]
                                          FP / AltiVec instruction census
  encoreos icon convert ICON OUT.icns [--preview P.png]
                                          classic icon family from an app icon
  encoreos icon app APP OUT.icns [--cache DIR] [--preview P.png]
                                          find a Linux app's icon and convert it
  encoreos icon generic OUT_DIR [--preview]
  encoreos settings DISK                  EncoreOS Preferences on a Mac disk and the
                                          machine they ask for (applied at start)
  encoreos launch DISK [--dry-run] [-- QEMU ARGS]
                                          start Mac OS with those settings
                                          (ENCOREOS_QEMU, ENCOREOS_MACOS_ROM,
                                          ENCOREOS_NDRVLOADER, ENCOREOS_DISPLAY_NDRV)
  encoreos bridge-gen SCHEMA OUT_DIR      EncoreBridgeLib calls from bridge/schema.toml
  encoreos splash-art ROM OUT_DIR [--preview]
                                          Happy Mac from the user's Mac OS ROM file
                                          EncoreOS's generic classic icons
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from . import __version__
from .disk import open_image


def _cmd_inspect(args) -> int:
    from .pipeline.inspect import inspect_image

    with open_image(args.image) as image:
        report = inspect_image(image)
    if args.json:
        print(json.dumps(report.to_dict(), indent=2, ensure_ascii=False))
        return 0
    print(f"Image:   {report.image} (layout: {report.layout})")
    for v in report.volumes:
        print(f"Volume:  {v['name']!r} {v['kind']}, {v['files']} files, "
              f"{v['folders']} folders, blessed: {v['blessed']}")
    if report.system_folder:
        print(f"System Folder: {report.system_folder}")
    for k in report.key_files:
        print(f"  {k.role:7} {k.mac_path}  {k.version or '?'}"
              + (f"  ({k.long_version})" if k.long_version else ""))
    for item in report.installer_items[:20]:
        print(f"Installer item: {item}")
    for note in report.notes:
        print(f"Note: {note}")
    return 0


def _cmd_ls(args) -> int:
    with open_image(args.image) as image:
        vol = image.boot_volume
        if vol is None:
            print("no Mac volume found", file=sys.stderr)
            return 1
        node = vol.lookup(args.path or "")
        if node is None:
            print(f"not found: {args.path}", file=sys.stderr)
            return 1
        items = vol.children(node.cnid) if node.is_dir else [node]
        for n in items:
            if n.is_dir:
                print(f"{'folder':>10}  {'':4} {'':4}  {n.name}/")
            else:
                size = (n.data.size if n.data else 0)
                rsize = (n.rsrc.size if n.rsrc else 0)
                print(f"{size:>10}  {n.file_type:4} {n.creator:4}  {n.name}"
                      + (f"  [rsrc {rsize}]" if rsize else ""))
    return 0


def _cmd_extract(args) -> int:
    from .pipeline.extract import extract

    out = Path(args.out)
    with open_image(args.image) as image:
        result = extract(image, out, whole_volume=args.all)
    print(f"Extracted {result.items} items ({result.bytes_written:,} bytes) to {out}")
    print(f"Manifest: {out / 'manifest.json'}")
    return 0


def _cmd_verify(args) -> int:
    from .pipeline.verify import verify_image

    with open_image(args.image) as image:
        report = verify_image(image, whole_volume=not args.system_folder)
    if args.json:
        print(json.dumps(report.to_dict(), indent=2, ensure_ascii=False))
        return 0 if report.usable else 2
    print(f"Checked {report.files_checked} files ({report.bytes_read:,} bytes).")
    for p in report.key_problems:
        print(f"KEY FILE  {p.key_file}: {p.mac_path} [{p.fork}] {p.issue}")
    others = [p for p in report.problems if not p.key_file]
    if others:
        print(f"{len(others)} other damaged item(s)"
              + ("; first 20:" if len(others) > 20 else ":"))
        for p in others[:20]:
            print(f"  {p.mac_path} [{p.fork}] {p.issue}")
    if report.usable:
        print("Result: usable" + (" (damage outside the key files)" if others else ""))
        return 0
    print("Result: NOT usable for EncoreOS: key boot files are damaged. "
          "Try another copy of the disc.")
    return 2


def _cmd_pef(args) -> int:
    from .mac import pef

    container = pef.parse(Path(args.file).read_bytes())
    print(f"Architecture: {container.architecture}, version {container.current_version:#x}")
    for s in container.sections:
        print(f"  section {s.index}: {s.kind:14} {s.name or '':10} "
              f"size {s.total_size:#x} packed {s.packed_size:#x}")
    for lib in container.libraries:
        flags = " (weak)" if lib.weak else ""
        print(f"import {lib.name}{flags}: {len(lib.symbols)} symbols")
        if args.symbols:
            for sym in lib.symbols:
                print(f"    {sym.name} [{sym.symbol_class}{', weak' if sym.weak else ''}]")
    print(f"exports: {len(container.exports)}")
    if args.symbols:
        for e in container.exports:
            print(f"    {e.name} [{e.symbol_class}] section {e.section}")
    return 0


def _cmd_fpcensus(args) -> int:
    from .audit.fragments import scan_extracted, scan_rom
    from .audit.ppcstats import census_fragments
    from .pipeline.extract import iter_extracted

    extract_dir = Path(args.extract_dir)
    frags = scan_extracted(extract_dir)
    if args.rom:
        rom = next((d for e, d, _r in iter_extracted(extract_dir)
                    if e.get("type") == "tbxi"), None)
        if rom is not None:
            scan_rom(rom, frags)
    result = census_fragments(frags.fragments)
    t = result["total"]
    print(f"{result['fragments']} PowerPC fragments, {t['instructions']} words of code")
    print(f"FP arithmetic {t['fp_arith']} (single {t['fp_arith_single']}, "
          f"fused {t['fused_multiply_add']}), AltiVec {t['altivec']}")
    print(f"FPSCR reads {t['fpscr_reads']} + record forms {t['fp_record_forms']} "
          f"= {t['fpscr_reads_per_1000_arith']} per 1000 FP arithmetic; "
          f"FPSCR writes {t['fpscr_writes']}")
    for row in result["top"]:
        print(f"  {row['fp_arith']:7d} arith {row['fpscr_reads']:4d} reads "
              f"{row['altivec']:6d} vec  {row['fragment']}")
    if args.json:
        Path(args.json).write_text(json.dumps(result, indent=2) + "\n")
    return 0


def _cmd_audit(args) -> int:
    from .audit.fragments import scan_extracted, scan_rom
    from .audit.interfaces import InterfaceIndex
    from .audit.report import build_report, markdown_summary
    from .pipeline.extract import iter_extracted

    extract_dir = Path(args.extract_dir)
    frags = scan_extracted(extract_dir)
    if args.rom:
        rom = next(((d, r) for e, d, r in iter_extracted(extract_dir)
                    if e.get("type") == "tbxi"), None)
        if rom is None:
            frags.errors.append("no Mac OS ROM file in the extract")
        else:
            scan_rom(rom[0], frags)
    interfaces = None
    if args.interfaces or args.headers:
        interfaces = (InterfaceIndex.load(Path(args.interfaces)) if args.interfaces
                      else InterfaceIndex())
        if args.headers:
            from .audit.interfaces import add_c_headers
            add_c_headers(interfaces, Path(args.headers))

    want = args.target.casefold()
    target = next((f for f in frags.fragments
                   if f.name.casefold() == want
                   or f.source.split(":")[-1].casefold() == want), None)
    if target is None:
        print(f"no fragment named {args.target!r}; found: "
              + ", ".join(sorted({f.name for f in frags.fragments})[:40]), file=sys.stderr)
        return 1
    target_rsrc = next((r for e, _d, r in iter_extracted(extract_dir)
                        if e["mac_path"] == target.source), b"")
    report = build_report(target, frags, target_rsrc, interfaces)
    out = Path(args.out or extract_dir / "audit")
    out.mkdir(parents=True, exist_ok=True)
    stem = target.name.replace(" ", "_")
    (out / f"{stem}.imports.json").write_text(json.dumps(report, indent=2) + "\n")
    (out / f"{stem}.imports.md").write_text(markdown_summary(report))
    print(markdown_summary(report))
    print(f"Wrote {out / (stem + '.imports.json')}")
    return 0


def _cmd_oracle_mkboot(args) -> int:
    from .oracle.boot import ComposeError, compose

    try:
        out = compose(Path(args.disc), Path(args.out),
                      Path(args.drivers_from) if args.drivers_from else None)
    except ComposeError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    print(f"Bootable oracle image: {out}")
    return 0


def _cmd_oracle_install(args) -> int:
    from .oracle.install import install

    try:
        install(Path(args.disc), Path(args.out), Path(args.ndrvloader),
                size_mb=args.size_mb, agree_license=args.agree_license,
                keep_setup_assistant=args.keep_setup_assistant)
    except (RuntimeError, TimeoutError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    return 0


def _cmd_oracle_run(args) -> int:
    import shutil as _shutil
    import tempfile as _tempfile

    from .mac import macbinary
    from .oracle import hfsutil, qemu

    if args.snapshot and args.boot:
        args.apps.insert(0, args.boot)     # no boot image in snapshot mode
        args.boot = None
    if not args.snapshot and not args.boot:
        print("give a boot image or --snapshot", file=sys.stderr)
        return 2
    work = Path(_tempfile.mkdtemp(prefix="encoreos-run-"))
    state = None
    expect = list(args.expect)
    try:
        results = Path(args.results) if args.results else work / "results.hfs"
        hfsutil.make_volume(results, "Results", args.results_mb)
        if args.put:
            # files a test program looks for on the Results volume
            with hfsutil.HFSSession(results) as hfs:
                for f in args.put:
                    hfs.put("", Path(f).name, b"TEXT", b"ttxt", Path(f).read_bytes())
        if args.snapshot:
            # Booted snapshot: apps go to Results:Run for the EncoreOS Launcher
            snap = Path(args.snapshot)
            image, state = snap / "boot.img", snap / "vm.state"
            meta = json.loads((snap / "snapshot.json").read_text())
            if meta.get("qemu") != qemu.QEMU:
                print(f"warning: snapshot made with {meta.get('qemu')}, running {qemu.QEMU}",
                      file=sys.stderr)
            with hfsutil.HFSSession(results) as hfs:
                hfs.mkdirs("Run")
                for app in args.apps:
                    blob = Path(app).read_bytes()
                    hfs.put_macbinary("Run", blob)
                    print(f"Added {macbinary.decode(blob).name} to Results:Run")
            if "launcher.done" not in expect:
                expect.append("launcher.done")
        else:
            image = work / "boot.img"
            _shutil.copyfile(Path(args.boot), image)
            with hfsutil.HFSSession(image, hfsutil.hfs_partition_number(image)) as hfs:
                hfs.mkdirs("System Folder:Startup Items")
                for app in args.apps:
                    blob = Path(app).read_bytes()
                    hfs.put_macbinary("System Folder:Startup Items", blob)
                    print(f"Added {macbinary.decode(blob).name} to Startup Items")
        print(("Restoring snapshot" if state else "Booting") + f" (timeout {args.timeout}s)...")
        res = qemu.run(image, results, expect, timeout=args.timeout,
                       poll=1 if state else 10,
                       screenshot=Path(args.screenshot) if args.screenshot else None,
                       state=state, type_text=args.type)
        if args.collect:
            qemu.collect(results, Path(args.collect))
    finally:
        _shutil.rmtree(work, ignore_errors=True)
    print(f"Finished in {res.elapsed:.0f}s" + (" (timed out)" if res.timed_out else ""))
    for name, data in res.found.items():
        print(f"--- {name} ---")
        print(data.decode("mac_roman", "replace").rstrip())
    return 1 if res.timed_out else 0


def _cmd_oracle_snapshot(args) -> int:
    import hashlib
    import shutil as _shutil

    from .mac import macbinary
    from .oracle import hfsutil, qemu

    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    image = out / "boot.img"
    _shutil.copyfile(Path(args.boot), image)
    with hfsutil.HFSSession(image, hfsutil.hfs_partition_number(image)) as hfs:
        hfs.mkdirs("System Folder:Startup Items")
        blob = Path(args.launcher).read_bytes()
        hfs.put_macbinary("System Folder:Startup Items", blob)
        print(f"Added {macbinary.decode(blob).name} to Startup Items")
    print(f"Booting and waiting {args.wait:.0f}s for Mac OS to settle...")
    secs = qemu.snapshot(image, out / "vm.state", wait=args.wait, memory_mb=args.memory)
    meta = {
        "qemu": qemu.QEMU,
        "memory_mb": args.memory,
        "boot_sha256": hashlib.sha256(image.read_bytes()).hexdigest(),
        "wait_s": args.wait,
    }
    (out / "snapshot.json").write_text(json.dumps(meta, indent=2) + "\n")
    print(f"Saved {out / 'vm.state'} in {secs:.0f}s; "
          f"use: encoreos oracle run --snapshot {out} APP.bin ...")
    return 0


def _cmd_profile(args) -> int:
    import shutil as _shutil
    import tempfile as _tempfile

    from .oracle import hfsutil, profile, qemu

    if args.snapshot and args.boot:
        args.apps.insert(0, args.boot)     # no boot image in snapshot mode
        args.boot = None
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    perf = profile.find_perf() if args.perf else None
    if args.perf and not perf:
        print("warning: perf not found; set ENCOREOS_PERF", file=sys.stderr)
    mon = profile.Monitor(perf, out / "perf.data" if perf else None)
    prof = profile.Profile(label=args.label or ("idle" if not args.apps else "apps"),
                           qemu=qemu.QEMU, machine=qemu.MACHINE, window=profile.Window())
    snap = Path(args.snapshot) if args.snapshot else None
    image = snap / "boot.img" if snap else (Path(args.boot) if args.boot else None)
    if image is None:
        print("give a boot image or --snapshot", file=sys.stderr)
        return 2
    state = snap / "vm.state" if snap else None
    if not args.apps:
        warmup = args.warmup if args.warmup is not None else (5 if snap else 90)
        print(f"Measuring {args.seconds:.0f}s of idle after {warmup:.0f}s warm-up...")
        work = Path(_tempfile.mkdtemp(prefix="encoreos-profile-"))
        try:
            run_image = image
            if not snap:
                # never boot the user's image itself: Mac OS writes to it
                run_image = work / "boot.img"
                _shutil.copyfile(image, run_image)
            qemu.idle(run_image, args.seconds, warmup, mon, state=state)
        finally:
            _shutil.rmtree(work, ignore_errors=True)
        prof.notes.append(f"idle desktop, warm-up {warmup:.0f} s")
    else:
        if not snap:
            print("apps are profiled from a snapshot (--snapshot)", file=sys.stderr)
            return 2
        from .mac import macbinary
        work = Path(_tempfile.mkdtemp(prefix="encoreos-profile-"))
        try:
            results = work / "results.hfs"
            hfsutil.make_volume(results, "Results", 16)
            with hfsutil.HFSSession(results) as hfs:
                hfs.mkdirs("Run")
                for app in args.apps:
                    blob = Path(app).read_bytes()
                    hfs.put_macbinary("Run", blob)
                    print(f"Added {macbinary.decode(blob).name} to Results:Run")
            res = qemu.run(image, results, ["launcher.done"], timeout=args.timeout,
                           poll=1, state=state, monitor=mon)
            qemu.collect(results, out / "results")
            for f in sorted((out / "results").glob("*.out")):
                rows = profile.parse_benchmarks(f.read_bytes().decode("mac_roman", "replace"))
                if rows:
                    prof.benchmarks[f.name] = rows
            if res.timed_out:
                prof.notes.append("timed out before launcher.done")
        finally:
            _shutil.rmtree(work, ignore_errors=True)
    prof.window, prof.perf_top = mon.window, mon.perf_top
    profile.write(prof, out)
    print(f"Host CPU {prof.window.cpu_percent}% of one core over {prof.window.seconds}s; "
          f"report in {out / 'profile.md'}")
    return 0


def _cmd_probe_gen(args) -> int:
    from .probe.gen import SpecError, generate, load

    try:
        written = generate([Path(p) for p in args.specs], Path(args.out))
    except SpecError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    total = sum(len(load(Path(p)).cases) for p in args.specs)
    for path in written:
        print(f"wrote {path}")
    print(f"{len(written)} suite(s), {total} case(s)")
    return 0


def _cmd_probe_diff(args) -> int:
    from .probe.diff import diff, format_report, load_run

    report = diff(load_run(Path(args.expected)), load_run(Path(args.actual)))
    print(format_report(report))
    return 0 if report.clean else 1


def _cmd_icon_convert(args) -> int:
    from .icons.convert import convert, load_source, preview

    family = convert(load_source(Path(args.icon)))
    Path(args.out).write_bytes(family.encode())
    if args.preview:
        preview(family).save(args.preview)
    print(f"{args.out}: {', '.join(family.elements)}")
    return 0


def _cmd_icon_app(args) -> int:
    from .icons.convert import preview
    from .icons.lookup import icon_for_app

    family, source = icon_for_app(args.app, Path(args.cache) if args.cache else None,
                                  linux_badge=not args.no_badge)
    Path(args.out).write_bytes(family.encode())
    if args.preview:
        preview(family).save(args.preview)
    print(f"{args.out}: from {source}")
    return 0


def _cmd_settings(args) -> int:
    from .settings import machine_from, read_prefs

    prefs = read_prefs(Path(args.disk))
    if not prefs:
        print("no EncoreOS Preferences on this disk: defaults apply")
    for k, v in prefs.items():
        print(f"{k}={v}")
    m = machine_from(prefs)
    print(f"machine: {m.memory_mb} MB, cpu {m.cpu}, network {m.net}")
    for n in m.notes:
        print(f"note: {n}")
    print("qemu: " + " ".join(m.qemu_args()))
    return 0


def _cmd_launch(args) -> int:
    import os
    import subprocess

    from .settings import launch_args

    env = os.environ
    missing = [v for v in ("ENCOREOS_MACOS_ROM", "ENCOREOS_NDRVLOADER") if not env.get(v)]
    if missing:
        print("set " + " and ".join(missing))
        return 2
    cmd, m = launch_args(Path(args.disk), env.get("ENCOREOS_QEMU", "qemu-system-ppc"),
                         env["ENCOREOS_MACOS_ROM"], env["ENCOREOS_NDRVLOADER"],
                         env.get("ENCOREOS_DISPLAY_NDRV"), extra=args.qemu_args)
    for n in m.notes:
        print(f"note: {n}")
    if args.dry_run:
        print(" ".join(cmd))
        return 0
    return subprocess.call(cmd, env={**os.environ, **m.env()})


def _cmd_bridge_gen(args) -> int:
    from .bridge_gen import write

    for p in write(Path(args.schema), Path(args.out_dir)):
        print(p)
    return 0


def _cmd_splash_art(args) -> int:
    from .pipeline.splash_art import happy_mac, to_raw

    icon = happy_mac(Path(args.rom))
    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    (out / "happymac.raw").write_bytes(to_raw(icon))
    if args.preview:
        from PIL import Image
        Image.frombytes("RGBA", (icon.width, icon.height), icon.rgba).save(out / "happymac.png")
    print(f"{out / 'happymac.raw'}: {icon.width}x{icon.height}")
    return 0


def _cmd_icon_generic(args) -> int:
    from .icons.convert import preview
    from .icons.generic import GENERIC, generic

    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    for kind in GENERIC:
        fam = generic(kind)
        (out / f"{kind}.icns").write_bytes(fam.encode())
        if args.preview:
            preview(fam).save(out / f"{kind}-preview.png")
        print(out / f"{kind}.icns")
    return 0


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(prog="encoreos", description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--version", action="version", version=f"encoreos {__version__}")
    sub = p.add_subparsers(dest="cmd", required=True)

    s = sub.add_parser("inspect", help="identify a disc image")
    s.add_argument("image")
    s.add_argument("--json", action="store_true")
    s.set_defaults(func=_cmd_inspect)

    s = sub.add_parser("ls", help="list a folder on the disc")
    s.add_argument("image")
    s.add_argument("path", nargs="?", default="")
    s.set_defaults(func=_cmd_ls)

    s = sub.add_parser("extract", help="extract the System Folder")
    s.add_argument("image")
    s.add_argument("out")
    s.add_argument("--all", action="store_true", help="extract the whole volume")
    s.set_defaults(func=_cmd_extract)

    s = sub.add_parser("verify", help="check a disc image for damaged files")
    s.add_argument("image")
    s.add_argument("--system-folder", action="store_true",
                   help="only check the System Folder")
    s.add_argument("--json", action="store_true")
    s.set_defaults(func=_cmd_verify)

    s = sub.add_parser("pef", help="dump a PEF container")
    s.add_argument("file")
    s.add_argument("--symbols", action="store_true")
    s.set_defaults(func=_cmd_pef)

    s = sub.add_parser("audit", help="Finder dependency audit of an extract")
    s.add_argument("extract_dir")
    s.add_argument("--target", default="Finder")
    s.add_argument("--interfaces", help="Multiversal defs/ folder")
    s.add_argument("--headers", help="C interface headers to index too "
                   "(e.g. Universal Interfaces 3.4 from your MPW install)")
    s.add_argument("--rom", action="store_true", help="also scan Mac OS ROM libraries (tbxi)")
    s.add_argument("--out")
    s.set_defaults(func=_cmd_audit)

    s = sub.add_parser("fpcensus", help="FP/AltiVec instruction census of an extract")
    s.add_argument("extract_dir")
    s.add_argument("--rom", action="store_true", help="include Mac OS ROM libraries")
    s.add_argument("--json", help="write the full census here")
    s.set_defaults(func=_cmd_fpcensus)

    s = sub.add_parser("oracle", help="real Mac OS 9 under QEMU (reference VM)")
    osub = s.add_subparsers(dest="oracle_cmd", required=True)
    o = osub.add_parser("mkboot", help="make a bootable image from your disc")
    o.add_argument("disc")
    o.add_argument("out")
    o.add_argument("--drivers-from", help="a second disc of yours with driver partitions")
    o.set_defaults(func=_cmd_oracle_mkboot)
    o = osub.add_parser("install", help="install Mac OS from your disc onto a new virtio disk image")
    o.add_argument("disc", help="your Mac OS install CD image")
    o.add_argument("out", help="new HFS disk image to create")
    o.add_argument("--ndrvloader", required=True,
                   help="EncoreOS driver loader with the virtio block driver (guest/classicvirtio)")
    o.add_argument("--size-mb", type=int, default=2048)
    o.add_argument("--agree-license", action="store_true",
                   help="agree to Apple's software licence for your disc when the installer asks")
    o.add_argument("--keep-setup-assistant", action="store_true",
                   help="leave Apple's Setup Assistant to run at first boot")
    o.set_defaults(func=_cmd_oracle_install)
    o = osub.add_parser("snapshot", help="boot once with the EncoreOS Launcher and save the VM state")
    o.add_argument("boot", help="image from 'oracle mkboot'")
    o.add_argument("launcher", help="EncoreOSLauncher.bin (probe/launcher)")
    o.add_argument("out", help="snapshot folder (boot.img, vm.state, snapshot.json)")
    o.add_argument("--wait", type=float, default=60, help="seconds to let Mac OS settle")
    o.add_argument("--memory", type=int, default=512)
    o.set_defaults(func=_cmd_oracle_snapshot)

    o = osub.add_parser("run", help="boot (or restore a snapshot), run guest apps, collect results")
    o.add_argument("boot", nargs="?", help="image from 'oracle mkboot' (not with --snapshot)")
    o.add_argument("apps", nargs="+", help="MacBinary (.bin) guest applications")
    o.add_argument("--expect", action="append", default=[],
                   help="result file the apps write to the Results volume (repeatable)")
    o.add_argument("--timeout", type=float, default=600)
    o.add_argument("--results", help="keep the Results volume image at this path")
    o.add_argument("--results-mb", type=int, default=16)
    o.add_argument("--screenshot", help="save a PNG of the screen at the end")
    o.add_argument("--collect", help="copy every file on the Results volume into this folder")
    o.add_argument("--snapshot", help="folder from 'oracle snapshot': restore instead of booting")
    o.add_argument("--put", action="append", default=[],
                   help="copy this host file to the Results volume first, as TEXT (repeatable)")
    o.add_argument("--type", help="type this text over QMP once Results:probe-keys.ready exists, "
                                  "then Return ({alt-x}, {ctrl-x}, {cmd-x} for modifiers)")
    o.set_defaults(func=_cmd_oracle_run)

    s = sub.add_parser("profile", help="host CPU, wake-ups, perf and benchmark report for a session")
    s.add_argument("boot", nargs="?", help="image from 'oracle mkboot' (idle profiling)")
    s.add_argument("apps", nargs="*", help="Mac apps (MacBinary) to run from a snapshot")
    s.add_argument("--snapshot", help="folder from 'oracle snapshot'")
    s.add_argument("--seconds", type=float, default=60, help="idle window (default 60)")
    s.add_argument("--warmup", type=float, help="seconds before the idle window (90 booting, 5 restoring)")
    s.add_argument("--timeout", type=float, default=300)
    s.add_argument("--perf", action="store_true", help="also record host symbols with perf")
    s.add_argument("--label", help="name for the report")
    s.add_argument("--out", required=True, help="folder for profile.json, profile.md")
    s.set_defaults(func=_cmd_profile)

    s = sub.add_parser("icon", help="classic Mac OS icons for Linux apps")
    isub = s.add_subparsers(dest="icon_cmd", required=True)
    o = isub.add_parser("convert", help="make an icns icon family from an app's own icon")
    o.add_argument("icon", help="PNG, ICO or SVG (SVG needs cairosvg)")
    o.add_argument("out", help="icns resource data to write")
    o.add_argument("--preview", help="also write a PNG strip of every variant")
    o.set_defaults(func=_cmd_icon_convert)
    o = isub.add_parser("app", help="find a Linux app's own icon (XDG, Flatpak) and convert it")
    o.add_argument("app", help="a .desktop file or desktop ID (org.gnome.Calculator)")
    o.add_argument("out", help="icns resource data to write")
    o.add_argument("--cache", help="directory of converted icons, keyed by source hash")
    o.add_argument("--no-badge", action="store_true",
                   help="leave out the penguin badge that marks Linux applications")
    o.add_argument("--preview", help="also write a PNG strip of every variant")
    o.set_defaults(func=_cmd_icon_app)
    o = isub.add_parser("generic", help="write EncoreOS's generic classic icons")
    o.add_argument("out_dir")
    o.add_argument("--preview", action="store_true", help="also write PNG strips")
    o.set_defaults(func=_cmd_icon_generic)

    s = sub.add_parser("settings", help="EncoreOS Preferences on a Mac disk and the machine they ask for")
    s.add_argument("disk", help="Mac OS disk image (HFS or HFS+, bare or partitioned)")
    s.set_defaults(func=_cmd_settings)

    s = sub.add_parser("launch", help="start Mac OS from an EncoreOS disk with its saved machine settings")
    s.add_argument("disk")
    s.add_argument("--dry-run", action="store_true", help="print the command instead")
    s.add_argument("qemu_args", nargs="*", help="extra QEMU arguments (after --)")
    s.set_defaults(func=_cmd_launch)

    s = sub.add_parser("bridge-gen", help="generate EncoreBridgeLib's calls from bridge/schema.toml")
    s.add_argument("schema")
    s.add_argument("out_dir")
    s.set_defaults(func=_cmd_bridge_gen)

    s = sub.add_parser("splash-art", help="startup artwork from the user's Mac OS ROM file")
    s.add_argument("rom", help="the 'Mac OS ROM' file from the user's disc")
    s.add_argument("out_dir")
    s.add_argument("--preview", action="store_true", help="also write happymac.png (needs Pillow)")
    s.set_defaults(func=_cmd_splash_art)

    s = sub.add_parser("probe", help="differential API probes")
    psub = s.add_subparsers(dest="probe_cmd", required=True)
    o = psub.add_parser("gen", help="generate probe app sources from YAML suites")
    o.add_argument("specs", nargs="+")
    o.add_argument("-o", "--out", required=True)
    o.set_defaults(func=_cmd_probe_gen)
    o = psub.add_parser("diff", help="compare two probe runs (.jsonl)")
    o.add_argument("expected")
    o.add_argument("actual")
    o.set_defaults(func=_cmd_probe_diff)

    args = p.parse_args(argv)
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
