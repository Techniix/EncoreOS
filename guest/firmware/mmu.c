/*
 * EncoreOS firmware: memory and MMU model for the client interface.
 *
 * Open Firmware hands a client three lists and keeps them current while
 * the client claims memory:
 *   - free physical memory   (/memory "available")
 *   - free virtual addresses (the cpu node's "available"; the cpu node is
 *     the package behind /chosen's "mmu" instance)
 *   - translations           (the cpu node's "translations": virt, size,
 *     phys, mode)
 *
 * The Mac OS Trampoline (the client started from the "Mac OS ROM" file)
 * runs with address translation on and claims memory top-down, always
 * mapped virt == phys (see the trace in docs/design/paravirt-machine.md).
 * This firmware does the same: every claim is identity-mapped, and only
 * an explicit "map" (the Trampoline maps a framebuffer window) creates a
 * translation whose virtual and physical addresses differ.
 *
 * Translation itself uses the 32-bit PowerPC hashed page table: a 64 KiB
 * table at the top of RAM, filled lazily. A DSI or ISI exception (vectors
 * in exc.S) lands in mmu_fault(), which looks the address up in the
 * translation list and otherwise maps it 1:1 -- RAM cacheable, anything
 * above RAM cache-inhibited and guarded. OpenBIOS works the same way, so
 * the client sees what it saw there.
 *
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include "fw.h"

#define MAXR 64

struct range { uint32_t base, size; };
struct xlate { uint32_t virt, size, phys, mode; };

static struct range phys_av[MAXR], virt_av[MAXR];
static int nphys, nvirt;
static struct xlate xl[MAXR];
static int nxl;

uint32_t ram_size, htab_base;
#define HTAB_SIZE 0x10000u

/* ---- range lists (sorted, non-overlapping) ---- */

static void range_remove(struct range *r, int *n, uint32_t base, uint32_t size)
{
    uint32_t end = base + size;
    for (int i = 0; i < *n; i++) {
        uint32_t b = r[i].base, e = r[i].base + r[i].size;
        if (end <= b || base >= e) continue;
        if (base > b && end < e) {          /* split in two */
            if (*n >= MAXR) return;
            for (int j = *n; j > i + 1; j--) r[j] = r[j - 1];
            (*n)++;
            r[i].size = base - b;
            r[i + 1].base = end;
            r[i + 1].size = e - end;
            return;
        }
        if (base <= b && end >= e) {        /* whole range goes */
            for (int j = i; j < *n - 1; j++) r[j] = r[j + 1];
            (*n)--;
            i--;
            continue;
        }
        if (base <= b) { r[i].base = end; r[i].size = e - end; }
        else r[i].size = base - b;
    }
}

static void range_add(struct range *r, int *n, uint32_t base, uint32_t size)
{
    if (!size) return;
    range_remove(r, n, base, size);         /* avoid overlaps */
    int i = 0;
    while (i < *n && r[i].base < base) i++;
    if (*n >= MAXR) return;
    for (int j = *n; j > i; j--) r[j] = r[j - 1];
    r[i].base = base; r[i].size = size;
    (*n)++;
    /* merge neighbours */
    for (int j = 0; j < *n - 1; ) {
        if (r[j].base + r[j].size == r[j + 1].base) {
            r[j].size += r[j + 1].size;
            for (int k = j + 1; k < *n - 1; k++) r[k] = r[k + 1];
            (*n)--;
        } else j++;
    }
}

static int range_contains(struct range *r, int n, uint32_t base, uint32_t size)
{
    for (int i = 0; i < n; i++)
        if (base >= r[i].base && base + size - 1 <= r[i].base + r[i].size - 1) return 1;
    return 0;
}

/* highest aligned block of `size` bytes inside the list; -1 if none */
static uint32_t range_top(struct range *r, int n, uint32_t size, uint32_t align)
{
    if (!align) align = 1;
    for (int i = n - 1; i >= 0; i--) {
        if (r[i].size < size) continue;
        uint32_t top = r[i].base + r[i].size - size;
        top &= ~(align - 1);
        if (top >= r[i].base) return top;
    }
    return 0xffffffffu;
}

