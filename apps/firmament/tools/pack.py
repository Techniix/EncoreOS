#!/usr/bin/env python3
"""Lays files one behind the other into the pack pack.c reads.

    python3 pack.py OUTPUT FILE...

'FwPk', the number of files, then for each its name (24 bytes, zeros behind)
and where it begins and how long it is; big-endian, 32 bits. A file that has
not changed is written the same, byte for byte.

SPDX-License-Identifier: MIT
"""
import pathlib
import struct
import sys

files = sorted((pathlib.Path(a) for a in sys.argv[2:]), key=lambda p: p.name)
at, table, body = 8 + 32 * len(files), b"", []
for p in files:
    data, name = p.read_bytes(), p.name.encode("ascii")
    if len(name) > 23:
        sys.exit(f"{p.name}: the name is longer than 23 letters")
    table += struct.pack(">24sII", name, at, len(data))
    body.append(data)
    at += len(data)
pathlib.Path(sys.argv[1]).write_bytes(b"FwPk" + struct.pack(">I", len(files)) + table + b"".join(body))
