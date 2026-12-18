# virtio-net driver for Mac OS 9 (Open Transport)

`ndrv-net` is an Open Transport Ethernet driver (a DLPI STREAMS driver,
service category `'otan'`) for QEMU's virtio-net PCI device
(`pci1af4,1000`). It replaces the emulated Sun GEM Ethernet that Mac OS 9
used through Apple's driver, so the `paravirt` machine can drop sungem
(see `docs/design/paravirt-machine.md`) and so EncoreOS can later bridge
networks such as ZeroTier into Mac OS 9.

Licence: GPL-2.0-or-later (it includes SheepShaver code).

## Parts

| Part | Origin | What it does |
|---|---|---|
| `sheepshaver/ether.cpp`, `ether.h`, `ether_defs.h` | SheepShaver (Christian Bauer, Marc Hellwig and contributors), GPL-2.0-or-later, unmodified; commit in `sheepshaver/UPSTREAM` | The DLPI side: streams, bind/unbind, SAP and SNAP handling, Ethernet II, 802.2 and IPX framing, multicast lists, fast path, DL_UNITDATA in and out |
| `src/glue.cpp` | EncoreOS (structure from SheepShaver's `EthernetDriver/Ethernet.cpp` stub) | Driver description, STREAMS tables, `ValidateHardware`, `GetOTInstallInfo`, `InitStreamModule` (starts the device, then SheepShaver's init), C/C++ bridges |
| `src/virtio-net.c` | EncoreOS, on classicvirtio's transport and virtqueue (MIT) | The device: feature negotiation (MAC, VERSION_1 only), 32 receive and 32 transmit 2 KiB buffers, MAC address, transmit from mblk chains, receive through a secondary interrupt handler into the DLPI code |
| `src/sysdeps.h`, `cpu_emulation.h`, `macos_util.h`, `debug.h` | EncoreOS | Lets SheepShaver's emulator-side code build as native PowerPC code: identity address mapping, direct calls through CFM transition vectors, logging to classicvirtio's virtio-serial log |

SheepShaver runs this DLPI code on the host and calls into Open Transport
through emulator thunks. Here it runs inside Mac OS, so each thunk is a
plain call through a function pointer looked up with the Code Fragment
Manager, as SheepShaver itself does.

## Build

Built with the other classicvirtio drivers by
`guest/classicvirtio/build-universal.sh` (Apple's Universal Interfaces,
local or the optional CI job), which calls `build.sh`. The resulting
`ndrvloader` carries ndrv-net too, and marks the virtio-net node
`device_type "network"` as real Macs and SheepShaver do.

## Status (2026-12-18)

Checked on the installed 9.2.2 disk on `paravirt` with
`-netdev user -device virtio-net-pci`, no sungem:

- Open Transport loads the driver at startup; the TCP/IP control panel
  shows it as "Ethernet".
- AppleTalk transmits (AARP and multicast).
- TCP/IP: DHCP lease (10.0.2.15), ARP, DNS, and Internet Explorer 5
  loads a plain HTTP page. (HTTPS sites fail, as they do on any OS 9
  browser without modern TLS.)

Not done yet: multicast filtering in the device (the device passes all
multicast and the DLPI layer filters), link-state reporting, statistics
for the Apple System Profiler, a bridge to ZeroTier.