/* ---- translations ---- */

static void xl_remove(uint32_t virt, uint32_t size)
{
    uint32_t end = virt + size;
    for (int i = 0; i < nxl; i++) {
        uint32_t b = xl[i].virt, e = b + xl[i].size;
        if (end <= b || virt >= e) continue;
        /* the Trampoline only unmaps whole mappings; trim otherwise */
        if (virt <= b && end >= e) {
            for (int j = i; j < nxl - 1; j++) xl[j] = xl[j + 1];
            nxl--; i--;
        } else if (virt <= b) {
            xl[i].phys += end - b; xl[i].size = e - end; xl[i].virt = end;
        } else {
            xl[i].size = virt - b;
        }
    }
}

static void xl_add(uint32_t virt, uint32_t size, uint32_t phys, uint32_t mode)
{
    xl_remove(virt, size);
    if (nxl >= MAXR) { fw_log("mmu: translation list full\n"); return; }
    int i = 0;
    while (i < nxl && xl[i].virt < virt) i++;
    for (int j = nxl; j > i; j--) xl[j] = xl[j - 1];
    xl[i] = (struct xlate){ virt, size, phys, mode };
    nxl++;
}

int mmu_translate(uint32_t virt, uint32_t *phys, uint32_t *mode)
{
    for (int i = 0; i < nxl; i++) {
        if (virt >= xl[i].virt && virt - xl[i].virt < xl[i].size) {
            *phys = xl[i].phys + (virt - xl[i].virt);
            *mode = xl[i].mode;
            return 1;
        }
    }
    return 0;
}

/* address the firmware can use (it runs untranslated) for a client pointer */
void *v2p(uint32_t virt)
{
    uint32_t p, m;
    return (void *)(mmu_translate(virt, &p, &m) ? p : virt);
}

/* ---- properties ---- */

static struct dt_prop *prop_buf(struct dt_node *n, const char *name, uint32_t maxlen)
{
    struct dt_prop *p = dt_find_prop(n, name);
    if (!p || p->len < maxlen) {
        uint8_t zero = 0;
        dt_prop(n, name, &zero, 1);
        p = dt_find_prop(n, name);
        p->data = fw_alloc(maxlen);
    }
    return p;
}

static struct dt_node *mem_node, *cpu_node;

static void update_props(void)
{
    if (!mem_node || !cpu_node) return;
    struct dt_prop *p = prop_buf(mem_node, "available", MAXR * 8);
    uint32_t *c = p->data;
    for (int i = 0; i < nphys; i++) { c[2 * i] = phys_av[i].base; c[2 * i + 1] = phys_av[i].size; }
    p->len = nphys * 8;
    p = prop_buf(cpu_node, "available", MAXR * 8);
    c = p->data;
    for (int i = 0; i < nvirt; i++) { c[2 * i] = virt_av[i].base; c[2 * i + 1] = virt_av[i].size; }
    p->len = nvirt * 8;
    p = prop_buf(cpu_node, "translations", MAXR * 16);
    c = p->data;
    for (int i = 0; i < nxl; i++) {
        c[4 * i] = xl[i].virt; c[4 * i + 1] = xl[i].size;
        c[4 * i + 2] = xl[i].phys; c[4 * i + 3] = xl[i].mode;
    }
    p->len = nxl * 16;
}

/* ---- the services ---- */

#define PAGE 0x1000u
static uint32_t pg(uint32_t size) { return (size + PAGE - 1) & ~(PAGE - 1); }

/* memory "claim": physical; with align 0 at `phys`, else top-down */
uint32_t mem_claim(uint32_t phys, uint32_t size, uint32_t align)
{
    size = pg(size);
    if (align) {
        if (align < PAGE) align = PAGE;
        phys = range_top(phys_av, nphys, size, align);
        if (phys == 0xffffffffu) return phys;
    } else {
        phys &= ~(PAGE - 1);
        if (!range_contains(phys_av, nphys, phys, size)) return 0xffffffffu;
    }
    range_remove(phys_av, &nphys, phys, size);
    update_props();
    return phys;
}

