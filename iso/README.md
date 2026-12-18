# PC boot (M6), prototype

`build-proto.sh OUT.iso [KERNEL]` makes one hybrid image that boots a PC
from a USB stick or a CD, with **legacy BIOS (MBR)** and with **UEFI** —
the owner's requirement for the EncoreOS boot loader.
`test-proto.sh OUT.iso` boots it all four ways under QEMU (SeaBIOS and
OVMF) and checks the initramfs's report of the firmware mode; CI runs
both (`.github/workflows/iso.yml`).

- **Boot loader:** GRUB 2 through `grub-mkrescue`, which writes the BIOS
  El Torito/MBR path and the UEFI ESP into the same image. Hidden and
  instant (`timeout 0`, no menu). Holding **Option (Alt)** while it
  starts shows the menu, the PC counterpart of the Mac startup picker
  (`keystatus` works on BIOS and on most UEFI firmware).
- **Kernel:** the build host's for now; **initramfs:** busybox and a
  10-line `init` that says whether the PC booted through BIOS or UEFI,
  then powers off. Buildroot (kernel, Mesa, PipeWire, ...) and the KMS
  session that starts `macrt` replace these next (PROJECT.md, M6).

Checked 2026-12-18: CD/BIOS, CD/UEFI, USB/BIOS, USB/UEFI all reach the
init. Not yet: Secure Boot (needs signed shim + GRUB, as distributions
ship), installing to an internal disk, and real PCs.
