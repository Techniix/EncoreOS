# Linux apps, hardware and networking: icons, drivers, Wi-Fi, ZeroTier

Requested 2026-12-18. Extends `system-apps.md` (Repertoire, the new
control panels) and the host stack in M5–M9. Everything here must feel
like part of Mac OS 9: Platinum windows, classic control panels and
Control Strip modules, Finder icons, no Linux dialogs shown to the user.

## 1. Mac OS 9 style icons for Linux apps

Goal: a Linux app installed from Flathub (Chrome, VLC, Discord, Steam,
OBS, ...) appears in the Finder, the Apple menu and the Application
menu with a proper classic icon family, not a scaled PNG.

### What a classic icon family needs

Mac OS 9 shows an icon at 32×32 and 16×16 (and 48×48 'icns' sizes for
OS 8.5+), in 1-bit, 8-bit (the system 256-colour palette) and 32-bit
with an 8-bit mask, plus generated selected and open states. Classic
icons are lit from the top left, sit on a slight drop shadow and keep a
crisp 1-pixel outline at 32×32 and 16×16.

### Owner requirements (2026-12-18)

- **Automatic, always.** Every Linux app gets a classic icon family the
  moment it is installed (and existing apps when EncoreOS starts), with
  no action by the user.
- **The original icons are never exposed.** Wherever Mac OS 9 shows an
  app (Finder, Apple menu, Application menu, Get Info, Open/Save
  dialogs, alerts, Control Strip, window proxy icons) it shows the
  classic family. Before conversion finishes, the generic classic
  application icon stands in, never the app's own PNG/SVG. Linux-side
  surfaces that EncoreOS themes (the Platinum GTK/Qt theme, the file
  chooser bridge) use the converted icons too.
- **One switch to turn it off**: "Use classic icons for Linux
  applications" (on by default) in the EncoreOS control panel's
  Linux Applications section; off shows each app's own icon, scaled
  only. The setting is stored by `encored` and applies at once (stubs'
  icons are swapped, nothing is reinstalled).

### How EncoreOS gets one, in order

1. **Our own curated overrides** (`guest/icons/apps/`), keyed by
   Flatpak/AppStream ID. Drawn by EncoreOS in classic style for apps
   whose publisher allows it. Only for icons whose licence and the
   publisher's brand rules allow a redrawn version (for example many
   free-software apps with CC or GPL artwork, checked one by one and
   recorded in `guest/icons/apps/LICENSES.md`).
2. **Automatic conversion of the app's own icon**, done on the user's
   machine at install time by `encored`, for every other app. The app's
   logo is kept as the publisher drew it (Google, Discord and other
   brand guidelines do not allow altering the logo itself). Only
   format work is done: pick the best source size (SVG preferred),
   render it at 32/16/48 with size-aware sharpening, map the 8-bit
   variant to the Mac OS system palette with ordered dithering, build
   1-bit and 8-bit masks, and add the classic drop shadow outside the
   artwork. Result cached as an 'icns' resource on the app's Finder
   stub.
   Implemented as `encoreos icon convert` (`tools/encoreos/icons/convert.py`,
   2026-12-18); `encored` will call the same code.
3. **Generic classic icons drawn by EncoreOS** (application, document
   by MIME type, folder kinds), all original, used when an app ships no
   icon or only an unusable one.

No icon in the repository comes from Apple (clean-room rule); the
classic look is reproduced from the published Human Interface
Guidelines, not copied.

Reuse check (before drawing anything): search for existing
classic-Mac-style Linux icon themes with a clear free licence and no
Apple-derived artwork; use what qualifies, record it in the Reuse audit.

Targets for the first override set (licence permitting): VLC, GIMP,
Inkscape, Blender, LibreOffice, Firefox, Thunderbird, OBS Studio,
Audacity, Krita, Steam (conversion only), Chrome (conversion only),
Discord (conversion only), Spotify (conversion only), Zoom (conversion
only), plus ~40 more by Flathub install count.

## 2. Modern hardware out of the box

The host layer is mainline Linux, so hardware support is Linux's,
shipped complete:

- Kernel: current stable, with the full `linux-firmware` set and
  Intel/AMD microcode in the image.
- Graphics: Mesa (AMD, Intel, NVIDIA via NVK/nouveau) works without
  extra steps.
- **Driver installer** (like Linux Mint's Driver Manager), as a
  Platinum control panel "Drivers": detects hardware that works better
  with a proprietary driver (NVIDIA's driver for CUDA/NVENC and best
  performance, Broadcom `wl`, some printers/scanners), shows the
  licence, and installs it on request. The base image is immutable, so
  drivers ship as signed system extensions (systemd-sysext images)
  built for the exact kernel of each EncoreOS release; an update
  downloads the matching extension with the new image (A/B update).
  NVIDIA: open kernel modules (Turing and newer) plus NVIDIA's
  user-space, downloaded from NVIDIA, never redistributed by us unless
  the licence allows.
- First boot (Setup Assistant, `boot-experience.md`) offers the
  Drivers panel when it finds such hardware.

## 3. Wi-Fi up to Wi-Fi 7, WPA3

- Wi-Fi 6/6E/7 cards: Intel AX2xx/BE200 (`iwlwifi`), MediaTek
  MT7921/MT7922/MT7925 (`mt76`), Qualcomm WCN785x (`ath12k`), Realtek
  (`rtw89`). Needs a recent kernel and current firmware; the release
  checklist tests at least one card of each family.
- Security: WPA2, **WPA3-Personal (SAE)** including transition mode,
  6 GHz (which requires WPA3), WPA3-Enterprise later. Supplicant: `iwd`
  (simpler, good WPA3/SAE support) behind NetworkManager; fall back to
  `wpa_supplicant` for cards where iwd misbehaves. Final choice in M5,
  recorded in the decision log.
- UI: the Wireless control panel and its Control Strip module
  (`system-apps.md`); joining a network from the classic AirPort-style
  menu.

## 4. ZeroTier, built in

Purpose: LAN games and file sharing over the internet as if on one
network. Classic games (Marathon, Myth, Unreal Tournament, ...) find each
other by broadcast; ZeroTier is a layer-2 virtual Ethernet, so broadcast
works.

- **Licence:** since ZeroTierOne 1.16 (2025-08) the core and service
  are MPL-2.0; only the network controller is under a commercial
  licence and is not in default builds. EncoreOS bundles the MPL client
  only. Networks are created at my.zerotier.com or a self-hosted
  controller; the UI can link there.
- **Integration:**
  - "ZeroTier" control panel (Platinum): join or leave a network by ID,
    see status, assigned addresses and members, approve-request hint.
  - Control Strip module: connected networks, quick join or leave.
  - Mac OS 9 networking: the guest's virtio-net Open Transport driver
    (M7) can bridge to a ZeroTier network, so TCP/IP **and AppleTalk**
    games and file sharing in Mac OS 9 see peers on that network. The
    TCP/IP control panel's configurations can name a ZeroTier network.
  - Linux apps see the ZeroTier interface normally.
- Settings are stored by `zerotier-one` on the persistent data
  partition; the Setup Assistant offers to join a network.

## 5. Flathub

Already planned: Flatpak is the only Linux package path, browsed in
Repertoire (`system-apps.md`). The icon conversion in section 1 runs
when Repertoire installs an app.
