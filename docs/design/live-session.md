# A live EncoreOS to try before installing

*Owner request, 2026-12-20: the first start from EncoreOS media should
give a standard EncoreOS to try thoroughly before installing, not
the install CD.*

## Can it be done?

Yes, with one constraint that shapes it. EncoreOS ships nothing of
Apple's, so a ready Mac OS cannot be put on the media: the only way to a
bootable System Folder is Apple's own installer, run from the person's
disc (the disc's own System refuses to start from anything else). The
first start therefore always installs Mac OS once; what changes is where
that install lives and how often it happens.

Today, *Try EncoreOS without installing* installs Mac OS into memory at
every start (about 10 minutes, then the desktop), and *Install* installs
it again onto the PC. The installer design (`installer.md`) dropped the
older "install inside a live Mac OS" plan for exactly that reason: two
installs of Mac OS for one result.

## The plan

1. **Keep the live system on the stick** (done in this change). A USB
   stick is almost always larger than the EncoreOS image written to it.
   When the person chooses *Try*, EncoreOS offers to use the stick's empty
   space: Setup adds one `ENCOREOS-DATA` partition after the image's own
   (`encoreos.setup live-data`: GPT only, the empty space after the last
   partition of the disk EncoreOS started from, at least 8 GB, every
   existing entry compared afterwards and the table restored on any
   difference, never on a CD or DVD). Mac OS is then installed once onto
   the stick (a 16 GB Macintosh HD at most) and every later start goes
   straight to the full EncoreOS desktop: Mac OS, the EncoreOS control
   panels and apps, Linux apps, network shares, games, with the person's
   files and settings kept. The existing data-partition rule (an
   `ENCOREOS-DATA` partition on the disk EncoreOS started from) mounts it
   at every start; a PC with an installed EncoreOS is never confused with
   it, since installs record their partition by PARTUUID.
2. **Install by copying what was tried** (done in this change, first
   version). Each start of a kept live system offers Setup again. When the
   person installs, Setup partitions the PC as before; then, if the stick
   holds an installed Mac OS, its Macintosh HD, ROM file and settings are
   copied onto the PC instead of running Apple's installer a second time.
   The PC starts the same Mac OS the person tried.
3. **In memory** (a DVD, an ISO in a virtual machine, a small stick, or
   *Memory Only*): as today, Mac OS is installed into memory at each start.
4. **Made by the Media Creator.** When the Media Creator writes a stick
   of 8 GB or more, it adds an empty partition named ENCOREOS-DATA in the
   free space after the image (GPT entry, both tables and their CRCs; no
   formatter needed on Windows, macOS or Mac OS 9). The first start finds
   exactly that partition with no filesystem on it, formats it ext4 and
   uses it without asking (`setup.py live-format`).
5. **Grown on the PC.** Mac OS Extended disks made on a stick leave room
   to grow to 128 GB (`mkhfs -G`: the HFS wrapper's block size and the HFS
   Plus allocation file are sized for it). Installing copies the disk and
   grows it (`mkhfs -g`) to the size chosen in Setup, or most of the PC's
   free space: the wrapper's block count, embedded extent and bad-block
   record, the HFS Plus block and free counts and its bitmap change, and
   the alternate headers move to the new end. Nothing Mac OS wrote moves.
6. **Installing from Mac OS.** *Install EncoreOS* sits at the top of the
   live system's Macintosh HD. The person picks the disk and the option
   Setup offers for it (free space, replace, erase), agrees to the licence,
   sees Setup's summary and chooses the Mac OS disk size, all in Mac OS;
   nothing is written yet. encored's install service (`install.disks`,
   `install.plan`, `install.schedule`) only asks Setup and stores the plan.
   Restart schedules it and asks the Finder to restart. Once Mac OS has
   stopped, the session runs `encoreos-setup --apply PLAN --carry DATA`:
   Setup's window shows only the progress while it partitions, copies
   EncoreOS, then copies this Mac OS disk (`setup.py carry`: sparse copy,
   ROM file, settings merged with Setup's choices winning, Linux apps'
   files) and grows it. Mac OS then starts from the PC's disk. Copying
   while Mac OS is stopped is what makes the copy whole; the PC itself does
   not restart. If anything fails, Setup says so and the live system goes
   on unchanged. The same carry runs when installing from Setup at startup
   with a Mac OS already on the stick, so its progress is shown there too.
7. **Next steps**
   - A live start that uses the PC's own disk for nothing at all, made
     visible: a menu-bar note "Live: nothing is saved to this PC".
   - Advanced partitioning from Mac OS (deleting partitions needs PC Disks
     to let go of them first).

## Checks

`tools/tests/test_setup.py`: the partition is added after the image on a
stick image file larger than the image, the image's own entries are
unchanged field by field, no second one is offered, a stick with too
little room and a CD are refused. `tools/tests/test_setup.py` also checks the carry: the copy is identical
and sparse, Setup's settings win over the live ones, the disk grows to the
chosen size, and a Mac OS that is not installed, or a partition that has
its own, is left alone. `host/encored` tests the install service: nothing
on an installed EncoreOS, Advanced and odd disk paths refused, no schedule
without a plan, cancel forgets both. `os/session-tools/test.sh`: a -G volume
with files grows from 16 to 64 GB and fsck_hfs finds it clean; one made
without -G is refused. The ISO workflow writes a 12 GB stick image with
the Media Creator's test tool and checks the new partition and the GPT. To do on hardware: the whole flow on a
real stick (Try, keep, Mac OS installed onto the stick, restart straight
to the desktop, Install copying it onto a PC).
