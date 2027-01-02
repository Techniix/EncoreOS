/*
 * EncoreOS firmware: build the device tree the Mac OS ROM reads.
 *
 * Fixed parts come from tree_static.c (generated from the OpenBIOS tree for
 * this machine, see research/ofw/gen_static_tree.py); this file adds what
 * depends on the run: sizes and frequencies from fw_cfg, the PCI host
 * bridge with its interrupt map, one node per PCI function from the scan
 * (named and described the way OpenBIOS does, so drivers and the ROM see
 * the same tree), MacIO's PCI properties, interrupt-parent links and
 * /aliases. /chosen gets its instance handles with the client interface.
 *
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include "fw.h"

struct static_prop { const char *name; uint32_t len; const uint8_t *data; };
struct static_node { const char *path; const struct static_prop *props; };
extern const struct static_node static_tree[];


#define PCI_HOST_PATH "/pci@f2000000"
#define PIC_PATH "/pci@f2000000/mac-io@c/interrupt-controller@40000"
#define UNIN_IRQ_BASE 0x1b   /* Uni-North PCI interrupts 0x1b-0x1e on the OpenPIC */

/* Create a node for each path component that does not exist yet */
static struct dt_node *mknode(const char *path)
{
    struct dt_node *n = dt_find(path);
    if (n) return n;
    /* split off the last component */
    int len = fw_strlen(path), cut = len;
    while (cut > 0 && path[cut - 1] != '/') cut--;
    char parent[256], name[64], unit[32];
    memcpy(parent, path, cut > 1 ? cut - 1 : 1);
    parent[cut > 1 ? cut - 1 : 1] = 0;
    const char *comp = path + cut;
    int i = 0, u = -1;
    for (; comp[i] && i < 63; i++) {
        if (comp[i] == '@') { u = i; break; }
        name[i] = comp[i];
    }
    name[u >= 0 ? u : i] = 0;
    if (u >= 0) {
        int k = 0;
        for (const char *s = comp + u + 1; *s && k < 31; s++) unit[k++] = *s;
        unit[k] = 0;
    }
    return dt_node(mknode(parent), name, u >= 0 ? unit : NULL);
}

static void add_static(const char *prefix_only)
{
    for (const struct static_node *sn = static_tree; sn->path; sn++) {
        if (prefix_only && fw_strncmp(sn->path, prefix_only, fw_strlen(prefix_only)))
            continue;
        if (!prefix_only && !fw_strncmp(sn->path, PCI_HOST_PATH, fw_strlen(PCI_HOST_PATH)))
            continue;
        struct dt_node *n = fw_strcmp(sn->path, "/") ? mknode(sn->path) : dt_root;
        for (const struct static_prop *p = sn->props; p->name; p++)
            dt_prop(n, p->name, p->data, p->len);
    }
}

/* ---- PCI ---- */

static const char *pci_name(const struct pci_fn *f, const char **type)
{
    uint32_t cls = f->class_rev >> 8;
    static char buf[24];
    *type = NULL;
    if (f->vendor == 0x106b && f->device == 0x0022) { *type = "mac-io"; return "mac-io"; }
    if ((cls >> 8) == 0x0c03) { *type = "usb"; return "usb"; }
    if (f->vendor == 0x1234 && f->device == 0x1111) { *type = "display"; return "QEMU,VGA"; }
    /* emulated ATI Radeon R100 (QEMU ati-vga,model=r100): named as the
       PCI Radeon Mac Edition's FCode names it, so Mac OS 9's own "ATI
       Driver Update" extension matches it and drives the card (3D) */
    if (f->vendor == 0x1002 && f->device == 0x5144) { *type = "display"; return "ATY,Rage6p"; }
    if (f->vendor == 0x1af4 && (f->device == 0x1000 || f->device == 0x1041)) { *type = "network"; return "virtio-net"; }
    if ((cls >> 16) == 0x01) { *type = "scsi"; return "scsi"; }
    char *q = buf;
    memcpy(q, "pci", 3); q += 3;
    q = fw_hex(q, f->vendor); *q++ = ',';
    fw_hex(q, f->device);
    return buf;
}

