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
4. **Next steps**
   - The Media Creator offers the data partition when it writes a stick,
     so the question is not asked at first start (it needs an ext4
     formatter on Windows, macOS and Mac OS 9, or an empty partition
     that the first start formats).
   - Grow the copied Macintosh HD to the size chosen in Setup (an HFS
     Plus grow in `mkhfs`), instead of keeping the stick's size.
   - An *Install EncoreOS* app inside the live Mac OS (over the Bridge)
     that runs Setup's steps, so installing does not need a restart into
     Setup.
   - A live start that uses the PC's own disk for nothing at all, made
     visible: a menu-bar note "Live: nothing is saved to this PC".

## Checks

`tools/tests/test_setup.py`: the partition is added after the image on a
stick image file larger than the image, the image's own entries are
unchanged field by field, no second one is offered, a stick with too
little room and a CD are refused. To do on hardware: the whole flow on a
real stick (Try, keep, Mac OS installed onto the stick, restart straight
to the desktop, Install copying it onto a PC).
