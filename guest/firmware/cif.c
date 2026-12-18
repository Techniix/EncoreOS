/*
 * EncoreOS firmware: the Open Firmware client interface (IEEE 1275, 6.3).
 *
 * The client passes one array: { service name, #args, #rets, args...,
 * rets... }. Every pointer in it is a client virtual address, translated
 * with v2p() because the firmware runs untranslated.
 *
 * Services are the set the Mac OS 9.2.2 Trampoline uses, recorded with
 * research/ofw/ciftrace.c (full=... mode) on the OpenBIOS boot:
 *   tree:      finddevice, getprop, getproplen, nextprop, setprop, peer,
 *              child, parent, canon, instance-to-package,
 *              instance-to-path, package-to-path
 *   devices:   open, close, read, write, seek, call-method
 *   memory:    claim, release, and through call-method the mmu
 *              ("translate", "claim", "map", "unmap", "release") and
 *              memory ("claim", "release") methods
 *   control:   milliseconds, quiesce, exit, test
 * Device instances are minimal: the console (writes go to the firmware
 * log), NVRAM (read/seek/size on the MacIO NVRAM), and a generic instance
 * that knows only its package. Reading a block device answers -1 for now
 * (driver install, piece 5, gives Mac OS its disk drivers).
 *
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include "fw.h"

#define NVRAM_BASE 0xfff04000u
#define NVRAM_SIZE 0x2000u

enum { INST_GENERIC, INST_CONSOLE, INST_NVRAM, INST_MMU, INST_MEMORY };

struct instance {
    uint32_t magic;
    struct dt_node *node;
    int type;
    uint32_t pos;
    char args[64];
};
#define INST_MAGIC 0x696e7374u   /* "inst" */

static int quiesced;

#ifndef CIF_TRACE
#define CIF_TRACE 0
#endif

static struct instance *ih(uint32_t h)
{
    struct instance *i = (struct instance *)h;
    if (!h || h & 3 || h < HEAP_ADDR || h >= HEAP_ADDR + HEAP_SIZE) return NULL;
    return i->magic == INST_MAGIC ? i : NULL;
}

static struct dt_node *ph(uint32_t h)
{
    /* packages are node addresses in the firmware heap */
    if (!h || h & 3 || h < HEAP_ADDR || h >= HEAP_ADDR + HEAP_SIZE) return NULL;
    return (struct dt_node *)h;
}

static void copy_out(uint32_t vbuf, const void *src, uint32_t len)
{
    if (vbuf && len) memcpy(v2p(vbuf), src, len);
}

static const char *str(uint32_t v) { return v ? (const char *)v2p(v) : ""; }

/* ---- paths ---- */

/* one component: name[@unit][:args]; empty name or unit match anything */
static struct dt_node *find_child(struct dt_node *n, const char *c, int len)
{
    const char *at = c, *end = c + len;
    while (at < end && *at != '@') at++;
    int nl = at - c;
    for (struct dt_node *k = n->child; k; k = k->peer) {
        if (nl && (fw_strncmp(k->name, c, nl) || k->name[nl])) continue;
        if (at < end) {
            int ul = end - at - 1;
            if (!k->unit || fw_strncmp(k->unit, at + 1, ul) || k->unit[ul]) continue;
        }
        return k;
    }
    return NULL;
}

/* resolve a path (aliases allowed); copies device arguments to args */
static struct dt_node *resolve(const char *path, char *args, int argsize)
{
    char buf[256];
    if (args) args[0] = 0;
    if (*path != '/') {
        /* alias: up to the first '/' or ':' */
        int l = 0;
        while (path[l] && path[l] != '/' && path[l] != ':') l++;
        struct dt_node *al = dt_find("/aliases");
        struct dt_prop *p = NULL;
        if (al) {
            for (p = al->props; p; p = p->next)
                if (!fw_strncmp(p->name, path, l) && !p->name[l]) break;
        }
        if (!p) return NULL;
        int pl = fw_strlen(p->data);
        if (pl + fw_strlen(path + l) >= (int)sizeof buf) return NULL;
        memcpy(buf, p->data, pl);
        memcpy(buf + pl, path + l, fw_strlen(path + l) + 1);
        path = buf;
    }
    struct dt_node *n = dt_root;
    const char *s = path;
    while (*s == '/') s++;
    while (*s && n) {
        const char *e = s;
        while (*e && *e != '/' && *e != ':') e++;
        n = find_child(n, s, e - s);
        if (*e == ':') {
            /* arguments run to the next '/' (they belong to this node) */
            const char *a = e + 1, *ae = a;
            while (*ae && *ae != '/') ae++;
            if (args) {
                int l = ae - a;
                if (l >= argsize) l = argsize - 1;
                memcpy(args, a, l);
                args[l] = 0;
            }
            e = ae;
        }
        s = e;
        while (*s == '/') s++;
    }
    return n;
}

