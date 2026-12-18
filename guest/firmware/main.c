/*
 * EncoreOS firmware for the paravirt machine: work in progress.
 * Stage so far: reset entry, PCI enumeration and BAR assignment, results
 * written to the RAM log. Next: device tree, client interface, ROM boot
 * (docs/design/paravirt-machine.md, "Step 2 plan").
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include "fw.h"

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
    build_tree(fns, n);
    dt_dump();
    fw_log("done\n");
}
