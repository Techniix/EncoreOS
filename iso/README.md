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
- **Keys at power-on:** Option (Alt) shows the chooser; Shift is passed
  to Linux as `encoreos.keys=shift` (the init reports it), on its way to
  Mac OS 9 through macrt, the firmware and the keyboard driver (an
  extensions-off start). Both use GRUB's `keystatus`. **Not verified
  yet:** in QEMU, keys injected over QMP never show up in the BIOS
  keyboard flags GRUB reads (keystatus itself is supported), so this
  needs a test on a real PC or another way to simulate a held key.
- **Look:** the menu is a Mac OS 9 Platinum "Startup Disk" window (rule 8
  in PROJECT.md): `theme/make-theme.py` draws the desktop colour, the
  window with its pinstriped title bar, the list frame, the lavender
  selection, drive icons and the Restart / Start Up buttons, all original
  drawing, and converts Fira Sans (SIL OFL) to GRUB fonts. Build with
  `SHOW_MENU=1` to see it without holding Option.
- **Silent start:** a normal start shows nothing from GRUB or Linux.
  GRUB leaves a UEFI PC's display mode alone (changing it gave Linux
  stale mode information) and gives a BIOS PC a 1024x768 graphics mode;
  the kernel is quiet, the init unbinds the Linux text console, and
  `splash/splash.c` (a small static DRM program using raw ioctls) fills
  the screen with the classic Mac grey in the current mode. The chooser's
  graphics are set up only when the chooser is shown.
- **Internal disks:** `install-disk-proto.sh DISK.img SIZE_MB` lays out
  GPT with a BIOS boot partition and a FAT32 EFI system partition, GRUB
  for both (image files only).
- **Kernel:** the build host's for now; **initramfs:** busybox and a
  10-line `init` that says whether the PC booted through BIOS or UEFI,
  then powers off. Buildroot (kernel, Mesa, PipeWire, ...) and the KMS
  session that starts `macrt` replace these next (PROJECT.md, M6).

Checked 2026-12-18: CD/BIOS, CD/UEFI, USB/BIOS, USB/UEFI all reach the
init, and the internal-disk image boots under BIOS and UEFI (CI). Not
yet: Secure Boot (needs signed shim + GRUB, as distributions ship) and
real PCs.
