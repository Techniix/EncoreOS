# EncoreOS project tracker

This is the single source of truth for EncoreOS: what we decided, how we
work, and what is done. Read it before starting work, and update it as
part of the work.

## Rules for working on EncoreOS

1. **Read this file first** at the start of every session, and re-read
   the relevant milestone before starting a task.
2. **Mark items off as they land**: `[x]` with the commit or date, in the
   same commit as the work. Add new items as soon as they are discovered;
   never keep a to-do list only in a conversation.
3. **Record decisions** in the decision log with a date and the reason. If
   a decision is reversed, add a new entry; don't edit history.
4. **Keep "Current state" accurate** at the end of every session: what
   works, what's in progress, what's next.
5. **Reuse first.** Before writing anything, look for an existing project
   that does it, and take as much as licences allow. For everything we
   use, check that it's the best available option, the current version,
   and used completely (no half-adopted features). Adapt it properly
   rather than wrapping it awkwardly. Record each one in "Reuse audit"
   below with its status and any follow-up, and re-check that table
   whenever a milestone starts.
6. Follow the conventions below. They are not optional.
7. **Speed changes need proof.** QEMU TCG stays the correctness baseline
   and fallback. An optimization lands only with bit-exact differential
   parity (`fpdiff`/`vfpdiff` against upstream, probe suites against the
   real Mac OS 9 oracle) and a measured gain; otherwise it is reverted and
   logged as a candidate. See `docs/design/translation-roadmap.md`.
8. **Everything looks and feels like Mac OS 9** (owner rule, 2026-12-18):
   every surface a user can see — boot loader menu, firmware messages,
   installer, setup, control panels for new settings, Linux apps' icons
   and windows — uses the Platinum look and Mac OS 9 wording. No Linux,
   GRUB or PC-firmware screen is shown on a normal start; anything that
   must appear is drawn in Platinum style. Artwork and fonts are
   EncoreOS's own (or freely licensed), never copied from Apple.
9. **Linux apps behave exactly like Mac OS 9 apps** (owner rule,
   2026-12-18): launching, windows, menus, keyboard, files, Open and
   Save, drag and drop, clipboard, printing, quitting and crashes all
   work the Mac way, seamlessly and fluidly, with one set of files for
   both. Every place where a user could tell is listed in
   `docs/design/seamless-linux-apps.md`; gaps there are bugs.
10. **Everything is configured inside EncoreOS** (owner rule,
   2026-12-18): every setting — how Mac OS 9 runs (memory, processor,
   translation, display, network), Linux programs, startup, hardware —
   is reachable from Apple's control panels made real or the EncoreOS
   control panel, with Restart Now where a restart is needed. Nothing is
   set by editing files, running commands, firmware setup or another
   computer. `docs/design/encoreos-settings.md`. **Exhaustive** (owner,
   2026-12-19): every feature and status of the PC and of Linux has a
   home inside Mac OS 9 in the place a Mac user would look (Apple's panel
   made real, a PowerBook-style panel or module, or a new panel), and
   hardware keys work; `docs/design/host-settings-map.md` is the
   checklist, and a PC feature with no row there is a bug.

## Current state

*Updated 2026-12-22 (night).*

- **2026-12-22, noon: installing with the real image** (QEMU, whole-disk
  install from the running system, Mac OS brought along, then a start from
  the disk's own boot loader): works on BIOS and on UEFI with an NVMe
  disk. Found and fixed after preview-20261222-cf37d6d: efivarfs was a
  module, so Setup could not make a firmware startup entry (the disk still
  starts through its fallback path), Startup System and the chooser could
  not see Windows; drivers for Intel VMD, eMMC, SD readers, IDE, RAID and
  VMware disks were modules, which the initramfs has none of, so such a PC
  could be installed to but not started from; the initramfs missed eMMC
  names and partitions from the tenth on. New: a BIOS install puts the
  UEFI loader there too; the grey start picture comes back on the graphics
  card's own driver. **Not seen yet:** VMD, eMMC (next image in QEMU's
  sdhci), a Windows entry on real firmware.
  Also seen in the real image: a USB stick offered to Mac OS and served by
  netatalk (AFP status and the file there); webgate and WebOne answer
  plain pages and refuse a certificate they do not trust. A secure page
  through WebOne could not be tried here (the workspace re-signs HTTPS).
- **2026-12-22, 11:05 UTC:** pre-release `preview-20261222-cf37d6d`
  published, the first whose image passed the smoke test (14 of 14). To
  do with the next one: its notes (`prerelease.yml`) still say that a
  start from the stick keeps nothing, which is only true of small sticks;
  changing that file publishes a release by itself.
- **2026-12-22, the image started for the first time in the workspace:**
  a CI image runs under QEMU here in a minute (`os/buildroot/smoke-image.py`,
  now a CI step). Found and fixed: **no kernel module could be loaded in
  any image since 2026-12-20** (zstd-compressed, kmod built without zstd:
  no Wi-Fi, touchpad, GPU, wired or USB sound drivers; previews
  20261220-cfbe89d to 20261221-c1d1383 are affected); no systemd-logind, so the
  lid and power-button settings did nothing; CUPS held port 515, so
  printing from Mac OS was off; systemd-networkd beside NetworkManager
  held network-online back two minutes; strict DNSSEC; no wireless
  regulatory database (5 GHz limited, 6 GHz off). The session waits for the graphics driver now.
  Get Linux Apps could not finish its first setup (Debian's /etc/resolv.conf
  is a link, which bubblewrap refuses to mount over); with the fix the whole
  setup (Debian, Flatpak, Flathub) ran in the image.
  Linux apps' window server (encore-ws) crashed at start for want of the
  keyboard layouts (xkeyboard-config), so no Linux window could open; with
  them the Terminal opens. `sudo apt-get install` works there too.
  Calling every read-only Bridge service there found more: a panic in one
  service (About EncoreOS, a non-ASCII line in pci.ids) stopped all of
  them; bluetoothctl never ends on a PC without Bluetooth, which would
  have stopped them too; Linux apps' icons were never converted (the
  converter was not in the image) and SVG icons need librsvg. Panics are
  answered as errors now and every outside program has a time limit
  (`within.rs`). Programs installed with `sudo apt` are listed and get
  icons as well (checked with Mousepad).
  macrt starts there with everything the session passes to it, but its
  picture did not reach a virtio-gpu screen: SDL scans out ARGB8888,
  which that and older Intel display engines refuse (patched,
  `os/buildroot/patches/sdl2`; with the next build Mac OS's start was
  seen drawing there).
  Works in the image: sleep and wake-up, an AirPrint printer found and
  set up by itself and printed to through encored, bubblewrap as the linux
  user, the session's alerts.

- **Night of 2026-12-21/22:** Energy Saver and Special > Sleep put the PC
  to sleep (`os/power/sleep`, EncoreOS Disks); Bluetooth control panel
  (`os/bluetooth/panel`) and the BlueZ parts the image lacked; EncoreOS
  Sound Device in the Control Strip (`os/sound/strip`); joined Wi-Fi
  networks, Bluetooth devices and the sound device survive a restart of
  the PC (`encoreos-keep-state`; they did not before); printing from Mac
  OS through CUPS (`host/encored/src/lpd.rs`). All checked on 9.2.2 under
  macrt, against stand-ins for hardware except printing (a real CUPS with
  a PDF queue); none seen on a PC yet. The guest-drivers release is
  current. Morning: File Sharing reachable from the network; a daily
  startup time and the clock over the Internet in the EncoreOS control
  panel; `sudo` (so apt) in the Linux system's Terminal, asked in Mac OS
  (`linuxroot.rs`); Linux apps could not start at all as the `linux` user
  (fixed; earlier checks ran as root); a Bluetooth Control Strip module;
  Map Buttons for unknown controllers (macrt patch 0027); EncoreOS's Mac
  programs on an installed disk now follow EncoreOS Update
  (`os/pcdisks/programs.c`; they never did before). Next: check the first
  image with all of this, the printer made without typing an address,
  Date & Time's own network-time checkbox, the codemod type 2 crash, ISp
  Check's -108.