/* phys.hi space bits as OpenBIOS writes them: I/O 0x01, 32-bit memory
   0x02, 64-bit memory 0x83 (non-relocatable), plus 0x40 if prefetchable */
static uint32_t space_code(const struct pci_bar *b)
{
    if (b->io) return 0x01000000;
    return (b->mem64 ? 0x83000000 : 0x02000000) | (b->prefetch ? 0x40000000 : 0);
}

static void pci_common_props(struct dt_node *n, const struct pci_fn *f)
{
    dt_prop_u32(n, "vendor-id", f->vendor);
    dt_prop_u32(n, "device-id", f->device);
    dt_prop_u32(n, "revision-id", f->class_rev & 0xff);
    dt_prop_u32(n, "class-code", f->class_rev >> 8);
    dt_prop_u32(n, "min-grant", f->min_grant);
    dt_prop_u32(n, "max-latency", f->max_latency);
    dt_prop_u32(n, "devsel-speed", (f->status >> 9) & 3);
    if (f->subsys_vendor) {
        dt_prop_u32(n, "subsystem-vendor-id", f->subsys_vendor);
        dt_prop_u32(n, "subsystem-id", f->subsys_id);
    }
    dt_prop_u32(n, "cache-line-size", f->cache_line);
    /* reg: config space, then each BAR (size only) */
    uint32_t reg[5 * 7], aa[5 * 6];
    int r = 0, a = 0;
    reg[r++] = f->devfn << 8; reg[r++] = 0; reg[r++] = 0; reg[r++] = 0; reg[r++] = 0;
    for (int i = 0; i < f->nbars; i++) {
        const struct pci_bar *b = &f->bar[i];
        uint32_t hi = space_code(b) | f->devfn << 8 | b->reg;
        reg[r++] = hi; reg[r++] = 0; reg[r++] = 0; reg[r++] = 0; reg[r++] = b->size;
        aa[a++] = space_code(b) | f->devfn << 8 | b->reg;
        aa[a++] = 0; aa[a++] = b->addr; aa[a++] = 0; aa[a++] = b->size;
    }
    dt_prop_cells(n, "reg", reg, r);
    if (a) dt_prop_cells(n, "assigned-addresses", aa, a);
    if (f->irq_pin) dt_prop_u32(n, "interrupts", f->irq_pin);
}

