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
- **Keys at power-on:** Option (Alt) shows the chooser; Shift (and the
  other Mac OS startup keys) go to Linux and on to Mac OS 9 through
  macrt, the firmware and the keyboard driver (Shift = extensions off).
  Command-Option-P-R resets PRAM: the initramfs chimes again and the
  session makes `nvram.img` anew. Command-V is a verbose start: no splash,
  the kernel's and systemd's messages on the screen instead.
  Two ways, because PC firmware differs: GRUB's `keystatus` (works on
  BIOS PCs; GRUB then adds `encoreos.keys=shift` to the kernel command
  line), and `keys/keys.c` in the initramfs, which reads the held keys
  from the kernel's input devices (EVIOCGKEY) for PCs where the boot
  loader cannot see them (OVMF's UEFI, many UEFI PCs). A normal start
  boots without entering GRUB's menu code, because some GRUB builds show
  their own menu while Shift is held. Checked in QEMU with held keys
  (monitor `sendkey` with a hold time): BIOS Shift through GRUB, BIOS
  Option shows the chooser, UEFI Shift through the kernel fallback when
  the keyboard repeats (as real keyboards do). UEFI Option is not seen
  by GRUB on OVMF, so the initramfs shows the same chooser itself:
  `chooser/chooser.c` draws the theme's window (written as raw pixels by
  `make-theme.py`), the entries in the firmware's UI font
  (`guest/firmware/font_sys.c`) and the drive icon, and takes arrows and
  Return from the kernel's input devices (checked under OVMF: Option
  held, Down, Return picks the second entry). simpledrm only shows a
  dumb buffer's later changes after DRM_IOCTL_MODE_DIRTYFB,
  which the chooser calls after each redraw. On UEFI PCs the chooser
  also lists the PC's other systems from the firmware's boot entries
  (`efiboot/efiboot.c`: skips this boot's own entry and firmware or
  network entries) and starts the chosen one by setting BootNext and
  restarting, as the design describes (checked under OVMF). GRUB's
  chooser lists Windows too, on both kinds of PC: its boot manager on an
  EFI system partition is chainloaded on UEFI PCs, and bootmgr on an
  NTFS partition is started with GRUB's `ntldr` on BIOS PCs (checked
  with a test disk under SeaBIOS and OVMF; starting a real Windows needs
  a Windows test disk). (QEMU's HMP `sendkey` holds keys
  well but its arrow and Return presses did not arrive at Linux here;
  QMP input events did.)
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
  the screen with the classic Mac grey in the current mode and draws the
  Happy Mac in the middle when the build supplies it: `encoreos
  splash-art "Mac OS ROM" DIR` takes it from the user's own ROM file
  ('cicn' -20020), and `HAPPY_MAC=DIR/happymac.raw ./build-proto.sh`
  adds it to the initramfs. It is build output only, never committed
  (docs/clean-room.md); without it the screen is plain grey. The chooser's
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

## Install media from the Media Creator

`DISC_PARTITION_MB=1024 ./build-proto.sh base.iso` adds an appended
partition (MBR entry 4 and a GPT entry, type 0x83, zeros) after the
ISO 9660 image. The Media Creator (`os/mediacreator`) writes the user's
Mac OS disc image into that partition unchanged, so the same file works
as a CD/DVD image and, written to a stick, as a USB disk, with BIOS and
UEFI, and nothing in the image has to be rebuilt or patched on the
user's computer. At start the initramfs's `macdisc` (`macdisc/macdisc.c`,
using the Media Creator's own disc check) reads MBR entry 4 on each
whole disk itself, because Linux doesn't scan partition tables on
optical drives, and reports the disc. Checked: eMac 9.2.2 disc found on
/dev/sr0 (CD, BIOS and UEFI) and /dev/sda (USB, BIOS); a base image
without a disc starts as before.
