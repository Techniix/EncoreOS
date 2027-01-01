#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Checks macrt's hypercall (docs/design/hypercall.md) without Mac OS: a few
instructions in the place of the firmware call every built-in service and
leave the answers in memory, where QMP reads them.

    hypercall.py QEMU-SYSTEM-PPC

Needs powerpc-linux-gnu-gcc. The same with Mac OS, its virtual memory and
the native modules is guest/hypercall/test.
"""
import json
import os
import socket
import struct
import subprocess
import sys
import tempfile
import time
import zlib

TEXT = b"123456789"
OUT, DONE, COPY, FILL = 0x1000, 0x1800, 0x2000, 0x2100
# service, then r4, r5, r6; names are places in the program
CALLS = [("0", "0", "0", "0"), ("1", "text", "9", "0"), ("1", "text + 4", "5", "crc4"), ("2", f"{COPY:#x}", "text", "9"),
         ("2", f"{COPY + 2:#x}", f"{COPY:#x}", "7"), ("3", f"{FILL:#x}", "0x41", "16"), ("4", "name", "0", "0"),
         ("4", "nobody", "0", "0"), ("0x99", "0", "0", "0")]


def program() -> str:
    s = ["\t.globl _start", "_start:", "\t.space 0x100", f"\tlis 31, {OUT}@h", f"\tori 31, 31, {OUT}@l"]
    for call in CALLS:
        for reg, v in enumerate(call, 3):
            s += [f"\tlis {reg}, ({v})@h", f"\tori {reg}, {reg}, ({v})@l"]
        # r7 must come through unchanged
        s += ["\tli 7, 0x77", "\t.long 0x18454E43", "\tstw 3, 0(31)", "\tstw 4, 4(31)", "\tstw 5, 8(31)", "\tstw 7, 12(31)", "\taddi 31, 31, 16"]
    s += [f"\tlis 31, {DONE}@h", f"\tori 31, 31, {DONE}@l", "\tlis 3, 0x600D", "\tstw 3, 0(31)", "1:\tb 1b",
          f'text:\t.ascii "{TEXT.decode()}"', 'name:\t.asciz "encore.crc32"', 'nobody:\t.asciz "nobody.home"',
          f"\t.set crc4, {zlib.crc32(TEXT[:4]):#x}"]
    return "\n".join(s) + "\n"


def main() -> int:
    qemu = sys.argv[1]
    with tempfile.TemporaryDirectory() as d:
        p = lambda n: os.path.join(d, n)
        with open(p("t.s"), "w") as f:
            f.write(program())
        cross = os.environ.get("CROSS", "powerpc-linux-gnu-")
        subprocess.run([cross + "gcc", "-nostdlib", "-static", "-Wl,-Ttext=0xfff00000,--build-id=none", "-o", p("t.elf"), p("t.s")], check=True)
        subprocess.run([cross + "objcopy", "-O", "binary", "-j", ".text", p("t.elf"), p("t.bin")], check=True)
        vm = subprocess.Popen([qemu, "-M", "paravirt", "-m", "64", "-bios", p("t.bin"), "-display", "none", "-nodefaults",
                               "-serial", "none", "-monitor", "none", "-qmp", f"unix:{p('q')},server=on,wait=off"])
        try:
            s = socket.socket(socket.AF_UNIX)
            for _ in range(100):
                try:
                    s.connect(p("q"))
                    break
                except OSError:
                    time.sleep(0.1)
            f = s.makefile("rw")
            f.readline()

            def cmd(name, **args):
                f.write(json.dumps({"execute": name, "arguments": args}) + "\n")
                f.flush()
                while "return" not in (r := json.loads(f.readline())):
                    if "error" in r:
                        raise RuntimeError(r)

            cmd("qmp_capabilities")
            for _ in range(100):
                cmd("pmemsave", val=0, size=0x3000, filename=p("mem"))
                with open(p("mem"), "rb") as m:
                    mem = m.read()
                if mem[DONE:DONE + 4] == b"\x60\x0d\0\0":
                    break
                time.sleep(0.1)
            else:
                print("hypercall: the program did not come to its end")
                return 1
        finally:
            vm.kill()
            vm.wait()
    got = [struct.unpack_from(">iIII", mem, OUT + 16 * i) for i in range(len(CALLS))]
    crc = zlib.crc32(TEXT)
    checks = {
        "version": got[0][:2] == (0, 1) and got[0][2] >= 5,
        "CRC-32": got[1][:2] == (0, crc),
        "CRC-32 in two parts": got[2][:2] == (0, crc),
        "memmove": got[3][0] == 0 and got[4][0] == 0 and mem[COPY:COPY + 10] == TEXT[:2] + TEXT[:7] + b"\0",
        "memset": got[5][0] == 0 and mem[FILL:FILL + 17] == b"A" * 16 + b"\0",
        "lookup": got[6][:2] == (0, 1),
        "lookup of a name nobody has": got[7][0] < 0,
        "no such service": got[8][0] == -1,
        "r7 unchanged": all(g[3] == 0x77 for g in got),
    }
    for name, ok in checks.items():
        print("ok  " if ok else "FAIL", name)
    if not all(checks.values()):
        print([(a, hex(b), hex(c), hex(d)) for a, b, c, d in got], mem[COPY:COPY + 12])
    return 0 if all(checks.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
