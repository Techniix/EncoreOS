#!/usr/bin/python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""sudo in EncoreOS's Linux system.

Programs there run as the `linux` user in a sandbox where nothing can gain
rights, so Debian's sudo cannot work. This one (linux-run puts it in
/usr/bin/sudo's place) hands the command to encored, which asks the person
in Mac OS and runs it as root of the Linux system only
(host/encored/src/linuxroot.rs has the protocol).

At a terminal the command gets one of its own (full-screen programs, job
control, no echo of passwords); in a pipe it gets this program's files.
"""
import array
import fcntl
import os
import select
import signal
import socket
import struct
import sys
import termios
import tty

SOCKET = os.environ.get("ENCOREOS_ROOT_SOCKET", "/run/encoreos/root/sock")
USAGE = "usage: sudo [-i | -s] [NAME=VALUE ...] [command [argument ...]]"


def fail(message, code=1):
    sys.stderr.write("sudo: %s\n" % message)
    sys.exit(code)


def parse(args):
    """(command, environment, folder) from sudo's arguments."""
    env, shell, folder = [], False, None
    while args and args[0].startswith("-"):
        a = args.pop(0)
        if a == "--":
            break
        if a in ("-h", "--help"):
            print(USAGE)
            sys.exit(0)
        if a in ("-V", "--version"):
            print("sudo for EncoreOS's Linux system")
            sys.exit(0)
        if a in ("-u", "--user", "-g", "--group"):
            who = args.pop(0) if args else ""
            if who not in ("root", "#0"):
                fail("only root can be asked for here")
        elif a.startswith("--user=") or a.startswith("--group="):
            if a.split("=", 1)[1] not in ("root", "#0"):
                fail("only root can be asked for here")
        elif a in ("-k", "-K", "-v", "-l", "--validate", "--list"):
            sys.exit(0)             # the person is asked in Mac OS, each time it is due
        elif a in ("--login", "--shell"):
            shell = True
            folder = "/root" if a == "--login" else folder
        elif a in ("--preserve-env", "--set-home", "--non-interactive", "--stdin") or \
                a.startswith("--preserve-env="):
            pass
        elif not a.startswith("--") and set(a[1:]) <= set("EHinsS"):
            shell = shell or "i" in a or "s" in a
            folder = "/root" if "i" in a else folder
        else:
            fail("option %s is not known\n%s" % (a, USAGE))
    while args and "=" in args[0] and args[0].split("=", 1)[0].isidentifier():
        env.append(args.pop(0))
    if shell:
        # what follows is a command line for the shell
        args = ["/bin/bash", "-l"] + (["-c", " ".join(args)] if args else [])
    if not args:
        fail(USAGE)
    return args, env, folder or os.getcwd()


def winsize():
    try:
        return struct.unpack("HHHH", fcntl.ioctl(0, termios.TIOCGWINSZ, b"\0" * 8))[:2]
    except OSError:
        return 24, 80


def receive(s):
    """One answer line from encored, and the terminal that may come with it."""
    line, fds = b"", []
    while not line.endswith(b"\n"):
        data, anc, _flags, _addr = s.recvmsg(1, socket.CMSG_SPACE(4))
        for level, kind, d in anc:
            if level == socket.SOL_SOCKET and kind == socket.SCM_RIGHTS:
                fds += list(array.array("i", d[:4]))
        if not data:
            break
        line += data
    return line.decode("utf-8", "replace").strip(), fds


def relay(master, s):
    """This terminal and the command's, joined until the command is done."""
    def resize(*_):
        rows, cols = winsize()
        fcntl.ioctl(master, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
    signal.signal(signal.SIGWINCH, resize)
    before = termios.tcgetattr(0)
    tty.setraw(0)
    try:
        watch = [0, master]
        while master in watch:
            ready = select.select(watch, [], [])[0]
            if master in ready:
                try:
                    data = os.read(master, 65536)
                except OSError:     # the command and all it started are gone
                    data = b""
                if not data:
                    break
                while data:
                    data = data[os.write(1, data):]
            if 0 in ready:
                data = os.read(0, 4096)
                if not data:
                    watch.remove(0)
                while data:
                    data = data[os.write(master, data):]
    finally:
        termios.tcsetattr(0, termios.TCSADRAIN, before)
    return receive(s)[0]


def main():
    command, env, folder = parse(sys.argv[1:])
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    try:
        s.connect(SOCKET)
    except OSError:
        fail("EncoreOS is not answering, so nothing can run as root now")
    at_terminal = all(os.isatty(n) for n in (0, 1, 2))
    rows, cols = winsize()
    fields = ["tty" if at_terminal else "files", str(rows), str(cols),
              os.environ.get("TERM", "dumb"), os.environ.get("LANG", "C.UTF-8"),
              folder, str(len(env))] + env + command
    data = b"\0".join(os.fsencode(f) for f in fields)
    # the length goes with the files; the rest may take more than one write
    s.sendmsg([struct.pack(">I", len(data))],
              [(socket.SOL_SOCKET, socket.SCM_RIGHTS, array.array("i", [0, 1, 2]).tobytes())])
    s.sendall(data)
    clear = os.isatty(2) and os.environ.get("TERM", "dumb") != "dumb"
    try:
        answer, fds = receive(s)
        if answer == "asking":
            sys.stderr.write("Mac OS is asking whether to allow this." + ("\r" if clear else "\n"))
            sys.stderr.flush()
            answer, fds = receive(s)
            if clear:
                sys.stderr.write("\033[K")
                sys.stderr.flush()
    except KeyboardInterrupt:
        sys.stderr.write("\n")
        sys.exit(130)
    try:
        if answer == "started" and fds:
            answer = relay(fds[0], s)
        elif answer == "started":
            answer = receive(s)[0]
    except KeyboardInterrupt:       # encored ends the command when this goes
        sys.exit(130)
    word, _, rest = answer.partition(" ")
    if word == "exit":
        sys.exit(int(rest))
    fail(rest or "the command was cut off")


if __name__ == "__main__":
    main()
