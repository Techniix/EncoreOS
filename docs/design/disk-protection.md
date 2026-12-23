# Protecting Macintosh HD

Owner's list, 2026-12-19: snapshots before installs and updates, help
after a crash, backups. Restore points and crash recovery are built;
backups to a USB disk are not.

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

### Backups to a USB disk

"Back Up Macintosh HD..." in the EncoreOS control panel does this:
1. Choose a USB disk with enough free space.
2. encored copies `macos.img` while Mac OS runs, from a snapshot when
   there is one (consistent), otherwise from a copy-on-write read taken
   once Mac OS has flushed (`sync` from the Finder's Special menu is not
   enough; the guest must be paused briefly).
3. Progress shows in the control panel.

Restoring is offered by EncoreOS Setup when it finds a backup on a
connected disk.
