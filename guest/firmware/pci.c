/*
 * EncoreOS firmware: PCI enumeration on the paravirt machine's main PCI
 * bus (Uni-North "pci@f2000000"): find every function on bus 0, size its
 * BARs, assign addresses and enable decoding and bus mastering. Replaces
 * what OpenBIOS does today ("No PCI init: the BIOS will do it" in the
 * machine).
 *
 * Config access: QEMU's Uni-North takes x86-style addresses when bit 31 is
 * set (bus << 16 | devfn << 8 | register) at CONFIG_ADDR; data at
 * CONFIG_DATA + (register & 3). Both little-endian.
 *
 * Address map: memory BARs from 0x80000000 (the bus's memory hole), I/O
 * BARs from 0x1000 in the bus's I/O space (seen by the CPU at 0xf2000000),
 * as OpenBIOS assigns them (research/ofw/devtree-paravirt-openbios.txt).
 * Memory BARs are placed largest first once every function is sized: BAR
 * sizes are powers of two, so in that order each one is naturally aligned
 * with no gaps. In bus order a large aperture (an emulated Radeon with 64
 * MiB of video memory has a 128 MiB one) left most of the window unused
 * for alignment and the rest no longer fitted.
 *
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include "fw.h"
#include "io.h"

#define CONFIG_ADDR ((volatile uint32_t *)0xf2800000)
#define CONFIG_DATA 0xf2c00000u

#define MEM_BASE 0x80000000u
#define MEM_END  0xf0000000u   /* macrt's paravirt PCI hole: 1.75 GiB (macrt patch 0012) */
#define IO_BASE  0x00001000u
#define IO_END   0x00800000u

static uint32_t cfg_addr(int devfn, int reg) { return 0x80000000u | (devfn << 8) | (reg & 0xfc); }

static uint32_t cfg_read32(int devfn, int reg)
{
    out_le32(CONFIG_ADDR, cfg_addr(devfn, reg));
    return in_le32((volatile uint32_t *)CONFIG_DATA);
}

static void cfg_write32(int devfn, int reg, uint32_t v)
{
    out_le32(CONFIG_ADDR, cfg_addr(devfn, reg));
    out_le32((volatile uint32_t *)CONFIG_DATA, v);
}

static uint16_t cfg_read16(int devfn, int reg)
{
    out_le32(CONFIG_ADDR, cfg_addr(devfn, reg));
    return in_le16((volatile uint16_t *)(CONFIG_DATA + (reg & 2)));
}

static void cfg_write16(int devfn, int reg, uint16_t v)
{
    out_le32(CONFIG_ADDR, cfg_addr(devfn, reg));
    out_le16((volatile uint16_t *)(CONFIG_DATA + (reg & 2)), v);
}

static uint32_t align_up(uint32_t v, uint32_t a) { return (v + a - 1) & ~(a - 1); }

int pci_scan(struct pci_fn *fns, int max)
{
    uint32_t mem = MEM_BASE, io = IO_BASE;
    int n = 0;

    for (int devfn = 0; devfn < 256 && n < max; devfn++) {
        uint32_t id = cfg_read32(devfn, 0x00);
        if ((id & 0xffff) == 0xffff || id == 0)
            continue;
        struct pci_fn *f = &fns[n++];
        f->devfn = devfn;
        f->vendor = id & 0xffff;
        f->device = id >> 16;
        f->class_rev = cfg_read32(devfn, 0x08);
        uint32_t r3c = cfg_read32(devfn, 0x3c);
        f->irq_pin = r3c >> 8 & 0xff;
        f->min_grant = r3c >> 16 & 0xff;
        f->max_latency = r3c >> 24;
        f->cache_line = cfg_read32(devfn, 0x0c) & 0xff;
        f->status = cfg_read32(devfn, 0x04) >> 16;
        f->nbars = 0;

        uint8_t hdr = cfg_read32(devfn, 0x0c) >> 16 & 0x7f;
        f->header_type = hdr;
        uint32_t ss = hdr == 0 ? cfg_read32(devfn, 0x2c) : 0;
        f->subsys_vendor = ss & 0xffff;
        f->subsys_id = ss >> 16;
        int nbar = hdr == 0 ? 6 : hdr == 1 ? 2 : 0;
        uint16_t cmd = cfg_read16(devfn, 0x04);
        cfg_write16(devfn, 0x04, cmd & ~3);   /* decoding off while sizing */

        for (int b = 0; b < nbar; b++) {
            int reg = 0x10 + b * 4;
            uint32_t orig = cfg_read32(devfn, reg);
            cfg_write32(devfn, reg, 0xffffffff);
            uint32_t probe = cfg_read32(devfn, reg);
            cfg_write32(devfn, reg, orig);
            if (probe == 0 || probe == 0xffffffff)
                continue;
            struct pci_bar *bar = &f->bar[f->nbars++];
            bar->reg = reg;
            bar->io = probe & 1;
            bar->mem64 = !bar->io && (probe & 6) == 4;
            bar->prefetch = !bar->io && (probe & 8);
            uint32_t size = ~(probe & (bar->io ? ~3u : ~15u)) + 1;
            if (bar->io) size &= 0xffff;
            bar->size = size;
            if (bar->io) {
                io = align_up(io, size);
                bar->addr = io;
                io += size;
                cfg_write32(devfn, reg, bar->addr);
            } else {
                if (bar->size < 0x1000) bar->size = 0x1000;
                bar->addr = 0;               /* placed below, largest first */
            }
            if (bar->mem64) b++;
        }
        f->command = cmd;
    }

    /* memory BARs, largest first (sizes are powers of two) */
    for (;;) {
        struct pci_fn *bf = 0;
        struct pci_bar *best = 0;
        for (int i = 0; i < n; i++)
            for (int b = 0; b < fns[i].nbars; b++) {
                struct pci_bar *bar = &fns[i].bar[b];
                if (!bar->io && !bar->addr && (!best || bar->size > best->size)) {
                    best = bar;
                    bf = &fns[i];
                }
            }
        if (!best) break;
        mem = align_up(mem, best->size);
        best->addr = mem;
        mem += best->size;
        cfg_write32(bf->devfn, best->reg, best->addr);
        if (best->mem64) cfg_write32(bf->devfn, best->reg + 4, 0);
    }
    /* I/O, memory, bus master */
    for (int i = 0; i < n; i++)
        cfg_write16(fns[i].devfn, 0x04, fns[i].command | 7);
    if (mem > MEM_END || io > IO_END)
        fw_log("pci: address space exhausted\n");
    return n;
}
