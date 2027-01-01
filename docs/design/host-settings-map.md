# Everything the PC can do, reachable from Mac OS 9

*Owner requirement, 2026-12-19: "If there are any settings or features
of the host or Linux that can't be accessed in Mac OS 9, we need control
panel apps or access somewhere (the appropriate places) … Anything that
would be out of reach inside Mac OS 9 needs something inside of it to be
able to get to it in order for EncoreOS to be complete."* (Rule 10 made
exhaustive.)

**The rule.** Every setting and status of the PC and of the Linux system
underneath has a home inside Mac OS 9, in the place a Mac OS 9 user would
look for it:

1. **An Apple control panel or Control Strip module that already covers
   the subject is made real** (Energy Saver really sleeps the PC, Date &
   Time really sets the clock), never duplicated.
2. **A subject Mac OS 9 had on some Macs only** (PowerBook battery,
   trackpad, brightness) gets an EncoreOS panel or module in the style of
   Apple's own for those Macs.
3. **A subject Mac OS 9 never had** (Bluetooth, Wi-Fi 6, HDR) gets a new
   EncoreOS control panel and, where it has a status worth seeing at a
   glance, a Control Strip module; nothing goes in a catch-all "advanced"
   panel.
4. **Hardware keys** (brightness, volume, keyboard light, sleep, airplane
   mode, the power button, the lid) do what the key says at once, with
   the Mac-style on-screen feedback where Mac OS 9 had one.

A subject is "done" when a person can see and change it without leaving
Mac OS. This table is the completeness checklist; every row is a task in
`docs/PROJECT.md` (M11).

## The map

| Subject | Where in Mac OS 9 | How |
|---|---|---|
| **Power: sleep, display sleep, disk sleep, scheduled start/shut down** | Energy Saver (Apple's) | Its settings drive the PC's idle policy: display off, system suspend (s2idle/S3), timed start/shut down through the RTC alarm. Special > Sleep suspends the PC |
| **Power: lid, power button, low battery action, power profile (quiet/balanced/performance), charge limit** | Energy Saver gains a "PC" section through EncoreOS (an Energy Saver plug-in where its architecture allows, else an EncoreOS "Power" panel beside it) | logind HandleLidSwitch / power key, power-profiles-daemon, the battery's charge_control_end_threshold |
| **Battery: charge, time left, charging, health** | Control Strip "Battery" module in the style of PowerBook's Battery Monitor; Power panel shows health and cycles | UPower over the Bridge; low-battery warnings as Mac alerts with the Mac's sound |
| **Display brightness** | Control Strip brightness module (as PowerBooks had); brightness keys | /sys/class/backlight (or DDC/CI for external monitors) |
| **Screen size, refresh, scaling, GPU** | EncoreOS control panel (Display, Graphics) — done; Monitors stays the Mac's view of the same modes | KMS, session |
| **Several displays, mirroring, arrangement, rotation** | Monitors (Apple's) made real, multi-display | KMS layout; macrt one Mac screen per display |
| **Night light, HDR, VRR** | Display Extras panel | KMS properties, gamma ramps |
| **Volume, mute, output and input device (speakers, headphones, HDMI, USB, Bluetooth), mic level** | Sound control panel (Apple's) made real: Output/Input list PipeWire devices; Control Strip Sound Volume; volume keys | PipeWire / WirePlumber over the Bridge |
| **Wi-Fi** | Control Strip "EncoreOS Wi-Fi" and Wi-Fi control panel — done (hidden networks, preferred order, captive portals to do) | NetworkManager |
| **Ethernet, IP settings, proxy, VPN** | TCP/IP (Apple's) shows the Mac side; an EncoreOS "Network" panel for the PC side: wired status, DHCP/static, DNS, VPN (WireGuard, OpenVPN) | NetworkManager |
| **Airplane mode** | Wi-Fi Control Strip menu and the Bluetooth panel; the airplane key | rfkill |
| **Bluetooth** | Bluetooth control panel + Control Strip module: discover, pair, connect, forget, battery of devices | BlueZ |
| **Keyboard: layout, repeat, function keys, keyboard light, Caps Lock/Command mapping** | Keyboard (Apple's) made real for layout and repeat; an EncoreOS "Keyboard Extras" section for the PC-only parts (Fn behaviour, backlight) | evdev/udev hwdb, /sys/class/leds |
| **Mouse and trackpad: speed, tap to click, scrolling direction, two-finger click, palm rejection** | Mouse (Apple's) made real for speed; "Trackpad" panel in the style of PowerBook's | the touchpad helper's libinput settings |
| **Serial ports and adapters, USB devices for Mac OS alone** | Real Hardware panel | sysfs, macrt (chardev-change, usb-host) |
| **Game controllers** | Game Controllers panel (InputSprocket mapping) | evdev, SDL |
| **Date, time, time zone, network time** | Date & Time (Apple's) made real | timedatectl, chrony |
| **Language and region, keyboard input methods (CJK)** | Text, Numbers, Keyboard (Apple's) synced to the PC's locale; input methods for Linux apps follow the Keyboard menu | localectl, fcitx5/IBus |
| **Printers and scanners** | Chooser and Desktop Printers (EncoreOS driver over CUPS); scanners for Linux apps through SANE | CUPS, IPP Everywhere |
| **Disks: PC disks on the desktop, USB sticks, SD cards, eject, health (SMART), partition/format** | Finder volumes (foreign file system), Drive Setup companion for PC disks, health in Apple System Profiler | udisks2, smartctl |
| **Install EncoreOS to the disk, dual boot with Windows, which system starts** | Install EncoreOS app; Startup Disk (Apple's) lists Windows and EncoreOS and sets the default | boot loader |
| **Updates: EncoreOS, firmware (UEFI, SSD, docks), Linux apps** | EncoreOS Update panel (and its Control Strip indicator); Repertoire for Linux apps | A/B images, fwupd, Flatpak |
| **Linux apps: install, permissions (files, camera, mic, network), storage use** | Get Linux Apps; Linux App Settings (done 2027-01-01) | Flatpak; linux-run's sandbox |
| **Camera and microphone for Linux apps** | Repertoire permissions; the camera light / privacy indicator as a Control Strip module | PipeWire portals |
| **Notifications from Linux apps** | Notification Manager alerts (planned) and a "Notifications" panel for which apps may notify | portal |
| **File Sharing, Remote access** | File Sharing (Apple's) made real (netatalk + Samba); remote login is off and has no UI by design | netatalk, Samba |
| **Security: disk encryption, firewall, secure boot status** | EncoreOS "Security" panel | LUKS, nftables (done: encored firewall.rs, in the Network section), mokutil |
| **Hardware and system information** | Apple System Profiler shows the PC (processors, memory, disks, PCI/USB devices, GPU, battery); Backstage for live details | sysfs, /proc |
| **Logs and problem reports** | EncoreOS panel, Startup: "Save a Report to a USB Stick" — done | journald |
| **Restart / shut down the PC** | Special menu (Shut Down powers off) and EncoreOS panel buttons — done | systemd |
| **Linux terminal (for those who want it)** | Prompter | Bridge pty |
| **Accessibility: zoom, larger text, high contrast, screen reader** | Apple's CloseView and Easy Access made real; text size through "Size of items" | macrt scaling, Orca for Linux apps |
| **Thermals and fans** | Status in Backstage; the power profile sets the fan policy | hwmon |

Anything found later that is not in this table is added to it (and to
M11) when it is found; a feature of the PC with no row here is a bug.
