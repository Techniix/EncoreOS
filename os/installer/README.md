# Install EncoreOS

Installs EncoreOS on the PC from inside the live Mac OS (a live system in
memory or kept on the stick; `docs/design/live-session.md`). A real Mac OS 9
application, built with Retro68, using the system's own Appearance: Platinum
window, push buttons with the default ring, radio buttons, a pop-up menu
and the movable alerts. Text and layout are EncoreOS's own.

Panes: Welcome, Important Information, Select Destination (the PC's disks,
what is on each, and the choices Setup offers for the selected one as radio
buttons), the licence (Agree/Disagree alert), Install Software (Setup's
one-sentence summary, what would be lost, the Mac OS disk size) and Restart.
Erasing asks again in a caution alert with Cancel as the default button.
Keys: Return = Continue, Esc or Cmd-. = Go Back, arrow keys move in the
disk list, Cmd-Q quits.

Nothing here writes to a disk. encored's install service (bridge/schema.toml,
`host/encored/src/install.rs`) asks EncoreOS Setup (`tools/encoreos/setup.py`)
for the disks and the plan; Restart schedules the plan and asks the Finder
to restart. With Mac OS stopped, the session runs `encoreos-setup --apply
PLAN --carry DATA`: EncoreOS Setup's window shows the progress while it
partitions, copies EncoreOS and then this Mac OS disk onto the new partition
(`setup.py carry`, grown to the size chosen with `mkhfs -g`); Mac OS then
starts from the PC's disk. Advanced partitioning stays in Setup at startup.

On an installed EncoreOS the app says EncoreOS is already installed.

`installer.r` overrides Retro68's SIZE resource: the app must be high-level
event aware, or the Finder refuses its Restart event.

Build (CI does this in `guest.yml` and `buildroot.yml`):

    cmake -S os/installer -B build/installer \
      -DCMAKE_TOOLCHAIN_FILE=$RETRO68/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
    cmake --build build/installer

Checked 2026-12-20 on Mac OS 9.2.2 under macrt with encored over the Bridge
(Setup stubbed with the sample disks in `os/setup/tests/probe-sample.txt`):
the disk list, the options, the licence alert, the plan and re-planning
when the size changes, the erase alert, and Restart (the plan scheduled,
Mac OS restarted).
