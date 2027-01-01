# System apps and Linux integration

Status: design, not started. Tracked in [PROJECT.md](../PROJECT.md),
milestones M9 and M10.

EncoreOS ships its own Mac software alongside Apple's: a hardware
inspector, a Linux app manager, control panels for things Mac OS 9 never
had, and the glue that puts Linux programs in real Platinum windows. This
document fixes how those pieces fit together.

## Principles

1. **Apple's panels keep working as the real thing.** Where OS 9 already
   has a control panel (Monitors, Sound, Date & Time, Energy Saver, TCP/IP,
   Startup Disk...), we never replace it. We make the layer underneath it
   real: the display driver reports the PC's actual modes, the Sound
   Manager output component lists the PC's actual audio devices, and so on.
   Apple's panel then configures the PC without knowing it.
2. **New settings follow OS 9 conventions.** One control panel per subject
   in the Control Panels folder, plus Control Strip modules for quick
   toggles, the way AirPort and the PowerBook battery worked. No catch-all
   "Settings" app.
3. **Everything looks native because it is native.** Our apps are Carbon
   CFM applications built with Retro68 against CarbonLib (from the user's
   disc), so their windows, controls and list views are drawn by Apple's
   own Appearance Manager, and they get Data Browser list views.
4. **The guest never gets a shell.** Guest apps call a fixed, versioned
   set of host methods. Each method is on an allowlist, and anything
   destructive needs a confirmation in the guest UI.

## Encore Bridge: the guest-host channel

```
 Mac OS 9 (guest)                                   Linux (host)
 ┌──────────────────────────┐                ┌───────────────────────────┐
 │ Backstage, Repertoire,   │                │ encored (host daemon)     │
 │ control panels, strips   │                │  hw    udev, sysfs, pci/usb│
 │        │                 │                │  net   NetworkManager     │
 │ EncoreBridgeLib (CFM)  ◄─┼─ virtio-vsock ─┼► bt    BlueZ              │
 │        │                 │                │  disp  KMS properties     │
 │ Apple events to apps     │                │  audio PipeWire           │
 └──────────────────────────┘                │  power UPower, logind     │
                                             │  apps  Flatpak, AppStream │
                                             │  win   Wayland bridge     │
                                             │  pty   shells (Prompter)  │
                                             └───────────────────────────┘
```

- **Transport:** virtio-vsock in the paravirt machine. A small guest
  driver exposes it to `EncoreBridgeLib`.
- **Messages:** length-prefixed CBOR. Each message is `{v, id, method,
  args}`, and replies or events reuse `id`. The method set is defined in one
  schema file (`bridge/schema.toml`), from which both the guest C stubs and
  the host dispatch table are generated.
- **Guest side:** `EncoreBridgeLib` is a CFM shared library. Calls are
  asynchronous: a completion routine runs at deferred-task time, or the
  app polls from its event loop. Host events (Wi-Fi dropped, device
  plugged in, battery low) arrive as Apple events sent to subscribed
  applications, which is how OS 9 apps already expect to hear about
  changes.
- **Host side:** `encored` is a separate Rust process, not part of
  `macrt`. That gives crash isolation, lets it hold only the privileges it
  needs (polkit rules per method) while `macrt` stays unprivileged, and
  keeps D-Bus code out of the GPL-2-only runtime.
- **Versioning:** each service has a version number. Guest apps check
  `bridge.version` and gray out features the host lacks.

## Backstage: the hardware inspector

Apple System Profiler shows the Mac that OS 9 thinks it is on, which is
the virtual machine. Backstage shows the real PC behind it.

- **Window:** groups on the left (Overview, Processor, Memory, Graphics &
  Displays, Sound, Storage, Network, USB, PCI, Input, Power, Sensors), the
  parts of the chosen group at the top right, the chosen part's details
  below. Built 2027-01-01: `os/sysapps/backstage.c` with
  `host/encored/src/backstage.rs`.
- **Per part:** name, kind, Linux driver, connection and its speed, maker's
  and device numbers, address, and the last warnings of the kernel about it.
  "given to Mac OS" for cards lent by Real Hardware.
- **Trouble** is marked with a bullet and repeated in the Overview: no
  driver, firmware not found, a disk about to fail.
