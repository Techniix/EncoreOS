# Protecting Macintosh HD

Owner's list, 2026-12-19: snapshots before installs and updates, help
after a crash, backups. All three are built.

## Where Macintosh HD lives

`$data/macos.img`: one raw HFS Plus disk image (up to 128 GB), on the
ENCOREOS-DATA partition (ext4, made by EncoreOS Setup), or in memory on
a live start. Mac OS sees it as a virtio disk.

## What exists

- **After a crash**: Mac OS runs Disk First Aid itself after an unclean
  stop. Two unexpected stops within ten minutes make the session offer a
  start with extensions off (2026-12-20).
- **Updates**: EncoreOS updates never touch `macos.img`; they swap the
  base system A/B with automatic rollback.

## Restore points (2026-12-23)

A restore point is a copy of `macos.img` in `$data/restore`, with the
System's ROM file and a small JSON note (time, size, reason). It is made
and used only between two starts of Mac OS, when nothing has the disk
open, so it is always consistent.

- **Copying** (`tools/encoreos/restore.py`): only the parts of the image
  that hold data are read and written, so empty space costs neither time
  nor room. This works on the ext4 partition every install already has.
- **When**: before the first start with a new version of EncoreOS (can be
  switched off), and on request. The two newest automatic ones are kept;
  the person's own are kept until deleted. At least 1 GiB always stays
  free; without the room no automatic point is made, and one asked for is
  refused with the figures.
- **Going back** first keeps the disk as it is now as another point, so it
  can be undone. The new disk is put in place by a rename when it is
  complete; a power cut in between leaves the old one.
- **Mac OS side**: "Restore Points" in the EncoreOS folder lists them, with
  Go Back, Delete and Save Now. It leaves a request file through encored
  (`restore.list`, `restore.ask`, `restore.remove`) and restarts Mac OS;
  the session does the work and shows a progress box.
- **When Mac OS does not start**: after repeated unexpected stops the
  session shows the list of points.

The startup chooser (Option) has "Earlier Macintosh HD...", which lists the
points before Mac OS starts.

Not done: copies that share blocks. XFS with reflink would make a point instant, and needs
another file system from Setup; the plain copy was chosen because it works
on existing installs. qcow2 overlays were rejected: every write would go
through the extra layer.

### Backups to a USB disk (2026-12-23)

A restore point is on the same disk as Macintosh HD. A backup is the same
thing on another one, for when the disk breaks or for another PC.

- **Making one**: Back Up... in Restore Points asks for the disk (USB disks
  first, then the PC's own) and restarts Mac OS; the session does it before
  the next start (`tools/encoreos/backup.py`), as for restore points. The
  first plan, copying while Mac OS runs, was dropped: it needs snapshots of a
  disk in use, and what Mac OS and its programs still hold in memory would
  be missing from it.
- **What is on the disk**: `EncoreOS Backups/DATE-TIME` with the written
  parts of the disk in pieces of 4 MB, compressed one by one, in files of at
  most 1 GB (FAT has no files over 4 GB; FAT and exFAT have no holes), the
  Mac OS ROM file, and an index with a checksum for each piece. The index is
  written last; a folder without one was cut off and goes with the next
  backup. After writing, everything is read again from the disk.
- **Going back**: backups on connected disks are in the list of restore
  points. Every piece is checked while the new disk is written beside the one
  in use; one bad piece and nothing changes.
- **Finding the disk again** after the restart: by its file system's UUID.
- **Room**: asked for before Mac OS restarts, as if nothing could be
  compressed.

Not done: Setup offering a backup when it installs EncoreOS. Until then:
install, start Mac OS, and Go Back in Restore Points.
