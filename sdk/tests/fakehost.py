#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""A stand-in app host for testing native programs without Mac OS.

Runs PROGRAM with a SOCK_SEQPACKET channel as fd 3 and answers its frames:
HELLO with the ABI, each answered call with status 0 and zero-filled
results (enough bytes for any reply), so a program runs its Toolbox calls
to the end. Prints a count of the calls by function number.

  fakehost.py [--max-calls N] PROGRAM
"""
import collections
import os
import socket
import struct
import subprocess
import sys


def main():
    args = sys.argv[1:]
    limit = None
    if args[:1] == ["--max-calls"]:
        limit = int(args[1])
        args = args[2:]
    a, b = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
    env = dict(os.environ, ENCORE_APP_FD="3")
    p = subprocess.Popen(args, pass_fds=(b.fileno(), 3), env=env,
                         preexec_fn=lambda: os.dup2(b.fileno(), 3))
    b.close()
    counts = collections.Counter()
    seq = 0
    total = 0
    while True:
        try:
            f = a.recv(2 << 20)
        except ConnectionResetError:
            break
        if not f:
            break
        magic, kind, abi, s, n = struct.unpack(">2sBBII", f[:12])
        assert magic == b"EN", f[:12]
        assert len(f) == 12 + n, (len(f), n)
        if kind == 6:
            seq += 1
            a.send(struct.pack(">2sBBII", b"EN", 6, 1, seq, 4) + struct.pack(">I", 1))
            continue
        body = f[12:]
        off = 0
        while off < len(body):
            fn, alen = struct.unpack(">II", body[off:off + 8])
            counts[fn] += 1
            total += 1
            off += 8 + alen
        assert off == len(body), "records do not fill the frame"
        if kind == 2:
            seq += 1
            res = struct.pack(">I", 0) + b"\0" * 4096
            a.send(struct.pack(">2sBBII", b"EN", 3, 1, seq, len(res)) + res)
        if limit and total >= limit:
            break
    a.close()
    rc = p.wait()
    print("exit %d, %d calls: %s" % (rc, total, dict(counts.most_common(8))))
    return rc


if __name__ == "__main__":
    sys.exit(main())