- **Copy** takes one part, **Copy Everything** all groups as text.
- **Live updates:** groups with readings are asked again every four seconds
  while the window is in front, and drawn only when something changed.
- **It changes nothing.** Turning devices off, unbinding drivers and
  flashing firmware are not offered; disks, sound, power and devices for
  Mac OS have their own places.

## Repertoire: the Linux app manager

A Flathub front end in Platinum style. Flatpak is the only package path
for apps, because the base system is an immutable Buildroot image with no
package manager.

- **Browse and search:** Flathub's AppStream catalogue. `encored` downloads
  it and decodes icons and screenshots into 32-bit pixmaps the guest can
  `CopyBits` directly.
- **Actions:** install, update, remove; show permissions from the
  Flatpak metadata, with Flatseal-style toggles for overrides; show disk
  usage.
- **Installed apps** appear in the Finder as small stub applications in
  `Applications (Linux)`, each with its real icon converted to an `icns`
  family. Double-clicking a stub asks the host to launch the app. The stub
  process stays alive as the app's Mac identity, so the app shows in the
  Application menu and works with Cmd-Tab and Hide Others.
- **AppImage** (one file, no install) gets the same stub treatment when
  dropped on Repertoire.

## Prompter: a terminal for the Linux underneath

Working name: *Prompter*, after the theatre prompter who works from the
wings. A native Mac OS 9 application (Carbon, Platinum appearance) that
opens a shell on the Linux base system.

- **Shell side (`encored`, `term` service, built 2026-12-23):** spawns the user's login
  shell in a pseudo-terminal as the unprivileged EncoreOS user, and
  streams bytes in both directions over the Encore Bridge. It reports
  window size changes (`TIOCSWINSZ`), relays signals (Command-period
  sends SIGINT, as Command-period cancels in Mac OS), and closes cleanly
  when the window closes. Several sessions at once, one per window.
- **Terminal emulation:** the **vt100** crate (MIT) in `encored`, not a
  hand-written parser (rule 5) and not, as first planned, libvterm in Mac
  OS: only rows that changed cross the Bridge.
- **Terminal side (guest app):** It draws with QuickDraw in Monaco or any installed fixed-width
  font, with ANSI 16/256 colours, scrollback, and a real Mac menu bar:
  File (New Window, Save Contents), Edit (Copy and Paste through the
  Scrap Manager), Font and Size, and a Window menu.
- **Mac integration:**
  - Dropping a Finder icon onto the window types its host path (the
    filesystem bridge knows the mapping).
  - Prompter is scriptable: AppleScript `do script "ls -l"` runs a
    command in a new window (built 2026-12-24). `do shell script`
    runs one without a window and returns its output, as on Mac OS X, so
    classic AppleScripts can drive Linux tools.
  - A worksheet mode in the style of MPW (Enter runs the selected
    lines) is a stretch goal.
- **Security:** the shell has the EncoreOS user's rights, no more.
  Administrative commands go through polkit, whose prompt appears as a
  Mac authentication dialog. An "Allow Prompter" switch in the EncoreOS
  control panel can disable the service completely (for kiosks and
  families). The Bridge `pty` service is local only, never exposed on a
  network.
- **Complement, not replacement:** a full Linux terminal from Flathub
  (GNOME Console, Ptyxis and others) will also run in a Platinum window
  once Linux apps in native windows work (M9). Prompter is the
  Mac-native one: available as soon as the Bridge exists (M10),
  scriptable, and in the system's own look.

## Linux apps in native Platinum windows

Every Linux window is a real Mac window, framed by Apple's own Platinum
window definition procedure (WDEF). The Linux app supplies only the
pixels inside.

1. The host runs an embedded Wayland compositor inside `macrt`, with
   Xwayland for X11 apps. It asks every client for server-side
   decorations (`xdg-decoration`), so apps draw no title bar of their own.
2. For each new toplevel, the host tells the app's stub process, which
   calls `NewCWindow` with the standard document WDEF. The title, close,
   zoom and collapse boxes and the grow box are Apple's, drawn by Apple's
   code.
3. The guest reports each proxy window's content rectangle and visible
   region whenever they change. The compositor scans the Linux surface out
   into exactly that region of the display on the GPU, with no copy
   through the guest. Windows layer and clip correctly against Mac
   windows, menus and dialogs.