static void add_pci(struct pci_fn *fns, int nfn, uint32_t pic)
{
    struct dt_node *host = mknode(PCI_HOST_PATH);
    static const char *const host_compat[] = {"uni-north", 0};
    dt_prop_str(host, "device_type", "pci");
    dt_prop_str(host, "model", "AAPL,UniNorth");
    dt_prop_strs(host, "compatible", host_compat);
    dt_prop_u32(host, "#address-cells", 3);
    dt_prop_u32(host, "#size-cells", 2);
    dt_prop_u32(host, "#interrupt-cells", 1);
    static const uint32_t host_reg[] = {0xf2000000, 0x02000000};
    dt_prop_cells(host, "reg", host_reg, 2);
    static const uint32_t ranges[] = {
        0x01000000, 0, 0x00000000, 0xf2000000, 0, 0x00800000,   /* I/O */
        0x02000000, 0, 0x80000000, 0x80000000, 0, 0x70000000,   /* memory: macrt's 1.75 GiB hole */
    };
    dt_prop_cells(host, "ranges", ranges, 12);
    static const uint32_t bus_range[] = {0, 0};
    dt_prop_cells(host, "bus-range", bus_range, 2);
    dt_prop_u32(host, "interrupt-parent", pic);
    static const uint32_t mask[] = {0x00fff800, 0, 0, 7};
    dt_prop_cells(host, "interrupt-map-mask", mask, 4);

    uint32_t map[32 * 7];
    int m = 0;
    for (int i = 0; i < nfn; i++) {
        struct pci_fn *f = &fns[i];
        if (f->vendor == 0x106b && f->device == 0x001f) {
            /* the host bridge's own function: its identity on the host node */
            dt_prop_u32(host, "vendor-id", f->vendor);
            dt_prop_u32(host, "device-id", f->device);
            dt_prop_u32(host, "revision-id", f->class_rev & 0xff);
            dt_prop_u32(host, "class-code", f->class_rev >> 8);
            dt_prop_u32(host, "min-grant", f->min_grant);
            dt_prop_u32(host, "max-latency", f->max_latency);
            dt_prop_u32(host, "devsel-speed", (f->status >> 9) & 3);
            if (f->subsys_vendor) {
                dt_prop_u32(host, "subsystem-vendor-id", f->subsys_vendor);
                dt_prop_u32(host, "subsystem-id", f->subsys_id);
            }
            dt_prop_u32(host, "cache-line-size", f->cache_line);
            continue;
        }
        const char *type;
        const char *name = pci_name(f, &type);
        char unit[8], *u = fw_hex(unit, f->devfn >> 3);
        if (f->devfn & 7) { *u++ = ','; fw_hex(u, f->devfn & 7); }
        char path[64];
        int pl = fw_strlen(PCI_HOST_PATH);
        memcpy(path, PCI_HOST_PATH, pl);
        path[pl++] = '/';
        int nl = fw_strlen(name);
        memcpy(path + pl, name, nl); pl += nl;
        path[pl++] = '@';
        int ul = fw_strlen(unit);
        memcpy(path + pl, unit, ul + 1);
        struct dt_node *n = mknode(path);
        if (type) dt_prop_str(n, "device_type", type);
        char c1[24], c2[24], *q;
        q = c1; memcpy(q, "pci", 3); q = fw_hex(q + 3, f->vendor); *q++ = ','; fw_hex(q, f->device);
        q = c2; memcpy(q, "pciclass,", 9); q += 9;
        uint32_t cls = f->class_rev >> 8;
        for (int s = 20; s >= 0; s -= 4) *q++ = "0123456789abcdef"[(cls >> s) & 15];
        *q = 0;
        pci_common_props(n, f);
        /* compatible as OpenBIOS gives it: none for functions it has no
           name for, the vendor,device pair twice for virtio devices */
        if (f->vendor == 0x1234 && f->device == 0x1111) {
            static const char *const vga[] = {"VGA", 0};
            dt_prop_strs(n, "compatible", vga);
        } else if (f->vendor == 0x1002 && f->device == 0x5144) {
            static const char *const ati[] = {"ATY,Rage6p", 0};
            dt_prop_strs(n, "compatible", ati);
        } else if (f->vendor == 0x1af4 && type) {
            const char *compat[] = {c1, c1, c2, 0};
            dt_prop_strs(n, "compatible", compat);
        } else if (type) {
            const char *compat[] = {c1, c2, 0};
            dt_prop_strs(n, "compatible", compat);
        }
        if (type && !fw_strcmp(type, "usb"))
            dt_prop_u32(n, "#address-cells", 1);
        if (type && !fw_strcmp(type, "display")) {
            dt_prop_str(n, "model", f->vendor == 0x1002 ? "ATY,Rage6p" : "QEMU VGA");
            uint16_t w = fwcfg_u16(FW_CFG_PPC_WIDTH), h = fwcfg_u16(FW_CFG_PPC_HEIGHT);
            uint16_t d = fwcfg_u16(FW_CFG_PPC_DEPTH);
            dt_prop_u32(n, "width", w);
            dt_prop_u32(n, "height", h);
            dt_prop_u32(n, "depth", d);
            dt_prop_u32(n, "linebytes", w * ((d + 7) / 8));
            if (f->nbars) dt_prop_u32(n, "address", f->bar[0].addr);
        }
        if (type && !fw_strcmp(type, "network")) {
            dt_prop_str(n, "network-type", "ethernet");
            dt_prop_str(n, "removable", "network");
            dt_prop_str(n, "category", "net");
        }
        if (type && !fw_strcmp(type, "scsi") && f->vendor == 0x1af4) {
            char dpath[72];
            memcpy(dpath, path, fw_strlen(path));
            memcpy(dpath + fw_strlen(path), "/disk", 6);
            struct dt_node *disk = mknode(dpath);
            dt_prop_str(disk, "device_type", "block");
            if (!dt_find_prop(dt_find("/aliases"), "virtio0"))
                dt_prop_str(dt_find("/aliases"), "virtio0", dpath);
        }
        if (f->irq_pin) {
            map[m++] = f->devfn << 8; map[m++] = 0; map[m++] = 0; map[m++] = f->irq_pin;
            map[m++] = pic;
            map[m++] = UNIN_IRQ_BASE + ((f->irq_pin - 1 + (f->devfn >> 3)) & 3);
            map[m++] = 1;   /* level */
        }
        if (type && !fw_strcmp(type, "mac-io")) {
            static const char *const mio_compat[] = {"Keylargo", 0};
            dt_prop_str(n, "model", "AAPL,Keylargo");
            dt_prop_strs(n, "compatible", mio_compat);
            dt_prop_u32(n, "#address-cells", 1);
            dt_prop_u32(n, "#size-cells", 1);
            dt_prop_u32(n, "#interrupt-cells", 1);
            dt_prop_u32(n, "interrupt-parent", pic);
            if (f->nbars) {
                uint32_t r[5] = {0, (space_code(&f->bar[0]) & 0x7fffffff) | f->devfn << 8 | f->bar[0].reg,
                                 0, f->bar[0].addr, f->bar[0].size};
                dt_prop_cells(n, "ranges", r, 5);
            }
            add_static(PCI_HOST_PATH "/mac-io@");
        }
    }
    if (m) dt_prop_cells(host, "interrupt-map", map, m);
}

