# Idle cost on the installed 9.2.2 disk (2026-12-17)

Setup: `paravirt,usb-input=off` with the EncoreOS loader, the Mac OS ROM
file, virtio tablet, keyboard and block, booting the installed 9.2.2
virtio disk to the Finder (one Disk First Aid dialog dismissed). Each
window is 20 s, starting 160 s after power-on. Host CPU is per QEMU
thread (`/proc/<pid>/task/*/stat`); guest figures come from QEMU's
`log int` and the two plugins here. Addresses and counts only (see
`docs/clean-room.md`).

| Measure | Value |
|---|---|
| Host CPU, vCPU thread | 23 % of a core |
| Host CPU, main loop | 3 % |
| Guest instructions executed | ~16.5 M/s, so the vCPU is halted ~77 % of the time |
| Program exceptions (`tw`/`twi` traps) | ~19,100/s, at 0x6806e8c0 and 0x6806e8c4 (half each) |
| `sc` | ~1,800/s |
| FPU unavailable | ~560/s |
| Decrementer | ~470/s |
| External | ~5/s |

Where the instructions go (`region.c`, 64 KiB regions):

| Region | Instructions/s | Share |
|---|---|---|
| 0x6806xxxx (contains the trap addresses) | 7.1 M | 44 % |
| 0x00f1xxxx and 0x00f2xxxx (RAM) | 4.6 M | 28 % |
| 0xffcexxxx (ROM) | 1.3 M | 8 % |
| everything else | 3.5 M | 20 % |

Conclusions:

- The traps are not an overhead on top of the idle loop; they are part
  of it. One trap occurs about every 870 guest instructions. With QEMU
  costing well under a microsecond per exception, a cheaper trap/`rfi`
  path in QEMU can save about 1–2 % of a core: not worth a patch under
  rule 7 until the bigger items are done. `trapcost.c` tried to measure
  instructions per trap handler, but the handler does not return to the
  instruction after the trap, so "time in handler" is not well defined;
  it is kept as a tool, not a result.
- The cost is the amount of guest code run per wake-up (~35,000
  instructions per decrementer interrupt), not the wake-up rate alone.
- The installed disk idles at about three times the cost of the install
  CD's desktop measured earlier (8.5 % of a core, mac99, ~270 DECR/s,
  ~6,600 traps/s). Booting with Shift held (meant to turn extensions off)
  did not change it, but whether extensions were actually off was not
  confirmed. Finding what the installed system runs at idle that the CD
  does not is the next step.

## Found: Apple CD/DVD Driver polling an empty CD drive

Startup keys did not work for the extensions-off test (the Shift check
happens before the virtio keyboard driver runs, and the USB attempt
was too late), so the extensions were disabled offline instead, on
throwaway copies of the disk image (hfsutils `hrename` into an
"Extensions (Disabled)" folder). vCPU over 30 s at the idle Finder:

| Disabled | vCPU |
|---|---|
| nothing | 22 % |
| Extensions, Control Panels, Startup Items | 10 % |
| Control Panels only | 24 % |
| Extensions only | 10 % |
| first 84 / 42 / 21 / 10 extensions | 11 / 11 / 11 / 10 % |
| first 5 | 19 % |
| Apple Audio Extension | 22 % |
| Apple Enet + Apple Enet DLPI Support | 19 % |
| AirPort Driver | 19 % |
| **Apple CD/DVD Driver** | **10 %** |

`paravirt` inherited QEMU's default empty IDE CD drive (`ide-cd` on the
MacIO ATA bus); the driver keeps polling it for a disc. Fix: the
machine sets `no_cdrom`, so the empty drive is gone unless `-cdrom` asks
for one. Result on the unmodified installed disk: vCPU **9–10 %** of a
core at idle (from 22 %), Finder normal. 

Readings within one setup vary by about ±1.5 points between runs (the
19 % rows may be noise or a small Ethernet/AirPort cost; sungem goes
away with the virtio-net work anyway). When EncoreOS mounts ISO images
it should do it through a virtio device and our own driver, not an
emulated ATAPI drive, or the same cost comes back.