4. Close, zoom, collapse, drag and grow map to `xdg_toplevel` requests.
   Keyboard focus follows the Mac's front window, and the Linux app gets
   input while its proxy window is frontmost.
5. Popups and menus inside Linux apps are drawn by the compositor above the
   proxy window, clipped to the screen.
6. **Integration:** the clipboard is bridged (Scrap Manager ↔ Wayland data
   device; TEXT, PICT ↔ PNG, styled text ↔ HTML). File-chooser portals
   (`xdg-desktop-portal`) open OS 9's Navigation Services dialogs, so
   Linux apps use the Mac Open and Save dialogs. Drag and drop between
   the Finder, Mac apps and Linux apps is required (rule 9,
   `seamless-linux-apps.md`).
7. **Menus (required, rule 9):** apps that export menus over DBusMenu (most Qt and KDE apps,
   and GTK apps through appmenu modules) get their menus in the Mac menu
   bar.

**Known limit:** apps that always draw client-side decorations (libadwaita)
keep their own header bar inside the Platinum frame. We ship a Platinum
GTK 3/4 and Qt theme so the inside matches the outside as far as possible.

## Settings: Apple's panels, made real

| Apple control panel | What makes it real |
| --- | --- |
| Monitors | Display NDRV reports the KMS modes of each connected display; multi-monitor arrangement maps to the KMS layout |
| Sound | Sound Manager output and input components list the PipeWire devices; volume and mute are the device's real controls |
| Date & Time | Guest clock syncs from the host; the network time server setting drives the host's NTP client; time zone is synced both ways |
| Energy Saver | Sleep timers become the host's idle and suspend policy; Shut Down and Restart power off or reboot the PC |
| Startup Disk | Lists EncoreOS installs and volumes, and sets the boot loader's default entry |
| TCP/IP, AppleTalk | Open Transport over virtio-net; TCP/IP follows the host's network (DHCP through NAT by default, or bridged to the LAN) |
| File Sharing | Works over the bridged network for AppleShare over IP to other Macs |
| Modem, Remote Access | A virtual modem (tcpser style, as in MacintoshPi) dials telnet BBSes |
| Mouse, Keyboard, Keyboard layouts | Work unchanged; the host passes raw events and the layout is synced |
| Memory | Read-only reflection of guest RAM; changing it takes effect at the next boot |
| Chooser | An EncoreOS printer driver lists the host's CUPS printers, including IPP Everywhere printers found on the network |

Apple's Software Update panel contacts servers that no longer exist and is
left alone. EncoreOS updates go through the EncoreOS Update panel below.

## Disks, networks and sharing: Apple's tools see what EncoreOS adds

Request from the project owner: file systems, networking and file sharing
that EncoreOS adds should show up in the Mac's own tools for each area,
not only in new EncoreOS apps. Principle: **plug into the extension point
Apple provided for that area**; patch an Apple application's behaviour at
run time only when no such point exists, and never ship Apple code.

### Disks and file systems

| Apple tool | What it can see today | How EncoreOS extends it |
|---|---|---|
| Finder (volumes, Get Info, Eject, Erase Disk) | HFS, HFS+, ISO 9660, audio CD, FAT through File Exchange | Host file systems (ext4, Btrfs, NTFS, exFAT, APFS read-only, SMB/NFS shares, Linux home folders) appear as volumes through a **File System Manager foreign file system** that talks to the file-system bridge. That is the documented way Mac OS adds file systems (AppleShare, PC Exchange and ISO 9660 are built the same way); Get Info shows the real format and capacity |
| Drive Setup | Disks on Apple's own ATA/SCSI drivers with Apple partition maps | EncoreOS virtual disks (HFS+ volumes in images or partitions) use an EncoreOS block driver that answers Drive Setup's calls, so Initialize, Test Disk and Update Driver work on them. Real PC disks with GPT are **never** offered to Drive Setup for initialisation: a click there would wipe Windows or Linux |
| Disk First Aid | HFS/HFS+ volumes it can read at block level | Works unchanged on EncoreOS's HFS+ volumes. For bridged foreign volumes it has no extension point; research whether its volume list can be extended. Otherwise checking those goes through the host's `fsck` from the EncoreOS panel |
| Startup Disk | Mac OS volumes with a System Folder | Lists EncoreOS installs and sets the boot loader default (already planned) |
| File Exchange (control panel) | PC disks (FAT) and extension mappings | Its type/creator mappings are reused for files on bridged volumes, so a `.txt` on ext4 opens in SimpleText exactly as on a FAT disk |