/* path in the client's buffer; returns the full length (IEEE 1275) */
static uint32_t path_out(struct dt_node *n, uint32_t vbuf, uint32_t buflen)
{
    char p[256];
    int l = dt_path(n, p, sizeof p);
    uint32_t c = (uint32_t)l < buflen ? (uint32_t)l + 1 : buflen;
    copy_out(vbuf, p, c);
    return l;
}

/* ---- instances ---- */

static struct instance *new_instance(struct dt_node *n, int type)
{
    struct instance *i = fw_alloc(sizeof *i);
    memset(i, 0, sizeof *i);
    i->magic = INST_MAGIC;
    i->node = n;
    i->type = type;
    return i;
}

static int node_is(struct dt_node *n, const char *name)
{
    return n && !fw_strcmp(n->name, name);
}

static struct instance *open_node(struct dt_node *n, const char *args)
{
    int type = INST_GENERIC;
    if (node_is(n, "nvram")) type = INST_NVRAM;
    struct instance *i = new_instance(n, type);
    if (args) {
        int l = fw_strlen(args);
        if (l > 63) l = 63;
        memcpy(i->args, args, l);
    }
    return i;
}

static uint8_t nvram_byte(uint32_t off)
{
    return *(volatile uint8_t *)(NVRAM_BASE + (off << 1));
}

static void nvram_put(uint32_t off, uint8_t v)
{
    *(volatile uint8_t *)(NVRAM_BASE + (off << 1)) = v;
}

static uint32_t inst_read(struct instance *i, uint32_t vbuf, uint32_t len)
{
    if (i->type == INST_NVRAM) {
        uint8_t *b = v2p(vbuf);
        uint32_t n = 0;
        while (n < len && i->pos < NVRAM_SIZE) b[n++] = nvram_byte(i->pos++);
        return n;
    }
    return 0xffffffffu;
}

static uint32_t inst_write(struct instance *i, uint32_t vbuf, uint32_t len)
{
    const char *b = v2p(vbuf);
    if (i->type == INST_CONSOLE) {
        for (uint32_t k = 0; k < len; k++) fw_log("%c", b[k]);
        return len;
    }
    if (i->type == INST_NVRAM) {
        uint32_t n = 0;
        while (n < len && i->pos < NVRAM_SIZE) nvram_put(i->pos++, b[n++]);
        return n;
    }
    return 0xffffffffu;
}

/* call-method: stack arguments come top of stack first, results too */
static int call_method(const char *m, struct instance *i, uint32_t *a, int na,
                       uint32_t *r, int nr)
{
    uint32_t phys, mode;
#define ARG(k) ((k) < na ? a[k] : 0)
    if (i->type == INST_MMU) {
        if (!fw_strcmp(m, "translate")) {             /* ( virt -- phys mode true | false ) */
            if (mmu_translate(ARG(0), &phys, &mode)) {
                if (nr > 0) r[0] = 0xffffffffu;
                if (nr > 1) r[1] = mode;
                if (nr > 2) r[2] = phys;
            } else if (nr > 0) r[0] = 0;
            return 0;
        }
        if (!fw_strcmp(m, "claim")) {                 /* ( [virt] size align -- base ) */
            uint32_t align = ARG(0), size = ARG(1), virt = align ? 0 : ARG(2);
            if (nr > 0) r[0] = virt_claim(virt, size, align);
            return nr > 0 && r[0] == 0xffffffffu ? -1 : 0;
        }
        if (!fw_strcmp(m, "release")) { virt_release(ARG(1), ARG(0)); return 0; }   /* ( virt size -- ) */
        if (!fw_strcmp(m, "map")) {                   /* ( phys virt size mode -- ) */
            mmu_map(ARG(3), ARG(2), ARG(1), ARG(0));
            return 0;
        }
        if (!fw_strcmp(m, "unmap")) { mmu_unmap(ARG(1), ARG(0)); return 0; }        /* ( virt size -- ) */
    }
    if (i->type == INST_MEMORY) {
        if (!fw_strcmp(m, "claim")) {
            uint32_t align = ARG(0), size = ARG(1), p = align ? 0 : ARG(2);
            if (nr > 0) r[0] = mem_claim(p, size, align);
            return nr > 0 && r[0] == 0xffffffffu ? -1 : 0;
        }
        if (!fw_strcmp(m, "release")) { mem_release(ARG(1), ARG(0)); return 0; }
    }
    if (i->type == INST_NVRAM && !fw_strcmp(m, "size")) {
        if (nr > 0) r[0] = NVRAM_SIZE;
        return 0;
    }
    if (!fw_strcmp(m, "seek")) { i->pos = ARG(0); if (nr > 0) r[0] = 0; return 0; }
#undef ARG
    fw_log("cif: no method \"%s\" on %s\n", m, i->node ? i->node->name : "?");
    return -1;
}

