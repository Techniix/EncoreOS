# EncoreOS base system (Buildroot external tree)

The Linux system under Mac OS 9 on a PC: kernel, firmware, graphics,
sound, network and Bluetooth, and the EncoreOS session that starts Mac OS
full-screen. It is a Buildroot `BR2_EXTERNAL` tree, pinned to Buildroot
2026.11.

```sh
git clone --depth 1 --branch 2026.11 https://gitlab.com/buildroot.org/buildroot.git
guest/firmware/build.sh out/guest              # PowerPC payload (needs gcc-powerpc-linux-gnu)
os/buildroot/prepare-macrt.sh /tmp/macrt-src   # QEMU v10.2.4 + macrt/patches
make -C buildroot O=$PWD/out/br BR2_EXTERNAL=$PWD/os/buildroot encoreos_x86_64_defconfig
make -C out/br MACRT_SRC=/tmp/macrt-src
```

CI (`.github/workflows/buildroot.yml`) does the same and checks that
every option of the defconfig survives Kconfig.

## What is in it

| Part | Choice |
|---|---|
| Toolchain | Bootlin x86-64-v2 glibc, bleeding edge (GCC 16, kernel headers 6.12; the stable one's 5.10 headers are too old for systemd) |
| Init | systemd (logind, NetworkManager, PipeWire need it) |
| Kernel | latest stable, `x86_64_defconfig` + `board/encoreos/linux.fragment` (GPUs, NVMe/AHCI/USB storage, HFS/HFS+, Wi-Fi and Bluetooth for Intel, MediaTek, Realtek, input, HDA/SOF/USB sound) |
| Firmware | linux-firmware (GPUs, Wi-Fi, Bluetooth, Ethernet), Intel and AMD microcode |
| Graphics | Mesa (iris, crocus, nouveau, r600, virgl, softpipe; radeonsi and llvmpipe need LLVM, later), GBM, EGL, GLES; SDL2 with KMSDRM |
| macrt | Buildroot's QEMU package built from the macrt source (`board/encoreos/local.mk`), ppc-softmmu, TCG, SDL, slirp, plus PipeWire audio, 9P and plugins (`external.mk`) |
| Bridge | `encored` (`package/encored`, from `host/encored`) as a systemd service on `/run/encoreos/bridge.sock` |
| PowerPC payload | `package/encoreos-guest`: `encoreos-fw.elf` into QEMU's data directory; ndrvloader image and display NDRV into `/usr/share/encoreos` when present |
| Sound, network | PipeWire + WirePlumber, NetworkManager + wpa_supplicant (WPA3), BlueZ |
| Linux apps | bubblewrap, OSTree (Flatpak itself is not a Buildroot package yet: own package, M9) |
| Root file system | SquashFS (zstd), mounted by the initramfs from the boot media |

## The session

`encoreos-session.service` runs `/usr/libexec/encoreos/session` on tty1
(no login prompt; a serial getty stays for debugging). It reads the
machine settings saved by the EncoreOS control panel
(`/var/lib/encoreos/settings.conf`, written by encored: `mac-memory-mb`,
`mac-processor`), the keys held at power-on
(`/run/encoreos/startup-keys`, written by the initramfs, or
`encoreos.keys=` on the kernel command line) and starts macrt
full-screen through SDL's kmsdrm backend, with the Bridge, PipeWire
sound and NAT networking. Same machine as `encoreos launch`
(`tools/encoreos/settings.py`).

Without an installed Mac OS (`macos.img` and the user's `macos-rom.bin`)
it runs `first-start`, which is where the installation from the disc on
the install media goes next.

Nothing here contains Apple software: the ROM and Mac OS come from the
user's own disc at first start (`docs/clean-room.md`).
