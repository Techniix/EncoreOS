#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Start a built EncoreOS image in QEMU and ask it how it is.

    os/buildroot/smoke-image.py IMAGE.iso BZIMAGE INITRD [--keep]

IMAGE.iso is the start medium (iso/build-proto.sh with ROOTFS), INITRD from
iso/mkinitrd-proto.sh. The real kernel, initramfs and system start with a
root shell on the serial port (systemd.debug_shell; a kernel argument only
this test gives) and the Mac OS session masked. Then: no unit may have
failed, the drivers must be loadable, the services EncoreOS needs must run,
and the machine must sleep and wake up. Uses KVM when there is one.

This found on its first run (2026-12-22) that no kernel module could be
loaded at all, that logind was missing and that CUPS held port 515: none of
it visible in the list of files.
"""
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time

OVMF = "/usr/share/OVMF/OVMF_"

CHECKS = [
    # name, command, what its output must (or, with "!", must not) contain
    ("failed units", "systemctl --failed --no-legend --plain --no-pager; echo done", "done\n"),
    ("drivers", "for m in mt7921e iwlwifi r8169 btusb hid_multitouch i2c_hid_acpi snd_usb_audio cifs wireguard; do "
                "modprobe $m || echo NO $m; done; for m in i915 amdgpu nouveau; do "
                "modprobe -n $m || echo NO $m; done; echo done", "done\n"),
    ("network card", "lsmod | grep -c ^e1000e", "1\n"),
    ("services", "systemctl is-active encored cups NetworkManager systemd-logind pipewire wireplumber avahi-daemon "
                 "systemd-resolved | sort -u", "active\n"),
    ("network-online", "for i in $(seq 90); do systemctl -q is-active network-online.target && break; sleep 1; done; "
                       "systemctl is-active network-online.target cups-browsed | sort -u", "active\n"),
    ("printing for Mac OS", "netstat -ltn | awk '$4 ~ /:515$/ { print $4 }'", "127.0.0.1:515\n"),
    ("one network manager", "test -e /usr/lib/systemd/systemd-networkd || echo done", "done\n"),
    ("company Wi-Fi", "grep -q MSCHAPV2 $(which wpa_supplicant) && echo done", "done\n"),
    ("programs", "for p in cupsd gs bwrap bluetoothctl wpctl nmcli mkhfs qemu-system-ppc encore-ws; do "
                 "which $p >/dev/null || echo NO $p; done; echo done", "done\n"),
    ("Linux user's sandbox", "setpriv --reuid $(id -u linux) --regid $(id -g linux) --clear-groups "
                             "bwrap --ro-bind / / --tmpfs /run id -un", "linux\n"),
    # the sockets, and the channel that follows Mac OS's volume; the card at
    # full, as nothing else turns it up
    ("sound for Linux apps", "export PIPEWIRE_RUNTIME_DIR=/run/pipewire; setpriv --reuid $(id -u linux) --regid $(id -g linux) "
                             "--init-groups python3 -c 'import socket; [socket.socket(socket.AF_UNIX).connect(p) for p in "
                             "(\"/run/pipewire/pipewire-0\", \"/run/pulse/native\")]' && echo open; "
                             "wpctl status | grep -c 'encoreos_linux  '; wpctl get-volume @DEFAULT_AUDIO_SINK@",
     "open\n1\nVolume: 1.00\n"),
    # a native application's program (here: a shell script) in its sandbox,
    # on EncoreOS's own system, with sound and name lookup
    ("native apps' sandbox", "printf '#!/bin/sh\\nid -u; test -S /run/pulse-native && test -S /run/pipewire-0 && "
                             "test -s /etc/resolv.conf && echo done\\n' > /run/napp; chmod 755 /run/napp; "
                             "/usr/libexec/encoreos/native-run /run/napp smoke", "970\ndone\n"),
    ("Linux apps' window server", "systemctl start encoreos-linux-apps; sleep 8; "
                                  "systemctl is-active encoreos-linux-apps; "
                                  "test -e /usr/share/X11/locale/en_US.UTF-8/Compose || echo NO dead keys",
     "active\n"),
    ("icons for Linux apps", "cd /usr/lib/encoreos/python && python3 -m encoreos.icons app encoreos-terminal /tmp/i.icns "
                             ">/dev/null && head -c 4 /tmp/i.icns; echo; python3 -c 'from encoreos.icons import svg; "
                             "from pathlib import Path; p = Path(\"/tmp/a.svg\"); p.write_text(\"<svg xmlns=\\\"http://www.w3.org/2000/svg\\\" "
                             "width=\\\"9\\\" height=\\\"9\\\"/>\"); print(svg.svg_to_png(p)[1:4].decode())'",
     "icns\nPNG\n"),
    # macrt's own way to the screen (SDL on KMS), with OpenBIOS to show
    ("picture", "(qemu-system-ppc -M mac99 -display sdl -full-screen -monitor none -serial none -audio none "
                ">/tmp/pic 2>&1 & p=$!; sleep 25; kill $p && echo ran); grep -c 'ERROR\\|Could not' /tmp/pic", "ran\n0\n"),
    # the numbers files on the PC's disk are kept under (users.table)
    ("owners' numbers", "echo $(id -u linux) $(id -g linux) $(id -u encore-app) $(id -g encore-app); "
                        "find /var/lib/encoreos/linux-home -maxdepth 0 -user 1000", "1000 1000 970 970\n/var/lib/encoreos/linux-home\n"),
    # EncoreOS Setup's own work, on the empty disk; as a UEFI PC the
    # firmware has the startup entry afterwards, first in line
    ("install", "cd /tmp; export PYTHONPATH=/usr/lib/encoreos/python; "
                "python3 -m encoreos.setup plan /dev/nvme0n1 erase --mac-gb 8 > plan.json; "
                "python3 -m encoreos.setup apply plan.json | tail -1", "done /dev/nvme0n1p3\n"),
    ("startup entry", "[ -d /sys/firmware/efi ] || echo EncoreOS; "
                      "[ -d /sys/firmware/efi ] && n=$(efibootmgr 2>/dev/null | grep ^BootOrder | cut -c12-15); efibootmgr 2>/dev/null | grep ^Boot$n | cut -c11-18", "EncoreOS\n"),
    ("sudo for Linux apps", "test -S /run/encoreos/linux-root/sock && echo done", "done\n"),
]


class Machine:
    def __init__(self, iso, kernel, initrd, work, uefi):
        self.qmp_path, self.ser_path = os.path.join(work, "qmp"), os.path.join(work, "ser")
        kvm = os.access("/dev/kvm", os.W_OK)
        self.slow = 1 if kvm else 6
        disk = os.path.join(work, "disk.img")           # an empty PC disk
        with open(disk, "wb") as f:
            f.truncate(40 << 30)
        firmware = []
        if uefi and os.path.exists(OVMF + "CODE_4M.fd"):         # a UEFI PC, as they are today
            shutil.copy(OVMF + "VARS_4M.fd", os.path.join(work, "vars.fd"))
            firmware = ["-drive", f"if=pflash,format=raw,readonly=on,file={OVMF}CODE_4M.fd",
                        "-drive", f"if=pflash,format=raw,file={work}/vars.fd"]
        args = ["qemu-system-x86_64", *firmware,
                "-drive", f"file={disk},format=raw,if=none,id=disk,discard=unmap,detect-zeroes=unmap",
                "-device", "nvme,drive=disk,serial=SMOKE", "-M", "q35", "-smp", "2", "-m", "3000", "-kernel", kernel, "-initrd", initrd,
                *(["-enable-kvm", "-cpu", "host"] if kvm else ["-cpu", "max"]),
                "-drive", f"file={iso},format=raw,if=virtio,readonly=on",
                "-append", "console=ttyS0 systemd.debug_shell=ttyS0 systemd.show_status=0 "
                           "systemd.mask=encoreos-session.service",
                "-display", "none", "-vga", "none", "-device", "virtio-gpu-pci",
                "-audiodev", "none,id=a", "-device", "intel-hda", "-device", "hda-output,audiodev=a",
                "-netdev", "user,id=n", "-device", "e1000e,netdev=n",
                "-qmp", f"unix:{self.qmp_path},server,nowait",
                "-chardev", f"socket,id=s,path={self.ser_path},server=on,wait=off,logfile={work}/console.log",
                "-serial", "chardev:s"]
        self.proc = subprocess.Popen(args)
        self.serial = self.connect(self.ser_path)
        self.qmp_file = self.connect(self.qmp_path).makefile("rw")
        self.qmp_file.readline()
        self.qmp("qmp_capabilities")
        self.n = 0

    @staticmethod
    def connect(path):
        for _ in range(100):
            try:
                s = socket.socket(socket.AF_UNIX)
                s.connect(path)
                return s
            except OSError:
                time.sleep(0.1)
        raise SystemExit("QEMU did not start")

    def qmp(self, command):
        self.qmp_file.write(json.dumps({"execute": command}) + "\n")
        self.qmp_file.flush()
        while True:
            r = json.loads(self.qmp_file.readline())
            if "event" not in r:
                return r.get("return")

    def sh(self, command, seconds):
        """A command's output, or None when no answer came in time. The
        markers are typed in two halves, so the echo of what was typed
        never looks like the answer."""
        self.n += 1
        a, b = f"BEG{self.n}IN", f"EN{self.n}D"
        self.serial.sendall(f"\nstty -echo cols 10000; echo {a[:2]}''{a[2:]}; {command}; echo {b[:2]}''{b[2:]}\n".encode())
        out, end = "", time.time() + seconds
        self.serial.settimeout(1)
        while time.time() < end:
            try:
                out += self.serial.recv(65536).decode("utf-8", "replace").replace("\r", "")
            except TimeoutError:
                continue
            if f"\n{b}\n" in out and f"{a}\n" in out:
                return out.split(f"{a}\n", 1)[1].split(f"\n{b}\n", 1)[0] + "\n"
        return None


def start(args, work, uefi):
    """A started image with everything up."""
    m = Machine(*args, work, uefi)
    for _ in range(20 * m.slow):                # until the shell answers
        if m.sh("echo up", 3):
            break
    else:
        m.proc.kill()
        raise SystemExit("the image did not start")
    m.sh("i=0; while [ $i -lt 120 ] && ! systemctl -q is-active multi-user.target; do sleep 1; i=$((i+1)); done",
         150 * m.slow)
    return m


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if len(args) != 3:
        sys.exit(__doc__)
    work = tempfile.mkdtemp(prefix="smoke-")
    bad = 0
    m = start(args, work, uefi=True)
    try:
        for name, command, want in CHECKS:
            got = m.sh(command, 60 * m.slow)
            ok = got is not None and got.lstrip("\n") == want
            bad += not ok
            print(f"{'ok  ' if ok else 'FAIL'}  {name}" + ("" if ok else f": {got!r}"), flush=True)
        if bad:
            print(m.sh("journalctl -b -p warning --no-pager | tail -60", 60 * m.slow))
        m.proc.kill()
        m.proc.wait()                           # its sockets are used again
        # sleep and wake up, as a BIOS PC: QEMU's UEFI firmware (Ubuntu's
        # ovmf 2024.02) crashes on the way back, before it reaches any system
        m = start(args, work, uefi=False)
        m.serial.sendall(b"\nsystemctl suspend\n")
        state = ""
        for _ in range(30 * m.slow):
            state = m.qmp("query-status")["status"]
            if state == "suspended":
                break
            time.sleep(1)
        time.sleep(2)
        m.qmp("system_wakeup")
        ok = state == "suspended" and m.sh("echo awake", 60 * m.slow) is not None
        bad += not ok
        print(f"{'ok  ' if ok else 'FAIL'}  sleep and wake up ({state})", flush=True)
    finally:
        if "--keep" in sys.argv:
            print("console:", os.path.join(work, "console.log"))
        m.proc.kill()
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
