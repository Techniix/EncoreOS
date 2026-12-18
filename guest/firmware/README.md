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

Output goes to a text log in RAM at 0x00d00000, read with QMP
`pmemsave` until there is a console.

## Next

4. The client-interface services from the trace, /chosen, MMU state.
5. Driver install (the classicvirtio loader's job today), 6. ROM boot,
7. error console.