Partitioning and formatting real PC disks (GPT, ext4, NTFS, exFAT) needs
a tool that knows those formats: an EncoreOS **Drive Setup companion**
in the same Platinum style, running `parted`/`mkfs` on the host through
the Bridge, with the usual warnings. Disk images and the Mac volumes on
them stay Drive Setup's job.

### Networking and sharing

| Apple tool | How EncoreOS extends it |
|---|---|
| TCP/IP, AppleTalk panels | Already planned: Open Transport over virtio-net with a layer-2 backend; TCP/IP mirrors the host's NetworkManager settings |
| Network Browser | Network Services Location (NSL) is a plug-in architecture; Mac OS 9 ships DNS, SLP and NBP plug-ins. An EncoreOS **NSL plug-in** adds SMB shares and DNS-SD/mDNS (Bonjour-style) services found by the host, so modern NAS boxes and PCs appear in Network Browser |
| Chooser | AppleShare over AppleTalk and TCP/IP works unchanged (real vintage Macs, netatalk). Printers through the planned CUPS driver. An SMB "server" entry in the Chooser is possible as a Chooser device package; Network Browser is the better first target |
| Mounting a share | SMB/NFS shares are mounted by the host and appear as volumes through the same foreign file system as local Linux disks; aliases to them work |
| File Sharing panel, Users & Groups | Turning on File Sharing configures netatalk (AFP, for real Macs) **and** Samba (SMB, for Windows, Linux and modern macOS) on the host for the same shared folders, with the users and passwords set in Users & Groups. The panel's activity monitor shows connected users from both |
| Web Sharing | Serves the Web Pages folder from the host's web server through the same mechanism |

### Order and research tasks

1. Read the File System Manager SDK (Apple Developer CD, "Guide – File
   System Manager"), Technote 1189 (disk drivers, File Exchange
   interface) and the NSL 1.1 SDK. Record which calls Drive Setup and
   Disk First Aid make, by observing them under the oracle (traces, not
   disassembly).
2. Foreign file system over the Bridge (with the M5 file-system bridge
   and netatalk-compatible metadata).
3. File Sharing → netatalk + Samba; NSL plug-in for SMB and DNS-SD.
4. EncoreOS block driver that Drive Setup accepts; Drive Setup companion
   for PC disks.

## Settings OS 9 never had: new control panels

Each is a small Carbon control panel built on a shared `EncoreUIKit`
(Platinum layout helpers, Data Browser lists, bridge plumbing).

| Panel | Contents | Control Strip module |
| --- | --- | --- |
| Wireless | Wi-Fi networks, join (WPA2/WPA3; Enterprise later), hidden networks, known networks, airplane mode | Signal strength and quick join, in the style of the AirPort module |
| Bluetooth | Discover, pair, connect, forget; battery levels; game controllers | On or off, and connected devices |
| Display Extras | HDR on or off, SDR brightness in HDR, VRR, refresh rate, rotation, colour temperature (night light), **scaling** (render OS 9 at 1/2 or 1/3 resolution and scale it up, so the desktop is usable on 4K screens) | Brightness |
| Power | Battery health and time remaining, power profiles, lid action, charge limit | Battery, in the style of the PowerBook module |
| Game Controllers | Map gamepads to InputSprocket devices for OS 9 games, and set up rumble and dead zones | none |
| EncoreOS Update | Signed A/B system image updates, release notes, roll back to the previous image | Update available indicator |
| EncoreOS | About, the Linux integration switches (clipboard, file chooser, window bridge), shared folders, recovery tools | none |

## Open questions

- Whether vsock or a dedicated virtio-serial port suits OS 9's interrupt
  model better; to be settled in M5 with the first real guest driver.
- How much of Flathub's catalogue to cache locally for offline browsing.
- Whether Repertoire should also manage EncoreOS's own Mac software
  bundles (drivers, panels), or leave that to EncoreOS Update.
