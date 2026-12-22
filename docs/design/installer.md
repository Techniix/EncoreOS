# Installing EncoreOS on a PC

Owner requirement (2026-12-19): EncoreOS needs a real installer, not just
the live stick. Installing must feel like one installer, not two (EncoreOS's,
then Apple's), be intuitive, and the partitioner must be careful: people who
keep Windows or Linux beside EncoreOS must not be able to lose them by
accident. The design and the code are reviewed twice, independently.

This replaces the older plan in `boot-experience.md` (an "Install EncoreOS"
Mac app running inside a live Mac OS), which needed Mac OS installed once
in memory before it could be installed again on the disk: two installs of
Mac OS, about 20 minutes, for one result.

## What the person sees

One app, **EncoreOS Setup**, drawn in Mac OS 9's Platinum style with the
Media Creator's renderer (`os/mediacreator/platinum`), full screen on the
PC's display before Mac OS starts. It looks and behaves like Apple's
installers: the same panes and buttons, Return/Esc, mouse or keyboard.

1. **Welcome.** "Welcome to EncoreOS." Two big choices:
   - *Install EncoreOS on this computer…*
   - *Try EncoreOS without installing* (today's live start: Mac OS is
     installed into the PC's memory and nothing on the PC changes)
2. **Select Destination.** Every internal and external disk, as in the
   Installer's destination list: icon, name (model), size, and what is on
   it ("Windows", "Linux", "Data: 2 volumes", "Empty"). Under the list, the
   choice for the selected disk, in words:
   - *Install in the free space (412 GB) — Windows is kept* (GPT disks,
     UEFI PCs);
   - *Erase this disk and install* (disks with no operating system);
   - *Replace the EncoreOS on this disk — your Mac OS disk is kept*
     (an existing EncoreOS);
   - or why nothing is possible, with what to do instead ("To make room,
     shrink Windows' partition in Windows' Disk Management, then restart
     Setup").
   The stick Setup is running from is not listed.
3. **Options.** Size of the Mac OS disk (slider with the default filled
   in: the largest the space allows, up to 128 GB), the computer's name.
4. **Summary.** A drawn bar of the disk before and after, existing parts in
   grey with their names, the new parts in EncoreOS colours, and one
   sentence: "EncoreOS will use 412 GB of free space on Samsung SSD 990
   PRO. Windows and its files are not changed." Install button.
   Erasing shows Apple's caution alert first ("Erase 'WD Blue 1TB'? All
   files on it will be lost: 'Backup' (NTFS, 931 GB)"), Cancel as the
   default button.
5. **Installing.** One progress bar for the whole job, in two steps:
   *Step 1 of 2: Copying EncoreOS* (partitions, files, boot loader; about
   a minute), then *Step 2 of 2: Installing Mac OS*. Step 2 is Apple's own
   Mac OS Install, run on the new disk and driven for the person; the
   EncoreOS window says beforehand that Apple's licence will appear and is
   the only thing to answer, and Apple's installer shows its own progress.
   This is the one place Apple's installer is on screen, as one step of
   EncoreOS Setup, not as a second installer.
6. **Done.** "EncoreOS is installed. Remove the USB stick and click
   Restart." The PC restarts into the installed EncoreOS; Apple's Setup
   Assistant opens on Mac OS's first start.

## Safety rules for the partitioner (non-negotiable)

1. **Existing partitions are never changed.** Setup never shrinks, moves,
   formats or writes into a partition it did not create in this run. It
   only adds partitions in unallocated space, or replaces a whole disk's
   partition table when the person chose to erase a disk.
2. **Disks with an operating system cannot be erased in Setup.** Windows
   (NTFS with Windows' folders, Microsoft's EFI boot manager, BitLocker),
   Linux (ext4/btrfs/xfs root file systems, LUKS, swap), macOS (APFS,
   HFS+ with a System folder), RAID and LVM members, and anything Setup
   cannot identify count as "may hold a system". Such a disk can only get
   a free-space install (when possible). An existing EncoreOS can only be
   replaced (system files) while its Mac OS disk is kept.
3. **Free-space installs only on GPT disks on UEFI PCs.** MBR disks have at
   most four primary partitions and a BIOS boot sector shared with
   Windows or another boot loader; writing there could stop the other
   system from starting. On BIOS PCs, and on MBR disks, EncoreOS goes on
   a disk of its own.
4. **Nothing of another system's boot is replaced.** EncoreOS brings its
   own EFI system partition (4 GiB, FAT32, "EncoreOS boot") and its own
   firmware boot entry; Windows' EFI partition and boot manager are not
   written to. The other systems stay startable from the firmware's boot
   menu and from EncoreOS's Startup Disk chooser.
5. **Plan, confirm, apply, verify.** The disk is read into a plan; the
   person confirms that plan; before writing, Setup reads the disk again
   and stops if anything differs from the plan (size, serial, partition
   table bytes). After writing, every existing partition entry is
   compared field by field with the saved copy (start, end, type, GUID,
   attributes, name); any difference restores the saved table and stops.
   A copy of the original partition table is kept on the new EncoreOS
   partition (`/var/lib/encoreos/setup/`) and in the log.
6. **Not the media we run from, not mounted disks.** The boot stick, and
   disks with mounted partitions other than those Setup made (PC Disks
   are unmounted first by asking `encored`), are refused.
7. **Big enough.** At least 16 GB of free space (4 GiB boot, the rest for
   EncoreOS's data and the Mac OS disk).
8. **Power.** On battery below 30 %, Setup asks for the charger before it
   writes.

## Layout made by Setup

| Partition | Size | Type | Contents |
|---|---|---|---|
| EncoreOS boot | 4 GiB | EFI system (FAT32, label `ENCOREOS`) | GRUB (UEFI; BIOS core on erased disks), kernel, initramfs, Startup Disk theme, `/encoreos/rootfs.squashfs` (room for a second system image for updates) |
| BIOS boot | 1 MiB | EF02 | Only on erased disks (BIOS PCs) |
| EncoreOS | rest of the space | Linux data (ext4, label `ENCOREOS-DATA`) | Macintosh HD image, ROM file, settings, Linux system |

GRUB is told the boot partition's UUID (`encoreos.boot=`), and the
initramfs prefers the system image on that partition, so an installed
EncoreOS with the stick still inserted starts the installed system.

## Where the code is

* `tools/encoreos/setup/` (Python, runs as root in the live system):
  `probe` (disks, partitions, systems, free space, as JSON),
  `plan` (what will be done; with a fingerprint), `apply` (does it,
  verifies, prints progress lines). Tested on disk image files, never on
  real disks, in CI.
* `os/setup/` (C, SDL2 + the Platinum renderer): the panes. Calls the
  Python tool; shows its progress.
* `session`: on a start from install media without an installed system,
  shows EncoreOS Setup instead of installing Mac OS into memory straight
  away. After Setup's step 1 the session runs its existing Mac OS install
  (Apple's installer, driven) with the new partition as its data
  directory, then asks to restart.

## Why Mac OS comes from Apple's installer, not from unpacked archives

Mac OS 9 install discs keep most of the system inside installer archives
(".tome" files and "System Morsels" pools) that only Apple's Installer
and its scripts know how to expand into a working System Folder: which
pieces go on which Mac, extension order, resource merging, the Finder's
first-run state. EncoreOS does not read or unpack them. Every Mac OS
install, on the PC and in the oracle VM, runs **Apple's own Mac OS
Install from the person's disc**, driven by the scripted clicks of
`encoreos oracle install` (screens found by OCR, the licence agreed only
with the person's consent). The result is exactly the System Folder
Apple's installer makes, for any disc that installer accepts, and no
Apple file or format knowledge lives in this repository
(docs/clean-room.md). The cost is the installer's few minutes on the
first start, which the boot experience covers.