/* ---- the dispatcher ---- */

static uint32_t tb_per_ms;

static uint32_t milliseconds(void)
{
    uint32_t hi, lo, hi2;
    do {
        __asm__ volatile("mftbu %0; mftb %1; mftbu %2" : "=r"(hi), "=r"(lo), "=r"(hi2));
    } while (hi != hi2);
    uint64_t t = ((uint64_t)hi << 32) | lo;
    return tb_per_ms ? (uint32_t)(t / tb_per_ms) : 0;
}

int cif_handle(uint32_t vargs)
{
    uint32_t *c = v2p(vargs);
    const char *svc = str(c[0]);
    uint32_t na = c[1], nr = c[2];
    uint32_t *a = &c[3], *r = &c[3 + na];
#define A(k) ((k) < na ? a[k] : 0)
#define R(k, v) do { if ((k) < nr) r[k] = (v); } while (0)
    if (CIF_TRACE) {
        fw_log("cif: %s", svc);
        for (uint32_t k = 0; k < na && k < 6; k++) fw_log(" %x", a[k]);
        if (!fw_strcmp(svc, "finddevice") || !fw_strcmp(svc, "open") ||
            !fw_strcmp(svc, "call-method") || !fw_strcmp(svc, "canon"))
            fw_log(" \"%s\"", str(A(0)));
        if (!fw_strcmp(svc, "getprop") || !fw_strcmp(svc, "getproplen") ||
            !fw_strcmp(svc, "setprop"))
            fw_log(" \"%s\"", str(A(1)));
        fw_log("\n");
    }

    if (!fw_strcmp(svc, "finddevice")) {
        struct dt_node *n = resolve(str(A(0)), NULL, 0);
        R(0, n ? (uint32_t)n : 0xffffffffu);
        return 0;
    }
    if (!fw_strcmp(svc, "getprop") || !fw_strcmp(svc, "getproplen")) {
        struct dt_node *n = ph(A(0));
        struct dt_prop *p = n ? dt_find_prop(n, str(A(1))) : NULL;
        if (!p) { R(0, 0xffffffffu); return 0; }
        if (svc[7] == 0) copy_out(A(2), p->data, p->len < A(3) ? p->len : A(3));
        R(0, p->len);
        return 0;
    }
    if (!fw_strcmp(svc, "nextprop")) {
        struct dt_node *n = ph(A(0));
        if (!n) { R(0, 0xffffffffu); return 0; }
        const char *prev = str(A(1));
        struct dt_prop *p = n->props;
        if (*prev) {
            p = dt_find_prop(n, prev);
            p = p ? p->next : NULL;
        }
        if (!p) { R(0, 0); return 0; }
        copy_out(A(2), p->name, fw_strlen(p->name) + 1);
        R(0, 1);
        return 0;
    }
    if (!fw_strcmp(svc, "setprop")) {
        struct dt_node *n = ph(A(0));
        if (!n) { R(0, 0xffffffffu); return 0; }
        dt_prop(n, str(A(1)), v2p(A(2)), A(3));
        R(0, A(3));
        return 0;
    }
    if (!fw_strcmp(svc, "peer")) {
        struct dt_node *n = A(0) ? ph(A(0)) : NULL;
        struct dt_node *p = A(0) ? (n ? n->peer : NULL) : dt_root;
        R(0, (uint32_t)p);
        return 0;
    }
    if (!fw_strcmp(svc, "child")) {
        struct dt_node *n = ph(A(0));
        R(0, n ? (uint32_t)n->child : 0);
        return 0;
    }
    if (!fw_strcmp(svc, "parent")) {
        struct dt_node *n = ph(A(0));
        R(0, n && n->parent ? (uint32_t)n->parent : 0xffffffffu);
        return 0;
    }
    if (!fw_strcmp(svc, "canon")) {
        struct dt_node *n = resolve(str(A(0)), NULL, 0);
        if (!n) { R(0, 0xffffffffu); return 0; }
        R(0, path_out(n, A(1), A(2)));
        return 0;
    }
    if (!fw_strcmp(svc, "instance-to-package")) {
        struct instance *i = ih(A(0));
        R(0, i && i->node ? (uint32_t)i->node : 0xffffffffu);
        return 0;
    }
    if (!fw_strcmp(svc, "instance-to-path") || !fw_strcmp(svc, "package-to-path")) {
        struct dt_node *n;
        if (svc[0] == 'i') { struct instance *i = ih(A(0)); n = i ? i->node : NULL; }
        else n = ph(A(0));
        R(0, n ? path_out(n, A(1), A(2)) : 0xffffffffu);
        return 0;
    }
    if (!fw_strcmp(svc, "open")) {
        char args[64];
        struct dt_node *n = resolve(str(A(0)), args, sizeof args);
        R(0, n ? (uint32_t)open_node(n, args) : 0);
        return 0;
    }
    if (!fw_strcmp(svc, "close")) return 0;
    if (!fw_strcmp(svc, "read") || !fw_strcmp(svc, "write")) {
        struct instance *i = ih(A(0));
        if (!i && svc[0] == 'w') {
            fw_log("cif: write to ihandle %x: ", A(0));
            const char *b = v2p(A(1));
            for (uint32_t k = 0; k < A(2) && k < 200; k++) fw_log("%c", b[k]);
        }
        uint32_t n = !i ? 0xffffffffu : svc[0] == 'r' ? inst_read(i, A(1), A(2))
                                                      : inst_write(i, A(1), A(2));
        R(0, n);
        return 0;
    }
    if (!fw_strcmp(svc, "seek")) {
        struct instance *i = ih(A(0));
        if (i) i->pos = A(2);       /* pos.hi pos.lo */
        R(0, i ? 0 : 0xffffffffu);
        return 0;
    }
    if (!fw_strcmp(svc, "call-method")) {
        struct instance *i = ih(A(1));
        if (!i) { R(0, 0xffffffffu); return 0; }
        int nargs = na > 2 ? na - 2 : 0;
        int nrets = nr > 1 ? nr - 1 : 0;
        int err = call_method(str(A(0)), i, &a[2], nargs, &r[1], nrets);
        R(0, err ? 0xffffffffu : 0);
        return 0;
    }
    if (!fw_strcmp(svc, "claim")) {
        R(0, cif_claim(A(0), A(1), A(2)));
        return 0;
    }
    if (!fw_strcmp(svc, "release")) { cif_release(A(0), A(1)); return 0; }
    if (!fw_strcmp(svc, "milliseconds")) { R(0, milliseconds()); return 0; }
    if (!fw_strcmp(svc, "quiesce")) {
        quiesced = 1;
        fw_log("cif: quiesce\n");
        mmu_dump();
        return 0;
    }
    if (!fw_strcmp(svc, "test")) {
        static const char *const known[] = {
            "finddevice", "getprop", "getproplen", "nextprop", "setprop", "peer",
            "child", "parent", "canon", "instance-to-package", "instance-to-path",
            "package-to-path", "open", "close", "read", "write", "seek",
            "call-method", "claim", "release", "milliseconds", "quiesce", "exit",
            "test", 0 };
        uint32_t missing = 0xffffffffu;
        for (int k = 0; known[k]; k++) if (!fw_strcmp(str(A(0)), known[k])) missing = 0;
        R(0, missing);
        return 0;
    }
    if (!fw_strcmp(svc, "exit")) {
        fw_log("cif: client exited\n");
        for (;;) ;
    }
    fw_log("cif: unknown service \"%s\"\n", svc);
    return -1;
#undef A
#undef R
}

