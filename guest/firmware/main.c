/*
 * EncoreOS firmware for the paravirt machine: work in progress.
 * Stage so far: reset entry, PCI enumeration and BAR assignment, device
 * tree, client interface, booting the Mac OS ROM file. Next: driver
 * install and console
 * (docs/design/paravirt-machine.md, "Step 2 plan").
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include "fw.h"

#ifndef STOP_AFTER_DRIVERS
#define STOP_AFTER_DRIVERS 0
#endif
#ifndef DUMP_TREE
#define DUMP_TREE 0
#endif

static struct pci_fn fns[32];

void fw_main(void)
{
    fw_log("EncoreOS firmware (work in progress)\n");
    int n = pci_scan(fns, 32);
    fw_log("pci: %d functions on pci@f2000000\n", n);
    for (int i = 0; i < n; i++) {
        struct pci_fn *f = &fns[i];
        fw_log("  %2x.%1x %4x:%4x class %6x pin %1x\n", f->devfn >> 3, f->devfn & 7,
               f->vendor, f->device, f->class_rev >> 8, f->irq_pin);
        for (int b = 0; b < f->nbars; b++)
            fw_log("     bar %2x %s %x size %x%s\n", f->bar[b].reg,
                   f->bar[b].io ? "io " : (f->bar[b].mem64 ? "m64" : "mem"),
                   f->bar[b].addr, f->bar[b].size, f->bar[b].prefetch ? " pf" : "");
    }
    for (int i = 0; i < n; i++)
        if (fns[i].vendor == 0x106b && fns[i].device == 0x0022 && fns[i].nbars)
            log_serial(fns[i].bar[0].addr);
    build_tree(fns, n);
    uint32_t ram = (uint32_t)fwcfg_u64(FW_CFG_RAM_SIZE);
    mmu_init(ram, dt_find("/memory@0"), dt_find("/cpus/PowerPC,G4@0"));
    mmu_reserve(0, 0x4000);                      /* exception vectors */
    mmu_reserve(HEAP_ADDR, 0x00f00000 - HEAP_ADDR);   /* firmware heap, log, stacks, data */
    mmu_reserve(0x04000000, 0x00800000);         /* load area (the ROM file) */
    options_from_nvram();
    drivers_install(fns, n, 0x04000000, 0x00400000);
    if (STOP_AFTER_DRIVERS) for (;;) ;
    cif_init();
    if (DUMP_TREE) dt_dump();
    if (boot_rom_file(0x04400000) < 0) {
        fw_log("Mac OS was not started.\n");
        console_alert("EncoreOS could not start Mac OS");
    }
    fw_log("done\n");
}
