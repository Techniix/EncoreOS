# Settings: everything inside EncoreOS

*Owner requirement, 2026-12-18: a configuration area in the settings for
how Mac OS 9 runs (amount of RAM and so on), even if it needs a restart.
"Everything should be accessible and contained within EncoreOS. Nothing
should have to be configured outside of the operating environment."*

This is rule 10 in `docs/PROJECT.md`. A user never edits a Linux file,
runs a command, opens a firmware setup screen or uses another computer
to change how EncoreOS behaves.

## Where settings live

1. **Apple's control panels, made real** wherever Mac OS 9 already has
   the setting: Monitors (resolution, colour depth, arrangement), Sound
   (output, input, volume), Date & Time (time, zone, network time),
   Energy Saver (sleep, shut down), Startup Disk, TCP/IP, AppleTalk,
   Keyboard, Mouse, File Sharing, Chooser (printers). They change the
   real hardware (`system-apps.md`).
2. **The EncoreOS control panel** for everything Mac OS 9 never had.
   It is laid out like Mac OS 9's Sound control panel: sections listed
   on the left, the chosen section on the right. A setting that only
   takes effect when Mac OS starts says so, and the panel offers
   **Restart Now** (it restarts Mac OS the normal way, through Special >
   Restart's route).
3. **Repertoire** for installing, updating and removing Linux programs;
   **Software Update** (EncoreOS's, M5) for EncoreOS itself.
4. **Wi-Fi and network joins** through the Control Strip / TCP/IP
   (`linux-integration-extras.md` §3); **ZeroTier** in its own panel.

## The EncoreOS control panel (first set)

| Section | Setting | Key | Default | Applied by | When |
|---|---|---|---|---|---|
| Mac OS | Memory: 256 MB … 1.5 GB | `mac-memory-mb` | 512 | macrt guest RAM size (`-m`); the Memory control panel shows it as Built-in Memory | next Mac OS start |
| Mac OS | Processor: PowerPC G4 (with AltiVec) / G3 | `mac-processor` | g4 | macrt CPU model | next start |
| Mac OS | Translation: Fastest / Most compatible (much slower) | `mac-translation` | fast | macrt patch 0029 (`ENCOREOS_COMPATIBLE=1`: fast paths off, `translation-roadmap.md`); "Most compatible" is the TCG baseline | next start |
| Mac OS (not shown yet) | Run Multiprocessing tasks on all processors | `mac-mp-all-cores` | on | Multiprocessing Services on host threads (`multicore.md`) | next start |
| Display | Double the size of everything on large displays | `display-double` | on | integer scaling of the Mac screen on high-DPI displays | at once (next display change) |
| Display | Use the PC's graphics card for 3D (OpenGL) | `display-gpu` | on | the GL/RAVE bridge (M7) | next start |
| Network | Connect: through the PC's connection / directly to the PC's network | `net-mode` | nat | macrt network backend (NAT, or bridged for AppleTalk and AFP) | next start |
| Network | AppleTalk with Macs on the network | `net-appletalk` | off | L2 bridge for AppleTalk (M7) | next start |
| Network | Web pages: Automatic / Simple / Full | `net-web` | auto | Simple: webgate (Protoweb, HTTPS gateway); Full: WRP drawing every page in headless Chromium (`encoreos-web.socket`, port 8086); Automatic: Full with 3.5 GB of RAM or more | next start |
| Display | Size of items: Automatic / Actual size / 125% / 150% / 175% / 200% | `display-scale` | auto | Mac screen = monitor size / scale, scaled back up; Automatic from the EDID's physical size (about 72-100 dpi for Mac OS), 200% from 1440 lines without one; replaces "Double the size of everything" (`display-double`=0 still means 100%) | next start |
| Mac OS | Memory: Automatic (1 GB, at most half the PC's memory) / 256 MB ... 1.5 GB | `mac-memory-mb` | auto | macrt -m | next start |
| Mac OS | Macintosh HD: Keep its size / Grow to 16, 32, 64, 128 GB / Grow into the free space | `mac-disk-grow` | 0 (keep) | the session grows the Mac OS Extended disk with `mkhfs -g` before Mac OS starts (never shrinks; at most 128 GB; 1 GB of the data partition stays free; installed EncoreOS only; disks made before 2026-12-21 lack the room and are left as they are) | next start |
| Network | Set the clock over the Internet | `time-network` | 1 | network time on or off; a time set by hand in Date & Time turns it off | at once |
| Power | Start up daily at: Never / 5:00 AM ... 10:00 PM | `power-start-at` (`HH:MM`, 0) | 0 | the hardware clock's alarm, set again every quarter of an hour; needs a PC whose firmware allows it | at once |
| PC Disks | Show the PC's disks in the Finder | `disks-pc` | on | encored mounts and bridges them | at once |
| PC Disks | Show my Linux home folder as a disk | `disks-home` | on | filesystem bridge (`platform-roadmap.md` §7) | at once |
| Linux Apps | Use classic icons for Linux applications | `classic-linux-icons` | on | icon conversion (`linux-integration-extras.md` §1) | at once |
| Linux Apps | Mark Linux applications with a penguin badge | `linux-badge` | on | icon conversion | at once |
| Startup | Show the Startup Disk chooser at every start | `always-show-chooser` | off | boot loader configuration | next PC start |
| Startup | Play the startup sound | `startup-sound` | on | boot splash / macrt | next PC start |

Values are stored in "EncoreOS Preferences" (Preferences folder) as
`key=value` lines. Today the machine settings are applied by the
launcher (`encoreos launch DISK`, `tools/encoreos/settings.py`), which
reads the file from the Mac disk before starting Mac OS: setting Memory
to 1 GB in the panel and restarting shows "Built-in Memory: 1 GB" in
About This Computer. `encored` reads the file over the Bridge when Mac OS
starts and when the panel changes it, applies what can be applied at
once, and passes the rest to `macrt` and the boot loader configuration
for the next start. Memory choices above what the PC can spare are
limited by encored (and said so in the panel), so Mac OS never takes
RAM Linux programs need (`native-performance.md`).

## Later sections

- **Mac OS:** keep Mac OS running in the background when all its
  windows are closed; virtual memory on/off is Apple's Memory panel.
- **Display:** which monitor shows the menu bar is Apple's Monitors.
- **Games:** gamepad mapping (`games-and-input.md`).
- **Privacy & Security:** Linux program permissions (Flatpak portals),
  "Allow Prompter", firmware updates (fwupd).
- **Recovery:** start from the install media, reset settings.