void mem_release(uint32_t phys, uint32_t size)
{
    range_add(phys_av, &nphys, phys & ~(PAGE - 1), pg(size));
    update_props();
}

uint32_t virt_claim(uint32_t virt, uint32_t size, uint32_t align)
{
    size = pg(size);
    if (align) {
        if (align < PAGE) align = PAGE;
        virt = range_top(virt_av, nvirt, size, align);
        if (virt == 0xffffffffu) return virt;
    } else {
        virt &= ~(PAGE - 1);
        if (!range_contains(virt_av, nvirt, virt, size)) return 0xffffffffu;
    }
    range_remove(virt_av, &nvirt, virt, size);
    update_props();
    return virt;
}

void virt_release(uint32_t virt, uint32_t size)
{
    range_add(virt_av, &nvirt, virt & ~(PAGE - 1), pg(size));
    update_props();
}

void mmu_map(uint32_t phys, uint32_t virt, uint32_t size, uint32_t mode)
{
    if (mode == 0xffffffffu) mode = phys < ram_size ? 0x02 : 0x6a;
    xl_add(virt & ~(PAGE - 1), pg(size + (virt & (PAGE - 1))), phys & ~(PAGE - 1), mode);
    mmu_flush();
    update_props();
}

void mmu_unmap(uint32_t virt, uint32_t size)
{
    xl_remove(virt & ~(PAGE - 1), pg(size + (virt & (PAGE - 1))));
    mmu_flush();
    update_props();
}

/* client "claim": physical and virtual together, identity-mapped */
uint32_t cif_claim(uint32_t virt, uint32_t size, uint32_t align)
{
    size = pg(size);
    uint32_t a;
    if (align) {
        /* the highest block free in both lists */
        if (align < PAGE) align = PAGE;
        a = 0xffffffffu;
        for (int i = nphys - 1; i >= 0 && a == 0xffffffffu; i--) {
            if (phys_av[i].size < size) continue;
            for (uint32_t t = (phys_av[i].base + phys_av[i].size - size) & ~(align - 1);
                 t >= phys_av[i].base && t + 1; t -= align) {
                if (range_contains(virt_av, nvirt, t, size)) { a = t; break; }
                if (t < align) break;
            }
        }
        if (a == 0xffffffffu) return a;
    } else {
        a = virt & ~(PAGE - 1);
        if (!range_contains(phys_av, nphys, a, size) || !range_contains(virt_av, nvirt, a, size))
            return 0xffffffffu;
    }
    range_remove(phys_av, &nphys, a, size);
    range_remove(virt_av, &nvirt, a, size);
    xl_add(a, size, a, 0x02);
    update_props();
    return a;
}

void cif_release(uint32_t virt, uint32_t size)
{
    uint32_t phys, mode;
    size = pg(size);
    virt &= ~(PAGE - 1);
    if (mmu_translate(virt, &phys, &mode)) range_add(phys_av, &nphys, phys, size);
    range_add(virt_av, &nvirt, virt, size);
    xl_remove(virt, size);
    mmu_flush();
    update_props();
}

/* reserve a physical range for the firmware (identity, not a translation) */
void mmu_reserve(uint32_t base, uint32_t size)
{
    range_remove(phys_av, &nphys, base, size);
    range_remove(virt_av, &nvirt, base, size);
    update_props();
}

/* ---- the hashed page table ---- */

static inline uint32_t mfsrin(uint32_t ea)
{
    uint32_t v;
    __asm__ volatile("mfsrin %0,%1" : "=r"(v) : "r"(ea));
    return v;
}

void mmu_flush(void)
{
    /* drop every PTE and TLB entry; faults refill from the list */
    memset((void *)htab_base, 0, HTAB_SIZE);
    __asm__ volatile("sync");
    for (uint32_t ea = 0; ea < 0x40000; ea += PAGE)   /* 64 sets x 2 ways */
        __asm__ volatile("tlbie %0" :: "r"(ea));
    __asm__ volatile("sync");
}

