# Install EncoreOS

The Mac OS 9 style installer (`docs/design/boot-experience.md`,
"Installing EncoreOS"). A real Mac OS 9 application, built with Retro68,
so it uses the system's own Appearance: Platinum window, push buttons
with the default ring, the progress bar and the movable Agree/Disagree
alert. Text and layout are EncoreOS's own.

Panes: Welcome, Important Information, Select Destination, Software
License Agreement (Agree/Disagree alert), Install Software (Start, and
Customize... with a checkbox list of components: EncoreOS System
(required), Linux Applications, Repertoire, Prompter, ZeroTier
Networking), Installing EncoreOS (progress), Installation Complete
(Restart). Keys: Return = Continue, Esc or Cmd-. =
Go Back, arrow keys move in the destination list, Cmd-Q quits.

Until `encored` and the Bridge exist (M5/M6), the destination list and
the installation are a demonstration, labelled as such on screen;
nothing is written. Disks holding another operating system are dimmed
and cannot be chosen.

Build (CI does this in `guest.yml`):

    cmake -S os/installer -B build/installer \
      -DCMAKE_TOOLCHAIN_FILE=$RETRO68/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
    cmake --build build/installer

`appearance_compat.h` declares the Appearance Manager calls Multiversal
lacks (from Apple's published Mac OS 8 Toolbox Reference; prototypes and
constants only). Note: Toolbox structures need 68K (2-byte) alignment on
PowerPC; without it StandardAlert silently showed nothing.

Checked 2026-12-18 on Mac OS 9.2.2 (paravirt, EncoreOS firmware,
1024x768): every pane, the alert, the progress bar and Restart; the
Install Software pane and the Custom Installation window draw correctly.
Not yet confirmed: that ticking a component there and clicking OK adds
it to the list (my scripted clicks kept landing before the app was up).