- **2026-12-21:** pre-release `preview-20261221-c1d1383` published.
  Mac OS side: EncoreOS's system programs are high-level-event aware
  (Restart and Shut Down quit them); Macintosh HD can be grown from the
  EncoreOS control panel (HFS Plus volumes are made growable to 128 GB);
  the Apple menu gets an EncoreOS folder alias once, and older EncoreOS
  programs left loose are tidied into the EncoreOS folder. Wi-Fi:
  Preferred Networks (order kept as NetworkManager priorities) and
  captive portals (NetworkManager's connectivity check on; Sign In in
  the panel and the Control Strip opens the page through Internet
  Config). Bridge driver: no more long stalls when encored is not there
  (quiet-host reads, write timeouts, flush). Firmware gets the ROM file's
  size from the machine (macrt patch 0025). Probes: six new suites
  (resources, files, menus, controls, appearance, desktop database) and a
  keyboard probe, all with 9.2.2 baselines that also match on paravirt;
  oracle Results volumes are written with machfs. The two-disk block
  driver soak is in the repo and passed every run that started (12 of
  12 since patches 0007/0008). Late evening:
  the power key brings up the shut-down alert (EncoreOS Power Key) and
  the volume and mute keys work; Linux windows are matched to their
  app's desktop ID in encored; macrt patch 0026 (default host FP state,
  no FMA fusion); all 13 probe suites, 655 cases, match on paravirt.
  Open: ISp Check's ISpConfigure
  (InputSprocket's setup dialog) returns -108 on paravirt, though pads
  bind and work in play; captive portals, the grown disk and the PC's
  power button still need checking on real hardware.

- **Live EncoreOS (evening):** the first start no longer just runs the installer from the disc. On a stick of 8 GB or more the live system is kept on the stick (the Media Creator leaves an empty ENCOREOS-DATA partition, the first start formats it; older sticks are asked), so Mac OS is installed once and later starts go straight to the desktop. Installing, from Setup at startup or from *Install EncoreOS* inside the live Mac OS, copies that Mac OS onto the PC (no second run of Apple's installer) and grows its disk to the size chosen (`mkhfs -G`/`-g`). Next: the whole flow on a real stick and PC; the menu-bar "Live" note; Advanced partitioning from Mac OS.

- **Firmament 0.2 (late afternoon):** the game grew from a sketch into a full god game (owner requests: the genre's features and its popular mods' ideas, evolving powers, plagues and disasters, faith from kindness, peoples leaning towards gods, a co-op mode and a mode with a winner): four world sizes and six biomes, 45 powers in six palette tabs, traits inherited from two parents, names, levels and legends, kingdoms with banners, rulers, diplomacy, rebellion and conquest, boats, roads, towers, monsters and great ones (dragon, Star Visitors, a Titan the player leads), tornadoes, meteors, the Sunfall, volcanoes; faith (Grace and Dread, prayers, patrons, shrines, conversions, peoples' leanings); evolution (seven families, three tiers, two branches each); plague strains with genomes that mutate; Sandbox, Co-op and Ascension (rival gods, resting powers, a winner). The map is drawn on every core into a native surface at the screen's resolution with particles, shake and flashes. Tests: determinism across threads and after save/load, network lockstep with player numbers, images of the art. Checked on 9.2.2 under macrt (surface, palette, Chronicle, Evolution, a meteor). Design: `docs/design/firmament.md`.

- **Native x86-64 apps, late afternoon (M11 nearly done):** callbacks (ModalDialog filters, control actions inside them, user items), documents and any-size file reads, a default menu bar, Standard File, rectangle arithmetic in the program, programs that link only the calls they use, C++ (Life), resource files through Rez, an SDK package, a container image and releases, and GPU surfaces inside Mac windows (Plasma, OpenGL ES at ~100 frames a second). macrt patch 0024 makes QuickDraw's accelerated CopyBits from 32-bit sources draw. EncoreOS's own programs moved into an "EncoreOS" folder (owner). **Firmament 0.1**, an original god game (owner request), is bundled as the showcase; multiplayer (lockstep, a must-have) comes next for it. Left in M11: more callback types, scale 1.5 surfaces on real hardware, the two independent reviews of the SDK and guide.
- **Icons (afternoon):** EncoreOS's own Mac programs get Finder icons of their own (14, `os/icons`), added by `encoreos.addicon` in the image build; the native samples have theirs.
- **Native x86-64 apps, afternoon:** Fractals, the bundled native demo, runs under macrt (menus, alerts, click to zoom, Fly In, Benchmark); icons from PNG for native apps; Apple events and EncoreQuitRequested; EncoreDrawPixels; call costs measured (19 us answered after spin-polling); debug mode and a stand-in app host for CI. Found: frames must stay below the socket buffer (128 KB now), and the emulated Radeon drops 32-bit CopyBits (worked around). Next: icons for EncoreOS's own Mac programs (owner remark), callbacks, native GPU surfaces.
- **Native x86-64 apps (2026-12-20, midday; M11):** the gate passed: an x86-64 program opened a real Mac OS 9 window under macrt and drew in it. Pieces: the app host (PowerPC, in every app file), macrt's `encore.app` module, a remote Toolbox of 860 calls generated from Multiversal Interfaces, libencore, a CMake toolchain with `add_application`, a packer, a sandbox script, CI, the design (`design/native-apps.md`) and the developer guide (`native-sdk.md`). Next: call costs measured, callbacks, the bundled demo app, native GPU surfaces.

- **Game controllers (2026-12-20, late morning; M12):** the PC's controllers reach Mac OS 9 as USB game pads named after them (macrt patches 0022-0023), seen and read by InputSprocket on 9.2.2; Game Controllers (a Mac OS 9 control panel modelled on Renga's Gamepads) sets everything for Mac OS and Linux apps: live picture with the pad's own face buttons, use with Mac OS/Linux apps, dead zone, triggers, A/B swap, rumble, battery, keyboard keys per program (Mac or Linux; typing checked in Stickies), the front-window rule. encored's pads service keeps the settings; EncoreOS Disks reports the front program; linux-run hides "Mac OS only" pads from Linux apps and shares SDL mappings. Next: InputSprocket's configuration dialog from ISp Check (ISpInit works, ISpConfigure showed nothing yet), the owner's test with a real game and DualSense, SDL's HIDAPI drivers in the image.

- **Early morning 2026-12-20:** X11 apps through Xwayland (root sized to the Mac screen, dialogs and menus placed right); the Platinum GTK theme for Linux apps; Linux apps' Finder icons in "Applications (Linux)" (double-click starts them; icons of removed apps go), Mac-style File and Edit menus, dialogs as movable modal windows, notifications as Mac OS notices, "unexpectedly quit" alerts, Shut Down waiting for Linux apps (and stopping when one will not close), the Mac's keyboard layout and key repeat in Linux apps. PC settings from Mac OS: the time zone follows Date & Time's city (and the PC tells Mac OS its zone), a hand-set Mac clock sets the PC's, tzdata and network time in the image; Trackpad and Power sections in the EncoreOS control panel; an EncoreOS Brightness Control Strip module and the brightness keys; "Startup System" (Startup Disk for the PC's systems, BIOS PCs too, through GRUB's environment block); putting a USB stick away ejects it. Fixed: encore-ws died of SIGBUS on a full /dev/shm (space now reserved, stale frame files removed). Linux apps are their own processes in the Application menu when opened from the Finder. Next: the owner's test of the next preview.
- **Overnight 2026-12-19/20 (owner's list):** EncoreOS Setup, one installer before Apple's (Platinum, careful partitioner reviewed twice, Advanced options with a warning), a Mac OS 9 style boot picker for other systems (Windows, Linux distros, firmware settings), About EncoreOS, PC Monitor, Network Shares (SMB), Software Library (Macintosh Garden through Infinite Mac), EncoreOS Update (A/B with rollback), Web Browser, a broad hardware set (kernel modules, firmware, SOF audio), restart keys, discs in other languages recognised. Then: one clipboard for Mac OS and Linux apps (text), the PC mouse's wheel and Mac cursors for Linux apps, Linux apps in the Mac's language, selections drawn right on the emulated Radeon (macrt 0020), CI able to build the guest drivers with one secret (`docs/ci.md`). Next: the owner's test of the next preview; the open items in M10 below.

- **Linux apps (2026-12-19, evening):** Linux windows composited under the Mac screen (encore-ws + macrt patch 0019 + Linux Windows), an Applications menu, Get Linux Apps (Flathub through a Debian system set up on first use) and a Terminal. Next: the owner's test on the next image; one Mac process per app, clipboard, drag and drop, Xwayland.

- **In progress:** the base system for PCs (`os/buildroot`, M6). The full image builds in CI (about 30 minutes from cache) and boots under QEMU: no login anywhere, the Platinum first-start alert, and with a disc on the media the session finds it, makes Macintosh HD (with EncoreOS's Mac programs pre-placed) and starts macrt on the installer CD. The first start now drives Apple's installer for the person (they only agree to Apple's licence) and restarts into the new Mac OS. Next: confirm the whole first start on the next CI image (macrt patch 0016 for KMS full screen, the owner's guest-drivers release, Python/Tesseract), then live-stick data and the Install EncoreOS app over the Bridge.
- **Media Creator rework (2026-12-19, afternoon):** three review passes; Mac OS 9 install CDs read straight from CD drives on Windows, macOS, Linux and Mac OS 9; BIN/CUE; a Navigation Services style Choose dialog with scroll bar, shortcuts and UTF-8 names; safe destinations (stick size, the stick holding the source, ISO replace and clean-up). Released as preview-20261219-bbe27cb. Next: the owner's tests on a real PC; the Full web renderer (WRP vs Browservice) and Wi-Fi in Mac OS 9 are planned.
- **Mac disks over 2 GB (2026-12-19, night):** the first-start Macintosh HD is now Mac OS Extended (HFS Plus) in the HFS wrapper Mac OS 9 starts up from, sized from the PC's free space (up to 128 GB) and reserved on the PC's disk; the wrapper's startup code is copied from the user's own disc (`macdisc --wrapper-system`), never shipped. Proven on macrt: a 32 GB disk installed by Apple's installer and started to the 9.2.2 desktop. The disc check (`core/disc.c`) reads HFS Plus now. Next: confirm on the next CI image; first-start disk-size choice; growing the disk later.
- **Also new (2026-12-18/19):** emulated ATI Radeon with host GL (Quake III demo runs, 38.6 fps timedemo on llvmpipe); Graphics section in the control panel (card, video memory up to 128 MB, screen size incl. ultrawide, refresh, scaling filter, advanced texture filtering/anisotropy); hypercall from Mac OS 9 code to native x86-64 code (32 ns per call, native modules; `docs/design/hypercall.md`); web gateway in the image (webgate + WebOne) with Mac OS's proxy set automatically; final review plan (`docs/final-review.md`).

- **Works:**
  - **EncoreOS firmware** (`guest/firmware`, 2026-12-18): Mac OS 9.2.2
    boots from a virtio disk or the install CD (found on either ATA bus)
    to the Finder on `paravirt` with no OpenBIOS; Restart comes back to
    the Finder and Shut Down powers off; all 7 probe suites match
    (479/479); 1920×1080 with EncoreOS's display driver; an on-screen
    alert when Mac OS can't start. It is the machine's default for
    ROM-file boots (macrt builds install it). Startup keys (Shift =
    extensions off) reach Mac OS through it. Booting from a System
    Folder on 9P is untested.
  - **Sound** (`guest/virtio-sound`, 2026-12-18): Mac OS 9 alerts play
    through virtio-sound, from the first boot of a fresh disk (the
    driver makes itself the default output) and after Restart; Main
    Volume and Mute work.
  - **PC boot prototype** (`iso/`, 2026-12-18): one image boots BIOS and
    UEFI PCs from CD, USB or an internal disk (CI-tested); nothing Linux
    on screen (grey DRM splash); holding Option shows a Mac OS 9
    Platinum "Startup Disk" chooser (GRUB on BIOS, drawn from Linux on
    UEFI, other systems started through BootNext); Shift reaches the
    initramfs on both kinds of PC.
  - **Mac OS 9 apps of our own** (Retro68, CI-built): Install EncoreOS
    (installer interface including Install Software / Customize,
    demonstration back end) and the EncoreOS
    control panel (classic Linux icons switch, startup options).
  - **Linux app icons:** `encoreos icon convert` / `icon app` (finds the app's icon, caches, penguin badge) / `icon generic`.
  - **Happy Mac splash** from the user's own ROM file (`encoreos splash-art`, `HAPPY_MAC=`), checked under SeaBIOS.
  - **EncoreOS Media Creator** (`os/mediacreator`, rule 8 look on every system): shared C core (disc check incl. damaged ROM files, image assembly, write + read-back SHA-256 verification); SDL2 + Platinum renderer for Linux (verified end to end), Windows and macOS (CI builds and draws every pane); Mac OS 9 version with the real Toolbox (verified on 9.2.2, output byte-identical). Install media = CI-built hybrid base + the user's disc in an appended partition; boots CD/USB, BIOS/UEFI with the disc found (`iso/macdisc`). USB sticks listed on Linux; Windows/Mac OS X stick support next.
  - **EncoreOS control panel** with sections like Mac OS 9's Sound panel, including Mac OS memory/processor/translation (rule 10), verified on 9.2.2.
  - **Encore Bridge works end to end:** Mac OS 9 app → EncoreBridgeLib (generated from `bridge/schema.toml`) → `.EncoreBridge` virtio-console driver → `encored` (Rust) → reply; settings and Linux-app icons cross it.
  - **Machine settings apply:** `encoreos launch` starts Mac OS with the control panel's memory/processor/network settings (1 GB verified in About This Computer).
  - **Media Creator** also writes USB sticks on Windows and Mac OS X (built, untested on real sticks) and Linux (udisks2); CI makes ready-to-run zips with the base image.
  - **Startup Disk chooser** lists Windows on BIOS and UEFI PCs.
  - **virtio-blk freeze:** likely fixed (notification race; recovery path); 6 of 6 stress runs passed, kept open until a soak test.
  - `encoreos` CLI: `inspect`, `ls`, `verify`, `extract`, `pef`, `audit`,
    `oracle mkboot`, `oracle run`, `oracle snapshot`, `profile` (`ENCOREOS_QEMU` / `ENCOREOS_MACHINE` pick the emulator and machine, `ENCOREOS_NDRVLOADER` adds the virtio tablet).
  - Reads APM, HFS, HFS+ and wrapped discs, with no root needed.
  - Parses resource forks, 'vers', 'cfrg' and PEF.
  - Full Finder dependency audit on real media.
  - **Oracle VM:** `encoreos oracle run` boots real Mac OS 9.2.2 under QEMU
    `mac99`, runs our Retro68-built apps from Startup Items, and collects
    their results from a USB-attached HFS volume. About 40 s per run on
    2 cores. Classic PPC and Carbon builds both run.
  - **Booted snapshots:** `encoreos oracle snapshot` saves a VM that has
    booted to the desktop with the EncoreOS Launcher running;
    `oracle run --snapshot` restores it, hot-plugs the Results volume and
    the Launcher runs every app in `Results:Run`. All 7 probe suites (479
    cases) take ~15 s instead of ~60 s, with identical results.
  - **Probe framework:** 7 suites, 479 cases (fixed-point math, memory,
    QuickDraw geometry, regions, text and date utilities, MathLib, run-time
    generated code). They run on real 9.2.2 in one ~60 s boot (~15 s from a
    snapshot) and are identical across separate boots. Baselines are in
    `probe/baselines/9.2.2-emac/`.
  - 67 tests passing; CI builds the tools, the guest apps and every probe
    suite.
  - **PowerPC FPU prototype** (`docs/design/ppc-fpu.md`): patch for QEMU
    10.2.4 with inline host-FP TCG ops, lazy FPSCR, translate-time
    single-precision proofs, inline lfs/stfs, AltiVec float and vperm on
    SSE/FMA/SSSE3. Inside real Mac OS 9.2.2: 5–8× faster FP kernels, Apple
    MathLib 2.4–2.9×, AltiVec float 3×, vperm 2.9×. Bit-identical to
    upstream (2 M-case scalar and AltiVec runs, all 467 probe cases incl.
    the new MathLib suite); FPSCR[FR] now correct.
  - `encoreos fpcensus`, the `fpcount` plugin and `probe/fpbench` (FP
    benchmark as a Mac OS 9 app) measure static, executed and in-OS FP.
  - **Indirect branches 3–4× faster** (inline jump-cache probe; calls,
    TVector calls, cross-fragment calls and jump tables measured with
    `probe/cpubench` inside Mac OS 9). BAT invalidation change: ~20% less
    host CPU for the same OS 9 session.
  - **Code/data page sharing:** CFM can put an app's globals in the same
    4 KB page as its code. QEMU then took its self-modifying-code slow
    path on every global write (one page invalidated 55 M times; calls
    20–85× slower). A per-page code byte range plus a per-page `icbi`
    mode (PowerPC's own rule for code changes) bring those calls back to
    full speed; all probes match.
- **M0, M1 and the M2 gate are done. M3 in progress:** `macrt/` builds
  QEMU 10.2.4 + the EncoreOS patch series. Mac OS 9.2.2 is installed on a
  virtio disk and boots on `paravirt` with no CD, no IDE disk and no
  sungem, from the Mac OS ROM file chain-loaded by the EncoreOS loader:
  - virtio drivers: input (pointer and keyboard with auto-repeat and dead
    keys), block (read-write, mount, boot, Disk First Aid), 9P host
    folders, and **network** (`guest/virtio-net`, Open Transport; TCP/IP
    and AppleTalk; default NIC);
  - idle: vCPU ~10 % of a host core on the installed disk (the empty
    default CD drive cost 11 %, now gone);
  - all 479 probe cases match on `paravirt`, and the 176 cases of the six suites added 2026-12-21 (Resource Manager, File Manager, menus, windows and controls, Appearance drawing, desktop database) match too (one boot of the eMac disc on macrt's QEMU build, all four probes);
  - the Open Firmware client interface the ROM uses is traced (~25
    standard services), the basis for replacing OpenBIOS.
- **Reference test disc:** Mac OS 9.2.2 eMac Install CD (WinWorld). It
  verifies clean. The local copy lives outside the repo.
- **Reference audit (eMac 9.2.2):** the Finder's fragment is `FinderLib`.
  - It imports 914 symbols from 32 libraries (38 weak), with 0 missing
    exports.
  - 546 of the imports are in Multiversal; 368 are private or newer.
  - Only weak libraries lack a provider on the boot CD: ColorPickerLib,
    ContextualMenu, FileSharingLib, DiskProxyLib.
- **Damaged disc on record:** the 9.2.2 PowerBook G4 CD (WinWorld). Its
  ROM is all zeros; `verify` rejects it.
- **Next:**
  - Idle desktop now 14–16% of a host core vs 54% for upstream QEMU
    10.2.4 (`encoreos profile`).
  - General CPU: jump-cache misses, cheaper time base, return prediction,
    Toolbox/Mixed Mode call cost. See `docs/design/translation-roadmap.md`.
  - Multicore: MP Services probe suite (1 vs N CPUs). PPC32 MTTCG plan in
    `docs/design/multicore.md` (round-robin SMP and a clean-room CPU
    plug-in first, then `tlbie` broadcast, then threads).
  - Long-term capabilities reviewed in `docs/design/platform-roadmap.md`
    (68k, displays, devices, native extensions, AppleTalk bridging to
    SheepShaver/Infinite Mac, filesystem bridge, compatibility database,
    profiling reports); flagged decisions are in the milestone lists.
  - Port `fpdiff` to a Retro68 probe for real-hardware golden data.
  - More probe suites: Resource Manager, File Manager / Desktop DB,
    Appearance drawing (pixels).
  - Startup experience and Apple-tool integration designed
    (`docs/design/boot-experience.md`, `system-apps.md`); M5–M7 items.
  - M3 continues: minimal EncoreOS firmware in place of OpenBIOS
    (services from the trace); display NDRV with host-supplied modes;
    MacIO/PMU last.

## Project summary

EncoreOS turns a user-supplied Mac OS 9 install disc into a bootable
x86-64 ISO. The PC boots straight to the Platinum desktop and runs Apple's
real Finder, System and apps. Apple's PowerPC code is translated to x86-64
by a QEMU TCG-based runtime (`macrt`) inside a paravirtual Mac: one Linux
process, virtio devices only, native OS 9 drivers. Linux underneath owns
the hardware. Linux programs run alongside, in real Platinum windows.

Full plan and research: the "Mac OS 9 on x86-64 bare metal: research and
plan" doc (Claude Docs), mirrored here in summary.
Design docs: [design/system-apps.md](design/system-apps.md).
Rules for independent code: [clean-room.md](clean-room.md).

## Components and names

| Name | What | Where | Language |
| --- | --- | --- | --- |
| EncoreOS | The whole system | this repo | |
| `encoreos` CLI | Disc pipeline, verify, audit | `tools/` | Python 3.10+ |
| `macrt` | Runtime: QEMU PPC TCG fork (pinned upstream + patch series), paravirt machine | `macrt/` | C (QEMU) |
| `encored` | Host daemon behind the Encore Bridge | `host/encored/` | Rust |
| Encore Bridge | Guest-host RPC over virtio-vsock (CBOR) | `bridge/` | schema + generated stubs |
| EncoreBridgeLib | Guest CFM library for the bridge | `guest/bridge/` | C (Retro68) |
| EncoreUIKit | Shared guest UI helpers for our apps | `guest/uikit/` | C (Retro68, Carbon) |
| Backstage | Hardware inspector app | `guest/apps/backstage/` | C (Carbon) |
| Repertoire | Flathub / Flatpak app manager | `guest/apps/repertoire/` | C (Carbon) |
| Prompter (working name) | Terminal for the Linux base system (libvterm, Bridge `pty` service) | `guest/apps/prompter/` | C (Carbon) |
| Control panels | Wireless, Bluetooth, Display Extras, Power, Game Controllers, EncoreOS Update, EncoreOS | `guest/panels/` | C (Carbon) |
| Guest drivers | virtio display, input, 9P, blk, snd, net, vsock | `guest/drivers/` | C (Retro68) |
| 3D shims | OpenGL, RAVE, Glide, DrawSprocket to host GPU | `guest/shims/` | C (Retro68) |
| Probe | Differential API probe + oracle VM harness | `probe/` | C (Retro68) + Python |
| OS image | Buildroot config, ISO generator | `os/` | Buildroot, shell |

## Conventions

- **Licence:** GPL-2.0-or-later for our code (compatible with QEMU's
  GPL-2.0-only). No GPL-3-only code may be linked into `macrt`. Every
  source file starts with an SPDX line.
- **Author identity:** commits, copyright lines and package metadata use
  the handle **Techniix**, never a real name.
- **Commit messages:** detailed. Say what changed, why, what was tested,
  and what is not yet verified. Code comments explain the why and cite the
  Apple documentation a format comes from.
- **Clean room:** follow [clean-room.md](clean-room.md). No Apple binaries,
  ROMs or resources in the repo, CI or releases. Test media lives outside
  the repo (`/home/claude/media` in the dev workspace) and `.gitignore`
  blocks disc image extensions.
- **Docs tone:** professional, about the project only.
- **Tests:** every parser or format change comes with a test. Disc fixtures
  are synthetic, built with independent tools (hfsutils, fsck.hfsplus);
  never commit real disc contents.
- **Honesty in tracking:** an item is done only when tested. If something
  was written but not run (for example, CI that hasn't run on GitHub
  yet), it stays open with a note.

## Decision log

| Date | Decision | Why |
| --- | --- | --- |
| 2026-12-17 | Run Apple's real code via translation (paravirtual Mac), HLE only as a later speed overlay | The real Finder depends on most of OS 9; HLE projects target System 6/7 |
| 2026-12-17 | Use the `Mac OS ROM` file from the user's own disc at build time | Needed to run the real Toolbox; ships nothing proprietary |
| 2026-12-17 | CPU core: fork of QEMU PPC TCG (softmmu) | Has an MMU model, so 9.1–9.2.2 can work (SheepShaver stops at 9.0.4) |
| 2026-12-17 | Primary target 9.2.2, first boot target 9.0.4 | 9.0.4 paths are proven by SheepShaver |
| 2026-12-17 | Project name EncoreOS; repo Techniix/EncoreOS | Chosen by the project owner; plain "Encore" is crowded |
| 2026-12-17 | Pure-Python disc readers, no kernel mounts | Builds run unprivileged; the dev workspace has no HFS+ kernel driver |
| 2026-12-17 | Linux apps: Flatpak only, shown in native Platinum windows via an embedded Wayland compositor | Immutable base image; Apple's WDEF draws the frames |
| 2026-12-17 | Our guest apps are Carbon CFM apps (Retro68 + CarbonLib from the disc) | Native Appearance drawing and Data Browser on OS 9 |
| 2026-12-17 | New settings follow OS 9 style: one control panel per subject + Control Strip modules | Matches how OS 9 added AirPort and battery settings |
| 2026-12-17 | Host services in a separate Rust daemon (`encored`), not in `macrt` | Crash isolation, least privilege, keeps D-Bus code out of the GPL-2 runtime |
| 2026-12-17 | Controllers enter through SDL3 on the host and reach OS 9 via InputSprocket, a virtual HID pad and key mapping | Covers ISp games, HID games and games with no joystick support |
| 2026-12-17 | Ship SDL3 + sdl2-compat + sdl12-compat for EncoreOS native apps | One backend serves SDL 1.2, 2 and 3 code |
| 2026-12-17 | Reference test disc: Mac OS 9.2.2 eMac Install CD | First image found that verifies clean, key files included |
| 2026-12-17 | M0 gate split: CI builds guest apps; running them is local-only (`encoreos oracle run`) | Running needs Mac OS from the user's disc, which may never enter CI |
| 2026-12-17 | Oracle results channel: USB-attached HFS volume, not serial or 9P | Serial hangs on mac99; classicvirtio's 9P needs Apple headers to build; USB storage works with the disc's own drivers |
| 2026-12-17 | Guest apps auto-run from Startup Items instead of LaunchAPPL | Works with an unmodified System Folder plus one folder; no serial link needed |
| 2026-12-17 | Probe cases are compiled in (generated C per suite), not read from a plan at run time | Simpler and deterministic; one app per suite, all launched from Startup Items in one boot |
| 2026-12-17 | PPC FP: guarded host FPU with lazy FPSCR (FI/FR/FPRF deferred to readers), upstream softfloat as slow path and reference | Only non-sticky fields change in the normal FPSCR state; keeps results bit-identical while removing softfloat and 3 of 4 helper calls |
| 2026-12-17 | Emulate FPSCR[FR] (upstream never sets it) | Real G3/G4 set it; costs nothing on the fast path; verified against the architectural definition |
| 2026-12-17 | No host-maths replacement of MathLib/vecLib in the default build | Results must stay Apple's; MathLib already runs at host speed through the fast path |
| 2026-12-17 | Base `macrt` on QEMU 10.2.4 (current stable) | The FPU work is done against it; the distro's 8.2.2 stays for the oracle only |
| 2026-12-17 | Host-FP TCG opcodes (fadd/fsub/fmul/fdiv/fma_f64, fround32_f64; x86-64 AVX/FMA3 backend) with inline guarded fast paths in target/ppc | Removes the helper call from the common FP case; other hosts fall back to helpers |
| 2026-12-17 | AltiVec float and vperm on host SSE/FMA/SSSE3 inside the helpers, lane-checked | AltiVec FP sets no status bits, so only per-lane result equality matters; bit-exact in Java and non-Java mode |
| 2026-12-17 | Rule 7: speed changes need differential parity and a measured gain; TCG remains fallback | Agreed with the project owner after reviewing an outside proposal; the BAT-flush experiment was reverted under it |
| 2026-12-17 | Future AOT/tier-1 compiler runs as a separate program writing per-user caches | Crash isolation, ahead-of-time warming, and translated Apple code stays local (clean-room) |
| 2026-12-17 | Multicore: guest SMP via Apple's own nanokernel (vCPUs on host threads), not a host re-implementation of MPLibrary; blue-task code stays single-CPU | MP tasks run guest code and the system uses kernel-level MP calls; only guest CPUs can run them faithfully. See docs/design/multicore.md |
| 2026-12-17 | Host CPU time counts as a measured gain under rule 7 | Work done while Mac OS 9 idles doesn't change wall-clock time but costs power and heat |
| 2026-12-17 | Long-term capabilities (platform-roadmap.md) shape current milestones only through flagged decisions: multi-head display driver, L2 networking, netatalk-compatible metadata, versioned Bridge, unmodified ROM on disk | Cheapest point to keep those doors open |
| 2026-12-17 | Native terminal app (Prompter, working name) over a Bridge `pty` service, with libvterm for emulation; Flathub terminals still usable via M9 | Mac-native, scriptable and available before Linux-app windowing; reuse a proven VT emulator |
| 2026-12-17 | Oracle snapshots: QMP `migrate` to a file plus USB hot-plug, and a Mac-side Launcher app, instead of `savevm` into a qcow2 overlay | The boot image stays a read-only raw CD-ROM; the Results volume can't be in the saved state because the host rewrites it per run |
| 2026-12-17 | Skip QEMU's SMC slow path for writes outside a page's code byte range (single-threaded TCG only) | CFM interleaves data and code in one page; parity on all 467 probe cases, ~8× on the affected calls. A per-byte bitmap was tried on top: no further gain (the remaining cost is the soft-TLB trap), so not kept |
| 2026-12-17 | Oracle runs disable QEMU's VGA NDRV (`vga-ndrv?=false`) | Same 1024×768 Open Firmware mode as the reference QEMU, which doesn't ship that NDRV; EncoreOS's own display driver replaces it in M5 |
| 2026-12-17 | Keep a bare OHCI controller and batch its idle frames, rather than removing USB | Mac OS 9 doesn't boot without a USB controller; batching cuts its idle cost with no device attached |
| 2026-12-17 | The installer is a Mac OS 9 style app in the live session; Apple's own installer and Setup Assistant do the Mac OS part | Owner's request: setup should feel like installing Mac OS; reuses Apple's real tools |
| 2026-12-17 | Boot from virtio storage by placing the Mac OS ROM file in memory and chain-booting it | OpenBIOS can't read Mac disks over virtio-blk; this is also the first step to replacing OpenBIOS with our own loader |
| 2026-12-17 | 9P and block drivers are built with Apple's Universal Interfaces, locally in the Retro68 container from the owner's MPW 3.5 GM image; the input driver stays on Multiversal + compat.h in CI | Owner's choice: File Manager layouts must be exact; local builds avoid hosting Apple's image anywhere. The `universal` CI job stays optional (runs only if an `INTERFACESFILE` secret is ever added) |
| 2026-12-17 | Build classicvirtio with our own clean-room declarations, not Apple's Universal Interfaces | Keeps Apple headers out of CI and the repo; Retro68's import stubs already cover the libraries |
| 2026-12-17 | macrt keeps the 32-bit target for multicore; no `qemu-system-ppc64`, no 64-bit guest | The MTTCG flag only reflects the binary; the 32-bit `tlbie` path is unsafe for SMP in both binaries, so the fix is needed either way |
| 2026-12-17 | Startup looks and sounds like a Mac: hidden loader, Happy Mac splash from the user's disc, original chime by default, Mac key combos for advanced options | Owner's request; Apple artwork stays out of the repo and the chime is Apple's trademark |
| 2026-12-17 | New file systems and network services plug into Apple's own extension points (File System Manager, NSL, File Sharing) | They then appear in the Mac's own tools; real PC disks are kept away from Drive Setup's Initialize |
| 2026-12-17 | macrt is a pinned upstream QEMU plus a patch series in this repo, not a vendored tree or a separate fork repo | Reviewable changes, easy rebases to new QEMU releases, no 500 MB tree in the repository |
| 2026-12-17 | Per-page icbi mode: pages whose writes keep missing their code drop write protection; `icbi` invalidates | PowerPC software must `icbi` changed code and Mac OS 9 does; ~10× on stores near code, parity on all probes; `ENCOREOS_ICBI_MODE=0` disables |
| 2026-12-17 | `paravirt` starts as a trimmed mac99 and loses Apple chips one at a time | Mac OS 9 boots from the first commit, so every step is checked by the probes |
| 2026-12-17 | Oracle machine selectable with `ENCOREOS_MACHINE` (default `mac99,via=pmu`) | Same probes run on upstream mac99 and on macrt's `paravirt` |
| 2026-12-17 | Commit oracle probe results as baselines | They are behaviour, not code; native overlays (M8) can be checked against them in CI without Apple software |
| 2026-12-18 | Display: rebuild and fix QEMU's qemu_vga.ndrv rather than revive classicvirtio's removed virtio-gpu driver | It already drives QEMU's VGA (and its DISPI mode setting) in Mac OS 9; three small fixes give the host's modes. classicvirtio's author removed his GPU driver in favour of other work |
| 2026-12-18 | `paravirt` has no default CD drive (`no_cdrom`) | Apple CD/DVD Driver polls an empty ATAPI drive at about 11 % of a host core at idle; an explicit `-cdrom` still adds one |
| 2026-12-18 | Linux app icons: keep publishers' logos unchanged; convert them to classic icon families automatically, redraw only where licence and brand rules allow | Brand guidelines (Google, Discord, ...) forbid altered logos; automatic conversion still gives every app a proper classic icon family |
| 2026-12-18 | Drive Apple's installer with OCR (Tesseract) anchored on body text, not fixed coordinates alone | Screens differ in timing; OCR confirms each screen before acting and reports what it saw when something differs. Bold button labels OCR badly, so buttons are clicked at measured offsets from nearby text |
| 2026-12-18 | virtio-net driver: reuse SheepShaver's DLPI code unmodified, compiled as native PowerPC, with our own virtio device layer | It is a complete, proven OT Ethernet DLPI implementation (framing, SAP/SNAP, multicast); only the emulator thunks needed replacing, and GPL-2.0-or-later suits a guest driver |
| 2026-12-18 | Bundle ZeroTier's client (MPL-2.0 since 1.16), not its controller | The controller is under a commercial licence; joining networks needs only the client |
| 2026-12-18 | Proprietary drivers as signed per-kernel system extensions, installed on request | The base image is immutable; a Mint-style driver panel keeps licences visible and the default image free |
| 2026-12-18 | The EncoreOS firmware adds the root `copyright` property Mac OS 9 checks for, with OpenBIOS's text (stored rot13 as in OpenBIOS) | An interoperability key, not Apple code or a resource: without it the Trampoline stops ("Official Apple copyright message missing"); OpenBIOS (GPL) does exactly this |
| 2026-12-18 | The firmware takes the virtio NDRVs out of the existing driver loader image instead of a new channel | Reuse: nothing changes in the driver build or the machine; the loader becomes a container. A fw_cfg file per driver can replace it later |
| 2026-12-18 | Firmware log mirrored to the MacIO ESCC (first serial port) | Mac OS reuses the RAM log within a second; serial survives and costs nothing |
| 2026-12-18 | Firmware gives client virtual claims addresses below 2 GiB | The first version gave 0xfffc0000, over the firmware's own ROM; OpenBIOS gave 0x7fd50000 |
| 2026-12-18 | `paravirt` defaults to the EncoreOS firmware for ROM-file boots, OpenBIOS otherwise | It passes the probes (479/479), boots the installed disk and the install CD, and fixes Restart; OpenBIOS stays for 9P boot and as a fallback until those move over |
| 2026-12-18 | PC boot loader prototype uses GRUB 2 | systemd-boot and rEFInd (the earlier candidates) are UEFI-only, and the owner needs BIOS/MBR too; GRUB writes both paths into one image from distribution packages. Limine is the other candidate, to compare once its download may be run |
| 2026-12-18 | GRUB 2 stays the release boot loader after trying Limine 11.4.1 | Both booted all four ways and were equally silent; Limine was ~2 s faster on BIOS and smaller, but GRUB sees Option and Shift on BIOS PCs itself, draws the Platinum Startup Disk chooser, and chainloads other systems (Windows) on BIOS PCs. Revisit if the Linux-side chooser takes over all of that |
| 2026-12-19 | Media Creator reads Mac OS 9 CDs straight from CD drives on all four systems; a disc that arrives as its HFS partition only is started through EncoreOS's virtio disk driver | Owner wants to make media from the CD itself; Mac OS 9's CD driver exposes only the HFS partition, whose missing partition map and CD drivers Mac OS needs only for ATAPI CD startup (tested) |
| 2026-12-18 | Media Creator: one portable C core; SDL2 with our own Platinum drawing on Windows, Mac OS X and Linux; the real Toolbox on Mac OS 9 | Owner wants a Mac OS 9 window on all four systems; native widgets would look like each host, SDL2's Mac OS 9 port is a CodeWarrior rough draft, and Carbon draws Aqua on Mac OS X |
| 2026-12-18 | Install media carries the user's disc image unchanged plus a CI-built EncoreOS base; Mac OS is installed on the PC's first start | Keeps the creator small enough for Mac OS 9 and keeps all Apple data on the user's own media |
| 2026-12-18 | Install media = CI-built hybrid base image with an appended raw partition holding the user's disc image; USB output writes it to the stick, ISO output saves it to a file | Owner wants both bootable USB and ISO; one image serves CD/DVD and USB, BIOS and UEFI (checked), and the creator only copies bytes, which is easy to do and to verify on all four systems. Supersedes the FatFs stick layout |
| 2026-12-18 | Rule 9: Linux apps behave exactly like Mac OS 9 apps; drag and drop and menu-bar menus are required, not later/stretch | Owner requirement: seamless, fluid, files and interoperation as if native |
| 2026-12-18 | Linux programs carry a small penguin badge (bottom right) on their classic icons, switchable | Owner request: they appear in the Finder and Application menu like Mac programs but can be told apart; bottom left is taken by the alias arrow; an original penguin, not Tux, avoids copying a mascot |
| 2026-12-18 | Linux and native x86-64 programs run as ordinary host processes with all cores, RAM, instruction set and GPU; only Mac OS 9 programs are translated | Owner requirement; the Mac look (rules 8, 9) must cost them no speed. Target: within 5% of plain Linux |
| 2026-12-19 | The PC's disks reach Mac OS as AppleShare volumes (netatalk on loopback, mounted by a background Mac program), not through a File System Manager plug-in | Works with Mac OS 9 as it is, uses maintained software (reuse first), and puts the PC's file systems (NTFS, exFAT, ext4) behind Linux's own drivers; a native plug-in remains possible later for speed |
| 2026-12-19 | Linux windows come from a separate window server, encore-ws (wlroots 0.20, headless, one output per window, frames in shared memory, line protocol), not a compositor compiled into `macrt` | Keeps the QEMU patch set small and rebases cheap; a crashing Linux app or compositor cannot take Mac OS down; wlroots does the protocol work (xdg-shell, decorations, fractional scale, popups) and is MIT-licensed; per-window outputs give every window its own scale, damage and frame pacing with no overlap handling |
| 2026-12-18 | Rule 10: everything is configured inside EncoreOS; Mac OS machine settings (memory, processor, translation, MP, display, network, PC disks) live in the EncoreOS control panel, laid out like Mac OS 9's Sound panel, with Restart Now | Owner requirement; Apple's own panels keep the settings they already have, made real, so nothing is duplicated |
| 2026-12-18 | Bridge schema in TOML, not YAML | serde_yaml is deprecated upstream; the toml crate is maintained and the schema needs no YAML features |
| 2026-12-18 | Bridge transport: a modern-only virtio console instead of virtio-vsock | vsock needs the host's vhost-vsock module (absent in many setups, including this workspace); a console works in every QEMU and the Bridge needs only one stream, since messages carry ids. Modern-only, because classicvirtio's debug log writes to transitional consoles |
| 2026-12-18 | Linux app icons are converted automatically and the originals are never shown; one switch turns it off (owner) | Owner request: everything should look like Mac OS 9; the switch is for users who prefer the apps' own icons |
| 2026-12-18 | Base system: Buildroot 2026.11 external tree with the Bootlin bleeding-edge glibc toolchain, systemd and Buildroot's own QEMU package pointed at the macrt source | Buildroot already packages everything the base needs except Flatpak, builds a small read-only root in one command, and its QEMU package only needs its source swapped; the stable Bootlin toolchain's 5.10 kernel headers are too old for systemd |
| 2026-12-18 | Bundled browser: Classilla (MPL) now, then a Mac OS 9 front end with Navigator's layout on WPE WebKit (Linux side) | Engines inside Mac OS run through translation and none keeps up with today's web; WPE WebKit is packaged by Buildroot and made for embedding; MacSurf's source is no longer public, Netscape 4 is proprietary and its marks are not ours |
| 2026-12-18 | 3D for Mac OS programs through an emulated ATI Radeon (R100 from ClassicMac/RetroBoot's QEMU patches) instead of API pass-through shims | Mac OS 9's own ATI drivers, already on the user's install, then give OpenGL, RAVE and QuickDraw 3D at once with no EncoreOS code in the guest; proven on Quake III, Unreal Tournament, Bugdom and others in ClassicMac; GPL-2 like macrt (reuse audit A1) |
| 2026-12-18 | Modern TLS done on the Linux side (gateway for old programs, EncoreTLS over the Bridge for new ones), KernelExEx's fixed policy; Protoweb on by default for plain HTTP/FTP only, falling back to the live web | Native-speed crypto and an up-to-date trust store instead of TLS through PowerPC translation; one policy for everything; Protoweb never breaks normal browsing and never sees HTTPS |
| 2026-12-18 | Blank Mac OS disk at first start: own `mkhfs` (C, from the published HFS format) instead of packaging hfsutils | Only a blank volume is needed; hfsutils' 1998 autoconf build does not cross-compile cleanly and fails under modern C; our output is checked byte for byte against hfsutils' hformat in CI |
| 2026-12-18 | Install from the disc at first start: the user's disc starts in macrt with C held next to a blank Macintosh HD, as on a real Mac | Exactly the Mac experience; Apple's own installer makes the bootable System (the CD's System refuses to run from anything else). Automating it through the Install EncoreOS app comes next |
| 2026-12-18 | 3D for Mac OS is opt-in (`display-gpu`, off by default) with 32 MB of Radeon video memory | The Radeon path is verified only under llvmpipe here; the paravirtual display stays the tested default until real hardware confirms it. 32 MB matches ClassicMac and is required: the ATI driver places its back buffer near the top of a 32 MB card |
| 2026-12-18 | Radeon video memory up to 128 MB (default 64), not the 1–2 GB asked about | 128 MB is the R100's own addressing limit (27-bit offsets) and Mac OS 9's 32-bit address space holds RAM and every PCI BAR (the aperture is twice the VRAM); OS 9 games targeted 16–64 MB cards |
| 2026-12-18 | Screen size on the Radeon through the card's EDID plus a small startup extension (ClassicMac Display, MIT) rather than patching ATI's driver | ATI's driver already offers the EDID mode; the Display Manager switch is what Monitors does; no Apple code is touched |
| 2026-12-18 | EncoreOS's Mac programs are written onto the blank Macintosh HD by mkhfs before Apple's installer runs | Apple's installer installs into an existing System Folder and keeps third-party files (tested); no HFS writer is needed on an existing volume and nothing touches Apple's files |
| 2026-12-20 | Install EncoreOS in the live Mac OS only plans; the disk work runs after Mac OS has stopped, in EncoreOS Setup's window (`--apply`), and the Mac OS disk tried is copied then | A running Mac OS disk cannot be copied consistently, and PC Disks holds the PC's partitions while Mac OS runs; doing the work in the gap between two Mac OS starts needs no PC restart and reuses Setup's checked partitioner unchanged. One partitioner, one set of safety rules |
| 2026-12-21 | The Apple menu's EncoreOS alias is made in Mac OS at the first start (EncoreOS Disks, Alias Manager), not written into the disk image | An alias record holds the volume's creation date and the folder's directory ID, which only exist once the disk is made; the Alias Manager writes a record Mac OS itself made, with no undocumented format in our code. A marker keeps the person's choice if they delete it |
| 2026-12-20 | The live stick's Macintosh HD is made with room to grow (mkhfs -G, 128 GB) and grown in place after the copy (mkhfs -g), not made fresh at the PC's size | Mac OS cannot be installed again without the disc and a second run of Apple's installer; growing an HFS Plus volume only touches the wrapper's counts and bad-block record and the HFS Plus header and bitmap, never anything Mac OS wrote. The room costs 4 MB of allocation bitmap and 2 MB wrapper blocks on the stick |
| 2026-12-20 | Native apps: the program runs in its own PC process and an app host (a PowerPC program in every app file) makes its Toolbox calls in Mac OS 9; the channel is a hypercall module in macrt (`encore.app`), not the Bridge | Rule 8 needs Mac OS 9's own windows; a separate process keeps a crashing app from taking Mac OS down and gives it all cores and memory (`native-performance.md`); the hypercall costs 32 ns against a device round trip for the Bridge. The app host is ordinary documented Mac programming, where a CFM plug-in would need undocumented interfaces (kept for later) |
| 2026-12-20 | The SDK's Toolbox is generated from Multiversal Interfaces (MIT), keeping the classic names, with Mac objects opaque and Carbon-style accessors | Multiversal describes the whole pre-Carbon Toolbox with types, 68K struct layouts and traps, the same source as Retro68's headers; Apple's headers may not be used. Opaque objects are what Carbon already asked of code, so programs port to and from Carbon |
| 2026-12-20 | Native apps build with Clang and CMake on Linux, resources with Retro68's Rez, files packed as MacBinary | Clang compiles classic "\p" Pascal strings; the toolchain file and `add_application` mirror Retro68's so Mac developers find nothing new; Rez and MacBinary are what Mac tools already read |
| 2026-12-20 | Controllers reach Mac OS 9 as a virtual USB HID game pad in macrt (one per controller, named after it), fed by SDL2's game controller layer; no InputSprocket driver of our own | InputSprocket 1.7's own HID support and the HID Library drive a class-compliant USB pad (checked on 9.2.2: 16 buttons and six axes seen under the controller's name), so both the InputSprocket and HID Library paths work with no Mac-side driver, and Apple's driver kit header cannot be used anyway (clean-room rule). SDL2 because macrt already links it (SDL3 when macrt moves); SDL's mappings make Xbox, PlayStation, Switch, 8BitDo and generic pads one layout |
| 2026-12-20 | The pad's right stick is Rx/Ry and the triggers Z/Rz; the d-pad is sent as a hat and as buttons 12-15 | InputSprocket reports Y-type axes inverted (a trigger on Ry read as fully pressed at rest) and does not offer the hat switch as a d-pad (both found on 9.2.2) |
| 2026-12-20 | Controller settings live in encored (gamepads.conf, strict grammar) and macrt follows the file; Game Controllers in Mac OS 9 sets everything, Mac and Linux side | Rule 10, and the owner's request that one Mac OS 9 program manage controllers for Mac OS and Linux apps without confusion; files keep macrt free of a Bridge client and nothing outside the grammar reaches it |
| 2026-12-20 | Keyboard keys from a controller are injected by macrt into Mac OS (so they reach Linux apps too, through Mac OS), per program, by the front program that EncoreOS Disks reports | One mapping works for Mac programs and Linux apps alike (Linux windows get their keys through Mac OS); EncoreOS Disks is already the always-running helper |
| 2026-12-20 | "Use with: Mac OS only" hides a pad from Linux apps by binding /dev/null over its evdev and hidraw nodes in linux-run; "Linux apps only" leaves it unplugged on the Mac's USB | bubblewrap already builds the apps' /dev; per-device hiding needs no daemon and no udev rules. Takes effect for Linux apps started afterwards (said in the window) |
| 2026-12-20 | Firmament is an original game in the spirit of WorldBox, not a clone: own code, rules, names and code-drawn art; WorldBox's multiplayer mods are not used | WorldBox is closed source and its mods are built on its own code, so neither can be shipped under EncoreOS's licences; the owner agreed |
| 2026-12-20 | Firmament's god powers evolve through faith (Grace for kindness, Dread for wrath) and mastery, but no base power is ever locked or charged for; an Almighty sandbox makes evolution free | The owner asked for evolving powers without taking away a god's control; evolution that only adds keeps both |
| 2026-12-20 | Firmament's peoples lean towards families of powers (fw_affinity), scaling the faith they give, rather than towards named gods | Gods are players, not fixed characters; leanings make play styles matter (a rain god among the Folk, a fire god among the Grimlings) and keep rival gods balanced |
| 2026-12-20 | Firmament's competitive mode (Ascension) is won by holding 60% of the world's towns for 2,000 ticks, with the great powers resting between uses there only | A winner should come from winning hearts, which kindness and answered prayers do best, not from wiping out the map; resting powers stop a race of Sunfalls; the sandbox keeps total freedom |
| 2026-12-20 | Firmament draws its map with the CPU into shared-memory buffers of a native surface (present.c), not through EncoreDrawPixels | Sending each frame through Mac OS and QuickDraw costs the emulated Mac most of its time; the surface shows the map at the screen's real resolution and full frame rate, and still falls back to EncoreDrawPixels |
| 2026-12-20 | The live system can be kept on the EncoreOS stick itself (a data partition in its empty space), and installing copies the Mac OS that was tried | The owner wants a full EncoreOS to try before installing; Mac OS can only come from Apple's installer on the person's disc, so it is installed once onto the stick and copied to the PC, which also removes the second install that made the older live-installer plan wasteful |
| 2026-12-20 | Firmament 0.4's high-definition art is drawn for EncoreOS in the style and palette of the owner's concept pictures, loaded as art packs over the code-drawn renderer | The owner wants the pictures' fidelity; code-drawn patterns cannot reach it, most good packs cannot be redistributed in an open-source repository, and the pictures are paintings, not tile sheets; art packs keep the code-drawn art as a fallback |
| 2026-12-20 | Firmament's rules are deterministic (integers, hashed randomness, fixed update order) and every change is a command for a tick | Multiplayer will be lockstep: a world is too large to send each tick but cheap to run on every machine; built in from the first version so it never needs retrofitting |
| 2026-12-20 | Native x86-64 apps get a developer guide kept up to date from the start of M11 (docs/native-sdk.md) and an SDK built as a framework on an existing toolchain (Retro68-style CMake toolchain files, a modern compiler) | Owner request: people must have a basis to develop for it; reuse first. Reviewed at least twice before it is called done |
| 2026-12-20 | Mac OS's clock follows the PC's clock (EncoreOS Disks sets it when they differ by more than 5 s) | One clock for the PC (rule 10). A time set in Mac OS's Date & Time panel is put back within 20 s until that panel sets the PC's clock ("Date & Time made real"), which is the intended fix rather than letting the two drift |
| 2026-12-20 | The source-and-destination colour compare on the emulated Radeon is treated as QuickDraw hilite (background and highlight colours swap) and is honoured even with GMC_CLR_CMP_CNTL_DIS set | That is the only way Mac OS's ATI accelerator uses it (traced on 9.2.2), and the literal reading drew every selection as a solid box over its text |
| 2026-12-20 | Linux → Mac clipboard: encore-ws reads a Linux app's text the moment it is copied; Mac → Linux: Linux Windows hands the Mac clipboard over when it comes to the front | Mac OS's clipboard holds data, not a promise, and the Linux app may have quit before the paste; the Scrap Manager only lets the frontmost program read another program's clipboard (memFullErr in the background, found in testing) |
| 2026-12-20 | With the INTERFACESFILE secret, buildroot.yml builds the guest drivers itself (and keeps them as an artifact); without it the guest-drivers release is used as before | The owner asked how to have CI build them; one secret is the only step left to the owner (docs/ci.md) |
| 2026-12-20 | EncoreOS Setup: one installer before Mac OS (Platinum, SDL on KMS) with Apple's installer as its step 2, instead of a Mac app in a live Mac OS | The Mac-app plan installed Mac OS twice (once in memory to run the installer, once on the disk); the owner asked for one natural installer. Partitioner rules (never change existing partitions, never erase a disk that may hold a system, free-space installs only on GPT/UEFI, EncoreOS's own ESP, plan-confirm-apply with fingerprints) reviewed twice by independent reviewers, all findings fixed |
| 2026-12-20 | The installed data partition is mounted by PARTUUID recorded on its boot partition, not by label | Two installs, or a live stick on a PC with EncoreOS, must never mount the wrong Mac OS disk (safety review) |
| 2026-12-20 | Windows is started from the Startup Disk chooser through the firmware (BootNext), not chainloaded | Chainloading changes the TPM measurements and BitLocker asks for the recovery key |
| 2026-12-20 | Software Library reads Infinite Mac's catalogue and downloads through its proxy, one file at a time on request, credited in the window | The Garden's maintainer provided that catalogue to Infinite Mac; the Garden blocks direct automated downloads (403s reported); EncoreOS bundles none of the software, like a browser. To be confirmed with Infinite Mac's author before release |
| 2026-12-20 | Network shares: SMB mounted by the PC's kernel and served to Mac OS over AFP, shares listed with libsmb2 | Mac OS 9 speaks AFP only; netatalk already serves the PC's disks; libsmb2 is small (LGPL) where Samba's client is large |
| 2026-12-20 | The PC's hardware clock keeps local time (/etc/adjtime LOCAL), not UTC | Windows keeps it in local time, and so did every Mac; with UTC a dual-boot PC shows the wrong time in Windows after each EncoreOS start until it syncs |
| 2026-12-20 | Apple's Date & Time sets the PC's time zone (through the Location Manager), rather than a new EncoreOS setting | Rule 8: the Mac OS 9 way of choosing a city is already there; zone1970.tab's coordinates connect the two |
| 2026-12-21 | Captive portals found by NetworkManager's connectivity check against GNOME's nmcheck.gnome.org, every 5 minutes; Sign In opens that same address | It is the check NetworkManager's own documentation uses and distributions ship; one small plain-HTTP request carrying nothing about the PC. Opening the check address works for every portal (they redirect plain HTTP) and avoids depending on a third site such as neverssl.com. Can be turned off with enabled=false |
| 2026-12-21 | Wi-Fi preferred order kept as NetworkManager connection priorities, the whole order rewritten as N-1 .. 0 on each move | NetworkManager already picks the highest-priority saved network in range, so no daemon of ours has to; writing the full order keeps it exact whatever order NetworkManager lists profiles in |
| 2026-12-21 | No `.tome` / System Morsels reader: Mac OS is always installed by Apple's own installer from the person's disc | Only Apple's Installer knows how those archives become a working System Folder for a given machine; driving it gives exactly Apple's result for any disc it accepts and keeps Apple format knowledge out of the repository (clean room). The scripted install already exists and is what first start uses |
| 2026-12-22 | Users that own files on the EncoreOS partition have fixed numbers in users.table | The partition outlives the image; numbers picked at build time shift whenever a package adds a user. 1000 for the Linux user, because Debian's packages never take it |
| 2026-12-22 | `sudo` for Linux programs is a request to encored, answered by the person in Mac OS, not rights inside the sandbox | bubblewrap forbids gaining rights, and a setuid program that worked there would be root of the whole PC. encored runs the command with its own /dev and process list, /proc/sys and /sys read-only and only the capabilities dpkg uses, so root of the Linux system cannot reach the PC's disks. Return in the question means no, because it may be the Return that ended the command |
| 2026-12-22 | Every image is started under QEMU in CI and asked how it is (`os/buildroot/smoke-image.py`); a check that a file is there is not enough | The first such start found a dozen faults that lists of files, unit tests and stand-ins had passed for days, among them no loadable driver at all |
| 2026-12-19 | Linux apps are installed into a Debian 13 system (linuxcontainers.org image, set up on first use) with Flatpak and Flathub, run with bubblewrap, not into the base image | Buildroot has no Flatpak and the base image stays read-only and small; Debian gives the Terminal a real distribution (bash, apt) and Flatpak gives Flathub's catalogue with its sandbox; bubblewrap is already in the image and needs no daemon; nothing is downloaded until the person installs a first app |
| 2026-12-19 | Mac disks over 2 GB are HFS Plus in an HFS wrapper whose startup code is copied from the user's own disc at first start | Mac OS 9 starts up from HFS Plus only through the wrapper's System file (TN1150; tested). That code is Apple's: like the Mac OS ROM file it comes from the user's disc (the System file's own wrapper code), never from the repository. Everything else in the wrapper is EncoreOS's own |
| 2026-12-19 | Full web's renderer is Chromium's headless shell from Chrome for Testing, started on demand through a systemd socket | Buildroot has no Chromium and building it takes hours per image; the headless shell is the Chromium project's own build (BSD-licensed, hash-pinned) and drives WRP unchanged (tested); on-demand start keeps its memory for Mac OS until a browser needs it |
| 2026-12-19 | NVIDIA firmware (Turing and later, GSP) copied into the image from Buildroot's linux-firmware source by post-build; Mac OS goes on a laptop's own panel and SDL is told that card | Buildroot has no option for it, and nouveau needs it for GTX 16/RTX 20-50 (RTX 50 at all); two-GPU laptops (owner testing on an Acer Nitro 5) have connectors on both cards |
| 2026-12-19 | First start always boots the install disc through the virtio disk driver at its Mac OS volume (`macdisc --volume`), never as an ATAPI CD with C held | The owner's first real-PC test stopped at the flashing "?" disk on the ATAPI route; the virtio route is the one tested to the installer's desktop, and one route for both kinds of disc |
| 2026-12-19 | Encore Bridge clients keep one connection with rising request ids (seeded from TickCount), and EncoreBridgeLib skips replies with other ids | A call that timed out while encored restarted gets its answer later; taking it for the next call's put every later call one behind |
| 2026-12-19 | Wi-Fi through NetworkManager + wpa_supplicant driven by nmcli in terse mode; new networks written as root-only keyfiles | NetworkManager is already in the image and handles DHCP, roaming and autoconnect; wpa_supplicant has the most mature WPA3/SAE and 6 GHz support across Intel and MediaTek cards; nmcli's terse output is a documented, stable interface and needs no D-Bus crate; a keyfile keeps passwords off command lines (readable by any process in /proc) and is where NetworkManager stores them anyway |
| 2026-12-19 | A reserved-instruction hypercall in macrt for Mac-to-native calls, next to the Bridge, with native modules as shared libraries | 32 ns per call and in-place access to Mac buffers make native acceleration of hot Toolbox paths possible; the Bridge stays for isolated, blocking or untrusted services. Kernel/ROM modification was considered and not needed for this (owner discussion 2026-12-18) |

## Milestones and checklist

### M0 Scaffolding
- [x] Repo layout, licence (GPL-2.0-or-later), README (2026-12-17)
- [x] Python tooling package, CLI entry point, test suite (2026-12-17)
- [x] GitHub Actions workflow for tools (lint + tests) (2026-12-17)
- [x] Confirm the tools workflow passes on GitHub (2026-12-17, run 50113578289, Python 3.10 + 3.13)
- [x] Retro68 toolchain: official container `ghcr.io/autc04/retro68` (classic PPC + Carbon); `guest` CI workflow builds `probe/hello` (2026-12-17)
- [x] **Gate (revised, see decision log):** CI builds the Retro68 app; it runs under QEMU `mac99` on Mac OS 9.2.2 locally via `encoreos oracle run` and reports `system=922` (2026-12-17)

### M1 Disc pipeline and static audit
- [x] APM reader with stride and unit probing (2026-12-17)
- [x] HFS reader, HFS+/HFSX reader, HFS wrapper detection (2026-12-17)
- [x] Extents overflow on both formats (2026-12-17)
- [x] Resource fork, 'vers', 'cfrg', PEF (incl. pidata) parsers (2026-12-17)
- [x] AppleDouble sidecars; `extract` with manifest and hashes (2026-12-17)
- [x] `inspect`: System Folder, key file versions, installer items (2026-12-17)
- [x] `audit`: imports, providers, private calls, Multiversal + C headers, 68k trap census (2026-12-17)
- [x] `verify`: damaged-disc detection (2026-12-17)
- [x] Tested on a real disc: 9.2.2 PowerBook G4 CD reads correctly, verify reports it damaged (2026-12-17)
- [x] Good disc image: 9.2.2 eMac Install CD verifies clean; `extract` (974 items) and `audit --rom` run in seconds (2026-12-17)
- [x] tbxi naming confirmed and the assumption corrected: ROM libraries are 'nlib' resources named in tbxi's `Romfile`; parcels are named by file (2026-12-17)
- [x] "Not PEF" in Big System Morsels is not damage: it is a resource-only installer pool whose 'cfrg' describes the System file; verify/audit now skip 'cfrg' in files with no data fork (2026-12-17)
- [x] `.tome` installer archive support, or document using the oracle VM installer instead: documented (2026-12-21, `docs/design/installer.md`, "Why Mac OS comes from Apple's installer"); every install runs Apple's Mac OS Install from the person's disc, so no tome reader is planned (decision logged)
- [x] Read every 'cfrg' resource, not only ID 0; index 'nlib' and 'fovr' library resources (2026-12-17)
- [x] **Gate:** manifest + Finder import list ranked by library from a good disc (2026-12-17). Ranking by observed call frequency comes from the M4 dynamic trace.

### M2 Oracle VM and probe framework
- [x] Oracle boots Mac OS 9.2.2 from the user's disc under QEMU `mac99` (`encoreos oracle mkboot`, driver partitions borrowed from a second user disc when needed) (2026-12-17)
- [x] Results channel: USB-attached HFS "Results" volume, read by the host after the run (2026-12-17)
- [x] `encoreos oracle run`: inject apps into Startup Items, boot, poll for result files, screenshot, shut down (2026-12-17)
- [x] Full install of 9.2.2 to a hard-disk image: Apple's Mac OS Install from the CD onto a virtio-blk HFS volume (license accepted with the owner's OK), 2026-12-17. Steps in `guest/classicvirtio/README.md`
- [x] Script the install (`encoreos oracle install`): replay the installer's clicks with screenshot checks (2026-12-18: Tesseract OCR finds each screen and anchors buttons to nearby text; `--agree-license` required; retries the CD read failure seen once; the result boots on `paravirt` to the Setup Assistant)
- [ ] Install from other discs/languages: collect the phrases per disc (only 9.2.2 eMac English tested)
- [ ] Find why the installer once failed reading "Big System Morsels" from the IDE CD (transient; second attempt worked)
- [x] Skip Apple's first-run assistants so an installed disk boots straight to the Finder (2026-12-18: `oracle install` deletes the Setup Assistant and AirPort Setup Assistant aliases from Startup Items with hfsutils; `--keep-setup-assistant` keeps them)
- [ ] 9.0.4 disc image and oracle run
- [ ] Driver partitions without a second disc (e.g. from Drive Setup's resources on the same disc)
- [x] Evaluate machfs to replace hfsutils for oracle image writes: good for the small Results volume (16 MB written in 0.01 s, forks and type/creator round-trip), not for the boot image (whole-volume rewrite, no partition map, 20 s just to read the 650 MB CD); hfsutils stays for in-place boot-image edits (2026-12-17)
- [x] Optional: Results volumes through machfs, so snapshot runs need no hfsutils (2026-12-21: `oracle/results.py` `ResultsVolume` writes the whole volume at once with machfs 1.3 when installed, else hformat/hcopy as before; `oracle run` and `oracle profile` use it. Same contents either way (test_oracle_results). The files probe, which writes to Results heavily, matches its 29 cases on a machfs-made volume)
- [x] Booted snapshot to skip the 40 s boot per run: `oracle snapshot` + `oracle run --snapshot`, EncoreOS Launcher app; 467 probe cases in 6–7 s (2026-12-17)
- [ ] Contribute `launchNoFileFlags` to Multiversal (missing from its Processes interface)
- [x] Probe runtime (`probe/runtime/probe_rt.c`): JSON lines to `Results:probe-<suite>.jsonl`, a start marker per case for crash location, a `.done` file at the end (2026-12-17)
- [x] YAML suite → C generator with table-driven `each:` cases (`encoreos probe gen`); diff tool with crash detection (`encoreos probe diff`) (2026-12-17)
- [x] First suites: fixmath (124 cases), memory (38), qdgeom (55), regions (28, full region data), textutil (47) (2026-12-17)
- [x] Baselines committed: `probe/baselines/9.2.2-emac/` (2026-12-17)
- [x] Probe runtime flushes the Results volume at each case start, so a hang still shows which case it was in (runs ~1.5 s per 100 cases slower) (2026-12-17)
- [x] Resource Manager suite (2026-12-21: `probe/suites/resources.yaml`, 26 cases on a scratch file on the oracle's Results volume, since the oracle starts from the read-only CD: create, add/get, missing, info, named and indexed lookup, Unique1ID, attributes, renumbering, removal, writing and reopening, ChangedResource/WriteResource, read-only files, sizes, adding twice; baseline identical across two runs. Found: a new resource starts with resChanged set; AddResource on a read-only file gives wrPermErr -61, and UpdateResFile afterwards noErr)
- [x] File Manager suite (2026-12-21: `probe/suites/files.yaml`, 29 cases in a scratch folder on the Results volume: create and duplicate, FSMakeFSSpec for missing names, write/read, reading past the end, SetFPos from start/end/mark, SetEOF, open-mode conflicts, writing read-only, locking, renaming, Finder info, folders, catalog lengths, bad names; baseline identical across two runs. Found: reading exactly to the end returns eofErr with the bytes; SetFPos before the start gives posErr and keeps the mark; SetEOF past the mark keeps the mark; a folder with a file in it gives fBsyErr)
- [x] Menu Manager suite (2026-12-21: `probe/suites/menus.yaml`, 41 cases: NewMenu, AppendMenu with ';' and the metacharacters / < ! ( ^, SetMenuItemText, InsertMenuItem, DeleteMenuItem, marks, enable flags, styles, MenuKey, GetMenuHandle, SetItemCmd; baseline identical across two runs. Found: InsertMenuItem with several items puts them in reverse order except at the end; MenuKey ignores case and skips disabled items. Probes must call InitMenus themselves: the console does it only when it first prints, and menu-list calls crash before that)
- [x] Window and Control Manager state suite (2026-12-21: `probe/suites/controls.yaml`, 45 cases on invisible windows: port rectangles, titles, refcons, SizeWindow, window order; control values, limits, clamping, checkbox mixed value, highlighting, visibility, titles, moving and sizing, TestControl part codes; baseline identical across two runs. Found: NewControl does not clamp its initial value or check its limits, SetControlValue and the limit setters do; SizeWindow ignores 0 x 0; the scroll bar's arrows are both at the bottom with the disc's Appearance setting)
- [x] Appearance drawing suite (2026-12-21: `probe/suites/appearance.yaml`, 27 cases: list box and edit text frames, separators, primary and secondary groups, placard, window header, tab pane, wells, focus ring, push buttons (off, pressed, inactive, default), checkboxes and radio buttons, popup arrows; each drawn into a white 32-bit GWorld and recorded as an FNV-1a hash of the RGB bytes plus the count of non-white pixels; identical across two oracle runs and on paravirt)
- [x] Desktop DB suite (2026-12-21: `probe/suites/desktopdb.yaml`, 8 cases on the Results volume's desktop database: PBDTGetPath, APPL add/get/remove, comments set/get/remove, icons by kind, missing entries (afpItemNotFound -5012); identical across two runs and on paravirt). The suites listed for M2 are all written
- [x] **Gate:** 292 probe cases, identical across two separate boots, 41 s per run (2026-12-17)

### M3 Headless Finder boot in `macrt`
- [x] Fork QEMU (10.2.4) as a pinned upstream + patch series (`macrt/qemu.pin`, `macrt/patches`, `macrt/build.sh`, CI `macrt.yml`); `paravirt` machine skeleton (step 0: trimmed mac99, 32-bit G3/G4, PMU + USB input) (2026-12-17)
- [x] Fast-path patch applied as `0001`; Mac OS 9.2.2 boots on `paravirt` and all 467 probe cases match (2026-12-17)
- [x] Split the fast-path patch into 6 reviewable patches (icbi mode added as 0007, `paravirt` now 0008) with full commit messages, each building on its own; probes 467/467 on the result (2026-12-17)
- [ ] `paravirt` control device (paravirt requests: CPU start, NVRAM, keys held at power-on)
- [ ] tbxi patch set for the user's ROM
- [x] Build classicvirtio's virtio-input driver without Apple headers (clean-room `compat.h`, CI artifact); pointer works on mac99 and `paravirt` (2026-12-17)
- [x] Oracle option `ENCOREOS_NDRVLOADER`: loads `ndrvloader` and adds `virtio-tablet-pci`; all 479 probe cases match on `paravirt` with it (2026-12-17)
- [x] virtio keyboard: EncoreOS `keyboard.c` in the virtio-input driver (key codes → Mac virtual keys, KeyMap, keyDown/keyUp via KCHR/KeyTranslate, modifiers); Finder typing and Command-O verified through the virtio keyboard (2026-12-17)
- [x] Keyboard: auto-repeat (KeyLast/KeyTime), dead keys, test text entry with Shift/Option (2026-12-17, checked by hand in Stickies; README)
- [x] Automate the keyboard check: a probe that reads typed text back (needs a QMP-driven probe step) (2026-12-21: `probe/keys` records every key event's character, key code and modifiers after writing Results:probe-keys.ready; `encoreos oracle run --type TEXT` types it over QMP send-key ({alt-x}/{cmd-x}/{ctrl-x} tokens, US layout) and Return. The same 30 events on mac99 with the USB keyboard, on paravirt, and on paravirt with `ENCOREOS_VIRTIO_KEYBOARD=1` (virtio keyboard and EncoreOS's driver, USB input off); baseline `probe-keys.jsonl`)
- [x] Disk First Aid reports "An unknown error has occurred" on the virtio disk after an unclean shutdown (2026-12-18: it needs Status csCode 6, Return Format List; block driver now answers it and the startup check reports "Verification and repairs completed successfully")
- [x] 640×480 on QEMU 10.2.4: QEMU's own `qemu_vga.ndrv` (found by our builds, not shipped by the distro) makes Mac OS 9 start in its default mode. The oracle now passes `-prom-env vga-ndrv?=false`, so every run keeps the 1024×768 Open Firmware mode like the reference (2026-12-17)
- [x] USB: Mac OS 9 needs a USB controller to boot (with none, the Mac OS ROM spins at a grey screen even with virtio input); a bare OHCI is enough. `paravirt,usb-input=off` drops the USB keyboard/mouse; macrt 0008 batches OHCI frames 16 at a time while nothing is attached: idle 10.7% → 8.5% of a core, main loop 3.7% → 1.3% (2026-12-17)
- [ ] Idle: remaining wake-ups (main loop ~600/s, vCPU ~500/s with batching on). Guest exception rates at the idle desktop (QEMU `log int`, 10 s, paravirt with virtio input): ~6,600 program exceptions/s, all `tw`/`twi` traps at two adjacent addresses in the Mac OS ROM's 0x6806xxxx code; ~950 `sc`/s; ~320 FPU-unavailable/s (lazy FP switching); ~270 decrementer/s; ~7 external/s. Identical with OHCI batching on or off. Each trap is a TB exit and exception round trip, so a cheaper trap/`rfi` path (or keeping those TBs in the jump cache across the BAT toggles) is the next idle lever
  - 2026-12-17, installed 9.2.2 disk on `paravirt`: vCPU 23 % of a core, ~19,100 traps/s, ~16.5 M guest instructions/s, 44 % of them in the 0x6806xxxx code that holds the traps. The traps are part of the idle loop (one per ~870 instructions), so a cheaper trap path is worth only ~1–2 % of a core; the lever is the amount of guest code per wake-up. Details and tools: `research/idle/`
- [x] Idle: find why the installed disk idles at ~2× the install CD's cost (2026-12-18: Apple CD/DVD Driver polling QEMU's default empty IDE CD drive; `paravirt` now sets `no_cdrom`; vCPU 22 % → 9–10 %; `research/idle/`)
- [x] Startup keys (Shift for extensions off, C, Option, Command-Option-P-R) don't reach Mac OS with virtio-only input: solved by passing them from the host through the firmware and seeding KeyMap from the keyboard driver (2026-12-18; see the M6 startup-key item for the host side)
- [ ] ISO images: mount through a virtio device and our driver, never an emulated ATAPI drive (an empty ATAPI drive costs ~11 % of a core at idle)
- [x] classicvirtio 9P driver built with Universal Interfaces (MPW 3.5 GM, owner-supplied, kept out of the repo): "Host Files" volume from a host folder, readable and writable from the Finder on mac99 and `paravirt`; oracle option `ENCOREOS_SHARE`; macrt builds with VirtFS (2026-12-17)
- [x] virtio-blk driver read-write: EncoreOS patches add writes, reliable mounting (accRun re-posting) and one driver instance per device; Finder writes verified on the host image (2026-12-17)
- [x] `paravirt` machine options `macos-rom` / `ndrvloader` replace the loader devices and boot-command (2026-12-17)
- [x] Trace the Open Firmware client-interface services and device-tree properties the Mac OS ROM trampoline uses (names/counts only) (2026-12-17: `research/ofw/ciftrace.c`; ~25 standard services, mostly a tree walk; `docs/design/paravirt-machine.md`)
- [x] Minimal EncoreOS firmware providing those services from a QEMU-generated device tree (done 2026-12-18, sub-items below; NVRAM is kept, /rtas is absent and the Trampoline copes); first test whether NVRAM, `power-mgt` and `/rtas` can be refused (plan and reuse check in `paravirt-machine.md`, 2026-12-18: small C firmware + libfdt; OpenBIOS stays selectable)
  - [x] Firmware pieces 1–2: reset entry and PCI enumeration/BAR assignment (`guest/firmware`, 2026-12-18; same functions and addresses as OpenBIOS)
  - [x] Firmware piece 3: device tree built from fixed data (generated from the OpenBIOS tree), fw_cfg and the PCI scan; matches the OpenBIOS tree apart from run-time state (2026-12-18)
  - [x] Firmware pieces 4–6: client interface, memory/MMU model with a lazily filled hashed page table, NDRV install (virtio NDRVs taken from the loader image, display NDRV from fw_cfg), VBE display set-up, Mac OS ROM file boot. **Mac OS 9.2.2 boots to the Finder without OpenBIOS; Restart and Shut Down work** (2026-12-18)
  - [x] Firmware piece 7: on-screen error console — a Mac-style alert with the last log lines when Mac OS can't be started or an exception hits before Mac OS takes over (2026-12-18); redrawn in Platinum style (grey bevelled box, caution icon, proportional font, default-button ring), sized to its text, showing only the messages from the boot step on (2026-12-18)
  - [x] Run the probe suites on the EncoreOS firmware: 479/479 match, booting the eMac install CD from IDE (2026-12-18; `ENCOREOS_FIRMWARE` + `ENCOREOS_MACOS_ROM` in the oracle)
  - [x] Make the EncoreOS firmware the default for `paravirt` ROM-file boots: the machine uses `encoreos-fw.elf` when `macos-rom=` is set and the file is among its firmware files (`macrt/build.sh` puts it there; CI builds it in `firmware.yml` and `macrt.yml`); `-bios` still picks OpenBIOS (2026-12-18)
  - [x] Review OpenBIOS-only workarounds under the EncoreOS firmware (2026-12-18): host relaunch on restart is not needed (Restart works); `no_cdrom` stays, since the idle cost came from Mac OS's CD driver polling an empty drive, not from the firmware; `vga-ndrv?=false` keeps working (the firmware reads -prom-env from NVRAM)
  - [x] EncoreOS firmware: find the CD's ATA bus and unit (ATAPI signature on MacIO's two ATA buses) instead of assuming the first bus; checked with the CD on bus 0 unit 0 and bus 1 unit 1 (2026-12-18)
  - [x] EncoreOS firmware: boot from a CD image — the eMac install CD boots to its Finder (2026-12-18; ROM file from `macos-rom=`, Mac OS's own ATA driver reads the CD)
  - [ ] EncoreOS firmware: boot from 9P — `bootpath` now prefers a virtio 9P share like the loader did, and a "Host Files" share mounts next to the startup disk (2026-12-18); starting Mac OS from a System Folder on the share is untested
  - [x] EncoreOS firmware: hand the ROM file size over fw_cfg instead of finding the file's end in zeroed RAM (2026-12-21: macrt patch 0025 adds `opt/encoreos/macos-rom-size`; the firmware uses it and keeps the old way for machines without it. Checked: Mac OS 9.2.2 boots, the firmware log shows 0x2a74fe = the ROM file's 2,782,462 bytes and a matching checksum; the series applies to QEMU v10.2.4)
  - [ ] Pieces 4–7: client interface (/chosen, MMU state), driver install, ROM boot, console
- [x] virtio-net Open Transport (DLPI) driver to replace sungem (2026-12-18: `guest/virtio-net`, SheepShaver's DLPI code + classicvirtio transport; AppleTalk out, TCP/IP DHCP/ARP/DNS/HTTP in IE 5 checked)
- [x] `paravirt`: virtio-net as the default NIC, drop sungem; re-run the probes (2026-12-18: default NIC is virtio-net-pci, `-nic model=sungem` still works; all 479 probe cases match; IE loads an HTTP page with no NIC options)
- [x] virtio-net: device multicast filtering and link state moved to bridged networking (M5, L2 backend) 2026-12-21: the DLPI layer already filters multicast, and behind macrt's NAT the link is always up and no foreign multicast arrives, so neither changes anything today
- [ ] virtio-net: Apple System Profiler info
- [x] Boot Mac OS 9.2.2 from a virtio disk with no CD and no IDE: Mac OS ROM placed in memory by QEMU, chain-booted by the loader (patch 0003); reaches the Finder (2026-12-17)
- [ ] Remove Apple devices one at a time from `mac99`, replace with virtio
- [ ] Framebuffer dump to PNG; trace mode (CFM binds, A-traps, Mixed Mode)
- [ ] **Gate:** 9.0.4 then 9.2.2 reach the Finder with no Apple chip models

### M4 Differential parity
- [ ] Probe suite green against the oracle; scripted Finder sessions
- [ ] Dynamic dependency trace dashboard
- [ ] **Gate:** no mismatches in the top 500 Finder imports

### M5 Linux front end and real settings
- [ ] virtio-gpu → KMS scanout via Mesa; modes; hardware cursor
- [ ] Display NDRV reports real KMS modes (Monitors panel works for real)
- [x] virtio-blk guest driver (classicvirtio's block NDRV with EncoreOS patches; installed disks boot from it, 2026-12-18)
- [ ] **Bug:** Mac OS 9 can freeze with two or more virtio-blk disks: a read from the second disk never reaches the device (QEMU blockstats unchanged) and Mac OS waits forever; the clock stops. 0x3440c8 is the doze loop of classicvirtio's synchronous wait (sync; mtmsr with MSR[POW]; isync; branch back: ReenableInterruptsAndWaitFor in QSend), so the driver is waiting for a completion interrupt for a request the device never saw. Reproduced three times (Media Creator reading or writing on the second disk; once during the disc check's first reads), not every run. Suspects: the notification for that queue goes to the wrong device or is skipped (`used->flags` check before VNotify) with several driver instances (patches 0004/0005). Patch 0007 (2026-12-18): QSend's wait now polls the used ring and re-notifies the device every 256 Ki spins; with it the same Media Creator run (disc on the second disk, output on the same 3 GB volume, so past 2 GB by allocation order) finished twice in a row, its 736 MB output byte-identical both times (before: frozen in 3 of 5 runs). Not proof yet: keep open until the root cause is known (log VNotify/interrupts per instance) and a repeated stress run passes Likely cause found (2026-12-18): QSend skipped the notification when the device had set VIRTQ_USED_F_NO_NOTIFY, after an avail-index store with only SynchronizeIO (eieio, no store-load order; single-threaded TCG emits no host fence for guest barriers at all) — the classic lost-wakeup race with QEMU's device thread. Patch 0008 always notifies. With 0008 alone: 2 of 3 runs finished identical, 1 stalled early (not captured); with 0007 + 0008 kept together. Next: a 10-run stress script (/tmp/mc9run.sh in the dev workspace → move into the repo) with the screen captured on a stall Stress run with 0007 + 0008 (2026-12-18): 4 of 4 Media Creator runs finished byte-identical (6 of 6 counting the earlier two); before the fixes 2 of 5. Keep open until a long soak and the per-instance logging confirm the race as the only cause. Soak 2026-12-21 (drivers of 2026-12-19, 0007 + 0008): 6 runs of the script, now in the repo as `guest/classicvirtio/tests/soak-two-disks.sh`, plus 2 of the repo version: every run whose copy started (7 of 8) finished byte-identical, 13 of 13 since the fixes. The other never began copying (33 KB read, Mac OS responsive, Media Creator waiting on its disc page: a scripted click came before the Open dialog), which the script now reports separately. Per-device counts from QEMU's trace events (`QEMU_EXTRA` in the script; no driver change needed), one good run: startup disk 8,864 notifications and 8,511 interrupts, second disk 3,512 and 2,373 (completions batch). A stall would show as a missing notification for the second disk; none has occurred since the fixes. Still open: the same trace of a stall with 0007/0008 removed, to prove the race
  - [x] Found on the way: the block driver ignored 64-bit (wide) positions, so any I/O past 2 GB of a disk would go to the wrong sectors; patch 0006 reads XIOParam.ioWPosOffset when kWidePosOffsetBit is set and answers Driver Gestalt 'wide' (built; boots; a 736 MB write ending past 2 GB of a 3 GB volume read back identical) (2026-12-18)
- [ ] Sound Manager component over virtio-snd → PipeWire (Sound panel works for real) — guest side done 2026-12-18 (`guest/virtio-sound`); host PipeWire output in `encored`
- [x] Date & Time ↔ host clock, NTP, time zone — the clock chip now runs in local time on the EncoreOS path (`-rtc base=localtime`; Mac OS keeps local time there, QEMU defaulted to UTC, so the menu bar was hours off), checked 2026-12-18; NTP and the time zone from Date & Time still to do; done 2026-12-20, see "Date & Time made real"
- [x] Energy Saver → host idle/suspend; Shut Down/Restart power the PC (2026-12-21, see M10)
- [x] ~~virtio-vsock guest driver~~ replaced by the virtio-console transport (decision 2026-12-18)
- [ ] Display NDRV: N heads and host-supplied mode lists from the first version (platform-roadmap.md ⚑4)
- [ ] Network: L2 virtio-net backend in encored (not slirp-only) so AppleTalk works; with it, virtio-net's multicast filter (control queue) and link state in the driver; bridges to SheepShaver udptunnel and Infinite Mac zones later (⚑6)
- [ ] File-system bridge metadata in netatalk-compatible format (⚑7)
- [ ] Bridge volumes as a File System Manager foreign file system (Finder, Get Info show real format); File Exchange mappings for bridged files
- [ ] EncoreOS block driver that Drive Setup accepts for EncoreOS disks; real GPT disks never offered for initialisation; Drive Setup companion for PC disk formats
- [ ] Research (oracle traces, no disassembly): calls Drive Setup and Disk First Aid make; whether Disk First Aid's volume list can be extended
- [x] Display NDRV offers host-supplied modes (2026-12-18: QEMU's own `qemu_vga.ndrv` rebuilt from source with EDID detailed timings, a single default mode and a 60 Hz rate; `paravirt,display-ndrv=`; boots at 1920×1080; `guest/qemu-vga`)
- [ ] Live resize: host window size → EDID preferred mode → driver re-reads and switches
- [x] Sound: virtio-sound driver + 'sdev' component (`guest/virtio-sound`, 2026-12-18): alert sounds play through virtio-sound (recorded with QEMU's WAV backend: a clean 440 Hz SimpleBeep), and after a Restart the Sound Manager keeps using "Virtual Sound". The fix was the component's routine descriptor: allocated in whatever heap was current at accRun, it was gone when the Sound control panel called the component (system error 10)
  - [x] Sound: per-call debug logging off by default (`SND_TRACE`) (2026-12-18)
  - [x] Sound: first-boot default — the driver sets the Sound Manager's 'odev' preference to "Virtual Sound" when none exists; a fresh disk plays alerts in its first session and after Restart with no clicks (2026-12-18)
  - [x] Sound: mute works; Main Volume reaches the driver as hardware volume (alerts use Alert Volume, as on real hardware) (2026-12-18)
  - [ ] Sound: a game's own sound channel at reduced Main Volume
- [x] Restart: fixed by the EncoreOS firmware, now the default for ROM-file boots (2026-12-18: Restart returns to the Finder, Shut Down powers off). Under OpenBIOS (still selectable with `-bios`) it remains broken, as upstream. After Mac OS has run, a reset leaves OpenBIOS looping (upstream `mac99` too, so not ours; NIP fff2xxxx with MSR 0 and the time base not reset). Clearing RAM or reformatting NVRAM at reset did not help (tried 2026-12-18, reverted). The planned host relaunch (`-no-reboot`) is no longer needed
- [ ] **Gate:** Finder on a real monitor with sound

### M6 Bare-metal ISO generator
- [ ] Buildroot defconfig (kernel drivers, Mesa, libinput, PipeWire, NetworkManager, BlueZ, Flatpak)
  - [x] External tree `os/buildroot` on Buildroot 2026.11: `encoreos_x86_64_defconfig` (Bootlin x86-64-v2 glibc toolchain, systemd, latest stable kernel + `linux.fragment`, linux-firmware and microcode, Mesa iris/crocus/nouveau/r600/virgl/softpipe with GBM/EGL/GLES, SDL2 KMSDRM, libinput, PipeWire + WirePlumber, NetworkManager + WPA3, BlueZ, bubblewrap, OSTree, udisks, polkit, SquashFS root); every option survives Kconfig (checked locally and in CI) (2026-12-18)
  - [x] macrt in the image: Buildroot's QEMU package built from QEMU v10.2.4 + macrt/patches (`prepare-macrt.sh`, `QEMU_OVERRIDE_SRCDIR`), with PipeWire audio, 9P and plugins turned back on (`external.mk`); `encored` package (Cargo, crates vendored from Cargo.lock) and `encoreos-guest` package (EncoreOS firmware into QEMU's data directory) (2026-12-18)
  - [x] Session: `encoreos-session.service` on tty1 starts macrt full-screen through SDL kmsdrm with the control panel's settings (encored's settings.conf), the Bridge socket, PipeWire sound, NAT, startup keys from the initramfs; `encored.service`; `first-start` placeholder (2026-12-18)
  - [x] First full build in CI: everything built (kernel, systemd, Mesa, SDL2, PipeWire, NetworkManager, macrt with the patch series, encored, session tools); rootfs.squashfs 225 MB; the image checks passed apart from a wrong readelf name in the check itself, now fixed (2026-12-18, run of 28d09d5)
  - [x] CI image boots under QEMU (virtio-gpu, SeaBIOS): no login anywhere after the fixes, the Platinum "Insert your Mac OS disc" alert without a disc, and with the eMac disc in the media's disc partition the session finds it, copies the ROM, makes Macintosh HD with EncoreOS's programs and starts macrt on the CD (2026-12-19). Found and fixed: encored needing the data partition, WebOne stripped, full-screen resize changing the KMS mode (macrt 0016)
  - [ ] Boot the CI image to the Mac OS desktop (next image with patch 0016 and the drivers release); splash on legacy BIOS boots (no framebuffer without a VESA mode)
  - [x] Initramfs hand-off to the real system: finds `/encoreos/rootfs.squashfs` on the boot media (CD, USB, internal disk), mounts it read-only under a RAM overlay, passes startup keys, the disc and the splash's pid in `/run/encoreos`, moves /run, /dev and the boot media across and switches root; the splash keeps the grey screen through switch_root until the session stops it right before macrt starts. `ROOTFS=` in `iso/build-proto.sh`. Checked under QEMU with a test root: CD and disk, SeaBIOS and OVMF (2026-12-18)
  - [x] Persistent data partition for `/var/lib/encoreos` (installed Mac OS disk, ROM, settings) instead of RAM (2026-12-21: installed PCs, live sticks and Media Creator sticks all have it; see the items below)
    - [x] Internal-disk layout: partition 3 is ext4 `ENCOREOS-DATA`, the ESP carries `/encoreos/rootfs.squashfs` (`ROOTFS=`, ESP sized to fit); the system mounts the label at `/var/lib/encoreos` (fstab, nofail, 5 s device timeout) and encored and the session want that mount (`WantsMountsFor`), so a live start without it still works from RAM (2026-12-18)
    - [x] CI test of the hand-off (`iso/test-handoff.sh`): a test root on CD/USB/internal disk, BIOS and UEFI, reports overlay root, live splash, boot media and the data partition (2026-12-18)
    - [x] Live USB sticks: a data partition in the stick's free space, offered at first start when the person chooses Try (owner request 2026-12-20, `docs/design/live-session.md`): `encoreos.setup live-space`/`live-data` (GPT only, after the image's last partition, at least 8 GB, existing entries compared and the table restored on any difference, never on a CD); Mac OS installed once onto the stick (16 GB Macintosh HD at most), later starts go straight to the desktop with files and settings; each start of a kept live system offers Setup, and Install copies the tried Mac OS onto the PC instead of installing it again. Tests on image files (2026-12-20); still to see on a real stick
    - [x] Media Creator: make the live data partition when writing a stick (the question then never comes at first start) (2026-12-20: empty GPT partition ENCOREOS-DATA added after verify on sticks of 8 GB or more; first start formats it; checked on a real grub-mkrescue image in CI)
    - [x] Grow the copied Macintosh HD to the size chosen in Setup (HFS Plus grow in mkhfs) (2026-12-20: `mkhfs -G` room at creation on sticks, `mkhfs -g` after the copy; fsck_hfs clean 16 → 64 GB)
    - [x] Install EncoreOS app inside the live Mac OS (Setup's steps over the Bridge, no restart into Setup) (2026-12-20: os/installer drives encored's install service; Restart schedules the plan, Setup applies it and carries the Mac OS tried onto the PC while Mac OS is stopped; checked in Mac OS 9.2.2 with Setup stubbed. Still to do on hardware: a whole install from a real stick)
    - [x] EncoreOS's own Mac apps are high-level event aware (2026-12-21: `os/sysapps/sysapp.r`, Retro68's default SIZE with that one flag, in About EncoreOS, PC Monitor, Network Shares, Software Library, EncoreOS Update, Web Browser, Startup System and Game Controllers; the dialog-based ones pass Apple events through `sa_dialog_event` in their filters, so the Finder's Quit ends them. Checked on 9.2.2: Restart from the control strip with EncoreOS Update or Software Library open quits them and Mac OS restarts. Update keeps its ShutDwnStart fallback)
  - [x] Session lifecycle: Shut Down in Mac OS powers the PC off, Restart starts Mac OS again with the settings saved meanwhile (macrt `-no-reboot`, `qmpwatch` reads the SHUTDOWN reason from QMP); startup keys used once per boot; macrt starts without the Bridge if encored is not up. Checked with a local macrt: Mac OS 9.2.2 started by the session script, Restart relaunched it with the new memory setting (640 → 768 MB), Shut Down ended in `systemctl poweroff` (2026-12-18)
  - [x] First start from the user's disc: Mac OS ROM file copied from the disc (`macdisc --rom`, byte-identical to the Python extraction), blank 2 GB "Macintosh HD" (`os/session-tools/mkhfs`, own HFS formatter; byte-identical to hfsutils' hformat at 1 MB–2047 MB apart from dates), the disc started in macrt with C held; the firmware now honours C (start from the CD even with a virtio disk present). Checked end to end with a local macrt: the eMac 9.2.2 CD desktop with the blank Macintosh HD mounted, Apple's installer run on it (driven by the oracle's installer script over QMP), Shut Down → the disk recognised as installed and kept, the next session start booted it to Apple's Setup Assistant (2026-12-18)
  - [x] Platinum alerts from the session (`os/session-tools/alert.c` on KMS, shared `iso/drmfb` with the chooser): no Mac OS and no disc (Shut Down), unreadable disc or no room (Restart); drawn on the start-up grey so they follow the splash. Checked with the picture mode and the session script (2026-12-18)
  - [x] Mouse in the alerts: an arrow pointer moved by mice, tablets and touchscreens; the button darkens while pressed and counts on release inside it, as on a Mac; Return still works (drmfb wait_input) (2026-12-19; to be tried on the next image)
  - [x] Larger Mac OS disks than 2 GB: HFS Plus in the HFS wrapper, up to 128 GB (2026-12-19; ticked 2026-12-21, the running-image check is its own item below)
    - [x] `mkhfs -p`: HFS Plus volumes, 8 MB to 2 TB, inside the HFS wrapper Mac OS 9 starts up from (TN1150): locked HFS volume, embedded extent also recorded as bad blocks, invisible System and Finder files in the blessed root. fsck_hfs clean 8 MB–2 TB; Apple's Disk First Aid (9.2.2 CD) "appears to be OK"; Apple's installer installed 9.2.2 onto a 32 GB one with EncoreOS's programs kept (2026-12-19)
    - [x] Found: a bare HFS Plus volume mounts as a second disk but Mac OS 9 does not start up from it ("?"); with a wrapper but no startup code in the wrapper's System it stops at the Happy Mac; with startup code it boots (32 GB disk to the 9.2.2 desktop). The installer refuses a wrapper without a System file or without the clean-unmount bit ("Problems were found on the disk") (2026-12-19)
    - [x] `mkhfs -w RSRC` (wrapper System's resource fork as given) and `-r` (space reserved with fallocate, so Mac OS never counts on free space the PC lacks) (2026-12-19)
    - [x] `macdisc --wrapper-system`: builds the wrapper System's resource fork from the user's own disc at first start (`mc_disc_read_wrapper_system`: the blessed System's 'boot' 22460 as 'boot' 2, KCHR 0, itlb 0, itlc 0, our 'vers'); tested in CI with a stand-in system of our own. End to end on macrt: `mkhfs -p -w` with the fork from the eMac 9.2.2 disc → Apple's installer → a 32 GB Macintosh HD that starts up to the 9.2.2 desktop, fsck clean after install and after use (2026-12-19)
    - [x] `core/disc.c` reads HFS Plus, bare, in a partition or in its wrapper (8-extent forks, UTF-16 catalog keys, name from the root thread): the session's installed check works on HFS Plus Mac disks; the ROM copied from an installed HFS Plus disk is byte-identical to the CD's (2026-12-19)
    - [ ] Session: HFS Plus Mac disk by default, sized from the data partition's free space (less 4 GB, at most 128 GB; `mac-disk-size`, `mac-disk-format=hfs` in settings.conf), Mac OS Standard 2 GB when the disc lacks the wrapper code; space reserved (-r) only on the data partition, sparse 2 GB in RAM on live media. Written and its sizing checked; the CI image (e5aa0d3) builds with the drivers. Still to see on a running image: the development workspace has no KVM, and the unmodified image too stays on the grey splash after 8 minutes there, so this needs a KVM machine or a real PC
    - [ ] `mac-disk-size`/`mac-disk-format` as first-start choices (Media Creator or a first-start pane), since no control panel exists before Mac OS is installed
    - [x] Grow the Mac disk later from the EncoreOS control panel (rule 10) (2026-12-21: Mac OS > "Macintosh HD: Grow to ..." (`mac-disk-grow`, checked by encored); the session runs `mkhfs -g` before Mac OS starts; every Mac OS Extended disk is now made with room for 128 GB. Checked: the panel stores the choice through encored on 9.2.2; the session logic on a test data directory (keep, size, max, capped to the free space; fsck clean); a grown volume has the same layout as a fresh one of that size. Not checked: Mac OS starting from a grown disk, as no HFS Plus install was at hand and a second virtio disk does not mount under the test macrt)
  - [x] First start drives Apple's installer for the person: the session runs tools/encoreos/oracle/install.py (Tesseract OCR over a second QMP socket) while macrt shows the installer, so they only agree to Apple's licence themselves (never agreed for them); any surprise leaves the installer on screen to finish by hand; when installed, Mac OS restarts straight into the new system (Setup Assistant). Image gets Python, Pillow, Tesseract (eng) and the driver; the driver now works at any screen size. Checked on macrt at 1360x768 with the eMac 9.2.2 disc: driven to Apple's licence, waited there until Agree was clicked, then options, install and Shut Down on its own; the disk came out installed with EncoreOS's programs kept (2026-12-19; the image run itself on the next CI image)
  - [x] Install EncoreOS app over the Bridge for the full installer experience (partitioning, copying) (2026-12-20: see the live-session items; Advanced partitioning stays in Setup at startup)
  - [ ] Flatpak as an own Buildroot package (not in Buildroot 2026.11); radeonsi + llvmpipe (Mesa with LLVM)
  - [x] Mac screen at the PC display's own size: the session reads the display's preferred mode from KMS (sysfs), halves it on displays 2560 wide or more when "Double the size of everything" is on, keeps it within 16 MB of video memory, rounds the width to 16; Mac OS 9.2.2 checked running at 1920x1080 under macrt (2026-12-18)
  - [x] More video memory for 4K without doubling: `display-vram-mb` sizes the standard VGA too (2026-12-18)
  - [ ] Following display changes (hot-plug) while Mac OS runs
  - [x] ndrvloader image and display NDRV in the image: `buildroot.yml` takes them from the guest-drivers release (ticked 2026-12-21)
- [ ] PC boot loader supports both legacy BIOS (MBR) and UEFI, on USB sticks and internal disks (owner requirement 2026-12-17); KMS session starting `macrt` (MacintoshPi launcher approach)
  - [x] Prototype (`iso/`): one hybrid GRUB image boots from CD and USB stick with BIOS and with UEFI (all four checked under QEMU, in CI); hidden, instant, Option/Alt shows the menu (2026-12-18)
  - [x] Internal-disk layout (GPT: BIOS boot partition + FAT32 ESP; GRUB for both) boots under BIOS and UEFI (`iso/install-disk-proto.sh`, CI) (2026-12-18)
  - [x] The Option-key menu drawn as a Mac OS 9 Platinum "Startup Disk" window (GRUB theme generated by `iso/theme/make-theme.py`: pinstriped title bar, list with drive icons, lavender highlight, Restart/Start Up buttons; Fira Sans for now); checked under BIOS and UEFI (2026-12-18)
  - [ ] An EncoreOS bitmap system font (own design, Charcoal-like weight) for the menu, firmware and installer, replacing Fira Sans
  - [ ] Secure Boot via signed shim; test on real PCs
  - [x] Decide GRUB vs Limine for the release: compared with Limine 11.4.1 (`iso/limine/build-limine-proto.sh`, same kernel and initramfs): both boot CD and USB under BIOS and UEFI, both silent to the grey Happy Mac splash; Limine reaches the splash ~2 s sooner under SeaBIOS and makes a smaller image (22 vs 33 MB), but cannot see held keys or draw the Platinum chooser, and has no ready path to start Windows on BIOS PCs from our chooser. GRUB stays (2026-12-18)
- [ ] Live mode and install mode; Startup Disk ↔ boot loader default
- [ ] EncoreOS Media Creator (`docs/design/media-creator.md`, owner requirement 2026-12-18): a Mac OS 9 style app like the installer that makes EncoreOS install media from the user's own disc; runs on Windows, Mac OS X, Mac OS 9 and Linux
  - [x] Design: shared portable C core (panes and texts, disc check, stick layout with FatFs), SDL2 + Platinum renderer on Windows/Mac OS X/Linux, Toolbox + Appearance on Mac OS 9 (2026-12-18)
  - [x] Shared core: panes and texts (`core/panes.c`), disc check (`core/disc.c`: APM or bare HFS, catalog walk, blessed System Folder, System 'vers', "Mac OS ROM"; same result as the Python reader on both 9.2.2 install CDs and a 9.2.2 disk) (2026-12-18)
  - [x] Platinum renderer + SDL2 front end (`platinum/`, `sdl/`): every pane, erase alert, Choose a File dialog, drag and drop, Mac keys; Linux run end to end under Xvfb (disc copied byte-identical); Windows built with mingw + SDL2 2.32.10; CI builds and draws every pane on Linux, Windows and macOS (2026-12-18)
  - [x] HFS+ discs in the disc check (`core/disc.c` reads HFS Plus bare, partitioned or wrapped; checked on installed 9.2.2 HFS Plus disks; no HFS Plus install CD at hand to try) (2026-12-19)
  - [x] Media layout: one hybrid image for CD/DVD and USB, BIOS and UEFI: the CI-built base (`DISC_PARTITION_MB=1024 iso/build-proto.sh`) has an appended partition (MBR 4 / GPT, type 0x83) that receives the user's disc image unchanged; the initramfs finds it (`iso/macdisc`) on CD and USB under BIOS and UEFI (2026-12-18). Replaces the FatFs data-partition plan: nothing is rebuilt or patched on the user's computer
  - [x] Media Creator outputs: "Bootable USB stick" and "ISO image file" from the base plus the disc, written then verified by read-back SHA-256 (`core/media.c`, `core/sha256.c`); ISO output checked end to end on Linux (byte-identical to the dd reference, hash = sha256sum, corruption caught); Linux sticks listed from sysfs (2026-12-18)
  - [x] USB sticks on Windows and Mac OS X: Raspberry Pi Imager's drivelist (Apache-2.0, vendored unchanged) behind `sdl/usb.h`; Windows locks/dismounts volumes and writes the physical drive unbuffered (administrator manifest); Mac OS X unmounts and opens the raw disk through authopen; the job's destination has its own mc_io. Built (mingw locally, macOS in CI) (2026-12-18)
  - [ ] Try USB writing on real sticks on Windows, Mac OS X and Linux; macOS 26: privileged helper instead of authopen (as Raspberry Pi Imager does)
  - [x] Linux: the stick is opened through udisks2 OpenDevice over sd-bus (polkit asks; falls back to open() for root/disk group); positioned I/O with fsync and page-cache drop before verification (2026-12-18)
  - [ ] Linux: test with udisks and a real stick
  - [x] CI builds the EncoreOS base (`iso.yml`: DISC_PARTITION_MB=1024), writes a stand-in disc into it with the Media Creator's core, boots that four ways, and uploads `encoreos-base.img.xz` + SHA-256 as an artifact (2026-12-18)
  - [x] Ready-to-run packages from CI (`mediacreator.yml` package job): Windows, Linux and macOS zips with the latest base image beside the program (inside the .app on macOS), base checked against its SHA-256; SDL2 bundled in the .app (2026-12-18)
  - [ ] Base image as a release asset and download in the Media Creator; a real kernel and the EncoreOS runtime in the base; universal (Intel + Apple silicon) and older Mac OS X builds; code signing
  - [x] Mac OS 9 front end (`os/mediacreator/macos9`, Retro68, Toolbox + Appearance, same core): disc chosen with the Open dialog and checked on 9.2.2, ISO saved with the Save dialog, written and verified, byte-identical to the Linux reference; built in CI (2026-12-18)
  - [x] Review pass 1 (code): found the Choose dialog without a scroll bar, names running off it, a 256-file limit, a location pop-up that did nothing, no way to another drive on Windows, '/' joins and ANSI-only file names there, no stick size or "stick holds the image" checks, silent ISO overwrite, half-written ISOs left behind, no hot-plug refresh (2026-12-19)
  - [x] New Choose dialog (Navigation Services style: Shortcuts and location pop-ups, Name/Size columns, Platinum scroll bar, wheel, Show: Disc Images/All Files, keyboard and type-to-select), UTF-8 paths everywhere incl. Windows' wide API; renderer: clipped UTF-8 text, scroll bar, pop-ups, menus (2026-12-19)
  - [x] Mac OS 9 CDs from a CD drive on Linux (sysfs, /dev/srN, udisks), Windows (\\.\D:, RAW volume, sector reads), Mac OS X (IOKit, authopen read-only, one password per disc) and Mac OS 9 (locked volumes, raw reads through the CD's driver); found by themselves, read after "reading..." shows; BIN/CUE rips; compressed .dmg named. Linux checked end to end with the eMac disc in a stand-in drive (media identical to the file's) and in CI with a stand-in disc of our own; Windows/macOS build in CI, not tried on real drives (2026-12-19)
  - [x] Mac OS 9 version tried on 9.2.2 with the eMac CD in the drive: found by itself, ISO made and verified. The Mac's CD driver shows only the HFS partition (no partition map, none of the disc's own drivers), and Mac OS doesn't start from that as an ATAPI CD ("?") but does through EncoreOS's virtio disk driver: the session now attaches such a disc that way (eMac installer's desktop reached, blank Macintosh HD beside it) (2026-12-19)
  - [x] Review pass 2 (failure modes): sticks too small or holding the image/base/program refused; ISO replace alert, free space, partial file removed; sticks re-listed every 2 s; time left shown (2026-12-19)
  - [ ] Review pass 3 (look and feel against Mac OS 9) on the CI screenshots of all three systems; real CD drives and sticks on Windows and macOS
  - [x] Mac OS 9 front end: "Where is the EncoreOS base image?" alert with Locate before the Open dialog; own SIZE resource (3 MB, runs in the background while writing) (2026-12-18)
  - [ ] Mac OS 9 front end: USB sticks (Device Manager, removable drives), the physical CD as source, drag and drop of the disc image
  - [ ] USB writing per platform (udisks2, DiskArbitration/authopen, Windows physical drives); Mac OS X build in CI
  - [ ] Base download with checksum; first-start install from the copied disc image
- [x] Install EncoreOS: Mac OS 9 style installer app in the live session (2026-12-20; Customize removed, as nothing implemented its components; Apple's installer automated at first start and Setup Assistant on first boot are separate items above) (Welcome, Destination with safe partitioning via the Bridge, License, Install, Customize), Apple's own installer automated in the background, Apple's Setup Assistant on first boot (`docs/design/boot-experience.md`)
  - [x] The app's interface (`os/installer`, Retro68, Appearance Manager): Welcome, Important Information, Select Destination (disk list with icons; other OSes dimmed and protected), License with the Agree/Disagree alert, Install with a progress bar, Installation Complete with Restart; keyboard: Return, Esc/Cmd-., arrows. Runs on Mac OS 9.2.2 (checked pane by pane); destination list and install are a marked demonstration until the Bridge exists (2026-12-18)
  - [x] Install Software pane with Customize... (component checkboxes, as in Apple's installers) (2026-12-18; checked on 9.2.2, including ticking components)
  - [x] Connect it to `encored` over the Bridge: real disks, partitioning, copying, Apple's installer in the background, restart (2026-12-20: through the install service; Apple's installer does not run again because the Mac OS tried is copied, and Restart hands over to Setup)
    - [x] Bridge service `disks` (read-only): `disks.list` (SATA/USB, NVMe, virtio, SD/eMMC; no CD, loop or RAM devices) and `disks.info` (size, model, removable, systems found on the partitions: Windows/NTFS, EncoreOS data, Linux, Mac HFS/HFS+), only for listed disks; generated guest calls; tested in encored and end to end with EncoreBridgeLib (2026-12-18)
    - [x] Select Destination lists the PC's real disks from `disks.list`/`disks.info` (model, size, removable; disks with Windows, Linux or Mac dimmed and protected; under 8 GB not selectable, under 1 GB not shown; the list scrolls); demonstration list only without the Bridge. Checked in Mac OS 9.2.2 with encored (2026-12-18)
    - [x] `disks.info` reports the largest unpartitioned space (`free_mb`; a disk without partitions that holds anything, or cannot be read, has none); the installer offers "Free space on <disk>" (8 GB or more) as its own destination next to a kept Windows/Linux/Mac (2026-12-18)
    - [x] Partitioning and copying through new, confirmed Bridge methods (2026-12-20: encored's install service only asks EncoreOS Setup and stores the plan the person confirmed; Setup partitions and copies after Mac OS has stopped)
- [ ] Real-Mac startup (`docs/design/boot-experience.md`): hidden boot loader, silent kernel, grey + Happy Mac splash from the user's disc, flicker-free hand-off to `macrt`
  - [x] Prototype: hidden GRUB, quiet kernel with the Linux console unbound, and `iso/splash` (a ~100-line static DRM program, no libdrm) painting the classic grey in the mode the firmware set — no Linux text on screen; checked under BIOS (1024x768) and UEFI (the firmware's 1280x800) (2026-12-18)
  - [x] Happy Mac from the user's disc on the splash: it is 'cicn' -20020 in the 68K ROM resources inside the user's "Mac OS ROM" file (found with tbxi dump on 9.2.2's ROM; -20021..-20023 are the floppy, "?" and "X" floppy icons); `encoreos splash-art ROM OUT_DIR` decodes it (`tools/encoreos/mac/cicn.py`), `HAPPY_MAC=happymac.raw iso/build-proto.sh` puts it in the initramfs, and the splash draws it centred (1x up to 1080 lines, 2x above, 3x from 2160). Checked under SeaBIOS at 1024x768 (2026-12-18)
  - [ ] Hand the framebuffer to `macrt`
  - [ ] Pipeline: run `splash-art` on the ROM extracted from the user's disc when building their image
- [ ] Startup chime from the initramfs: original EncoreOS chime by default, user-supplied sound optional; audit the disc for a startup sound
  - [x] Original EncoreOS chime (`iso/chime`: rising bell arpeggio D–A–D–F♯ with inharmonic partials, ~2.4 s, synthesised in code) played from the initramfs with ALSA directly through tinyalsa 2.0.0 (vendored, BSD-3): waits for the sound card, unmutes the main outputs, `encoreos.chime=0..100` sets the volume; HD Audio built into the EncoreOS kernel. CI records it from an emulated HD Audio card (`iso/test-chime.sh`); checked locally: 2.3 s recorded (2026-12-18)
  - [x] "Play the startup sound" and "Show the Startup Disk chooser at every start" from the EncoreOS control panel act before Mac OS: the initramfs reads settings.conf from the ENCOREOS-DATA partition (label read from the ext4 superblock, mounted read-only, no waiting). CI checks the sound off case is silent (2026-12-18)
  - [ ] Chime volume from the Sound panel; user's own startup sound; SOF laptops (firmware-loaded DSPs) chime later
- [ ] Startup key combinations: Option picker (incl. other OSes via BootNext), Shift/Space passed to Mac OS 9, Cmd-Option-P-R NVRAM reset, Cmd-V verbose, Cmd-Option-O-F "EncoreOS Firmware" console
  - [x] Keys held for Mac OS 9's own startup checks: the host passes them (`-fw_cfg name=opt/encoreos/startup-keys,string=shift`; oracle `ENCOREOS_STARTUP_KEYS`), the firmware puts them in /chosen, the virtio keyboard driver holds them in KeyMap (re-set every 100 ms, because the Event Manager clears KeyMap after the driver starts) until the first host key/button or 15 s. Shift gives an extensions-off boot (2026-12-18)
  - [x] The host side, boot part: keys held at power-on are read by GRUB on BIOS PCs and by `iso/keys` (kernel input devices) on UEFI PCs, and reach the initramfs (checked in QEMU with held keys, 2026-12-18)
  - [x] Hand them to macrt (`-fw_cfg opt/encoreos/startup-keys`): the session passes the keys the initramfs saw, once per boot (2026-12-18)
  - [x] C held starts from the CD (firmware `set_bootpath`), as on a real Mac (2026-12-18)
  - [x] Option chooser on UEFI PCs whose firmware hides modifiers from GRUB (OVMF): the initramfs draws the same Platinum chooser itself (`iso/chooser`), keyboard from evdev (2026-12-18)
  - [x] Other systems in the chooser on UEFI PCs: `iso/efiboot` lists the firmware's boot entries (skipping this boot, firmware and network entries) and starts the chosen one by setting BootNext and restarting; checked under OVMF (BootNext set and honoured by the firmware) (2026-12-18)
  - [x] Other systems in the GRUB Startup Disk chooser: Windows found by its boot manager on an EFI system partition (UEFI, chainloaded) or bootmgr on NTFS (BIOS, GRUB ntldr); checked with a test disk under SeaBIOS and OVMF: "Windows" listed on both (2026-12-18)
  - [ ] Start real Windows from the chooser (needs a Windows test disk); other Linux systems and other EncoreOS installs; act on "verbose start" from the Linux-side chooser
- [ ] `macrt`: keys held at power-on, shared NVRAM file, keep the splash's KMS mode
- [ ] Hardware out of the box: current stable kernel, full linux-firmware and microcode; release checklist tests one Wi-Fi card per family (Intel BE200, MediaTek MT7925, Qualcomm WCN785x, Realtek rtw89) (`docs/design/linux-integration-extras.md`)
  - [x] Broad driver set as modules, loaded only for hardware present (owner request 2026-12-19): Intel VMD/RST, SD/eMMC and Realtek card readers, RAID/SAS HBAs; wired NICs (Intel, Realtek, Broadcom, Atheros/Killer, Aquantia, Marvell, NVIDIA, USB adapters); Wi-Fi of every family (Intel incl. older DVM, MediaTek mt76 all, Realtek rtw88/rtw89/rtl8xxxu/rtlwifi, Atheros/Qualcomm ath9k-ath12k, Broadcom brcmfmac/brcmsmac/b43); Bluetooth controllers; laptop keyboards, touchpads, touchscreens, pens, sensor hubs, game controllers and vendor mice; HDA codecs, Intel SOF and AMD ACP audio; webcams (UVC), USB4/Thunderbolt; laptop platform drivers (Acer, ASUS, Dell, HP, Lenovo, Samsung, MSI, Surface), sensors and CPU frequency; virtual machines' graphics, disks and NICs. Firmware for all those Wi-Fi/Bluetooth families, and Sound Open Firmware (new sof-firmware package from sof-bin v2026.09.2) (2026-12-20)
  - [ ] Check the image size and boot time with the broad set; the first CI build reports which symbols the kernel did not take (merge_config warnings)
- [ ] Proprietary drivers as signed systemd-sysext images per kernel (NVIDIA user-space, Broadcom wl), installed on request
- [ ] **Gate:** `make iso ISO=<disc>` boots a PC to the desktop in under 30 s

### M7 Networking and 3D
- [ ] Bundled browser (`docs/design/browser.md`, owner request 2026-12-18): Classilla through webgate now; "EncoreOS Navigator" later — a Navigator-feel Mac OS 9 front end (original art, no Netscape marks) on WPE WebKit running on the Linux side
- [ ] Modern TLS and Protoweb (`docs/design/secure-networking.md`, owner requirement 2026-12-18): a Linux-side gateway for old Mac programs (HTTPS for them, KernelExEx's fixed TLS policy), EncoreTLS over the Bridge for new programs, Protoweb on by default for plain HTTP/FTP with live-web fallback, never HTTPS through Protoweb
  - [x] Image: webgate (Buildroot cargo package from host/webgate, 127.0.0.1:3128) and WebOne 0.19.1 (self-contained .NET single file built in buildroot.yml; loopback only; log, temp and its CA in systemd's writable directories) as systemd services; OpenSSL and CA certificates for .NET's TLS (2026-12-19)
  - [x] Mac side: EncoreOS Web Proxy (guest/webproxy, background extension) sets Internet Config's HTTP and FTP proxies to 10.0.2.2:3128 at every start from `-prom-env encoreos-proxy=...`; "off" turns them off only if they still point at the gateway. Control panel Network: "Use EncoreOS's web gateway" (net-gateway, default on). Checked on 9.2.2: Internet Preferences holds 10.0.2.2:3128 (2026-12-19)
  - [ ] Classilla and other browsers with their own proxy settings: preset them to the gateway
  - [ ] Check on a booted image: Classilla through webgate loads an HTTPS site; Protoweb pages with net-protoweb=1
- [ ] Modern websites in Mac OS 9's own browsers (owner idea 2026-12-19; cost accepted 15:18: "truly feel like those old browsers just access the modern web perfectly", fast and responsive): a Chromium on the Linux side renders the page on the PC's own CPU and GPU and streams it to Internet Explorer 5, Netscape, iCab or Classilla, so sites they could never run (heavy JavaScript, modern CSS, video) work. A setting chooses how the web reaches Mac OS: "Simple" (today: webgate + WebOne, HTTPS translated to HTTP, Protoweb for the old web) or "Full" (rendered by Chromium), in the control panel's Network section (rule 10); "Full" is the default where the PC has the memory (about 4 GB and up)
  - [ ] Archaic (tenox7/archaic, Apache-2.0), WRP's own small native client for vintage computers: its own window, so it tells WRP the window size, scroll position and colours; prefetches while scrolling; times its decoding at start and picks WRP's fast formats (ABM, AB8 for slow CPUs). Runs on 68k Macs (System 6, Mac OS 7.5 with Open Transport; QuickDraw; Retro68 build, src/mac.c). A PowerPC build for Mac OS 9 with Mac OS 9 menus and Platinum look is the likely way to "fast and responsive": "EncoreOS Web" next to IE and Netscape, which keep working through WRP's proxy mode (WRP also has /proxy.pac).
  - [x] Evaluate WRP (4.14.5, commit 10c7498) with Chrome 158 on the PC side: on a local JavaScript + CSS-grid page, ISMAP pages render in about 0.7 s (GIF encoding 5 ms, 22 KB), proxy mode answers the old browser's own request with the rendered page in 0.1-0.7 s. In Mac OS 9.2.2 under macrt, Internet Explorer 5.1 showed the page through WRP and followed a link clicked inside the picture (2026-12-19)
  - [x] Archaic for PowerPC Mac OS 9 (`guest/web/archaic`: pinned commit, a CMake patch, an address-only resolver and HiWord/LoWord, all Apache-2.0; in CI): runs on 9.2.2, passes its picture test (WRP picks AB8) and shows the page at its window's width in about a second (2026-12-19)
  - [ ] Archaic on PowerPC: Platinum look and Mac OS 9 menus; offer the PowerPC changes upstream
  - [x] Full web in the image (2026-12-19): Buildroot packages `wrp` (Go, pinned 10c7498) and `chromium-headless-shell` (Chrome for Testing 159.0.8154.112, hash-checked; its X11/ATK/NSS libraries, DejaVu and Liberation fonts); `encoreos-web.socket` on 127.0.0.1:8086 starts WRP and Chromium only when a Mac browser connects and stops them after 10 idle minutes; Chromium runs as a dynamic user with its own sandbox, profile kept in /var/lib/encoreos-web; "EncoreOS Web" (Archaic for PowerPC, options pointing at 10.0.2.2:8086) placed on Macintosh HD; control panel Network: "Web pages: Automatic / Simple / Full" (`net-web`), Full sends Internet Explorer and Netscape through WRP's proxy mode (Automatic: Full from 3.5 GB). Checked here: WRP drives the headless shell (0.7 s for the test page); not yet run inside the image
  - [ ] Full web: check in the image on real PCs (Chromium's libraries and sandbox, memory on 2 GB, first-page time)
  - [ ] Test Full web against real sites from a PC with internet (the build workspace has no general web access) Found 2026-12-19 from its README; not built or run yet
  - [ ] Responsiveness targets: page shown within a second of the live site, smooth scrolling and video at 30 fps or better at the browser's window size; the renderer is reached over the loopback-fast 10.0.2.2 link, so the limit is the old browser decoding images in PowerPC translation: measure, then send only changed regions, choose JPEG/PNG/GIF per browser, and if needed decode through the hypercall (M8)
  - [ ] Reuse first: compare WRP (tenox7/wrp, Apache-2.0: headless Chrome through chromedp; an image with a clickable map, or simplified HTML; works back to NCSA Mosaic 2.0; its latest version has an HTTP proxy mode again, so the Mac's browser keeps its own address bar and bookmarks) with Browservice (ttalvitie/browservice, MIT: CEF, images plus a small JavaScript client; no Mac OS 9 browsers in its tested list; unmaintained since 2026 with a pinned Chromium, so it would need building against current CEF). Try both with IE 5.1, Netscape 4.8 and Classilla on 9.2.2
  - [ ] Chromium in the image: neither Buildroot nor the image has it; a prebuilt CEF or Chromium payload like WebOne's, kept up to date (security); disk (~200 MB) and memory (several hundred MB) cost mean "Full" is off by default and refused below ~4 GB of RAM
  - [ ] Seamless (rules 8, 9): the Mac's browser just visits sites; the EncoreOS Web Proxy extension points it at the renderer in "Full"; typing, scrolling, back/forward and downloads checked; pages sized to the browser window
- [x] Open Transport driver over virtio-net (TCP/IP panel works for real) (2026-12-18, done early in M3; see above)
- [x] Printing from Mac OS → CUPS (2026-12-21): Apple's own LaserWriter 8 prints to an LPR printer at 10.0.2.2 (Desktop Printer Utility, Printer (LPR)); encored receives the job (`lpd.rs`, loopback only) and hands it to CUPS. cups-lpd hangs up on LaserWriter's extra bytes. CUPS, cups-filters and Ghostscript are in the image. Checked on 9.2.2 with a real CUPS here: a Finder window printed in colour, to a PDF queue
  - [ ] The printer made by itself on the desktop (found printers offered in Mac OS; no address to type); USB printers; a real AirPrint printer from the image
- [ ] NSL plug-in: SMB shares and DNS-SD services in Network Browser (`docs/design/system-apps.md`, Disks, networks and sharing)
- [ ] File Sharing panel and Users & Groups configure netatalk (AFP) and Samba (SMB) on the host for the same folders
- [ ] Virtual modem for Modem / Remote Access
- [ ] 3D for Mac OS programs: emulated ATI Radeon R100 with host GL through EGL (ClassicMac/RetroBoot QEMU `hw/display/ati*`, GPL-2), driven by the ATI extensions already installed from the user's disc (ATI Radeon 3D Accelerator, OpenGLRendererATI, QuickDraw 3D RAVE: present on the eMac 9.2.2 install); firmware device node `ATY,Rage6p`; replaces the API-shim plan (`docs/research/reuse-audit-2026-12-18.md` A1)
  - [x] macrt patch 0011: ClassicMac/RetroBoot's R100 model with host GL (EGL/GLES on Linux) rebased to QEMU 10.2.4; EncoreOS firmware names the card `ATY,Rage6p`, programs its boot mode through the ATI CRTC, gives it no NDRV and points `screen` at it; Mac OS 9.2.2 boots to the Finder with its own ATI driver driving the card (`-vga none -device ati-vga,model=r100`) (2026-12-18)
  - [x] Quake III Arena demo (Mac, from Jason2Brownlee/Quake3OfficialArchive, owner's suggestion; kept outside the repo) installs and runs in Mac OS 9.2.2 on the Radeon: main menu drawn by the card on host GL, ~46 frames/s on llvmpipe with 2 cores at 640x480. Needs `vgamem_mb=32`: with 16 MB the driver's back buffer was off the end of video memory and every frame was black (2026-12-18)
  - [ ] A 3D test program in CI (OpenGL and RAVE draws through the card, checked from the host); more game checks (Bugdom, Unreal Tournament) and a Quake III timedemo by hand
  - [x] macrt patch 0020: selections drawn right on the Radeon. Mac OS's ATI accelerator draws QuickDraw's hilite mode as one blit with the source-and-destination colour compare and GMC_CLR_CMP_CNTL_DIS set; we filled the box, so every text selection and list row was a solid lavender box hiding its text and never cleared. Now the background and highlight colours trade places, text untouched. Checked on 9.2.2: Stickies word selection and deselection, Software Library's list (2026-12-20)
  - [ ] Screen size: the ATI driver starts at 640x480 on a disk set up with the VGA; set the display mode the session wants (Display Manager over the Bridge, or the card's EDID/xres)
  - [x] Session and `launch_args` use the Radeon (`-vga none -device ati-vga,model=r100,vgamem_mb=32,romfile=,guest_hwcursor=on`, ClassicMac's settings) when `display-gpu=1`; off by default until tested on real hardware (2026-12-18)
  - [ ] Present the Radeon's scanout through macrt's KMS output without a copy (today each flip is read back from GL)
- [ ] Graphics settings (`docs/design/graphics.md`, owner request 2026-12-18: configured like memory and processor, 86Box-style options, advanced ones behind a switch)
  - [x] Settings `display-gpu`, `display-vram-mb` (16/32/64/128), `display-size` (auto or WxH), `display-refresh` (50–240 Hz, also the card's vblank rate), `display-hw-cursor`; applied by the session and `encoreos launch`, accepted by encored (2026-12-18)
  - [x] macrt patch 0012: paravirt PCI window 1.75 GiB; firmware places memory BARs largest first and reports the window, so the Radeon gets up to 128 MB (the R100's limit); Mac OS 9.2.2 and Quake III run with 128 MB (2026-12-18)
  - [x] EncoreOS Display extension (guest/display, from ClassicMac Display, MIT): sets Mac OS to the session's size from `-prom-env encoreos-display=WxH`; the card's EDID offers that exact size (1360x768 checked) (2026-12-18)
  - [x] EncoreOS's Mac programs reach the System Folder: `mkhfs -a` places them (MacBinary, in folders) on the blank Macintosh HD at first start and Apple's installer keeps them; checked with the 9.2.2 eMac disc (install, Setup Assistant, EncoreOS in Control Panels). The image carries them in /usr/share/encoreos/mac, built in buildroot.yml (control panel always; EncoreOS Display when the interfaces secret is set) (2026-12-18)
  - [x] EncoreOS's programs on Macintosh HD follow the system (2026-12-22): EncoreOS Update replaced the PC side only, so an installed disk kept the Mac programs it was made with. encored lists what this version ships (`programs` service), EncoreOS Disks compares half a minute after start and exchanges what changed (os/pcdisks/programs.c); programs the person threw away stay away, disabled ones are updated where they are. Checked on 9.2.2: an open program and EncoreOS Disks itself replaced while running, a new one added, a deleted one not put back, every fork identical to the shipped one
  - [ ] Disks whose EncoreOS Disks is older than 2026-12-22 cannot do this themselves: they need the new "EncoreOS Disks" copied into Extensions once (offer it on the PC's disks), or a new installation
  - [ ] Disks installed before this (or by the user's own installer) get EncoreOS's programs: copy them in over the Bridge, or a "Install EncoreOS Additions" step in the control panel's first run
  - [x] ndrvloader, qemu_vga.ndrv and EncoreOS Display into the image: buildroot.yml takes them from the owner's "guest-drivers" pre-release (built here with the Universal Interfaces; checksums verified) when the INTERFACESFILE secret is not set (owner's choice 2026-12-18; GitHub refuses release creation from the development session, so the owner uploads it) (2026-12-19)
  - [ ] Clean-room declarations so CI builds every guest driver with Retro68's multiversal headers, checked byte for byte against the Universal Interfaces build; then a workflow (contents: write) that rebuilds and replaces the guest-drivers asset when driver sources change (owner's idea, approved 2026-12-18). Scoped 2026-12-19: the block and 9P drivers alone need ~150 declarations (the File System Manager's whole dispatch-selector table, FCB/VCB/WDCB layouts, FSM utilities, Driver Gestalt, disk driver status, VM calls), then sound (Sound Manager components) and the display driver (Video/Display Manager): several sessions of work
  - [x] Control panel: Display (Screen size, Refresh rate, Double size) and a new Graphics section (Graphics card, Video memory, Hardware cursor); checked on 9.2.2 on the Radeon (2026-12-18)
  - [x] Control panel: "Show advanced options" in Graphics reveals Textures (as the game asks, bilinear, trilinear) and Anisotropic (off to 16x), applied through macrt patch 0014 (2026-12-18)
  - [x] Benchmark: Quake III demo `timedemo 1; demo demo001` at 640x480, llvmpipe on 2 cores: 38.6 fps; 33.4 fps with trilinear + 16x anisotropic (2026-12-18)
  - [x] Scaling filter (Sharp and smooth by default, Sharp, Smooth) and whole-multiple scaling in macrt's SDL output (patch 0013), set in Display; aspect ratio always kept (2026-12-18)
  - [x] Ultrawide monitors (owner request 2026-12-18): native size by default (2560x1080, 3440x1440, 3840x1600, 5120x1440 on the standard display with enough video memory; 3440x1440 checked on 9.2.2), "Double the size" now keys on 1440+ lines so 2560x1080 stays native; ultrawide sizes in the Screen size menu; video memory setting applies to the standard display too (-device VGA,vgamem_mb); firmware finds the VGA in any slot (2026-12-18)
  - [ ] Radeon above 2048 wide: ATI's Mac OS 9 driver drops the EDID (2560x1080 and 3440x1440 fall back to its fixed list), so the session gives it 1712x720 / 2048x864 / 2048x576 and SDL scales; find out whether a different EDID (lower pixel clock, reduced blanking) gets it accepted
  - [ ] Stretch-to-fill aspect option (needs absolute mouse mapping without SDL's logical size)
  - [ ] Hardware cursor shows a magenta square at 640x480 after a mode change on the Radeon (seen once at 3440x1440 fallback); investigate
  - [ ] Screen shaders through librashader: built-in CRT, Scan lines, LCD presets (EncoreOS's own) and any RetroArch preset file (Advanced)
  - [ ] 3D resolution 1x–4x and MSAA 2x–8x in ati_gl (Advanced; needs zero-copy presentation)
  - [ ] Vertical sync, frame-rate limit, frame-time overlay; renderer choice GPU/software (Advanced)
- [ ] DrawSprocket and Glide later; Radeon 9000/9700 (Ptolemy Optics) only if the R100 is not enough
- [ ] ZeroTier built in: bundle the MPL-2.0 zerotier-one client (no controller); bridge a ZeroTier network to the guest's virtio-net so OS 9 TCP/IP and AppleTalk games see peers
- [x] Wi-Fi supplicant: wpa_supplicant (with its D-Bus interface, WPA3/SAE, nl80211) under NetworkManager, not iwd (decision 2026-12-19) (2026-12-19)
- [ ] Wi-Fi managed inside Mac OS 9 (owner requirement 2026-12-19: "a Mac OS 9 style wifi menu that shows all the way up to the latest modern wifi networks"): an AirPort-style Control Strip module whose pop-up menu lists the networks in range with signal bars and a lock for secured ones, and joins with one choice; an AirPort-style Wi-Fi control panel for the rest (other network, forget, preferred order, hidden networks, captive portals); both over a Bridge wifi service backed by NetworkManager on the Linux side. Every current network shows: 2.4, 5 and 6 GHz, Wi-Fi 6/6E/7, WPA2/WPA3 (SAE, Enterprise), with Mac OS 9 wording (base: MacOS9-Airport-Extreme, GPL-2, audited). Mac OS sees an ordinary Ethernet link the whole time, so every Mac program just works
  - [x] Bridge `wifi` service in encored (status, scan, join, forget, power) over nmcli in terse mode: one entry per network name with the strongest access point, band (2.4/5/6 GHz) and security in Mac words (WPA2/WPA3, WPA3, Enterprise, Enhanced Open...); joins run on a thread and report joining → connected / bad-password / not-found / unsupported / failed through `wifi.status`; new networks are written as 0600 NetworkManager keyfiles (exact byte-list SSID) and loaded, so passwords never reach a command line. Tested with recorded nmcli output (7 Rust tests) and end to end from the generated Mac-side calls against encored with `tests/fake-nmcli.sh` (in CI). Image gains nmcli and wpa_supplicant's D-Bus interface, without which NetworkManager cannot drive any Wi-Fi card (2026-12-19)
  - [ ] Wi-Fi standard per network (Wi-Fi 6/6E/7) in `wifi.scan` once NetworkManager exposes it, or from `iw`; 6 GHz already implies 6E or 7
  - [x] Enterprise (802.1X) joins (2026-12-22): networks marked Enterprise ask for a user name and password (Wi-Fi panel and Control Strip; `wifi.join_enterprise`): PEAP or TTLS with MSCHAPv2. "Verify the network's certificate" is on by default (the PC's certificate authorities, and the user name's domain when it is an address), because a network that is not checked can collect passwords by using the same name. The image's wpa_supplicant had no EAP at all and has it from now on. Checked on 9.2.2 with a stand-in nmcli (refused, then accepted, from the panel; refused from the strip); the image's NetworkManager reads the profile as meant. WEP stays refused, with the reason: it is broken, and a WEP router should be changed
  - [ ] A real Enterprise network: join, wrong password, own certificate authority (needs a way to add a certificate), TTLS with PAP
  - [ ] Check `wifi.*` on real NetworkManager with the owner's MT7922 and an Intel AX/BE card
  - [x] Control Strip module "EncoreOS Wi-Fi" (`os/wifi/strip`): signal in the strip, menu with Turn Wi-Fi Off/On, networks sorted by signal with EncoreOS's own fan+padlock icons, current one marked, Other Network..., password dialog with bullets, wrong-password notification; Mac OS Roman conversion of names. Our own code and glyphs (MacOS9-Airport-Extreme's module uses Apple's PICT bitmaps, so only its documented lessons are reused). Checked in Mac OS 9.2.2 under macrt with encored and the stand-in nmcli (2026-12-19)
  - [x] Wi-Fi module recovers when encored restarts while Mac OS runs; the "Not Available" seen first was the generated calls failing on any non-empty text field the caller passed NULL for (the module skips the address), now skipped as meant (bridge_gen). Checked under macrt: connected glyph, encored restarted with the radio idle, the cell redrew itself and the menu filled again (2026-12-19)
  - [x] Bridge driver: fail writes at once while a previous transmit is still outstanding (no 10 s waits with the Toolbox held); a flush control call to drop stale bytes (2026-12-21: writes give up after 2 s and fail at once while one is outstanding; reads give up after 0.5 s while the host is quiet, as QEMU drops what is sent with nothing connected, which was the real cause of the long stalls; flush is control call 0x4246, called by wm_done after a failed call. Checked on 9.2.2: Mac OS held about 90 s → under 18 s without encored, and programs work once encored starts)
  - [x] Put "EncoreOS Wi-Fi" in Control Strip Modules at first start, with the other pre-placed Mac programs (buildroot workflow; 2026-12-19)
  - [x] Wi-Fi control panel (`os/wifi/panel`, Control Panels:Wi-Fi, pre-placed): status (connected network, signal in words, band, security, address), Turn Wi-Fi Off/On, the networks in range with icons, band and Connected/Saved/security, Join (double-click, Return), Forget (with a caution alert), Other Network..., Refresh (waits for a new scan); a failed join comes back as a stop alert. The join dialog, glyphs and Bridge connection are shared with the strip (`os/wifi/core/wifimac.c`); the strip now reports only failures of its own joins. Checked in Mac OS 9.2.2 under macrt with the stand-in nmcli (2026-12-19)
  - [x] Owner's first real-PC install (Acer Nitro 5, 2026-12-19, preview d62ff11): started in under 5 minutes, Apple's installer ran (about 5 minutes), USB mouse smooth, picture sharp. Follow-ups done the same day: laptop touchpads (I2C HID, PS/2 SMBus, pinctrl in the kernel; `touchpad` helper turning the pad into a mouse through libinput and uinput, started by udev), "Size of items" with an EDID-based automatic choice (the 15.6" 1080p panel gets 150%), Mac memory Automatic = 1 GB where the PC has it (was 512 MB), and an alert before the automatic install so the self-clicking installer is expected
  - [x] Restart and shut down the whole PC from Mac OS (owner, 2026-12-19): EncoreOS control panel, Startup, "Restart the PC..." and "Shut Down the PC..." (caution alert first); encored's system service leaves word in /run/encoreos/after-mac, Mac OS shuts down cleanly, the session then reboots or powers off. Special > Shut Down still turns the PC off and Special > Restart restarts Mac OS alone. Checked under macrt: alert, word left ("reboot"), Mac OS shut down (2026-12-19)
- [x] Owner's second real-PC session (installed Mac OS, 2026-12-19): starts in 2-3 minutes; windows drag and scroll smoothly (standard display); memory setting works; Restart quick; Shut Down powers off; Windows key + Q quits. Found: no sound, PC disks not shown, ATI graphics start at 640x480 before switching, window outlines leave trails on ATI
  - [x] No sound: macrt asked for PipeWire, but nothing started a PipeWire (no user login exists). PipeWire and WirePlumber now run as system services (WirePlumber's logind/D-Bus features off, as they need a desktop login) and the session points macrt at /run/pipewire (2026-12-19; not yet run on hardware)
  - [x] "Save a Report to a USB Stick" (EncoreOS panel, Startup): encored writes hardware, drivers, logs and settings to a new text file on the first free FAT/exFAT/NTFS USB stick, so problems on real PCs can be diagnosed without a shell (2026-12-19)
  - [x] PC disks on the desktop (2026-12-19): encored mounts the PC's partitions (NTFS through ntfs3, read-only when Windows left it hibernated or dirty; exFAT; FAT; ext4) under /run/encoreos-pc, never EFI, Microsoft reserved, recovery, swap, EncoreOS's own or a disk mounted by anything else; netatalk serves them over AFP on loopback only (guest = the `linux` user; metadata in xattrs, AppleDouble on FAT/exFAT) and is reloaded, not restarted, when disks come and go. "EncoreOS Disks" (background-only, Extensions folder) mounts each volume as an AppleShare volume from 10.0.2.2 with no dialog, leaves alone what the user puts away, takes off what the PC no longer offers, and mounts everything again after a file-server restart. Checked on 9.2.2 with Ubuntu's netatalk 3.1: both volumes on the desktop at startup, opened, a folder made from the Finder. Chosen over a File System Manager plug-in on the 9P or block route: Mac OS has spoken AFP since 1985, netatalk is maintained, and nothing in Mac OS needs changing (decision log)
  - [x] Put Away of a USB stick or card ejects it (2026-12-20): EncoreOS Disks calls disks.eject when a removable volume leaves the desktop; encored unmounts the disk and has the kernel let go of it (device/delete, as udisks' power-off starts), refusing internal disks and disks with other volumes still shown; Mac OS then says "You can now remove the disk “NAME”." Checked: encored test with a stand-in USB stick (delete written, internal disk refused); the Mac side builds. Still to see with a real stick
  - [x] PC disks, housekeeping (2026-12-22): Mac OS no longer sees what Windows, macOS and Linux keep for themselves (paging and hibernation files, Recycle Bin, System Volume Information, boot files; `veto files`), and Windows gets the Mac's "Network Trash Folder", "TheVolumeSettingsFolder" and "Temporary Items" with the hidden attribute (ioctl on FAT/exFAT, system.ntfs_attrib on ntfs3). Checked in the image with an NTFS and a FAT32 stick: attributes read back, and an AFP listing shows only the person's folders. exFAT not tried
  - [x] A saved Wi-Fi network whose password was changed asks for the new one at the next Join (panel and strip; 2026-12-22, panel checked on 9.2.2)
  - [ ] PC disks: a hard-disk or Windows-style volume icon instead of netatalk's; the "._" files on FAT and exFAT hidden from Windows; hotplug without polling (udev → encored)
  - [ ] PC disks: check on the Nitro 5 (NTFS with Fast Startup on → read-only; a USB stick appearing and going)
  - [x] Owner's third session (2026-12-19, preview-20261220-662c155): sound works; Wi-Fi joins; memory 1 GB; automatic "Size of items" right; ATI window dragging clean; PC restart from the EncoreOS panel works. Asked for: a way to see the Wi-Fi password while typing; Full web pages that fill a wider window; Full web clicks that sometimes said "Unable to find map" or went to another page; PC restart/shut down somewhere more visible than a control panel; a boot picker for multi-boot PCs; downloads through the browser; Infinite Mac's Infinite HD software library
  - [x] Wi-Fi join dialog: "Show password" checkbox (field shows the typed text or bullets, TextEdit record updated too); checked on 9.2.2 (2026-12-19)
  - [x] Full web: WRP patch keeps the last 32 image maps across captures (a page shown after another capture, e.g. a redirect fetched twice, still clicks right; reproduced "Unable to find map" with a page fetched twice, fixed); a file typed as an address downloads cleanly (net::ERR_ABORTED from the download no longer printed before the file); clicked downloads already worked (checked with a .sit through the proxy). Pages are rendered as wide as a window filling the Mac screen (session writes WRP_GEOM) (2026-12-19)
  - [x] PC restart, shut down and other systems always at hand: "EncoreOS Power" Control Strip module (power symbol): Sleep, Restart…, Shut Down…, "Restart into <system>…" for each other system, "Start Up With:" the default (choosing one makes it the default). encored `boot` service reads the firmware's boot list (UEFI Boot####/BootOrder/BootCurrent; network, setup, shell and inactive entries left out, never removed), sets BootNext for one start or moves an entry to the front of BootOrder (efivarfs immutable flag lifted by ioctl); Restart into sets BootNext, then Mac OS shuts down normally and the session restarts the PC. wm_alert: a Control-Strip-safe alert (StandardAlert drew no text there). Checked on 9.2.2 with a stand-in UEFI list (Windows, network, EncoreOS, ubuntu): menu, default changed to ubuntu (BootOrder 4,0,1,3), Restart into ubuntu set BootNext 4 and shut Mac OS down for the restart (2026-12-19)
  - [x] BIOS PCs choose their system from Mac OS too (2026-12-20): GRUB's environment block on an installed EncoreOS's boot partition holds encoreos_default and encoreos_once (update.py bios-systems/bios-default/bios-next; encored's boot methods use them when there is no UEFI list); on a normal start GRUB starts Windows (ntldr /bootmgr) when that is the choice and bootmgr is found, else EncoreOS; once is cleared before use. Startup System and the Power module work unchanged. Windows is listed when the PC has an NTFS partition. Checked with iso/test-grubenv.sh (GRUB under SeaBIOS: once honoured then cleared, default Windows found and started) and the commands on a stand-in boot partition
  - [ ] Startup control panel, rest: a timed startup menu when EncoreOS has its own boot manager; detecting systems on disks that have no firmware entry; Linux systems on BIOS PCs
  - [x] Infinite HD on request (owner chose it, 2026-12-19): "Infinite HD: classic software from Infinite Mac" in the EncoreOS control panel (PC Disks); encored starts encoreos-infinite-hd.service (only with EncoreOS installed and ~2.3 GB free), which runs tools/encoreos/infinitehd.py: finds the current manifest through infinitemac.org's main script, downloads the 5,273 non-empty 256 KiB chunks of the 2000 MB HFS disk from /Disk with four workers, checks each against its BLAKE2b name, resumes after interruptions; status for disks.infinite_hd; EncoreOS Disks posts a notice when it is ready (with the credit); the session attaches it at the next Mac OS start as its own disk with snapshot=on (programs can save, discarded at the next start, as on the site). Live check: manifest found, first chunks downloaded and verified, volume name "Infinite HD"
  - [ ] Classic software library (owner, 2026-12-19: "everything [on Infinite Mac's Infinite HD] available for us"): Infinite Mac's code is Apache-2.0, but Infinite HD's contents are third-party software (most still under copyright, abandonware), so nothing of it goes into the repository or the images. Plan: (1) a "Software Library" in Mac OS built on Infinite Mac's open library metadata (titles, descriptions, screenshots, links to Macintosh Garden and other hosts) that downloads on the person's request and unpacks with what EncoreOS can ship; (2) an optional "Get Infinite HD" that fetches the disk on request from where Infinite Mac publishes it and mounts it like a PC disk, after asking Infinite Mac's author (bandwidth, terms); (3) downloads through Full web already work for single files (checked)
  - [x] Not needed (2026-12-21): Apple's own 9.2.2 install puts StuffIt Expander 6.0 on the disk from the person's disc (Applications (Mac OS 9):Internet Utilities:Aladdin Folder), seen on the test install. Was: unpacking .sit/.hqx/.bin/.cpt in Mac OS without shipping StuffIt Expander (reuse check: unar/libxad on the Linux side, results written as Mac files with forks through the AFP/metadata layer)
  - [ ] Full web: follow the browser window's width (IE gives no width to a proxy; EncoreOS Web/Archaic does), and a better pointer than the whole page being one link in IE
  - [ ] Full web video (YouTube): through a Linux browser in a Mac window, or WRP-side transcoding to a QuickTime movie for Mac OS 9's QuickTime Player
  - [x] After the driver takes the display over, the grey Happy Mac picture is drawn again on its device (2026-12-22, `encoreos-splash`, session `renew_splash`; seen under QEMU with bochs-drm)
  - [x] A Linux system set up in the live EncoreOS comes along when installing (2026-12-22): `setup.carry_tree` copies the Linux home and the Linux system through tar with owners, permissions, hard links (Flatpak's store) and attributes; left out whole, with a line saying so, when it does not fit (2 GB stay free). The home was copied before with every file owned by root, so Linux apps could not have written there. Checked with the Debian system set up in the image (901 MB): the copy is identical by rsync -HX with checksums. Then done in the image itself: whole-disk install on NVMe, then carry of Mac OS, home and Linux system; the same tar checksum on both sides
  - [x] The PC's firmware variables are mounted (sys-firmware-efi-efivars.mount, 2026-12-22): Buildroot builds systemd without EFI support, so nothing mounted them, and even with the driver built in EncoreOS Setup wrote no startup entry and Startup System saw no other system. Checked in the image with OVMF: whole-disk install on NVMe, "EncoreOS" first in BootOrder, started through it (BootCurrent). The smoke test starts the image as a UEFI PC now, installs on an empty disk and looks for the entry
  - [x] The image of 7edef19 passes the whole smoke test here (2026-12-22), and `linux-owner` repaired an installed disk with the numbers of an earlier image in it: home and Debian's user back to 1000, setuid programs untouched, a program run through linux-run wrote to its home
  - [ ] Sleep on UEFI PCs cannot be tried in QEMU: Ubuntu's ovmf 2024.02 crashes in its own code on the way back (exception 05 before any kernel runs; Ubuntu's kernel does not return either). The smoke test checks sleep as a BIOS PC; the owner's laptops are the check for UEFI
  - [x] Start from an SD/eMMC card (sdhci) with the storage drivers built in: the installed disk as a card, by BIOS (2026-12-22). Intel VMD cannot be tried in QEMU
  - [x] The Linux user's and native applications' numbers are fixed (users.table: 1000, 970), and `linux-owner` gives files on partitions from earlier images back to them, once (2026-12-22). They had moved between two images (107, then 108, which was the other's), so an update would have locked Linux apps out of their own files. tests/test_linux_owner.py
  - [ ] Everything that needed a driver module, on the owner's PCs with the first image after 2026-12-22: Wi-Fi, touchpad, GPU, wired network, Bluetooth (see Current state)
  - [ ] Touchpad still dead on the Nitro 5 (2026-12-22: images since 2026-12-20 loaded no module at all, the I2C HID driver included; look again with a newer one) (owner, 2026-12-19, second image): likely no I2C bus at all, since Intel laptops' I2C controllers are LPSS functions and the kernel had no LPSS driver; added MFD_INTEL_LPSS_PCI/ACPI, iDMA64 and more Intel pinctrl drivers; the problem report now lists input devices and the touchpad helper's status. Check on the next image
  - [ ] Pointer stopped at an invisible border after a resolution change (owner, 2026-12-19): classicvirtio patch 0009 scales to CrsrPin; drivers rebuilt; the owner uploads the new guest-drivers package, then check on the PC
  - [ ] Persistent NVRAM (PRAM): EncoreOS's firmware gives the NVRAM node read/seek/size but no write, and macrt formats the NVRAM afresh at every start, so nothing Mac OS keeps in PRAM survives. Tried 2026-12-19: a macrt "nvram=FILE" machine option (backing file, formatted once); Mac OS 9.2.2 wrote nothing to it through a volume change and Shut Down, as the firmware has no write path, so the option was not kept. Needs: firmware NVRAM write, then the macrt option, then check whether the ATI driver keeps its mode across starts 2026-12-22: the firmware can write the NVRAM by now, but Mac OS 9.2.2 on paravirt neither writes nor reads it once started: given an "APL,MacOS75" partition (where Linux finds XPRAM on NewWorld Macs) with a location in it, the partition was unchanged at the Finder and the location unused. Next suspect: the NVRAM driver Mac OS uses after start (an ndrv matched on the nvram node)
  - [x] Window-drag outline trails on the emulated R100: ATI's driver sends a fourth brush dword in CNTL_PAINT packets, which the decoder took for the first corner; macrt patch 0018. Reproduced and fixed in Mac OS 9.2.2 here (2026-12-19)
  - [ ] ATI Radeon: start Mac OS at the target size instead of 640x480 (ATI's driver ignores the EDID until EncoreOS Display switches it; see persistent NVRAM)
  - [ ] Touchpad helper: check on real touchpads (not testable in the build workspace: no uinput, no touchpad)
  - [x] Trackpad settings in the EncoreOS control panel (2026-12-20): new Trackpad section with tap to click (on), scrolling in the direction the fingers move (off, classic Mac behaviour) and tracking speed (slow, medium, fast); stored as trackpad-tap, trackpad-natural, trackpad-speed; encored applies them at once by restarting the touchpad helpers, which read them through libinput's tap, natural-scroll and acceleration settings
- [x] Wi-Fi preferred order (2026-12-21): Wi-Fi control panel, Preferred Networks...: the saved networks, in range or not, in the order they are joined when several are in range, with Move Up and Move Down. encored `wifi.saved` and `wifi.prefer` keep the order as NetworkManager `connection.autoconnect-priority` values (N-1 .. 0, touching only profiles whose value changes; unset profiles keep NetworkManager's order). Checked on 9.2.2 with a fake nmcli: two Move Ups put the third network first, the order was still there after a Mac OS restart
- [x] Wi-Fi hidden networks: Other Network... in the panel and the Control Strip joins with `hidden=1`, written to the keyfile (done with the panel and strip, 2026-12-19; ticked 2026-12-21)
- [x] Wi-Fi captive portals (2026-12-21): NetworkManager's connectivity check is on in the image (libcurl selected so buildroot builds it with -Dconcheck; `/etc/NetworkManager/conf.d/20-encoreos-connectivity.conf`, GNOME's nmcheck server, every 5 minutes; decision logged). encored `wifi.portal` reports NetworkManager's `portal` connectivity and the address to open. The Wi-Fi control panel then says "NAME needs you to sign in" and shows Sign In..., which opens the address in the browser chosen in the Internet control panel (Internet Config: ICFindConfigFile, then ICLaunchURL; without ICFindConfigFile it returned -37); a portal redirects that request to its page. A failure says what to open by hand. Checked on 9.2.2 with a fake nmcli reporting a portal: status and button shown; Sign In... opened Internet Explorer on the check address, which loaded over the network
  - [x] Control Strip: 'Sign In to "NAME"...' in the EncoreOS Wi-Fi menu behind a portal, opening the same page (2026-12-21; `wm_open_url` in os/wifi/core/wifiurl.c, shared with the panel). Checked on 9.2.2: the item appears with a portal, opens Internet Explorer on the address, and is gone with full connectivity
  - [ ] Captive portals on real hardware (a phone hotspot with a portal, or a hotel/café network)
- [ ] **Gate:** Classilla browses; an OpenGL game runs accelerated

### M8 Native Toolbox overlay
- [x] Hypercall: Mac OS 9 code calls native x86-64 code in macrt through one reserved instruction (macrt patch 0015, `docs/design/hypercall.md`): 32 ns per call; built-in CRC-32/memmove/memset/lookup; native modules (`host/native`, ABI 1) loaded from /usr/lib/encoreos/native; firmware advertises it in the device tree; Mac library `guest/hypercall`. Proof in Mac OS 9.2.2 with every answer checked against PowerPC code: CRC-32 of 8 MB 61x faster, copies 2.8x, demo.hostinfo writes the PC's uname into a Mac buffer (2026-12-19)
- [ ] Hypercall test in CI (oracle run of guest/hypercall/test on macrt)
- [ ] Bridge doorbell over the hypercall for small synchronous Bridge calls; measure against the virtio round trip
- [ ] First Toolbox overlay through the hypercall: BlockMove/BlockMoveData (an extension patching the trap), checked bit-for-bit by the probes and measured (rule 7)
- [ ] Hot-path profiling; first overlays (QuickDraw blits, regions, text, Memory Manager)
- [ ] **Gate:** overlays pass their probes and speed up benchmark apps

### M9 Linux app integration
- [ ] Looking native (`seamless-linux-apps.md`, "Looking native", owner 2026-12-19): logical size = Mac size (font DPI 72, Mac font sizes), drawn at the monitor's resolution through the Wayland output scale = "Size of items", composited in macrt's output stage in physical pixels; libre fonts metric-matched to Charcoal/Geneva/Monaco, smoothing from Appearance; Platinum GTK 3/4 and Qt themes drawn to Mac OS 9's control metrics, colours from Appearance; Mac cursors and alert sound
- [ ] Wayland window server (`host/windowserver`, encore-ws; a separate process rather than inside `macrt`, see decision log):
  - [x] wlroots 0.20 headless compositor: one output per toplevel and per popup, cropped to the window geometry (CSD shadows cut away), scaled by "Size of items"; frames copied to shared memory with damage rectangles; line protocol for windows, titles, app ids, sizes, cursors and requests; pointer, buttons, scroll, keys, focus, resize, close; server-side decorations requested (xdg-decoration and KDE); popup placement kept on the Mac screen. Checked with gtk3-demo at 100% and 150%: list clicks, arrow keys, focus (active title), the Run button opening a second app (SSD, menu bar) and its Application menu as a popup window (2026-12-19)
  - [x] Xwayland (2026-12-20): X11-only apps run under Xwayland (wlroots, started on first use; DISPLAY set for everything encore-ws starts; the socket shared into the Linux system). Normal X windows are Mac document windows, override-redirect ones (menus, lists, tooltips) popups of their window, announced again once X places them; normal windows are moved in X's root to where the Mac shows them so menus land beside them; 1x1 helper windows are not shown. Checked in the dev container: xterm (drawn, typing), GTK forced to X11 (toplevel with its class; a combo box list as a popup at the right offset); `tests/x11-smoke.sh`. Image: Buildroot's Xwayland (BR2_PACKAGE_WLROOTS_XWAYLAND)
  - [x] xterm's pop-up menus at the right place and size (2026-12-20): X's root window took the size of the largest per-window output (as tall as the tallest Linux window), so Xaw menus wrapped into a row of columns and were pushed to the root's edge; encore-ws now adds an undrawn output of the Mac screen's size when it learns it, so the root is the Mac screen. xterm's Ctrl-click menu: 218x444 under the pointer (was 3569x57 at the left edge). X clients started before the screen size is known still see the old root size (Xlib keeps it)
  - [x] Dialogs as movable modal windows (2026-12-20): encore-ws reports "dialog ID PARENT" for toplevels with a parent (xdg set_parent; X11 transient-for), also on "hello"; Linux Windows makes such a window again as a movable modal one (no size box) and shows it centred over its window. Old Mac sides ignore the event. Checked: GTK dialog on Wayland and X11 reported in the container; on 9.2.2 a GTK "Save changes before closing?" dialog came up in a movable modal frame over its window
  - [x] Buildroot package and session start: `encore-ws` package (wlroots 0.20 from Buildroot, its pixman renderer), `encoreos-linux-apps.service` running it as the locked `linux` user (home /var/lib/encoreos/linux-home, sockets in /run/encoreos-linux), started by the session with the scale = monitor pixels per Mac pixel and restarted only when that changes; macrt and encored pointed at its sockets; the foot terminal as the first Linux app; "Linux Windows" in Startup Items, handing the front to the Finder until a Linux window opens (2026-12-19)
  - [x] Starting apps from Mac OS: `linux.apps` lists installed apps (desktop entries of Type=Application that are shown, the Linux user's first, then system and Flatpak; ID and name), "launch ID" makes encore-ws run that entry's Exec= (IDs only, never commands; field codes dropped; children reaped without SIG_IGN, which apps inherit); the Applications menu in Linux Windows lists them and reports one that cannot start. Checked on 9.2.2: Widget Factory started from the menu, a text field took "Hello Mac" with Shift and space (2026-12-19)
  - [x] Getting Linux apps from Mac OS (owner request 2026-12-19): "Get Linux Apps…" (Applications and File menus of Linux Windows) searches Flathub (`linux.search`), installs or removes in the background (`linux.install`/`remove`, one job at a time, progress from `linux.job`), and tells the person through the Notification Manager when it is done; the Applications menu is reloaded. The first install sets up the Linux system: Debian 13 from linuxcontainers.org (SHA-256 checked) with Flatpak and Flathub, run with bubblewrap (`tools/encoreos/linuxsystem.py`, `linux-run`); encore-ws starts apps exported from it inside it (`ENCORE_WS_SYSROOT`/`SYSRUN`, Flatpak `@@` tokens dropped). Checked: Flathub search live; Firefox from Flathub drawn by encore-ws in the Debian prototype (2026-12-19)
  - [x] A proper terminal: "Terminal" (foot) in the Applications menu runs bash in the Debian system once it is set up, BusyBox sh before (2026-12-19)
  - [ ] Check Get Linux Apps on the next image: first-time set-up time, progress, a Flathub app opening from the Applications menu
  - [x] Installing with apt from the Terminal (2026-12-22): `sudo` in the Linux system (rootfs usr/lib/encoreos/linux/sudo.py, bound over Debian's) hands its command to encored, Mac OS asks the person (Linux Windows, "Allow the Linux command ... to run as administrator?"), and it runs as root of the Linux system only (host/encored/src/linuxroot.rs). Checked as the real `linux` user in a Debian 13 root against 9.2.2: apt-get installs a package, sudo -i, pipes, exit codes, Control-C, closing the terminal, a write to /proc/sys and a device node refused. The same evening a Flathub app (Vim, with its runtime) was installed there and run as that user through linux-run
  - [x] Linux apps start as the `linux` user (2026-12-22): linux-run made mount points in the system's own /run, which only root may; every start failed with "Can't mkdir /run/user". Earlier checks had run as root. /run is a fresh tmpfs now
  - [x] Linux apps' storage (2026-12-20): Get Linux Apps shows how much the Linux system and its apps use (`linux.storage`) and has "Remove Linux System…" (caution alert, Cancel the default) which closes open Linux apps and removes Debian, Flatpak and every app in the background (`linux.remove_system`), keeping the Linux user's files. Checked on 9.2.2 with a stand-in 300 MB system: size shown, removed, status reported
  - [x] Clipboard, text, both ways (2026-12-20): a Linux app's copy is read by encore-ws at once and put on the Mac clipboard (`clip` event, `linux.clip_get`), so it can be pasted in any Mac program even after the app quits; text copied in Mac OS becomes the Linux selection when Linux Windows comes to the front (`linux.clip_set`, a seat data source offering UTF-8 text). Line breaks and Mac OS Roman converted, 64 KB at most. Checked on 9.2.2 with wl-copy/wl-paste: Linux text (accents, an em dash) in the Finder's clipboard window, Stickies text pasted in Linux; `host/windowserver/tests/clip-smoke.sh`
  - [ ] Drag and drop through the seat; styled text, pictures and files on the clipboard (see the clipboard task)
  - [ ] Zero-copy frames: dmabuf to macrt's GPU output instead of a CPU copy; direct scan-out for windows without CSD
  - [ ] Cursor shapes → Mac cursors; app cursor images
- [ ] Proxy windows: Apple WDEF frames, visRgn clipping, focus, input
  - [x] First version, end to end (2026-12-19): "Linux Windows" Mac app (`os/linuxapps`) makes a Platinum document window per Linux toplevel and a plain box per popup, titles from the app (UTF-8 → Mac OS Roman), sizes from the window server, cascaded placement; drag, grow, zoom, close box, Command-W/Q; focus on activation and suspend/resume; pointer, buttons (Control-click = right), keys with Command as Control and Option as Alt. encored `linux` service relays encore-ws's protocol (poll/send); frames go straight from encore-ws to macrt. macrt patch 0019 composites: content painted in a key colour by Mac OS, Linux pixels drawn under the Mac screen at output resolution, key transparent, so Mac windows, menus, notices and the Control Strip cover Linux windows exactly. Checked with gtk3-demo on 9.2.2: content shown in the Mac window, title follows the app, clicks select rows, arrow keys move the selection, the content follows a dragged window, the Control Strip and a notice draw over it
  - [x] Popups no longer deactivate their window (2026-12-20): shown with ShowHide, which leaves the highlighting alone, and passed over when finding the front window for the keyboard; a GTK menu now opens with its window's title bar and menu bar staying active, and choosing an item works. (The Mac OS 8.5 floating classes were tried first: CreateNewWindow refuses the help class on 9.2.2 with -5605)
  - [x] Popups move with their window (2026-12-20): Place() moves a toplevel's open popups by the same offset; checked on 9.2.2 by dragging a gtk3-demo window with its Application menu open
  - [x] Size box drawn over the content's bottom-right corner (only the box, clipped, so no scroll-bar lines cross the app), redrawn on activation; dragging it resizes the Linux window (2026-12-20). Live resizing is not Mac OS 9 behaviour (it drags an outline), so it stays as is
  - [ ] Check at 150 % and 200 % on a real high-DPI panel (Linux pixels 1:1, Mac pixels scaled)
  - [x] Key presses in quick succession: checked again on 9.2.2 (2026-12-20): 26 letters at 20 ms each, then ten Left arrows and Shift-X, all arrived in a GTK text view in order ("…opXqrs…"); the earlier lost arrow is not reproducible
  - [x] Linux Windows had Retro68's default SIZE (cannot run in the background), so the window server's events were taken in only while it was in front; now its own SIZE (background and foreground, suspend/resume events, high-level events, 2 MB), MaxApplZone at start, and the front check on idle passes too (2026-12-20)
  - [x] A window whose toplevel role is destroyed before its surface (wl-clipboard does this) crashed encore-ws on a wlroots assertion; the role's listeners are now removed with the role (2026-12-20)
  - [ ] The movable alert's title bar shows pink stripes on the Radeon (Linux Windows' launch alert; same with and without patch 0020). Traced: Mac OS itself asks the card for 0xFFCCCC fills there, so it is likely the disk's Appearance colour setting, not macrt; compare with the VGA display and a real Mac
  - [x] Linux Windows called the Bridge (the app list) from inside the poll callback while the poll's reply was still being read from the same buffer, so events after a "hello" in one reply were lost (no windows after a Mac OS restart); the call now waits until the poll is done (2026-12-20)
  - [x] "hello" from the Mac side replays every window and the Linux clipboard, so Mac OS restarting while encored and encore-ws run on picks everything up again (2026-12-20)
  - [x] Thousands of colours or fewer: Linux Windows switches the main screen to millions (HasDepth/SetDepth) when a Linux window opens, as games switch depth. Checked on 9.2.2: set Thousands from the Control Strip, opened gtk3-demo's Pickers, the screen went back to millions and the window showed (2026-12-20)
  - [x] Mouse wheel (2026-12-20): macrt patch 0021 sends the PC mouse's wheel over a visible Linux window to encore-ws ("axis DX DY" on the display socket, the only command it takes from there); elsewhere it reaches Mac OS as before. Checked: gtk3-demo's list scrolls from the display socket; the macrt side builds, untested with a real wheel (SDL offscreen has none)
  - [x] Cursor shapes from the app as Mac OS theme cursors (I-beam, pointing hand, open/closed hand, watch, cross, plus, left-right resize; hidden for "none"), only over the app's content while Linux Windows is in front (2026-12-20). Checked with gtk3-demo: the I-beam over its text view. Apps that send a cursor image instead of a name show the arrow
  - [ ] Cursor images (apps' and games' own cursors) as Mac colour cursors
  - [ ] One Mac process per Linux app (menus, Application menu, Command-Tab), replacing the single "Linux Windows" app
- [x] Stub applications in `Applications (Linux)` (2026-12-20): Linux Windows writes an application icon for each installed Linux app into "Applications (Linux)" on the startup disk (one per pass of its event loop): the stub program (os/linuxapps/stub, carried inside Linux Windows as 'STUB' 128 and written out as the data fork, with Linux Windows' own 'cfrg' and 'SIZE'), the app's name, its desktop ID in 'STR ' 128 and its classic icon from icons.for_app as a custom icon ('icns' -16455, kHasCustomIcon). Opened, the stub sends Linux Windows 'EnLW'/'lnch' and quits; the app starts in a Mac window. Existing icons are left as the person arranged them. Checked on 9.2.2: the folder appeared with "XTerm" (generic classic icon with the penguin badge), and double-clicking it opened xterm in a Mac window
- [x] Icons of uninstalled Linux apps are removed from "Applications (Linux)" (2026-12-20; by the ID in each stub, only when the app list came from the PC; other files and moved stubs left alone). Checked on 9.2.2: with xterm's entry replaced by "Text Editor", the folder held "Text Editor" and no "XTerm" after the next start
- [x] A Linux app is its own process in Mac OS (2026-12-20): its Finder icon stays running while the app has windows (asks Linux Windows 'runs' every second; up to 30 s for the app to start), so it is in the Application menu and Command-Tab with its name and icon; choosing it there brings the app's windows forward ('frnt'); its Quit (File menu, Command-Q, Shut Down) asks the app's windows to close ('quit'). Windows are matched to the app by app_id/class: the desktop ID itself, or its last part, case ignored. Existing icons get the newer stub code when Linux Windows carries one. Checked on 9.2.2: XTerm opened from the Finder appeared in the Applications palette, choosing it brought the xterm window in front of the Finder, and closing the window removed it
- [ ] Apps chosen from Linux Windows' Applications menu through their Finder icon: with LaunchApplication the icon's first Apple event to Linux Windows failed with memFullErr (now retried); with the Finder opening the icon ('odoc') the app starts but the icon's process leaves at once, while opened by the person from the Finder it stays (tests on 9.2.2, 2026-12-20). The menu starts apps directly until that is understood; OpenStub (Finder 'odoc') kept
- [x] Renamed icons are found by their desktop ID (2026-12-20): no second icon is written for a renamed one; its code is still kept up to date. Checked on 9.2.2: "XTerm" renamed "My Terminal" stayed the only icon after a restart, and opened xterm as "My Terminal" in the Application menu
- [x] Linux apps whose app_id does not match their desktop ID (2026-12-21): encored turns the name a window gives (app_id, X11 class) into the installed app's desktop ID before Mac OS sees it: the ID, StartupWMClass, the ID's last part, then the program Exec runs. Unit tests cover Debian names, Flatpak `--command` and wrappers; not yet seen with real apps on the image
- [ ] Linux apps' Finder icons that were moved are found by their ID
- [ ] Clipboard bridge (text, styled text, pictures, file references, both ways); file-chooser portal → Navigation Services
  - [x] Plain text both ways (2026-12-20, see Linux apps above)
  - [ ] Styled text (styl ↔ text/html or RTF), pictures (PICT ↔ PNG), file references
- [ ] Seamless Linux apps (rule 9, `docs/design/seamless-linux-apps.md`, owner requirement 2026-12-18):
  - [ ] One set of files: the user's Mac volume is the Linux apps' home; live Finder updates; lossless name translation; no `._`/escaped names shown
  - [ ] Kinds and opening: MIME ↔ type/creator, one shared "open with" binding for Mac and Linux documents
  - [ ] Drag and drop between the Finder, Mac apps and Linux apps (files, text, pictures)
  - [ ] Menus in the Mac menu bar (DBusMenu; generated File/Edit menus otherwise) — required, no longer a stretch goal. Done 2026-12-20: a generated Edit menu (Undo, Cut, Copy, Paste, Clear, Select All with their Command keys) that sends the focused Linux app its own shortcuts (Control-Z/X/C/V/A, Delete); checked on 9.2.2 with a GTK entry (Select All then typing replaced the text; Select All then Clear emptied it; Select All, Copy, then Paste at the end doubled "abc" to "abcabc"). Also a generated File menu (New, Open…, Close, Save, Save As…, Print…, Get Linux Apps…, Quit) whose app items are the app's shortcuts (Control-N, O, S, Shift-Control-S, P), shown on 9.2.2. Still: the app's own menus through DBusMenu
  - [ ] Keyboard: Command as the app's Ctrl for shortcuts, Option as Alt, Mac layout and dead keys in Linux apps
  - [x] "Unexpectedly quit" alert when a Linux app crashes (2026-12-20): encore-ws remembers the apps it launched and reports "crashed ID SIGNAL" for a fatal signal (segmentation fault, bus error, illegal instruction, arithmetic error, abort; through the Linux system's wrapper they arrive as exit status 128 + signal); Linux Windows shows Mac OS's own wording, "The application “NAME” has unexpectedly quit, because an error of type N occurred." (SIGSEGV 1, SIGBUS 2, SIGILL 3, SIGFPE 4, else 10). Checked: tests/crash-smoke.sh; on 9.2.2 a launched app killed by SIGSEGV brought up the alert
  - [ ] Process Manager presence: Application menu, Command-Tab, About This Computer, Force Quit
  - [x] Shut Down and Restart ask Linux apps to close and wait for them (2026-12-20): Linux Windows answers Quit only when its Linux windows are gone (AESuspendTheCurrentEvent), so an app can ask about unsaved work in its Mac window; after 30 s with windows still open the Quit is answered "cancelled" and the shut-down stops, as when a Mac app's Save dialog is cancelled. Checked on 9.2.2: an app refusing to close stopped Shut Down after 30 s with Mac OS still usable; with an xterm, Mac OS shut down after about 10 s
  - [ ] Required Apple events (open app, open documents, print) for Linux apps
  - [ ] One Trash, one set of mounted volumes (eject for both), one set of printers and fonts
  - [x] Notifications as Mac notices (2026-12-20): notifyd.py is the freedesktop notification server in each Linux app's D-Bus session (linux-run starts it; Flatpak apps reach it directly or through the portal); each notification is spooled as one file, encored passes it in linux.poll ("notify APP TAB SUMMARY TAB BODY"; three at a time, a flood trimmed to the newest ten), and Linux Windows shows it with the Notification Manager ("Firefox: Download finished" and the body, Mac OS Roman), silently, the Application menu marked. The Linux system gets python3-dbus and python3-gi (also added to systems set up earlier, at the next app install). Checked: notifyd with notify-send (markup and entities removed, transient ones skipped); on 9.2.2 Mac OS 9's floating notice showed "Firefox: Download finished / résumé.pdf was saved in Downloads"
  - [ ] Linux sound follows the Sound control panel; notification actions (buttons) and replies
  - [ ] Fluidity budgets measured on the release PCs (window 0.3 s, drag at refresh rate, clipboard < 100 ms)
- [ ] Repertoire (Flathub browse, install, update, remove, permissions)
- [ ] Platinum GTK and Qt themes
- [ ] Classic icon families for Linux apps: curated overrides (licence-checked), else automatic conversion of the app's own icon at install (32/16/48, system palette, masks, shadow; logo unchanged), else EncoreOS generic icons
  - [x] The converter: `encoreos icon convert ICON OUT.icns [--preview P.png]` (`tools/encoreos/icons`) — PNG/ICO/SVG to an 'icns' family with 48/32/16 32-bit + 8-bit masks, 8-bit icl8/ics8 in the computed Mac OS default palette (ordered dither), ICN#/ics#, classic drop shadow outside the artwork; checked on the QEMU, LibreOffice Writer and gVim icons (2026-12-18)
  - [x] Finding the app's own icon and caching the result: `encoreos icon app APP OUT.icns [--cache DIR]` (`tools/encoreos/icons/lookup.py`) — desktop ID or .desktop file → Icon= → hicolor (scalable SVG, else largest PNG) or pixmaps across XDG and Flatpak export dirs; cache keyed by the icon's hash and converter version; anything missing or unreadable gives the generic application icon, never the original. Checked on LibreOffice Writer (SVG) (2026-12-18)
  - [ ] Hook the converter into `encored`'s app install (Flatpak/AppStream icon lookup, cache on the Finder stub): automatic for every app, at install and at startup for existing apps; the app's own icon is never shown (generic classic icon until conversion is done) — owner requirement 2026-12-18
  - [x] "Use classic icons for Linux applications" switch (on by default) in the new EncoreOS control panel (`os/controlpanel`), saved to "EncoreOS Preferences" (2026-12-18)
  - [x] EncoreOS control panel reorganised like Mac OS 9's Sound panel (sections on the left): Mac OS (Memory, Processor, Translation, Multiprocessing), Display, Network, PC Disks, Linux Apps (classic icons, penguin badge), Startup; pop-up menus and checkboxes, "Restart Now" lit when a setting needs a restart. Checked on 9.2.2: sections switch, Memory set to 1 GB, Restart Now restarts Mac OS, the preferences file holds every key (2026-12-18)
  - [x] Machine settings applied at start: `encoreos settings DISK` reads EncoreOS Preferences from the Mac disk (own HFS/HFS+ reader) and `encoreos launch DISK` starts Mac OS on paravirt with them (memory clamped to 128–1536 MB and half the PC's RAM; G4/G3; NAT network). Checked: Memory set to 1 GB in the panel → About This Computer shows Built-in Memory 1 GB (2026-12-18)
  - [ ] `encored` takes this over (reads over the Bridge, applies display/disks/icons at once); translation and MP options in macrt; bridged networking
  - [ ] `encored` reads the switch and swaps the stubs' icons at once
  - [x] Penguin badge marking Linux programs (owner request): original penguin drawn by `tools/encoreos/icons/badge.py`, bottom right at every size and depth, on converted and generic icons alike; on by default, `--no-badge` / `linux_badge=False`, cache keyed separately (2026-12-18)
  - [x] "Mark Linux applications with a penguin badge" switch in the EncoreOS control panel (2026-12-18)
  - [ ] Get Info Kind "Linux application"
  - [ ] Linux programs as Finder application icons (`Applications (Linux)`) and in the Application menu with their badged small icon
- [ ] Reuse check: free classic-Mac-style icon themes without Apple artwork
- [ ] Draw the generic classic icon set (application, documents by MIME type, folders) and the first curated overrides
  - [x] First generic set, original drawing: application (Platinum window with a gear), document, folder (`encoreos icon generic OUT_DIR`, all sizes and depths through the converter) (2026-12-18)
  - [ ] Documents by MIME type; curated overrides
- [ ] Full hardware for Linux programs (`docs/design/native-performance.md`, owner requirement 2026-12-18): all cores and the full instruction set, all RAM beyond the Mac's fixed allotment, GPU through Mesa/vendor drivers with zero-copy windows; `macrt` in its own cgroup with a normal weight, never pinning cores away
  - [ ] Release benchmark: CPU (all cores), memory, Vulkan in a window and full screen, disk — within 5% of plain Linux with the Mac running
- [ ] **Gate:** Firefox from Flathub runs in a Platinum window with copy and paste to SimpleText


### Final: independent review and polish
- [ ] When the roadmap is complete: the three-reviewer audit, consolidation, low-risk polish and Claude's verification pass in `docs/final-review.md` (owner request 2026-12-18); prerequisites (image, evidence, screenshots) prepared the day before

### M10 System apps and new control panels
- [x] About EncoreOS (owner request 2026-12-19): the real PC (encored system.about: computer, processor, memory, graphics, display, storage, network, battery, firmware, versions), "Created by Techniix", the philosophy and credits; in the Apple menu. Checked on 9.2.2 under macrt (2026-12-20)
- [x] PC Monitor (owner request 2026-12-19): the real PC's processor (graph and per core), memory, network, disks, busiest programs, uptime and temperature, once a second (encored system.monitor). Checked on 9.2.2 (2026-12-20)
- [x] Network Shares (owner request 2026-12-19): SMB servers (Bonjour and typed), AppleShare-style login (Guest / Registered User, remember password), choose shared folders; the PC mounts them (mount.cifs) and serves them over AFP with the PC's disks (encored netshares.rs; smbshares on libsmb2 7.0.0). Checked on 9.2.2 against Samba up to the list of shared folders (2026-12-20)
- [x] Software Library (owner request 2026-12-19): search the Macintosh Garden's catalogue (through Infinite Mac's public catalogue and caching proxy: the Garden's maintainer gave Infinite Mac the dump, and the Garden blocks direct automated downloads), see an item's description, systems and files, download one into the "Downloads" disk (served with the PC's disks); only Mac OS 9-compatible items (68K/PowerPC, System 6-9) are listed. tools/encoreos/library.py, encored library service, os/sysapps/library.c. Checked on 9.2.2: search "marathon", details, a 5.6 MB download through the proxy (2026-12-20)
  - [ ] Ask Mihai Parparita (Infinite Mac) before release whether EncoreOS may use the catalogue and proxy this way, or host a mirror of the index/details ourselves
- [x] EncoreOS Update (owner request 2026-12-19): new versions from GitHub releases (encoreos-update.tar, checked against SHA256SUMS), staged in /encoreos/next on the boot partition, tried once by GRUB (grubenv encoreos_try: next -> tried), kept by the session once Mac OS has run two minutes, otherwise the old system starts again and the app says the update was undone. tools/encoreos/update.py, encored system.update_*, os/sysapps/update.c; the image knows its version (/etc/encoreos-release). Checked: unit tests of stage/keep/undo and the bundle checks; the app on 9.2.2 (2026-12-20)
  - [ ] Try a real update between two CI images on a PC; signed bundles (minisign) in addition to the checksum
- [x] Restart a frozen Mac OS from the keyboard (owner request 2026-12-19): Control-Alt-Delete held 2 s or Control-Command(Windows/Alt)-Power resets Mac OS through QMP (zapkey); Mac OS checks its disk itself afterwards; Control-Alt-Delete never restarts the PC (ctrl-alt-del.target masked) (2026-12-20)
- [x] Web Browser (owner request 2026-12-19, "a real browser"): an app in the Apple menu that opens Firefox (Flathub) in Mac OS windows through Linux Windows, offering to install it the first time (2026-12-20)
- [x] EncoreOS's own programs in one folder (owner request 2026-12-20): PC Monitor, Network Shares, Software Library, EncoreOS Update, Web Browser and the EncoreOS Web folder go into "EncoreOS" at the top of the disk instead of the Apple menu or the disk's top level; About EncoreOS stays in the Apple menu; control panels, extensions, Control Strip modules and Startup Items stay where Mac OS needs them (`buildroot.yml`, `os/icons/icons.txt`, 2026-12-20)
- [x] An alias of the EncoreOS folder in the Apple menu, so the programs stay one menu away (2026-12-21: made by EncoreOS Disks at the first start with the Alias Manager (NewAlias, an 'alis' 0 resource, type 'fdrp', isAlias flag) rather than written at image build time; a marker in the Preferences folder makes it once, so an alias the person throws away stays away. Checked on 9.2.2: "EncoreOS ▸" in the Apple menu lists the folder; deleted, it is not made again)
- [x] EncoreOS Update: move the programs an older version put in the Apple menu into the EncoreOS folder (2026-12-21: EncoreOS Disks does it at every start, by creator (PC Monitor, Network Shares, Software Library, EncoreOS Update, Web Browser), from the Apple menu and the top of the disk; where the folder already has one of that name, the old copy goes to the Trash, never deleted. Checked on 9.2.2. A copy whose name is already in the Trash stays where it is)
  - [x] Platinum GTK theme for Linux apps (2026-12-20): B00merang Project's Mac OS 9 theme as EncoreOS-Platinum, copied by the session into the Linux user's ~/.themes, GTK_THEME for the window server's apps and the Linux system's, a Flatpak override so Flathub apps read it. Checked with gtk3-widget-factory under encore-ws
  - [ ] Firefox's own toolbar look on Mac OS 9 lines; video and sound checked on the image
- [x] Crash recovery (2026-12-20): when macrt stops unexpectedly twice within ten minutes, the session asks (Platinum alert on the PC's display) whether to start again or with extensions off (Shift through the firmware's startup keys, for one start); a single crash still just restarts. Shell-checked and session tests pass; not yet seen on a real crash loop
- [ ] Protecting Macintosh HD: snapshots before installs and updates (needs a copy-on-write data partition: btrfs or a qcow2 overlay), Disk First Aid after a crash, backups to a USB disk
- [ ] Other languages (`docs/design/languages.md`, owner request 2026-12-19)
  - [x] Discs in other languages recognised by the System's region code (macdisc prints it); Apple's installer is then left to the person with an explanation instead of being clicked through in English (2026-12-20)
  - [ ] Installer phrase tables per language with Tesseract language packs
  - [ ] EncoreOS's own strings in tables/`STR#` resources, chosen from the PC's and the Mac's language
  - [x] UTF-8 to the system script's encoding on non-Roman Mac OS (2026-12-20): wc_utf8_to_mac / wc_mac_to_utf8 use Apple's Text Encoding Converter, found at run time through the Code Fragment Manager, when the system script is not Roman; Roman systems keep the built-in table. Every Mac program that shows text from the PC gets it. Roman path checked on 9.2.2; not yet tried on a Japanese or other non-Roman Mac OS
  - [x] Linux apps in the Mac's language (2026-12-20): the session records the disc's region code at install (`mac-region`), `encoreos.maclocale` maps it to a locale (Inside Macintosh region codes; US English otherwise), the Linux system generates that locale and Flatpak fetches its translations (`set_language`, also for systems set up before), encore-ws and the apps get LANG (C.UTF-8 until the locale exists). Unit-tested; not yet tried with a localised disc
  - [ ] Keyboard layout chosen in Setup and set in Mac OS
  - [x] WS-Discovery (2026-12-20): Windows 10/11 PCs, which no longer announce themselves with NetBIOS, appear in Network Shares' server list (`host/encored/src/wsd.rs`: Probe to 239.255.255.250:3702, ProbeMatches' metadata address, WS-Transfer Get for the computer name). Checked against a stand-in responder over real multicast (`tests/wsd-responder.py`); not yet against a Windows PC
  - [x] Disconnect ejects the share's volume from the desktop first (by its Mac name; refused with an explanation while documents on it are open), so Mac OS is never left with a vanished server (2026-12-20; builds, not yet run against a mounted share)
  - [ ] Try mounting on the image (the sandbox kernel has no SMB client)
- [x] Encore Bridge schema (`bridge/schema.toml`) and `encored` skeleton (`host/encored`, Rust): length-prefixed CBOR over vsock or a Unix socket; `bridge.version`, `prefs.get/set` (known keys only, now vs at-restart), `icons.for_app` (classic icons with the switches); a test keeps dispatch and schema in step; CI `host.yml` (2026-12-18)
- [x] Bridge guest side: EncoreBridgeLib core (`guest/bridge`, TinyCBOR 7.1) and typed calls generated from the schema (`encoreos bridge-gen`); tested on Linux against a live encored (all methods, host errors), built for PowerPC with Retro68; CI checks the generated files and runs the test (2026-12-18)
- [x] Bridge transport on Mac OS 9: `.EncoreBridge` over a modern-only virtio console (`guest/virtio-bridge`; console rather than vsock: no vhost module needed). End to end on 9.2.2: the Bridge Test app called bridge.version, prefs.set/get and icons.for_app through EncoreBridgeLib and the driver to encored, and received LibreOffice Writer's classic icon (14,452 bytes) (2026-12-18)
- [x] The EncoreOS control panel sends each change to encored over the Bridge (prefs.set); checked on 9.2.2: Memory 1 GB and the badge switch reached encored at once (2026-12-18)
- [ ] Bridge: asynchronous calls, EncoreBridgeLib as a CFM shared library; the installer calling it; encored runs as the EncoreOS user with polkit per method; macrt adds the Bridge device and starts encored
- [ ] EncoreUIKit
- [ ] Backstage (hardware inspector)
- [ ] Prompter terminal: `encored` pty service, libvterm port, Scrap Manager copy/paste, AppleScript `do script`, Finder drop → path, admin via polkit, "Allow Prompter" switch
- [x] Wireless panel + Control Strip module: Wi-Fi panel and EncoreOS Wi-Fi (2026-12-19; ticked 2026-12-21)
- [x] Bluetooth panel (2026-12-21, `os/bluetooth/panel`; encored `bluetooth` service over bluetoothctl): devices with kind, state and battery; Pair (a code to type on a keyboard; a code to compare as an alert), Connect, Disconnect, Forget, on and off. Checked on 9.2.2 with a stand-in bluetoothctl. The image lacked bluetoothctl and BlueZ's keyboard, mouse, controller and audio plug-ins, so no Bluetooth device could have worked before; added, with the kernel's HIDP and UHID
  - [x] Bluetooth Control Strip module (2026-12-22, `os/bluetooth/strip`): on and off, paired devices with their battery, connecting and disconnecting, the control panel; its waves show whether Bluetooth is on. Checked on 9.2.2 with the stand-in adapter
  - [ ] A real adapter: keyboard, mouse, DualSense, headphones
- [x] **Bug:** joined Wi-Fi networks were forgotten at every restart of the PC: the system runs from memory and nothing kept NetworkManager's folder. `encoreos-keep-state` binds it and BlueZ's from the data partition before they start; EncoreOS Setup carries them to the installed system (2026-12-21; script tested in a mount namespace, to be seen on the image)
- [ ] Display Extras (HDR, VRR, refresh, scaling, colour temperature)
- [ ] Power panel + battery Control Strip module
- [x] Game Controllers (2026-12-20): Mac OS 9 control panel modelled on Renga's Gamepads: Controllers (live picture with the pad's own face buttons, use with Mac OS/Linux apps, dead zone, trigger point, A/B swap, rumble, battery), Keyboard Keys (per program, Mac and Linux apps), Mac OS & Linux (where each pad goes, front-window rule). Checked on 9.2.2 under macrt
- [ ] EncoreOS Update (A/B images) and EncoreOS panel
- [ ] Drivers control panel (like Linux Mint's Driver Manager): detect, show licence, install; offered by the Setup Assistant
- [ ] ZeroTier control panel and Control Strip module; Setup Assistant offers to join a network
- [ ] **Gate:** join Wi-Fi, pair a Bluetooth controller and turn on HDR without leaving Mac OS
- [ ] Everything reachable from Mac OS 9 (`docs/design/host-settings-map.md`, owner 2026-12-19), one task per row:
  - [x] Energy Saver made real (2026-12-21): EncoreOS Disks reads the sleep and display times through the Power Manager's own calls (GetSleepTimeout, GetDimmingTimeout), watches keys, clicks and the pointer, and asks encored for `power.idle_sleep` (not while a sound plays) and `power.display` (a laptop panel's light). Special > Sleep: Mac OS refuses with "until the case is closed" on this machine; the extension EncoreOS Sleep (os/power/sleep, 68k) recognises that notification by the system's own text, silences it and has the PC sleep instead. Checked on 9.2.2 with a stand-in systemctl and sysfs: the menu, a one-minute time, typing putting it off, display off and on
  - [x] Startup time (2026-12-22): "Start up daily at" in the EncoreOS control panel's Power section arms the PC's clock (`power-start-at`), as Energy Saver's own Schedule cannot be read without Apple's hardware. Checked on 9.2.2 against a stand-in clock
  - [ ] Energy Saver: display sleep on external monitors, a game controller counting as use; a real suspend and wake-up on the owner's PC
  - [x] encored `power` service: battery status from the kernel's power_supply class (no UPower; several batteries; energy or charge figures; mice and gamepads left out), health, cycles, time to empty or full, charge limit, profile; `power.sleep`; settings `power-lid`, `power-button`, `power-profile`, `power-charge-limit` checked and applied at once and at start (logind drop-in in /run, ACPI platform_profile and EPP, charge_control_end_threshold). The power key is left to Mac OS by default ("shut down" = Mac OS's own shut-down alert) so Mac OS never loses power under it (2026-12-19)
  - [x] Power section in the EncoreOS control panel (2026-12-20): Closing the lid (sleep, nothing, shut down), Power button (asks whether to shut down, as on a Mac; or sleep), Performance (quiet, balanced, highest), Charge battery to (100, 90, 80, 60 %), applied at once by encored's power service. Checked on 9.2.2: section shown, Performance set to Quiet reached the PC's settings
  - [x] "Power Settings…" in the battery Control Strip module's menu (2026-12-20): opens the EncoreOS control panel through the Finder (checked on 9.2.2 with a stand-in battery)
  - [x] It opens straight at the Power section (2026-12-20): the module leaves "Power" in "EncoreOS Panel Section" in the Preferences folder; the panel reads that note once, deletes it and shows that section (checked on 9.2.2)
  - [x] The power key brings up the shut-down alert (2026-12-21): Mac OS 9 does not show its own for a keyboard its ADB or USB software does not drive (keyDown 0x7F in four forms went to the Finder as typing), so the keyboard driver shows the key in KeyMap only (at least 260 ms), EncoreOS Disks looks five times a second and opens "EncoreOS Power Key" (os/sysapps/powerkey.c): Restart, Sleep, Cancel, Shut Down, with the Mac's keyboard shortcuts. Checked on 9.2.2 from QEMU's key event on: alert, Escape, Return shuts down and powers off. Needs the guest-drivers package of 2026-12-21 (second)
  - [x] Volume and mute keys (2026-12-21): the same way; EncoreOS Disks moves Mac OS's own output volume by a sixteenth (balance kept, a beep at the new level), Mute remembers the level. Checked on 9.2.2 with virtio-sound: the Control Strip's slider follows
  - [ ] Power button and volume keys on a real PC: that SDL passes the ACPI power button's key to macrt (it is an input device of its own, not a keyboard)
  - [x] Battery Control Strip module, EncoreOS's own drawing in the PowerBook spirit: fill, plug on mains, bolt when charging, red when low; percentage or time beside it (kept in `power-strip-show`); menu with charge, time, condition, display choice and Sleep; low-battery notices at 10 % and 5 %; left out on PCs without a battery. Checked on 9.2.2 with a stand-in laptop battery (ENCORED_SYSFS): 60 %, time 3:00, charging 2:00, 9 % red with the notice (2026-12-19)
  - [x] Mac OS's clock follows the PC's (2026-12-20): EncoreOS Disks (always running) compares it with `system.time` (local seconds since 1904) every 20 s and sets it when they differ by more than 5 s, so Mac OS is right again after the PC sleeps. Checked on 9.2.2: the Mac paused for 150 s showed 3:32, and 3:35 (the PC's time) within 30 s
  - [x] Brightness Control Strip module (2026-12-20): "EncoreOS Brightness" (a sun; Brightest, 85 … 25 %, Dimmest, the nearest level marked) sets the laptop's backlight through encored (power.brightness / power.set_brightness: /sys/class/backlight, firmware before platform before raw as systemd orders them, never below 5 %); not loaded on PCs without a backlight. Checked on 9.2.2 with a stand-in backlight at 50 %: 55 % marked, 85 % chosen wrote 16484 of 19393
  - [x] Brightness keys (2026-12-20): encored watches the input devices that have KEY_BRIGHTNESSDOWN/UP (read, not grabbed; looked for again every 30 s) and moves the backlight a tenth per press or repeat; left to the kernel when ACPI's own backlight is the one in use (video.brightness_switch_enabled). Unit-tested (events, key bitmaps, levels); still to try on a real laptop
  - [ ] External monitors' brightness (DDC/CI)
  - [ ] Monitors made real for several displays (arrangement, mirroring, rotation)
  - [x] Sound devices (2026-12-21): Control Strip module EncoreOS Sound Device (`os/sound/strip`) lists the PC's outputs and inputs and switches between them (encored `sound` service over wpctl); the choice is kept across restarts (WirePlumber had nowhere to write its state). Volume and mute keys done the same day. Checked on 9.2.2 with a stand-in wpctl
  - [ ] Apple's Sound panel listing the same devices in its Output and Input tabs; microphone level; real devices, Bluetooth headphones among them
  - [x] Wi-Fi strip and panel (2026-12-19), hidden networks through Other Network… in both; [ ] preferred order, captive portals
  - [x] Network (PC side), addresses: PC Network, a control panel after Apple's TCP/IP (2026-12-22): the PC's wired and Wi-Fi connections with state and speed, "Using DHCP" or "Manually", address, subnet mask, router, name servers (own ones with DHCP, too). `network.list/set/change` (network.rs): input checked with a reason in words, the change runs on beside Mac OS, settings the PC cannot connect with are taken back. Checked on 9.2.2 with a stand-in nmcli (wrong address, fixed address, refused, back to DHCP) and in the image with the real NetworkManager (fixed address, own name server, DHCP: addresses, routes and resolver as asked). The Wi-Fi rows are only seen with the stand-in
  - [x] VPN with WireGuard (2026-12-22): "VPN…" in PC Network adds one from its configuration file (any line ends; other files refused with a reason), switches it on and off, removes it; one that is on comes back at the next start. The private key goes to NetworkManager in a file only root can read and never on a command line. Checked on 9.2.2 with a stand-in nmcli (wrong file, add, on, remove) and import/remove with the image's NetworkManager
  - [ ] VPN: switch one on in an image with the WireGuard module (kernel option added 2026-12-22) and pass traffic through it, from Mac OS too
  - [ ] Network (PC side), rest: OpenVPN (NetworkManager plug-in, not in Buildroot); airplane mode and its key; IPv6 addresses shown
  - [x] Linux apps type with the Mac's keyboard layout (2026-12-20): Linux Windows reads the current layout ('KCHR' ID, Script Manager smScriptKeys of the key script) and sends "keymap LAYOUT[:VARIANT]" to encore-ws (Apple's IDs follow the region codes: French fr, British gb, German de, Swiss French ch:fr, Dvorak us:dvorak, ...), which compiles that XKB keymap for the seat, so Wayland and X11 apps both follow; again after a window-server restart. Checked on 9.2.2 with an xterm through Xwayland: U.S. typed "yw", Swiss French from the keyboard menu "zw", back to U.S. "yw"; tests/keymap-smoke.sh
  - [x] The Keyboard control panel's Key Repeat Rate and Delay Until Repeat apply to Linux apps (2026-12-20): Linux Windows reads KeyRepThresh/KeyThresh and sends "repeat RATE DELAY" (encore-ws: wlr_keyboard_set_repeat_info). Checked on 9.2.2 with an xterm: K held 1.5 s gave 12 characters with the default settings (400 ms, 10/s; wlroots' own default would give 23), 1 with Delay Until Repeat Off
  - [ ] Keyboard Extras: Fn keys, keyboard backlight; layouts of non-Roman scripts
  - [x] Trackpad panel (PowerBook style): tap to click, scroll direction, speed, two-finger click (2026-12-20: a Trackpad section of the EncoreOS control panel; two-finger click is always on through libinput's clickfinger)
  - [x] Date & Time made real (2026-12-20): Apple's own Date & Time control panel is the place. The PC's zone is given to Mac OS at start (EncoreOS Disks writes a MachineLocation from tzdata's zone1970.tab city and the zone's offset; Date & Time shows "Tokyo is a city in the current time zone"); a city chosen with Set Time Zone becomes the PC's zone (the city's own zone when it is one, else the nearest zone with that offset), Mac OS is told the zone's real offset today, and the Mac clock follows the PC's within 20 s. Kept as the time-zone setting, linked as /etc/localtime by encored and by the initramfs before systemd starts. Image: tzdata, systemd-timesyncd (network time on the PC; time-network=0 turns it off), RTC kept in local time (/etc/adjtime LOCAL). Checked on 9.2.2: PC Tokyo → Date & Time shows Tokyo; Vancouver chosen → America/Vancouver, Mac told UTC−7 (British Columbia's rule since 2026; Mac OS 9's list says −8)
  - [x] Date & Time: a time set by hand goes to the PC (2026-12-20): EncoreOS Disks notices the Mac clock moving apart from its own tick count (more than 10 s since the last look, and no time-zone change), and the PC takes that local time (clock_settime, hwclock) with network time turned off so it stays. Checked on 9.2.2: set two hours ahead in Date & Time, it stayed, and time-network=0 reached the PC
  - [x] Date & Time: "Use a Network Time Server" is the PC's network time (time-network, also "Set the clock over the Internet" in the EncoreOS control panel), both ways (EncoreOS Disks, FollowNetTime; 'pref' 1998 of Date & Time Preferences, found by comparing the file with the box on and off). Mac OS's own time client stays at "manually", so only the PC sets the clock. The place chosen in Mac OS is kept exactly (time-place) and given back at the next start: before, a city sharing its zone with a larger one was lost (Cupertino became Los Angeles), and Mac OS reported "Your Macintosh's time zone is not valid" for tzdata's coordinates. The time zone needs no question in EncoreOS Setup: Mac OS's Setup Assistant asks for a city at the first start and the PC follows it. All checked on 9.2.2 (2026-12-22): Chicago in the Assistant, Cupertino in the panel and after a restart, the box off and on from both sides, no error. Not checked: a summer date (daylight saving bit). Until a city has been chosen, the box is on and opening the panel shows that error, which is then true
  - [ ] Text/Numbers/Keyboard synced to the PC locale; input methods for Linux apps
  - [x] Printers (CUPS) through Mac OS's desktop printers (2026-12-21, see M7)
  - [ ] Scanners for Linux apps
  - [ ] Disks: PC disks in the Finder, eject, SMART health in Apple System Profiler, Drive Setup companion
  - [x] Startup Disk lists Windows and EncoreOS installs and sets the boot default (2026-12-20: "Startup System" in the Control Panels folder, laid out like Startup Disk: each system the firmware can start with a disk icon, its kind and the one running now; selecting one makes it the default at once (front of BootOrder); Restart… restarts into it through the Finder so documents are saved first; BIOS PCs get an explanation pointing to the Option-key chooser. Checked on 9.2.2 with a stand-in UEFI list: EncoreOS, Windows, ubuntu listed; selecting ubuntu gave BootOrder 4,3,0,1; Restart set BootNext 4 and Mac OS shut down)
  - [ ] EncoreOS Update: system images, firmware (fwupd), update indicator
  - [ ] Repertoire: Linux app permissions (files, camera, mic, network), storage; camera/mic in-use indicator
  - [ ] Notifications panel for Linux apps
  - [x] File Sharing made real for AppleShare clients (2026-12-22, `host/encored/src/macshare.rs`): while Apple's File Sharing is on with TCP/IP, port 548 of the PC's private addresses leads to Mac OS's own file server and Bonjour announces it; off closes it. Users and privileges are Mac OS's. Checked on 9.2.2: off, on, off from another address (server status; no full mount, as no AFP client is here)
  - [ ] The same folders over SMB for Windows and current Macs (Samba cannot see inside Mac OS's own disk: needs a shared folder both sides use)
  - [ ] Security panel: disk encryption, firewall, secure boot status
  - [ ] Apple System Profiler shows the PC (CPUs, memory, disks, PCI/USB, GPU, battery); Backstage for live details
  - [ ] Accessibility: CloseView and Easy Access made real; Orca for Linux apps
  - [x] Problem report to a USB stick; restart/shut down the PC from Mac OS (2026-12-19)

### M11 Native x86-64 apps
Design: [design/native-apps.md](design/native-apps.md); guide: [native-sdk.md](native-sdk.md).
- [x] **Gate:** an x86-64 program opens a Toolbox window (2026-12-20): `sdk/samples/hello` opened a real Mac OS 9 window from x86-64 code under macrt on 9.2.2, drew into it with QuickDraw, showed the PC's kernel, and quit cleanly (the app host leaves the Application menu with it)
- [x] App host (2026-12-20): the PowerPC half of every native app (`sdk/apphost`), started by the Finder, starts the program through macrt's `encore.app` module (`host/native/app.c`: SHA-256 cache, posix_spawn, SOCK_SEQPACKET channel) and makes its Toolbox calls; yields with an event mask of 0 while the program computes
- [x] Remote Toolbox generated from Multiversal Interfaces (2026-12-20, `tools/encoreos/toolboxgen.py`): 860 calls from 23 managers plus 11 Carbon-style accessors; host-layout types, opaque Mac objects, big-endian marshalling with 68K layouts, stable function numbers, void calls batched with a flusher thread
- [x] SDK toolchain (2026-12-20): `sdk/cmake/encore.toolchain.cmake` (Clang with `\p` strings, `add_application`, Rez for resources), packer (`encoreos.nativepack`), CI (`sdk.yml`: app host, generated code current, samples, SDK artifact)
- [x] Sandbox for native programs in the image (`native-run`: bubblewrap, read-only root, its own data folder, GPU and sound devices)
- [ ] Developer guide `docs/native-sdk.md`, started with the first M11 work (2026-12-20) and updated with every change, written to go into EncoreOS's documentation at the end (owner request 2026-12-20)
- [ ] SDK as a framework people can build on: a toolchain in the spirit of Retro68 (CMake toolchain file, `add_application`, resources, packaging), versatile (C, C++, other languages through the same ABI; Toolbox, host GL/Vulkan, SDL3, POSIX where safe); reuse an existing toolchain rather than writing one (owner request 2026-12-20). First version done: Clang + CMake + Retro68's Rez + Multiversal; C++ (2026-12-20: the Life sample, C++17 with std::thread, checked on 9.2.2 at 73 generations a second); SDK package and image (2026-12-20: `sdk/package.sh` makes encoreos-sdk-VERSION.tar.gz with the app host prebuilt, checked by building a sample from the package alone; `sdk/docker/Dockerfile` adds Clang and the SDK to Retro68's image, so Rez works; `sdk.yml` builds the samples in that setting, packages the SDK, pushes ghcr.io/techniix/encoreos-sdk from main and makes a GitHub pre-release for `sdk-v*` tags). Resource files checked end to end: Rez wrote a Basilisk-style folder for a .rsrc name, so the toolchain now asks it for MacBinary and the packer takes the fork out; Word Count's 'STR#' and 'vers' work on 9.2.2. To come: the first `sdk-v0.1.0` tag after the reviews
- [x] A native demo application bundled with EncoreOS (owner request 2026-12-20): Fractals (`sdk/samples/fractals`), a Mandelbrot, Julia and Burning Ship explorer computed on every core in 64-bit floating point, with Mac OS 9 menus, alerts and its own icon; click to zoom, Fly In (continuous zoom), Benchmark (one core against all). Checked under macrt on 9.2.2; built and put in "Applications (Mac OS 9)" by `buildroot.yml` (2026-12-20)
- [ ] Fractals with the GPU once native surfaces exist
- [x] Finder icons for native apps (owner request 2026-12-20): `add_application(... ICON icon.png)` makes the classic icon family and the Finder bundle; the three samples have their own icons (`sdk/samples/make_icons.py`)
- [x] Icons of their own for EncoreOS's Mac programs (owner remark 2026-12-20): 14 icons drawn by `os/icons/make_icons.py` (About EncoreOS, PC Monitor, Network Shares, Software Library, EncoreOS Update, Web Browser, the EncoreOS control panel, Game Controllers, Startup System, Wi-Fi, Linux Windows, and the Disks, Display and Web Proxy extensions), added at image build time by `encoreos.addicon --map os/icons/icons.txt`; checked in the Finder on 9.2.2
- [x] Icons for the Control Strip modules' Finder files, EncoreOS Web and EncoreOS Power Key (2026-12-21, os/icons)
- [ ] A desktop-database rebuild after an EncoreOS update that adds icons to programs the Finder has already seen
- [x] Apple events (2026-12-20): the app host handles open application, open documents, print and quit when the program's WaitNextEvent/GetNextEvent returns kHighLevelEvent; `EncoreQuitRequested()`
- [x] Documents (2026-12-20): open and print documents' files queued by the app host and taken with `EncoreNextDocument`; `add_application(... OPENS TYPE)` adds 'FREF's for the document types. Checked on 9.2.2 with the Word Count sample (a 344 KB text file: bytes, lines, words and characters exact)
- [x] Dropping a text file on Word Count's icon in the Finder was refused in the test setup (the file springs back), though the app's 'FREF' lists TEXT: check whether the Finder's desktop database only learns the types after a rebuild, and whether the drag itself reaches the Finder correctly through QMP (2026-12-21: rechecked on 9.2.2 under macrt: a slow drag of a TEXT file through QMP highlights Word Count's icon and the Finder launches it with the file (the test machine then shows Word Count's "runs only on EncoreOS" alert, as it has no native runtime). Word Count's catalog entry has hasBundle and hasBeenInited (0x2100): the Finder accepts drops once it has seen the program and read its 'BNDL', which mkhfs leaves to it by clearing hasBeenInited. The earlier refusal was on a first look or a too-fast drag)
- [x] Measured costs of a call (2026-12-20, guide section 10): answered 19 us (spin-polling in the app host; 128 us before), batched 1.7 us including Mac drawing, EncoreDrawPixels 640x360 35 ms
- [x] macrt: the emulated Radeon drew nothing for CopyBits srcCopy from a 32-bit source in system memory (found with EncoreDrawPixels). Fixed 2026-12-20 (patch 0024): RB3D_PLANEMASK now resets to all planes (the driver enables the mask without writing it), rect lists take the fourth corner as v0 + v2 - v1, and NON_POWER2 textures are addressed in texels. Checked with plain srcCopy on 9.2.2. The app host keeps ditherCopy: the card's path is about three times slower under emulation
- [ ] Recheck 3D games that draw rect lists (Bugdom, the Quake 3 and Unreal Tournament runs) after patch 0024's rect-list change
- [ ] Faster HOST_DATA uploads in the emulated Radeon (QuickDraw's accelerated copies spend their time there), so Mac programs that copy from GWorlds get the card's speed
- [x] Debug mode (2026-12-20): ENCORE_SYNC=1 or `.encore-sync` answers every call so a failing one stops the program with its number; `sdk/tests/fakehost.py` runs programs without Mac OS (CI smoke test)
- [x] Callbacks (2026-12-20): CALLBACK frames; ModalFilterUPP, ControlActionUPP, UserItemUPP (EncoreSetUserItem) and DeviceLoopDrawingUPP from plain C functions; nested callbacks (four levels, own buffers per level); calls that may run callbacks are sent unbatched. Checked under macrt on 9.2.2 with the Color Mixer sample (filter keys and clicks, TrackControl action procedures inside the filter, the user item swatch); CI runs a filter through the stand-in host
- [ ] More callback types as programs need them: Apple event handlers (needs the AppleEvents manager in the generated calls), TextEdit click loops, List definitions, Sound Manager completions (these run at interrupt time and need a queue instead of a round trip)
- [x] Hello carries the highest call number (2026-12-20), so an app host older than its program says so in an alert instead of answering "unknown call" (found when an app host built before NewDialog was added refused it)
- [x] Pointer arguments the Toolbox only reads but declares non-const annotated as input (2026-12-20: RGBForeColor, RGBBackColor, OpColor, HiliteColor, SetCPixel, ClipRect, ScrollRect), so these calls batch. A test now checks that every annotation names a real argument: six did not (NewWindow, GetNewWindow, GetMenuItemText, GetDialogItemText...), so NewWindow and GetNewWindow were missing and two text calls copied 256 bytes in for nothing
- [x] A default menu bar from the app host (2026-12-20): Apple menu (About, desk accessories) and File > Quit until the program changes the menu bar (`menu_bar_calls`); checked on 9.2.2 with Hello (About alert, Command-Q) and Fractals (its own menus, no leftovers)
- [x] Native surfaces (2026-12-20): GPU drawing (OpenGL ES/OpenGL/Vulkan through Wayland) over an area of a native app's own window, through the Linux-window compositing path: encore-ws native socket (`-n`, claim/place/configure, events routed to the owner, no proxy window), `Encore/Surface.h` and `libencore_surface` (`add_application(... SURFACE)`), native-run binds the sockets, the session's encore-ws gets `-n`. Checked under macrt on 9.2.2 with the Plasma sample (OpenGL ES 2, 480x300 at about 100 frames a second on llvmpipe; moving the window and a floating window over it compose correctly)
- [ ] Native surfaces at a scale other than 1 (150% "Size of items"): wp_viewporter is in place, to check on the owner's PC; a resize while the window grows (zoom box) through EncoreSurfaceUpdate
- [ ] Surfaces on 16-bit screens: macrt keys only 32-bit screens; either key 16-bit screens too or switch the screen to millions of colours while a surface is shown
- [x] Large buffers (2026-12-20): FSRead and FSWrite take any size; libencore splits them into 64 KB calls (annotations.yaml `chunked`). Found on the way: libencore read an output buffer after the return value while the app host writes it first, so FSRead returned garbage (fixed; a test checks the order)
- [x] Smaller programs (2026-12-20): libencore built with function sections and programs linked with --gc-sections, so only the calls used are linked (Hello's program 230 KB -> 23 KB)
- [ ] The app host (177 KB) is copied into every native application; a shared copy (a CFM shared library in the Extensions folder, the per-app stub only loading it) would make applications a few tens of KB
- [ ] CFM container plug-in for x86-64 shared libraries callable from PowerPC apps (reverse direction; later)
- [x] Two independent reviews of the SDK and the guide (owner request 2026-12-20): one of correctness and robustness, one of the guide and the developer's experience (following the guide from the package alone to a new app). Fixed the same day: the sandbox ran programs as root with every capability (now the encore-app user, no capabilities, bwrap in its own user namespace; checked: CapEff 0, read-only root); data-folder names could be ".." (now letters, digits, - and _); byte pointers taken as one value (GetKeys wrote 16 bytes into 1 on the Mac's stack; now buffers); strings copied 256 bytes whatever the caller's buffer (now by length, and out by default); raw `Ptr` arguments sent as addresses (now buffers where annotated, else left out: 53 calls); FSRead zeroed the buffer past what it read; surface tokens were the same in every sandbox (now 128 random bits, answered claimed/taken); the app host left programs running when it failed; frames were trusted beyond their received length; EncoreDrawPixels and EncoreSurfaceDrawKey changed the port's colours; very wide pixel draws and oversized programs failed badly. Guide: the first example did not compile, `$ENCORE_SDK` was undefined, stale lines, and new sections on where programs run (libraries, glibc, sandbox), targets, build type, and threads. SDK: Release builds by default, C++ runtime linked in, WindowPtr/WindowRef/DialogPtr/GrafPtr aliased as Apple's headers do, classic start-up calls and HLock compile, Pascal string helpers, NumToString, EncoreStartupKind, handle copies of any size, names in the stand-in host, licences stated and only the needed tools in the package
- [ ] From the reviews, still to do: Carbon's accessor set (regions, controls, dialogs, TextEdit, QDGlobals); Rez without Docker (a static Rez in the package, or resources described in YAML) and VERSION/MEMORY in add_application; the stand-in host driving event loops (scripted events, canned replies for Standard File and FSRead); call names in libencore's error messages; more callback types (FileFilter, DlgHook, Apple event handlers, TextEdit click loops, Time Manager); FindFolder, GWorlds, catalog listing, Navigation Services, Drag Manager, Printing; assets beside the program (beyond resources), a debugger hook (gdbserver through native-run), a pinned Retro68 image, find_package/pkg-config for other build systems; Life's threads as a pool
- [ ] Native programs get the whole PC (`docs/design/native-performance.md`): own host threads on all cores, 64-bit address space and all RAM, full instruction set, direct GPU; only Toolbox calls go over the Bridge and wait for the Mac

### M12 Games, controllers, SDL and media
Design: [design/games-and-input.md](design/games-and-input.md).
- [x] Firmament 0.1, a god game bundled with EncoreOS as the showcase of native x86-64 applications (owner request 2026-12-20; `apps/firmament`, `design/firmament.md`): an original game in the spirit of WorldBox (none of its code, art or names): a 320x200 world from a seed, sixteen powers (land, water, lava, rain, fire, lightning, meteor, four peoples, sheep, wolves, inspect) with four brush sizes, villages that grow, farm, build and send settlers, kingdoms with colours and borders, war between peoples, fire that spreads and land that regrows; deterministic rules in integer arithmetic on every core, every change a command for a tick (lockstep-ready); Mac OS 9 menus, a Platinum toolbar, Standard File worlds (type 'FwLd'), opens its documents, its own icon and pixel art drawn by code. Checked on 9.2.2 under macrt (play, zoom, kingdoms, Save As, Open); a test checks that one thread and seven give the same world tick by tick (CI)
- [x] Firmament network games, first version (2026-12-20; `apps/firmament/net.c`): lockstep over TCP on the LAN, port 47250; File > Host Network Game, Join Network Game (address dialog), Leave. The host is the clock and relay: players' commands get the host's next tick and go to everyone; after each tick the host allows it to the others; a joining machine gets the world and the waiting commands; hashes every 64 ticks flag a player out of step. While playing together New and Open are off and only the host sets the pace. `tests/nettest.c` (CI): a host and a player joining at tick 300, both giving commands, identical after 2,500 ticks. Checked with Firmament hosting on 9.2.2 under macrt and a player on the PC joining it (2 players shown, no desync)
- [ ] Firmament multiplayer, next: player colours and names on commands (who did what), chat, a list of games on the LAN (broadcast discovery), the host pausing everyone, a player leaving and coming back, playing over the internet, two Macs tested against each other
- [x] Firmament 0.2 (2026-12-20; owner requests the same afternoon; `design/firmament.md`): four world sizes and six biomes, a New World dialog (size, seed, mode, Almighty), 45 powers in a tabbed Platinum palette, inherited traits, names, levels and legends, kingdoms with banners, rulers, diplomacy, rebellion and conquest, boats, roads, towers, monsters and great ones (a Titan the player leads, the divine magnet), tornadoes, meteors, the Sunfall, volcanoes; faith (Grace and Dread, prayers, patrons, shrines, conversion, peoples' leanings); evolution (7 families x 3 tiers x 2 branches); plague strains that mutate; Sandbox, Co-op and Ascension modes; the Chronicle, Kingdoms (war and peace) and Evolution windows; map overlays and a minimap; the map drawn on every core into a native surface at the screen's resolution, with particles. Worlds and network snapshots are fw_save's compact format (version 2); joining players learn their player number. Tests (CI): simtest (1 vs 7 threads, save/load mid-game, resting powers, faith), nettest, rendertest. Checked on 9.2.2 under macrt
- [ ] Firmament 0.3 (owner request 2026-12-20, five stages, then a review pass and a pre-release to test):
  - [x] Stage 1, society (2026-12-20): twelve professions and seven resources, town buildings (shrine, temple, cathedral, granary, mine, lumber camp, smithy, barracks, market, dock, library, walls), cultures with tenets, languages whose words drift, creeds with doctrines, missionaries and schisms, clans and dynasties; Populous touches (the Prophet, the Beacon, Flatten Land, Grace from followers). Save format 3
  - [x] Stage 2, politics, war and chaos (2026-12-20): alliances, plots (coups, assassinations, secession, holy wars, betrayal, union), armies with captains, marches and sieges, barbarian bands and outlaws, the Forsaken (a god's betrayed faithful turned on it), eras, World Laws, Armageddon
  - [x] Stage 3, creatures, gear and powers (2026-12-20): 43 kinds (16 animals with habitats, 12 monsters, five great ones, caravans), weapons of six materials from the town's best smithing (star metal from meteor craters), armour, named legendary weapons forged for heroes and found where their bearers fell, golems from deep mines, treants from felled forests, slimes that split, a phoenix that is reborn once, serpents that sink boats; an ecosystem with per-kind limits and hunters that only hunt while hungry; 81 powers (Anoint, Beacon, Inspire, Discord, Armageddon and every creature)
  - [x] Stage 4, visual fidelity (2026-12-20): the land lit per pixel from a smooth light grid (hillshade from heights, hollows darker, the era's colour), coastlines and forest edges that wander inside tiles, textured ground (grass blades and flowers, furrows, ripples, puddles, rock), water with depth, moving ripples, sun glints, sky reflection and surf; standing pictures sorted by depth for buildings (eighteen, roofs in the people's and kingdom's colours), trees by biome (broadleaf, pine, palm, acacia, dead) swaying in the wind, and mountain peaks with snow; every standing thing casts a shadow that follows the sun; a day and night (1,200 ticks; View > Day and Night) with lamplit windows, glowing altars, forges, fire and lava lighting their surroundings; snow and rain falling; people drawn from parts (their people, age, kingdom colours, craft clothes and tools, weapons by material, armour, shields, crowns, capes, plumes, hoods, prophets' robes) and 23 new creature pictures; zoom steps up to 24 (48 on the native surface)
  - [x] Stage 4 follow-up from the owner's concept pictures (2026-12-20): terraced land (contours of the smooth height field drawn as south-facing cliffs with rock layers and shade beneath, sandstone in deserts, lilac stone in mountains), lilac snow-capped peaks, turquoise shallows with coral, clouds over the map when zoomed out (their shadows offset beneath), round thatched huts flying the kingdom's flag
  - [x] Stage 5, interface (2026-12-20): the Inspector (Gods > Inspector, or the Inspect power / I key): a person with a painted portrait (their people, skin and hair, age and grey hair, beards, eyes that blink, mood in the mouth, scars, crowns, helmets, hoods, straw hats), station, home and kingdom, health, mood and hunger, gear, legendary item, army, family, culture, faith, sickness and nature; a creature on its own ground; a town with its buildings drawn, stores, unrest, faith, culture, tongue and creed; a kingdom with its banner, ruler, dynasty, capital, alliance, wars and armies; Follow (the camera keeps the person in view), Home, Kingdom, Go There, Capital. Parchment nameplates over towns, names over rulers, captains, heroes, prophets and great ones up close, a ring round the one inspected. Great events as Platinum alerts in the map's corner (click to go there). The year and age over the map. History (Gods > History): people and sickness, towns, kingdoms and armies, the god's Grace and Dread over time. World Laws (Gods > World Laws...): the ten laws as checkboxes (lockstep commands; fixed in Ascension) and the age of the world. Icons for the six new powers, every icon shaded with a drop shadow, a help panel in the palette for the power under the mouse; help text for every power. View > Names
  - [x] Review and polish pass; pre-release build for the owner to test (2026-12-21: review pass done with 0.3; published as preview-20261221-c1d1383, image built from c1d1383 with the 0.4 art so far)
- [ ] Firmament 0.4, a high-definition look (owner decision 2026-12-20, from the owner's two concept pictures): an art-pack loader (PNG sprite sheets with a description file) and an edge-matching tile renderer at 32 pixels a tile for close zoom, the code-drawn art kept for far zoom and as fallback; the art drawn for EncoreOS in the concept pictures' style and palette (redistributable under the project's licence, nothing cut from the pictures); buildings about 64 px, people 24-32 px with walk and work frames, all 43 creatures; rivers and waterfalls in the world rules; gaps may be filled with free art that matches (owner, 2026-12-20: attribution licences such as CC-BY or OGA-BY are fine, credited in the app and in a CREDITS file; no non-redistributable packs)
  - [x] Engine (2026-12-20): PNG sheets in `apps/firmament/art/` built into the program (`assets.c`, `.incbin`), decoded with stb_image, indexed by `art/sheets.txt` (`sheets.c`); special colours for the kingdom, the god, windows and glowing pixels; from zoom 16 the land is drawn at 16 art pixels a tile and buildings, trees, mountains, rocks, bushes, campfires, wells, haystacks, tents, barrels and boats come from the sheets
  - [x] Terrain in the concept pictures' style and palette (2026-12-20, first pass): grass in tones with tufts and flowers, sandy paths between road tiles, farms in furrows, sand and dunes, snow and ice, swamps with reeds, rock; water in depth bands with surf, a second incoming wave line, drifting ripples and glints; terraces as curving cliffs with dark lips and layered faces
  - [x] Sheets, first pass (2026-12-20, `art/tools/make_sheets.py`): eighteen buildings and town props, trees for every biome, mountains, rocks, bushes, grass, crops
  - [x] People in the sheets (2026-12-20): every craft and station for the four peoples, three frames, with skin, hair, metal and kingdom colours filled in per person
  - [x] Creatures in the sheets (2026-12-20, first pass): all 33 animals, monsters and great ones plus caravans, two frames each; birds and small animals want a second pass
  - [x] Rivers (2026-12-20): world generation runs rivers from high ground down a breadth-first distance to the water, so every river reaches the sea or joins another; river land is fertile; drawn at every zoom, with sandy banks, flowing ripples, plank bridges where roads cross and waterfalls where they drop off a plateau
  - [ ] Wider cliff faces; more building variety per people (Sylvan, Stoutkin, Grimling styles)
- [ ] Firmament next: sounds, a floating palette window, player names and colours on commands, balance passes from real play (plague strength, faith rates, Ascension length), Inspect windows for a person, a town and a kingdom, the magnet and the Titan shown more clearly, a 16-bit-screen fallback check
- [x] Host gamepad layer (2026-12-20): SDL2's game controller layer in macrt (ui/sdl2-pads.c; Xbox, PlayStation, Switch Pro, 8BitDo, generic; wired and Bluetooth through the kernel's drivers), up to four pads, player lights, battery, rumble; settings from Game Controllers through encored (pads service). SDL3 when macrt moves to it
- [x] InputSprocket sees standard gamepads (2026-12-20): through a virtual USB HID game pad (hw/usb/dev-encore-pad.c) that InputSprocket 1.7's own HID support drives, named after the controller; checked on 9.2.2 (16 buttons, six axes, live state)
- [x] Virtual USB HID gamepad for HID Library games (2026-12-20): the same device
- [x] Per-game key mapping for games without joystick support (2026-12-20): Game Controllers' Keyboard Keys, per program (Mac or Linux), front program reported by EncoreOS Disks, keys injected by macrt
- [x] "Map Buttons..." for controllers SDL does not know (2026-12-22): macrt (patch 0027) lists them and reports their raw inputs, Game Controllers asks for each control in turn on its picture (Skip, Back, Cancel; an input used twice is refused), and the mapping serves Mac OS and Linux apps at once and after restarts (kept in the state folder, /run/encoreos/pads/mappings before did not survive). A known controller can be learned anew. Checked on 9.2.2 with a virtual joystick (13 buttons, 6 axes, a hat; one stick upside down, a trigger that is a button and an axis)
- [ ] Map Buttons with a real unknown controller; a way back to SDL's own mapping for a known one
- [ ] Sticks as the mouse in Keyboard Keys (Renga has it): needs relative pointer motion beside virtio-tablet
- [x] Back and Start held 3 s turn keys off until the settings change again (2026-12-20)
- [ ] Test with a commercial InputSprocket game and a real DualSense on the owner's PC
- [ ] With the next preview: the notes call the button *Save Report*; it is *Save a Report to a USB Stick* (EncoreOS control panel, Startup). Changing prerelease.yml publishes, so do it then
- [x] InputSprocket's configuration dialog, the one real games open (2026-12-22): ISp Check's -108 was its own fault: it never called MaxApplZone, so InputSprocket found 25 KB free and gave up (seen by logging FreeMem before the call; no resource or dialog call was made at all). With it, the dialog shows the pad under its own name with stick, hat, Rx/Ry/Z/Rz, 16 buttons and the game's need icons; a third button set to Fire there fires, an unassigned one does nothing (9.2.2, virtual pad). A pad connected after the game started moves it, but the dialog says "You have no devices to configure!" until the game is started again: Apple's behaviour for a device it did not see at ISpInit
- [x] SDL's HIDAPI drivers in the image's SDL2 (2026-12-22): external.mk switches them on (SDL 2.32.10 configured here with Buildroot's options: "hidapi joystick support... yes"); macrt patch 0028 lists a pad's evdev nodes when SDL names it by hidraw, so "Mac OS only" still hides it from Linux apps, and turns on PlayStation rumble over Bluetooth
- [ ] A DualSense, a Switch Pro and an 8BitDo pad through SDL's own drivers on the owner's PC: found, named, rumble (cable and Bluetooth), "Mac OS only"; lightbar colour and gyro have no setting yet
- [ ] Game Controllers needs Mac OS to see a pad first: it restarts InputSprocket when a pad plugged in later is not found (checked); a pad plugged in while a game runs is found by the game only if the game looks again
- [ ] Game mode virtualisation: classic modes scaled by the compositor (aspect, integer, sharp bilinear, CRT), 8-bit palettes on the GPU
- [ ] SDL3 EncoreOS backend (video as a Platinum proxy window, host GL/Vulkan, input, PipeWire audio) in the x86-64 SDK
- [ ] sdl2-compat and sdl12-compat on top of SDL3
- [ ] SDL2 backend for Retro68 PowerPC apps over the bridge
- [ ] QuickTime Music Architecture synth on FluidSynth; USB MIDI → OMS driver
- [ ] QuickTime video digitizer over V4L2 (webcams); Sound input over PipeWire
- [ ] Stretch: TWAIN over SANE (scanners)
- [ ] Instant resume (session snapshot), screenshots and recording, Sunshine-compatible streaming
- [ ] **Gate:** an OS 9 InputSprocket game played with a DualSense, at native resolution, at a capped frame rate

### Performance track (alongside M3–M11)
- [x] Mac OS 9 idle detection (macrt patch 0010, from ClassicMac/Ptolemy, reuse audit A5): idle Finder 97% → 12% of a host core; guest state untouched (2026-12-18)
- [x] (2026-12-21, macrt patch 0026) Build macrt with -ffp-contract=off (no FMA fusion can change FP results if a build targets x86-64-v3 or newer; today's builds use v1/v2, which have no FMA)
- [ ] RetroBoot CPU patches one by one under rule 7: MMU contexts, branch cache/RAS, notdirty, hot data pages; compare FP fast paths with ours (reuse audit B1)
- [x] PPC floating point: measure TCG FPU throughput on OS 9 workloads; add hardfloat fast paths (2026-12-17: `docs/design/ppc-fpu.md`; 2.5–5.3×, bit-identical)
- [x] FP census tools: `encoreos fpcensus` (static), `fpcount` TCG plugin (executed) (2026-12-17)
- [x] Differential FPU test `fpdiff` (results + FPSCR, lazy chains, FR definition check) (2026-12-17)
- [x] FPU: inline TCG fast path (host SSE/FMA ops emitted inline, helper only on guard failure) (2026-12-17)
- [x] FPU: translate-time proof of single-precision operands (per-block FPR mask) (2026-12-17)
- [x] FPU: inline `lfs`/`stfs` single↔double conversion for normal values (2026-12-17)
- [x] AltiVec float (vaddfp vsubfp vmaddfp vnmsubfp vmaxfp vminfp) on SSE/FMA; vperm on SSSE3; `vfpdiff` (2026-12-17)
- [x] MathLib probe suite (175 cases) + `probe/fpbench` Mac OS 9 benchmark app; `ENCOREOS_QEMU` selects the oracle emulator (2026-12-17)
- [ ] FPU: elide lazy records that a later FP op in the same block overwrites
- [ ] FPU: one FPSCR fast-state check per block instead of per instruction
- [ ] FPU: slow-path helpers return results instead of writing FRT (flag F1; needed before FPRs live in host registers)
- [ ] AltiVec: remaining helpers (vmsum*, vsum*, saturating ops, vrefp/vrsqrtefp, vctsxs/vctuxs)
- [x] CPU: inline jump-cache probe for indirect branches (3–4× on calls/returns/jump tables; `probe/cpubench`) (2026-12-17)
- [x] CPU: BAT invalidation full-flush above 16 pages (~20% less host CPU per OS 9 session) (2026-12-17)
- [ ] CPU: return-address prediction for `blr` and CFM glue (`bctr`) recognition
- [x] CPU: BAT-configuration address spaces — built, verified, measured: no idle gain, reverted; patch kept in research/ppc-cpu (2026-12-17)
- [ ] CPU: idle cost (~15% of a host core): jump-cache misses and TB hash lookups after timer interrupts
- [ ] Upstream fixes to offer: BAT old-range flush uses the new size mask; range flush clears the jump cache page by page past the 64-page break-even
- [x] CPU: skip the SMC slow path for writes outside a page's code range (CFM data next to code; ~8×) (2026-12-17)
- [x] CPU: per-page icbi mode for pages shared by code and data (macrt 0007): Launcher-launched cpubench xfrag 4.8→59, toolbox 2.0→25, recurse 86→140 M/s; 467/467 probes (2026-12-17)
- [x] `codemod` probe suite (12 cases): run-time code with dcbst/sync/icbi/isync next to heavily written data; matches the oracle on macrt with icbi mode on and off (pages verified to enter icbi mode and icbi to invalidate) (2026-12-17)
- [ ] Long 68k-emulator/CFM soak with icbi mode (many apps launched and quit)
- [ ] CPU: cheaper PowerPC time base (host clock reads ~5%)
- [ ] CPU: Toolbox call cost (Mixed Mode / 68k emulator; `TickCount` barely improved)
- [ ] MP Services probe suite, run with 1 and N CPUs (`docs/design/multicore.md`)
- [x] PPC32 MTTCG investigation: gate is the binary's TARGET_LONG_BITS, not host or guest; real blocker is 32-bit `tlbie` never broadcast (shared by both binaries); keep the 32-bit target (2026-12-17, `docs/design/multicore.md`)
- [ ] `paravirt`: N CPUs under round-robin TCG, CPU start via paravirt request
- [ ] Clean-room CPU plug-in (`cpup`) from the SIGP interface in Apple's APSL xnu `MPPlugIn.h`; cap 4 CPUs
- [ ] Broadcast `tlbie`/`tlbia` for POWERPC_MMU_32B when more than one CPU; audit reservations, dcbz, OpenPIC IPIs
- [ ] G4 litmus tests (sync/eieio/isync) and a TLB-shootdown torture app; count `tlbie` per second in real use
- [ ] Enable MTTCG for the 32-bit target in macrt after the above; N CPUs opt-in per app
- [x] `encoreos profile`: idle or app runs (from a snapshot), host CPU and wake-ups per named QEMU thread, perf top symbols, parsed benchmark output; profile.json + profile.md (2026-12-17)
- [ ] Idle: main-loop thread wakes ~1,100×/s (likely the OHCI 1 ms frame timer for USB input) for ~5% of a core; goes away when `paravirt` uses virtio-input. vCPU: 10% at ~190 wake-ups/s, mostly jump-cache flushes and misses
- [ ] Tier-1/AOT (PEF fragments, hot regions) per `docs/design/translation-roadmap.md`, with a lockstep TCG comparison mode first
- [ ] FPU: fix upstream fidelity bugs in the slow path: FX set without a 0→1 transition; compares clearing FI
- [ ] FPU: `fpdiff` as a Retro68 probe; golden runs on real G3 (750), G4 (7400, 7450) for fres/frsqrte estimates, fctiw high word, fmuls frC precision. The project owner has no real Mac: collect runs from the community (68kMLA, MacRumors PowerPC forum) via the compatibility repo; until then keep QEMU's behaviour for these undefined-by-architecture cases
- [x] FPU: check vCPU-thread MXCSR at start-up (2026-12-21, macrt patch 0026): put back to the default with a warning rather than falling back to softfloat; checked with a preloaded library that sets FTZ/DAZ. All 13 probe suites (655 cases) match on paravirt with it
- [ ] 13 probe programs in Startup Items at once: one (codemod) quits with an error of type 2 before it starts, on macrt before and after patch 0026; alone it matches 12 of 12. Compare with the oracle, then find out whether it is Mac OS, the launcher order or macrt
- [ ] FPU: fast paths for fsqrt (G5-only, low priority), fres/frsqrte once hardware tables exist
- [ ] P1 benchmark harness, results per commit
- [ ] P2 direct-mapped guest memory, block chaining
- [ ] P3 GPU API remoting options, per-game profiles (frame cap, tick pacing)
- [ ] P4 AltiVec → SSE/AVX, MP Services on host cores
- [ ] P5 x86-64 fragment SDK performance

## Reuse audit

Last reviewed 2026-12-17; rows added 2026-12-20. "Status" says whether our use is optimal and
complete; "Follow-up" items also appear in the milestone checklists.

| Project | Used for | Status | Follow-up |
| --- | --- | --- | --- |
| stb_image (nothings/stb) v2.34 | Firmament: decoding its built-in PNG sprite sheets (`apps/firmament/third_party`, PNG reader only) | Optimal: single file, MIT or public domain, latest release, unchanged | none |
| QEMU (`mac99`, PPC TCG) | Oracle VM; base of `macrt`; plugin API for `fpcount` | Oracle uses Ubuntu's 8.2.2. FPU work is on 10.2.4 (current stable). Upstream PPC FPU is softfloat-only, ~10% of a 1 GHz G4, and has FR/FX/FI deviations from hardware | `macrt` = 10.2.4 + patch series (`macrt/patches`); FPU, branch and SMC patches verified in system mode under Mac OS 9 (`docs/design/ppc-fpu.md`); offer the bit-identical parts upstream once split |
| Multiversal Interfaces (MIT, autc04/multiversal) | The native SDK's Toolbox: types, layouts, constants and calls generated from its YAML definitions (`sdk/third_party/multiversal`, commit 0b3806c) | Added 2026-12-20; complete coverage of the pre-Carbon Toolbox; one malformed enum name worked around in the generator | Follow upstream; report the enum name |
| SDL2 game controller layer and its controller database (zlib) | macrt's controllers (ui/sdl2-pads.c): one layout for Xbox, PlayStation, Switch, 8BitDo and generic pads, names, types, battery, rumble, player lights | Added 2026-12-20. Buildroot builds SDL2 with `--disable-hidapi-joystick` and `--disable-joystick-virtual`, so the image uses the kernel's drivers (evdev) only: DualSense lightbar, gyro and HD rumble are out | Enable SDL's HIDAPI drivers in the image's SDL2; SDL3 when macrt moves to it |
| Renga's Gamepads preferences (Techniix/haiku, MIT, the owner's own) | The model for Game Controllers: sections, live tester with layout families, tuning, use with Mac/Linux, JoyToKey-style keys per program, Back+Start escape | Redone as a Mac OS 9 control panel 2026-12-20 (owner's suggestion) | Button mapping brought over 2026-12-22; sticks as the mouse still to bring over |
| B00merang Project "Mac OS 9" GTK theme (GPL-3.0) | The Platinum look of Linux apps' GTK 3/4 controls (package `encoreos-gtk-theme`, installed as EncoreOS-Platinum, unchanged) | Chosen 2026-12-20 over grassmunk/Platinum9 (ships Apple fonts and wallpapers, GTK 2 only for controls) and writing our own; looks right in gtk3-widget-factory | Tune to Mac OS 9 control metrics and Appearance colours; a font metric-matched to Charcoal; libadwaita apps ignore themes |
| Xwayland (X.Org, MIT) through wlroots' xwayland module | X11-only Linux apps in Mac windows (encore-ws, lazy start; Buildroot BR2_PACKAGE_WLROOTS_XWAYLAND) | Added 2026-12-20; normal and override-redirect windows mapped, root sized to the Mac screen | X11 dialogs as movable modals; HiDPI for X11 clients (they render at 1x) |
| tzdata (public domain) with zone1970.tab | The PC's time zone, matched to the city chosen in Mac OS's Date & Time (encored timezone.rs) | Added 2026-12-20; Buildroot BR2_TARGET_TZ_INFO | Ask for the zone in EncoreOS Setup |
| systemd-timesyncd (LGPL-2.1+) | Network time on the PC; turned off when the person sets the clock by hand in Date & Time | Added 2026-12-20 (already part of systemd) | Map Date & Time's network-time checkbox |
| dbus-python and PyGObject (MIT / LGPL-2.1+), Desktop Notifications Specification 1.2 | notifyd.py, the notification server in each Linux app's D-Bus session (Debian packages in the Linux system) | Added 2026-12-20; chosen over writing a D-Bus client in Rust or C against Debian's glibc | Actions (buttons) and the Mac alert sound |
| XKB (xkeyboard-config, MIT) through libxkbcommon | Linux apps type with the Mac's keyboard layout ("keymap" in encore-ws from the 'KCHR' ID) | Added 2026-12-20 | Non-Roman layouts; input methods |
| Dolphin (GPL-2.0+) | Reference for the PowerPC 750 JIT: FPR allocation, bit-exact lfs/stfs, single/double pitfalls | Read, not linked | Use its conversion algorithms for the inline lfs/stfs work |
| RPCS3 (GPL-2.0) | Reference for VMX→SSE/AVX (NJ as FTZ/DAZ, accurate NaN) and PPU LLVM AOT with caching | Read, not linked | AltiVec (P4) and PEF ahead-of-time translation |
| xemu TCG floating-point WIP (2021, unmerged) | Prior art for host-FP TCG opcodes (x87 on SSE2) | Same approach taken for PowerPC in our patch | Offer our opcodes upstream with both front ends as users |
| Infinite Mac (Mihai Parparita, Apache-2.0; infinitemac.org) | Infinite HD on request: EncoreOS downloads the site's own chunked disk (manifest from the site's assets, chunks from /Disk, checked against their BLAKE2b names) when the person turns it on; nothing of it ships with EncoreOS. Credited in the control panel, the ready notice and the README | Uses the published disk as served; no code copied (the chunk format was read from the repository) | Ask the author whether he minds EncoreOS users fetching it (bandwidth); follow manifest changes; Infinite HD6 for System 6 not offered |
| netatalk (GPL-2.0+) | The PC's disks to Mac OS over AFP (loopback) | Buildroot's 4.4; tested against Ubuntu's 3.1 | Volume icons, hidden Mac folders on Windows volumes |
| WRP (Apache-2.0) | Full web: pages rendered by headless Chromium as image maps for Mac browsers | Pinned 10c7498 + patch 0001 (maps kept across captures, clean downloads) | Offer patch 0001 upstream |
| libvterm (MIT) | Planned: terminal emulation in Prompter | Not used yet | Port with Retro68 in M10; track upstream releases |
| LLVM (Apache-2.0 with LLVM exception) | Candidate tier-1/AOT backend | Not used; licence checked: the exception was written for GPLv2 combinations such as QEMU | Decide backend when tier-1 starts |
| Retro68 (`ghcr.io/autc04/retro68`) | Guest toolchain, classic PPC + Carbon | Current (image built 2026-12-13). Toolchain fully used; LaunchAPPL replaced by Startup Items | Re-check the image digest per milestone |
| Multiversal | Headers for guest code; audit interface index | Missing OS 8/9 APIs (Appearance) and some driver-level declarations | Contribute missing definitions upstream instead of keeping private patches |
| classicvirtio (MIT) | virtio-input NDRV (pointer), built in CI from a pinned commit (`guest/classicvirtio`) | Builds with Multiversal + our clean-room `compat.h`; 9P/block need more interfaces | Extend `compat.h` for 9P and block; offer `compat.h` upstream (or to Multiversal); evaluate its 9P boot for `macrt` |
| tbxi (MIT) | ROM dump in the audit | Only `dump` used so far | Use `tbxi build` and tbxi-patches for the ROM patch set in M3 |
| hfsutils | Writing to HFS volumes for the oracle; independent checker in tests | Works, but is an external C tool needing a private HOME per call | Keep for in-place edits of the APM boot image (machfs can't) and as the Results fallback; keep in tests as the independent checker |
| machfs 1.3 (Infinite Mac, MIT) | Results volumes for oracle runs (2026-12-21, optional `oracle` extra) | Fast whole-volume write in Python; no partition maps, rewrites the whole volume. Latest PyPI release. We use Volume/Folder/File, desktop database on, dates set (it leaves 0) | Building writable boot volumes from an extract |
| Infinite Mac | Reference for disc-image build pipelines | Not used directly | Borrow its import-disks approach when building install volumes |
| fsck.hfsplus (hfsprogs) | Independent validation of test HFS+ images | Complete for our use | none |
| SheepShaver (kanjitalk755) | Design reference | Not used yet | Mine ROM patches, NQD acceleration and host driver designs in M3/M5 |
| GRUB 2 (GPL-3.0+, Ubuntu packages) | PC boot loader: one image for BIOS and UEFI, CD and USB (`iso/`) | Used through `grub-mkrescue`; menu hidden; theme, keystatus | Chosen over Limine (2026-12-18); Secure Boot through signed shim |
| Raspberry Pi Imager drivelist (Apache-2.0, 5970238) | Media Creator: USB stick listing on Windows and Mac OS X | Windows and macOS enumeration, display sanitising | Linux path (Qt/lsblk) not used: own sysfs code; Media Creator binaries become GPL-3.0+ |
| TinyCBOR 7.1 (MIT) | EncoreBridgeLib CBOR encoding/parsing on Mac OS 9 | Encoder and parser, unchanged | — |
| ciborium 0.2 (Apache-2.0/MIT), vsock 0.5 (Apache-2.0), toml (MIT/Apache-2.0) | encored: CBOR framing, virtio-vsock listener, schema check in tests | Used as libraries | — |
| SDL2 2.32.10 (zlib) | Media Creator window, input and drag and drop on Windows, Mac OS X, Linux | Video, events, hit testing, file drop | Latest 2.x; SDL3 when its Mac OS X range suits |
| Limine 11.4.1 (BSD-2-Clause) | Compared as the boot loader (`iso/limine/`) | Linux protocol, hybrid ISO, bios-install | Not used; kept as a re-runnable comparison |
| OpenBIOS (GPL-2.0) | Firmware of the oracle and of `paravirt` boots without a ROM file; reference for the EncoreOS firmware (device tree layout, VGA/VBE set-up, the compatibility `copyright` property) | Replaced by the EncoreOS firmware for ROM-file boots (2026-12-18); read, not linked | Move 9P boot over, then keep OpenBIOS only for the oracle's mac99 reference |
| Fira Sans (SIL OFL 1.1) | Text in the boot loader's Startup Disk chooser (`iso/theme/fonts`, unmodified) and the firmware alert (`guest/firmware/font_sys.c`, rasterised by `tools/gen_font.py`) | Stand-in | Replace with EncoreOS's own bitmap system font |
| Buildroot 2026.11 (GPL-2) | Base system for PCs (`os/buildroot`): toolchain, kernel, firmware, Mesa, SDL2, PipeWire, NetworkManager, BlueZ, QEMU package for macrt | Latest release (2026.11); external tree, no fork | Add Flatpak as our own package; LLVM for radeonsi/llvmpipe; follow each release |
| hfsutils 3.2.6 (GPL-2) | Test oracle for `mkhfs` (blank HFS volumes) and the host-side install pipeline | Debian package in CI; not shipped in the image | Keep as oracle |
| tinyalsa 2.0.0 (BSD-3) | Startup chime playback in the initramfs (`iso/chime/vendor/tinyalsa`, PCM + mixer, no plugins) | Latest release, vendored unchanged | Follow releases; plugins not needed |
| ClassicMac 8572400 (MIT app, GPL-2 QEMU patches) | ATI R100 3D, classicvirtio 9P/input fixes, slirp HTTP redirect, Mac OS 9 idle detection, RetroBoot CPU speed patches | Audited 2026-12-18 (`docs/research/reuse-audit-2026-12-18.md`) | Integrate A1, A2, A4, A5; B1 per rule 7 |
| Ptolemy 38e5607 (GPL-2) | Display NDRV modes/cursor/gamma, guest tools, differential CPU testing ideas; Radeon 9000/9700 model (Metal) | Audited 2026-12-18 | B3 now; B2 only if needed; no second CPU runtime |
| Certainly 1cb5848 / macTLS 36596d3 (MIT, BearSSL) | Guest-side TLS fallback behind EncoreTLS | Audited 2026-12-18 | Certainly first (Retro68) |
| MacOS9-Airport-Extreme d47e48a (GPL-2) | Wi-Fi control panel and Control Strip UI over a Bridge wifi service | Audited 2026-12-18 | B4 with M10 |
| AgentBridge 26b0305 (GPL-3) | Structured UI introspection for CI tests | Audited 2026-12-18 | B5, test tool only |
| macQJS (MIT), macMAKE (proprietary, no source), MacSurf (no source published), MacOS9-USB2-EHCI (contains Apple libraries), RetroBoot (no licence) | — | Audited 2026-12-18 | Not used now; see the audit for why |
| WebOne 0.19.1 (BSD-3) | Old-browser HTTPS gateway (`docs/design/secure-networking.md`) | Prototype built in CI: 15 MB self-contained, ready in 0.73 s, 52 MB RSS, HTTP->HTTPS works | Package into the image; test with Mac OS 9 browsers; Protoweb routing |
| Mbed TLS 3.6 LTS (as in KernelExEx) | Fallback guest-side TLS for Mac OS 9 without the Bridge | Planned, later | Same config and tests as KernelExEx |
| MacintoshPi (GPL-2) | Planned boot/launcher approach | Not used yet | Adopt the launcher and boot-service design in M6 |
| Classix (GPL-3) | Reference only | Can't be linked into `macrt` | none |
| SDL3, sdl2-compat, sdl12-compat | Planned (M12) | Not used yet | none |
| Wayland, Xwayland, Flatpak, NetworkManager, BlueZ, PipeWire, CUPS, SANE, FluidSynth | Planned host stack (M5–M12) | Not used yet | Prefer their stable D-Bus/library APIs; no reimplementation |

## Reuse from other projects

| Project | Licence | What we take |
| --- | --- | --- |
| QEMU | GPL-2.0-only | PPC TCG core, base of `macrt`; oracle VM |
| classicvirtio (elliotnunn) | MIT | virtio input, 9P, block guest drivers; transport/virtqueue under our virtio-net driver |
| SheepShaver (macemu) | GPL-2.0-or-later | Open Transport DLPI Ethernet code (`ether.cpp`), unmodified, in `guest/virtio-net` |
| QemuMacDrivers (ozbenh) | GPL-2.0 | QEMU VGA display NDRV, built from source with EncoreOS fixes (`guest/qemu-vga`) |
| tbxi (elliotnunn) | MIT | ROM dump and rebuild, patching |
| Multiversal (autc04) | MIT | Interface definitions for the audit |
| Retro68 (autc04) | GPL-3 + runtime exceptions | Guest-side toolchain, LaunchAPPL (separate works, not linked into `macrt`) |
| MacintoshPi (jaromaz) | GPL-2.0 | Launcher, autostart and boot-service approach; virtual modem idea |
| Classix (zneak) | GPL-3.0 | Reference only for PEF/CFM ideas; not linkable into `macrt` |
| machfs (elliotnunn), Infinite Mac (mihaip) | MIT (machfs, used as a pip dependency, not vendored); Infinite Mac: check before vendoring | Results volumes; disc-image build recipes |
| ZacOS 9 | check before vendoring | Possible Platinum GTK/Qt theme assets |

## Mac OS 9 internals learned from real media

Facts confirmed on the 9.2.2 eMac CD, kept here so later work doesn't
rediscover them:

- **System file libraries:** the System file holds its shared libraries
  (AppearanceLib, WindowsLib, MenusLib, ControlsLib, DragLib,
  IconServicesLib, DataBrowserLib, NavigationLib, CoreFoundationLib and
  more) in its **data fork**. They are listed across about a dozen
  'cfrg' resources with IDs other than 0.
- **'fovr' resources** in the System file are newer copies of ROM
  libraries (InterfaceLib, PrivateInterfaceLib, StdCLib,
  NameRegistryLib...). The System's copy overrides the ROM's.
- **'nlib' resources** hold named PEF libraries, in the System file, in
  extensions and in the ROM. Their names come from the resource name, or
  from tbxi's `Romfile` for the ROM.
- **Mac OS ROM layout (tbxi dump):** Bootscript, MacOS.elf (trampoline) and
  Parcels. Parcels hold driver and library PEFs, plus MacROM (the 4 MB
  image). MacROM holds the NanoKernel, the 68k ROM and its resources,
  including 'nlib' InterfaceLib (ID 5), StdCLib (ID 10) and MPLibrary (as
  'ncod').
- **Installer pools:** "Big System Morsels" (type 'rsrc', creator 'RSED')
  is a resource-only pool merged into the System file. Its 'cfrg' points
  at the System's data fork, not its own.
- **The Finder** is a PEF fragment named `FinderLib` in the Finder file's
  data fork. Its 68k code is limited to one LDEF and one WDEF.
- **Booting under QEMU mac99 (OpenBIOS):** OpenBIOS finds the 'tbxi'
  file only through an Apple Partition Map, so a bare HFS disc gives "No
  valid state has been set by load or init-program". With an APM but no
  driver partitions, the Mac OS ROM loads but Mac OS shows the flashing
  "?" disk: it needs a CD driver (Apple_Driver_ATAPI and friends) from the
  partition map. The PowerBook G4 CD's driver partitions are intact
  despite its damaged files, and work for the eMac volume.
- **Serial on mac99:** ESCC port A carries OpenBIOS's console, and opening
  `.AOut` from Mac OS hangs: no usable results channel.
- **USB storage on mac99:** an unpartitioned HFS image on QEMU
  `usb-storage` mounts under 9.2.2 with the disc's USB Device Extension.
- **Startup Items:** the eMac CD has none; creating the folder is enough
  for the Finder to launch its contents at boot.
- **PowerPC InterfaceLib doesn't export HiWord/LoWord** (68k inline
  routines), so PPC code can't call them.
- **StringToNum doesn't validate:** "12a" gives 121, because non-digits are
  folded in arithmetically. Reimplementations must copy quirks like this,
  and the probes record them.
- **NewHandle(-1)** fails with MemError -116 (memSCErr).
- **CarbonLib** is on the eMac CD (as an INIT), and Carbon apps built with
  Retro68 run under the oracle.
- **The eMac CD** is a bare HFS volume with no partition map. The
  PowerBook G4 CD has an APM whose DDM declares 2048-byte blocks with a
  512-byte map stride.

## Known issues and open questions

- The WinWorld 9.2.2 PowerBook G4 image is damaged (see Current state).
- classicvirtio (MIT): its input driver now builds with Multiversal plus
  EncoreOS's clean-room `guest/classicvirtio/compat.h` (CI, 2026-12-17).
  The 9P and block drivers still need File System Manager (FSM.h),
  Disks.h, Patches.h, StringCompare.h, CodeFragments.h and MemoryBlock /
  LockMemory / GetPhysical declarations. Retro68 already ships PEF import
  stubs for DriverServicesLib, NameRegistryLib and the other system
  libraries, so only declarations are missing (StdCLib has no stub and
  isn't needed).
- WinWorld downloads need the download page's cookie and referer, and the
  file URL needs `curl -g` for its literal brackets.
- Upstream QEMU's PowerPC FPU deviates from real hardware: FR never set
  (fixed in our patch), FX set without a 0→1 transition, compares clear
  FI, fres/frsqrte exact instead of estimates. Real-hardware data is
  needed for the estimates, the fctiw high word and 750-family fmuls
  precision. Details in `docs/design/ppc-fpu.md`.
- `fpcount` on the oracle boot: Mac OS 9 reads FPSCR ~150 times per 1000
  executed FP arithmetic ops (MathLib's save/restore), versus 7 per 1000
  statically. FPSCR reads must stay cheap.
- The `gh` CLI in the dev workspace has no token; pushes go through the
  session's git proxy, and CI status is read from the public GitHub API.
