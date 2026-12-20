#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""A stand-in app host for testing native programs without Mac OS.

Runs PROGRAM with a SOCK_SEQPACKET channel as fd 3 and answers its frames:
(an event loop sees only null events, so give --max-calls N to end a
program that runs until it is quit)
HELLO with the ABI, each answered call with status 0 and zero-filled
results (enough bytes for any reply), so a program runs its Toolbox calls
to the end. Prints a count of the calls by function number.

With --press-return, a ModalDialog call that passes a filter runs that
filter the way Mac OS would (a CALLBACK frame with a Return key-down
event), serving the calls the filter makes, and answers ModalDialog with
the item the filter chose; the program's exit status shows what it saw.

  fakehost.py [--max-calls N] [--press-return] PROGRAM
"""
import collections
import os
import socket
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def number_of(name):
    with open(os.path.join(HERE, "..", "toolbox", "numbers.txt")) as fh:
        for line in fh:
            n, f = line.split()
            if f == name:
                return int(n)
    raise SystemExit("no function %s" % name)


class Host:
    def __init__(self, sock, limit, press_return):
        self.a = sock
        self.limit = limit
        self.seq = 0
        self.total = 0
        self.counts = collections.Counter()
        self.modal = number_of("ModalDialog") if press_return else None
        self.callbacks = 0

    def send(self, kind, body):
        self.seq += 1
        self.a.send(struct.pack(">2sBBII", b"EN", kind, 1, self.seq, len(body)) + body)

    def recv(self):
        try:
            f = self.a.recv(2 << 20)
        except ConnectionResetError:
            return None
        if not f:
            return None
        magic, kind, abi, s, n = struct.unpack(">2sBBII", f[:12])
        assert magic == b"EN", f[:12]
        assert len(f) == 12 + n, (len(f), n)
        return kind, f[12:]

    def run_filter(self, fid):
        """ModalDialog with a filter: Mac OS calls it with each event."""
        event = struct.pack(">HIIIH", 3, 0x240D, 0, 0, 0)     # keyDown, Return
        args = struct.pack(">II", 1, fid) + struct.pack(">I", 0x1000) + \
            struct.pack(">I", 1) + event + struct.pack(">II", 1, 0)
        self.send(4, args)
        self.callbacks += 1
        body = self.serve(until_callback_result=True)
        st, ret = struct.unpack(">iI", body[:8])
        assert st == 0, "callback failed: %d" % st
        item = struct.unpack(">i", body[8 + 16:8 + 20])[0]
        return ret, item

    def serve(self, until_callback_result=False):
        while True:
            got = self.recv()
            if got is None:
                return None
            kind, body = got
            if kind == 6:
                self.send(6, struct.pack(">I", 1))
                continue
            if kind == 5:
                assert until_callback_result, "a callback result nobody asked for"
                return body
            off = 0
            answer = None
            while off < len(body):
                fn, alen = struct.unpack(">II", body[off:off + 8])
                self.counts[fn] += 1
                self.total += 1
                if fn == self.modal:
                    fid = struct.unpack(">I", body[off + 8:off + 12])[0]
                    if fid:
                        ret, item = self.run_filter(fid)
                        answer = struct.pack(">ii", 0, item if ret else 0)
                off += 8 + alen
            assert off == len(body), "records do not fill the frame"
            if kind == 2:
                self.send(3, answer or (struct.pack(">I", 0) + b"\0" * 4096))
            if self.limit and self.total >= self.limit:
                return None


def main():
    args = sys.argv[1:]
    limit = None
    press = False
    while args[:1] and args[0].startswith("--"):
        if args[0] == "--max-calls":
            limit = int(args[1])
            args = args[2:]
        elif args[0] == "--press-return":
            press = True
            args = args[1:]
        else:
            raise SystemExit(__doc__)
    a, b = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
    env = dict(os.environ, ENCORE_APP_FD="3")
    p = subprocess.Popen(args, pass_fds=(b.fileno(), 3), env=env,
                         preexec_fn=lambda: os.dup2(b.fileno(), 3))
    b.close()
    h = Host(a, limit, press)
    h.serve()
    a.close()
    rc = p.wait()
    names = {}
    try:
        with open(os.path.join(HERE, "..", "toolbox", "numbers.txt")) as fh:
            for line in fh:
                n, f = line.split()
                names[int(n)] = f
        import yaml  # optional: the SDK's own calls' names
        for p in yaml.safe_load(open(os.path.join(HERE, "..", "toolbox", "pseudo.yaml"))) or []:
            names[p["number"]] = p["name"]
    except Exception:
        pass
    common = ", ".join("%s %d" % (names.get(fn, str(fn)), k) for fn, k in h.counts.most_common(8))
    print("exit %d, %d calls, %d callbacks: %s" % (rc, h.total, h.callbacks, common))
    return rc


if __name__ == "__main__":
    sys.exit(main())
