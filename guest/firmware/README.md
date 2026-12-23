# EncoreOS firmware for the paravirt machine (work in progress)

Replaces OpenBIOS on `paravirt` (plan: `docs/design/paravirt-machine.md`,
"Step 2 plan"). Small C program, no Forth, MIT licence, built with a
PowerPC cross compiler (`gcc-powerpc-linux-gnu`):

    guest/firmware/build.sh OUT
    qemu-system-ppc -M paravirt,... -bios OUT/encoreos-fw.elf

## Done

1. **Reset entry** (`entry.S`): real mode at 0xfff00100; sets MSR, the
   time base, the decrementer and the BATs explicitly (state Mac OS leaves
   behind is what stops OpenBIOS from restarting), stack in RAM, copies
   `.data`, clears `.bss`.
2. **PCI** (`pci.c`): enumerates bus 0 of Uni-North's `pci@f2000000`,
   sizes BARs (32- and 64-bit), assigns memory from 0x80000000 and I/O
   from 0x1000, enables decoding and bus mastering. Checked on
   `paravirt` with virtio-net, two virtio-input and virtio-blk: the same
   8 functions as OpenBIOS finds, with the same I/O and 32-bit memory
   addresses; 64-bit BARs land at other (equally valid) addresses because
   OpenBIOS aligns them differently.
3. **Device tree** (`tree.c`, `devtree.c`, `tree_static.c`): nodes and
   properties, lookup by path, a text dump. The fixed parts (root,
   options, CPU, memory, ROM, NVRAM, Uni-North, MacIO's children) are
   generated from the OpenBIOS tree by `research/ofw/gen_static_tree.py`;
   frequencies and RAM size come from fw_cfg; the host bridge (with its
   interrupt map), one node per PCI function, MacIO's PCI properties,
   interrupt-parent links, /aliases and the virtio disk's `disk` child are
   built from the scan, named and described the way OpenBIOS does.
   `research/ofw/compare_trees.py` against the OpenBIOS dump leaves only
   the expected differences: /chosen instance handles and MMU
   `available`/`translations` (piece 4), the PCI host's `available`,
   phandle values, 64-bit BAR addresses, and OpenBIOS's own packages.

4. **Client interface and memory** (`cif.c`, `mmu.c`, `exc.S`): the
   services the 9.2.2 Trampoline uses (recorded with
   `research/ofw/ciftrace.c` in `full=` mode), /chosen instance handles,
   `/memory` and MMU `available`/`translations` kept current. Client
   claims are identity-mapped top-down; the client runs with translation
   on over a 64 KiB hashed page table at the top of RAM, filled lazily by
   the DSI/ISI handlers (vector stubs copied to low RAM, `ba` into the
   firmware). The firmware itself runs untranslated.
5. **Drivers** (`drivers.c`): the virtio NDRVs are taken from the EncoreOS
   driver loader the machine places at 0x4000000 (PEF containers, matched
   by their `pci1af4,DDDD` driver description) and set as
   `driver,AAPL,MacOS,PowerPC` on the PCI function nodes; the display
   NDRV comes from fw_cfg `ndrv/qemu_vga.ndrv`. The standard VGA is put
   in the host's mode through its Bochs VBE registers (MMIO BAR 2).
6. **ROM boot** (`boot.c`): reads the offset/size constants from the
   Mac OS ROM file's boot script, checks its Adler-32 over the file's
   exact size (fw_cfg `opt/encoreos/macos-rom-size` from macrt patch
   0025; machines without it: the last non-zero byte), copies the
   compressed Toolbox to 4 MiB-aligned memory and publishes it in
   `/rom/macos`, loads the Trampoline ELF, sets `bootpath` and the
   compatibility `copyright` property, and starts the client.

Startup disk: a virtio 9P share, else the first virtio block disk, else the
first ATAPI CD; with C among the startup keys (`-fw_cfg
name=opt/encoreos/startup-keys,string=c`) the CD comes first, as on a
real Mac (the EncoreOS session's first start).

Result (2026-12-18): Mac OS 9.2.2 starts from a virtio disk to the Finder
with no OpenBIOS, and from the install CD on IDE (with no virtio disk,
bootpath names the first ATAPI device found on MacIO's ATA buses); all 7 probe suites match (479/479) on it, run with
`ENCOREOS_FIRMWARE=fw.elf ENCOREOS_MACOS_ROM=rom` in the oracle; **Restart works** (the firmware starts cleanly from
reset, which OpenBIOS could not) and **Shut Down powers the machine off**.

Run it with the same machine properties as before (`macos-rom=`,
`ndrvloader=`) plus `-bios OUT/encoreos-fw.elf -serial file:LOG`. The
log goes to RAM at 0x00d00000 and, once MacIO is placed, to the first
serial port, because Mac OS reuses that RAM. Build options (via
`EXTRA_CFLAGS`): `-DCIF_TRACE=1` logs every client-interface call,
`-DDUMP_TREE=1` dumps the device tree, `-DSTOP_AFTER_DRIVERS=1` stops
before booting.

7. **Error console** (`console.c`): when Mac OS cannot be started, or an
   exception hits before Mac OS takes over, a Mac OS 9 Platinum alert on
   the boot framebuffer (grey bevelled box, caution icon, bold title,
   default-button ring) shows the messages from the boot step on, sized
   to the text. The proportional font (`font_sys.c`) is rasterised from
   Fira Sans (SIL OFL) by `tools/gen_font.py`, 2-bit coverage blended
   onto the grey; regenerate with
   `tools/gen_font.py > font_sys.c`.

## Next

8. Make this firmware the machine's default; then the OpenBIOS-only
   workarounds go (`vga-ndrv?`,
   `no_cdrom` where it was for OpenBIOS, host relaunch on restart).
9. Booting from a System Folder on a 9P share (bootpath already prefers
   the share, as the loader did; a "Host Files" share mounts next to the
   startup disk, checked; booting from the share itself untested).

`-prom-env` settings reach the firmware the way they reached OpenBIOS:
QEMU writes them into NVRAM's "system" partition and the firmware copies
them to /options (`vga-ndrv?=false` keeps the Open Firmware mode).


PRAM (2026-12-23): Mac OS finds its driver through the first node whose
`device_type` is "nvram". That is a child of the PMU here, as in PowerBooks,
and macrt answers the PMU's NVRAM commands (macrt patch 0030); the
memory-mapped node keeps its path for the loader but not that type.

Virtio device types (2026-12-18): modern PCI IDs are 0x1040 + the virtio type; the driver matching used 0x1041, which shifted every modern-only device down by one and put the console (0x1043) on the block driver's slot. Fixed; the listing now reads input 18, sound 25, console 3, as in the virtio specification.