/* every node below MacIO that has interrupts gets the PIC as parent */
static void link_interrupts(struct dt_node *n, uint32_t pic)
{
    if (dt_find_prop(n, "interrupts") && !dt_find_prop(n, "interrupt-parent") &&
            n->parent && n->parent != dt_find(PCI_HOST_PATH))
        dt_prop_u32(n, "interrupt-parent", pic);
    for (struct dt_node *c = n->child; c; c = c->peer) link_interrupts(c, pic);
}

void build_tree(struct pci_fn *fns, int nfn)
{
    dt_node(NULL, "device-tree", NULL);
    add_static(NULL);                    /* root, options, cpus, memory, rom, nvram, uni-n */
    mknode("/aliases");
    mknode("/chosen");

    uint32_t tb = fwcfg_u32(FW_CFG_PPC_TBFREQ);
    uint32_t clk = fwcfg_u32(FW_CFG_PPC_CLOCKFREQ);
    uint32_t bus = fwcfg_u32(FW_CFG_PPC_BUSFREQ);
    uint32_t ram = (uint32_t)fwcfg_u64(FW_CFG_RAM_SIZE);
    struct dt_node *cpu = dt_cpu();
    if (cpu) {
        /* The fixed tree is a G4's (7400). With macrt's -cpu 750 (Processor:
         * PowerPC G3) the node has to say so: told of a G4, Mac OS waits on a
         * grey screen for ever. The caches are the same size and shape. */
        uint32_t pvr;
        __asm__("mfspr %0, 287" : "=r"(pvr));
        if (pvr >> 16 == 8) {
            cpu->name = fw_strdup("PowerPC,750");
            dt_prop_str(cpu, "name", cpu->name);
        }
        dt_prop_u32(cpu, "cpu-version", pvr);
        dt_prop_u32(cpu, "timebase-frequency", tb);
        dt_prop_u32(cpu, "clock-frequency", clk);
        dt_prop_u32(cpu, "bus-frequency", bus);
    }
    dt_prop_u32(dt_root, "clock-frequency", bus);
    /* macrt's EncoreOS hypercall instruction (target/ppc/encore_hcall.c):
     * Mac code checks this property in the Name Registry before using it */
    uint32_t hsize;
    if (fwcfg_file("opt/encoreos/hypercall", &hsize))
        dt_prop_u32(dt_root, "encoreos,hypercall", 1);
    uint32_t memreg[2] = {0, ram};
    dt_prop_cells(dt_find("/memory@0"), "reg", memreg, 2);

    /* The PIC node is created with MacIO; make sure it exists first so
       its phandle can be used in the host's interrupt map. */
    struct dt_node *pic = mknode(PIC_PATH);
    add_pci(fns, nfn, (uint32_t)pic);
    link_interrupts(dt_root, (uint32_t)pic);

    /* PRAM. Mac OS's ROM file finds its driver through the first node whose
     * device_type is "nvram". The memory-mapped one here is no flash chip, so
     * the driver for "nvram,flash" found nothing and PRAM read as zeros,
     * even straight after a write. As in PowerBooks it is a child of the PMU
     * instead: macrt answers the PMU's NVRAM commands (macrt patch 0030). The
     * loader still reaches it by path, through /chosen. */
    struct dt_node *pram = mknode("/pci@f2000000/mac-io@c/via-pmu@16000/nvram");
    dt_prop_str(pram, "device_type", "nvram");
    dt_prop_u32(pram, "#bytes", 0x2000);
    struct dt_node *mapped = dt_find("/nvram@fff04000");
    dt_prop_str(mapped, "device_type", "nvram-memory");
    dt_prop_str(mapped, "compatible", "encoreos,nvram");

    struct dt_node *al = dt_find("/aliases");
    static const char *const aliases[][2] = {
        {"nvram", "/nvram@fff04000"},
        {"via-pmu", "/pci@f2000000/mac-io@c/via-pmu"},
        {"rtc", "/pci@f2000000/mac-io@c/via-pmu/rtc"},
        {"scca", "/pci@f2000000/mac-io@c/escc/ch-a"},
        {"sccb", "/pci@f2000000/mac-io@c/escc/ch-b"},
        {"mac-io", "/pci@f2000000/mac-io@c"},
        {"screen", "/pci@f2000000/QEMU,VGA@e"},
    };
    for (unsigned i = 0; i < sizeof aliases / sizeof aliases[0]; i++)
        if (dt_find(aliases[i][1])) dt_prop_str(al, aliases[i][0], aliases[i][1]);
    /* a display QEMU put in another slot (an emulated ATI Radeon, or the
     * standard VGA added with -device VGA,vgamem_mb=... for large
     * screens): "screen" is the first one found */
    if (!dt_find_prop(al, "screen")) {
        struct dt_node *pci = dt_find("/pci@f2000000");
        for (struct dt_node *c = pci ? pci->child : NULL; c; c = c->peer) {
            if (c->name && (!fw_strcmp(c->name, "ATY,Rage6p") || !fw_strcmp(c->name, "QEMU,VGA"))) {
                char path[80];
                if (dt_path(c, path, sizeof path) > 0) dt_prop_str(al, "screen", path);
                break;
            }
        }
    }
    /* keep virtio0 (set while adding PCI) after the others, as OpenBIOS */
    struct dt_prop *v0 = dt_find_prop(al, "virtio0");
    if (v0) { char p[72]; memcpy(p, v0->data, v0->len); dt_prop_str(al, "virtio0", p); }
}