static uint32_t victim;

static void write_pte(volatile uint32_t *pte, uint32_t ea, uint32_t vsid, int h,
                      uint32_t pa, uint32_t mode)
{
    pte[1] = (pa & 0xfffff000u) | 0x180 | (mode & 0x7b);   /* R, C set */
    __asm__ volatile("eieio");
    pte[0] = 0x80000000u | (vsid << 7) | ((uint32_t)h << 6) | ((ea >> 22) & 0x3f);
    __asm__ volatile("sync; tlbie %0; sync" :: "r"(ea));
}

static void insert_pte(uint32_t ea, uint32_t pa, uint32_t mode)
{
    uint32_t vsid = mfsrin(ea) & 0x00ffffff;
    uint32_t hash = (vsid & 0x7ffff) ^ ((ea >> 12) & 0xffff);
    for (int h = 0; h < 2; h++) {
        uint32_t hh = h ? ~hash : hash;
        volatile uint32_t *g = (uint32_t *)(htab_base + ((hh & 0x3ff) << 6));
        for (int s = 0; s < 8; s++) {
            if (!(g[2 * s] & 0x80000000u)) {
                write_pte(&g[2 * s], ea, vsid, h, pa, mode);
                return;
            }
        }
    }
    /* both groups full: replace an entry of the primary group, and flush
       the TLB since the old entry's address is not fully recoverable */
    volatile uint32_t *g = (uint32_t *)(htab_base + ((hash & 0x3ff) << 6));
    volatile uint32_t *pte = &g[2 * (victim++ & 7)];
    pte[0] = 0;
    __asm__ volatile("sync");
    for (uint32_t e = 0; e < 0x40000; e += PAGE)
        __asm__ volatile("tlbie %0" :: "r"(e));
    __asm__ volatile("sync");
    write_pte(pte, ea, vsid, 0, pa, mode);
}

/* called from the DSI and ISI handlers; returns 0 if it mapped the page */
int mmu_fault(uint32_t ea, int instruction)
{
    uint32_t pa, mode;
    ea &= ~(PAGE - 1);
    if (!mmu_translate(ea, &pa, &mode)) {
        pa = ea;
        mode = ea < ram_size ? 0x02 : 0x2a;     /* RAM, or I + G */
    }
    if (instruction) mode &= ~0x08;             /* no execution from guarded pages */
    insert_pte(ea, pa, mode);
    return 0;
}

void mmu_init(uint32_t ram, struct dt_node *memory, struct dt_node *cpu)
{
    ram_size = ram;
    mem_node = memory;
    cpu_node = cpu;
    nphys = nvirt = nxl = 0;
    range_add(phys_av, &nphys, 0, ram);
    /* virtual addresses below the PCI and firmware area; the Trampoline
       claims a window here for the interrupt controller (OpenBIOS gave
       0x7fd50000, just under 2 GiB) */
    range_add(virt_av, &nvirt, 0, 0x80000000u);
    htab_base = (ram - HTAB_SIZE) & ~(HTAB_SIZE - 1);
    mmu_reserve(htab_base, HTAB_SIZE);
    /* segment registers: VSID = segment number, Kp = 1 (as OpenBIOS) */
    for (uint32_t i = 0; i < 16; i++)
        __asm__ volatile("mtsrin %0,%1" :: "r"(0x20000000u | i), "r"(i << 28));
    __asm__ volatile("mtsdr1 %0; isync" :: "r"(htab_base));
    mmu_flush();
    update_props();
}

void mmu_dump(void)
{
    fw_log("mmu: phys available");
    for (int i = 0; i < nphys; i++) fw_log(" %x+%x", phys_av[i].base, phys_av[i].size);
    fw_log("\nmmu: translations");
    for (int i = 0; i < nxl; i++) fw_log(" %x+%x>%x/%x", xl[i].virt, xl[i].size, xl[i].phys, xl[i].mode);
    fw_log("\n");
}