/* /chosen: instance handles for the console, memory, mmu, NVRAM */
void cif_init(void)
{
    uint32_t tb = fwcfg_u32(FW_CFG_PPC_TBFREQ);
    tb_per_ms = tb / 1000;
    struct dt_node *ch = dt_find("/chosen");
    struct dt_node *screen = resolve("screen", NULL, 0);
    struct instance *con = new_instance(screen ? screen : dt_root, INST_CONSOLE);
    struct instance *mmu = new_instance(dt_find("/cpus/PowerPC,G4@0"), INST_MMU);
    struct instance *mem = new_instance(dt_find("/memory@0"), INST_MEMORY);
    struct dt_node *nv = dt_find("/nvram@fff04000");
    struct instance *nvi = nv ? new_instance(nv, INST_NVRAM) : NULL;
    struct dt_node *rtc = resolve("rtc", NULL, 0);
    struct instance *rtci = rtc ? new_instance(rtc, INST_GENERIC) : NULL;
    dt_prop_u32(ch, "stdin", 0);
    dt_prop_u32(ch, "stdout", (uint32_t)con);
    if (nvi) dt_prop_u32(ch, "nvram", (uint32_t)nvi);
    dt_prop_u32(ch, "mmu", (uint32_t)mmu);
    if (rtci) dt_prop_u32(ch, "rtc", (uint32_t)rtci);
    dt_prop_u32(ch, "memory", (uint32_t)mem);
    dt_prop_u32(ch, "display", (uint32_t)con);
}
