# Protecting Macintosh HD

Owner's list, 2026-12-19: snapshots before installs and updates, help
after a crash, backups. This note is the plan; nothing here is built yet
except crash recovery (below).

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

## Plan

### Snapshots (instant, no extra space at first)

Copying a 32 GB image takes minutes and doubles the space, so snapshots
need copy-on-write files. Two ways:

1. **Data partition on XFS (reflink) or btrfs instead of ext4.**
   `cp --reflink=always macos.img snapshots/NAME.img` is instant and
   shares blocks until either side changes. This needs `mkfs.xfs` or
   `mkfs.btrfs` in Setup, the kernel option, and the session's mount
   (already filesystem-independent: by PARTUUID). Existing installs keep
   ext4 and get no snapshots until reinstalled or converted.
2. **qcow2 overlay** on top of the raw image. This works on ext4, but
   every write goes through qcow2 and its metadata. There is a speed cost,
   and committing or discarding the overlay is a manual step.

Recommendation: XFS with reflink (1). It is the simplest for the person,
and its cost is paid once at Setup.

When to take a snapshot:
- before Apple's installer runs over an existing Mac OS;
- before an EncoreOS update;
- before installing Mac software that the person marks as risky (later);
- on request from the EncoreOS control panel ("Save a restore point").

Keep the last three automatic snapshots plus the named ones. Restoring
happens from the boot picker ("Macintosh HD as it was on ...") or from the
control panel, and takes effect at the next start.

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

## Decision for the owner

Switch the data partition to XFS with reflink for new installs (done in
Setup and reviewed like the rest of the partitioner)? Until then, only
crash recovery and backups by copy are possible.
