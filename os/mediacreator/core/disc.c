/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Media Creator: check the user's Mac OS disc image.
 *
 * Formats, from Inside Macintosh: Files (HFS: master directory block,
 * catalog B*-tree, extent records) and Inside Macintosh: More Macintosh
 * Toolbox (resource fork layout), Technical Note TN1150 (HFS Plus: volume
 * header, catalog keys and records, fork data; the HFS wrapper), and
 * Inside Macintosh: Devices (Apple partition map). HFS Plus volumes, bare
 * or in their wrapper, are read like HFS: install discs that use Mac OS
 * Extended, and the user's installed Mac disk (the session checks it). The checks match
 * tools/encoreos/pipeline/inspect.py: the blessed System Folder must
 * hold a System file of Mac OS 9.0.4 or later and a "Mac OS ROM" file.
 */
#include "disc.h"

#include <string.h>

#define CAT_FILE 2           /* HFS record type; HFS Plus: 0x0002 in 16 bits */

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static uint64_t be64(const uint8_t *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }

typedef struct {
    mc_read_fn read;
    void *ctx;
    uint64_t vol;           /* volume start in the image */
    uint64_t alloc_start;   /* first allocation block, from the volume start */
    uint32_t block_size;    /* allocation block size */
    int plus;               /* HFS Plus (TN1150) rather than HFS */
} volume;

typedef struct {
    uint32_t start[8], count[8];
    uint64_t length;        /* logical length of the fork */
} fork;

/* HFS extent record: three (start, count) pairs of 16 bits */
static void extents(fork *f, const uint8_t *rec, uint32_t length)
{
    memset(f, 0, sizeof *f);
    for (int i = 0; i < 3; i++) {
        f->start[i] = be16(rec + 4 * i);
        f->count[i] = be16(rec + 4 * i + 2);
    }
    f->length = length;
}

/* HFSPlusForkData: logical size (64 bits), clump size, total blocks, then
 * eight (start, count) pairs of 32 bits */
static void plus_fork(fork *f, const uint8_t *fd)
{
    memset(f, 0, sizeof *f);
    f->length = be64(fd);
    for (int i = 0; i < 8; i++) {
        f->start[i] = be32(fd + 16 + 8 * i);
        f->count[i] = be32(fd + 20 + 8 * i);
    }
}

/* read from a fork through the extents in its catalog record (three for
 * HFS, eight for HFS Plus: enough for the catalog and the files the disc
 * check reads; more needs the extents overflow file and is reported as a
 * failure) */
static int fork_read(const volume *v, const fork *f, uint64_t off, void *buf, uint32_t len)
{
    uint8_t *out = buf;
    if (off + len > f->length) return -1;
    while (len) {
        uint64_t base = 0;
        int done = 0;
        for (int i = 0; i < 8 && !done && f->count[i]; i++) {
            uint64_t size = (uint64_t)f->count[i] * v->block_size;
            if (off < base + size) {
                uint64_t in = off - base;
                uint32_t n = (uint32_t)(size - in < len ? size - in : len);
                uint64_t at = v->vol + v->alloc_start + (uint64_t)f->start[i] * v->block_size + in;
                if (v->read(v->ctx, at, out, n)) return -1;
                out += n; off += n; len -= n;
                done = 1;
            }
            base += size;
        }
        if (!done) return -1;
    }
    return 0;
}

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* HFS name (Pascal string, Mac Roman): ASCII letters compared without
 * regard to case, like the File Manager */
static int names_equal(const uint8_t *pstr, const char *c)
{
    size_t n = strlen(c);
    if (pstr[0] != n) return 0;
    for (size_t i = 0; i < n; i++)
        if (lower(pstr[1 + i]) != lower((uint8_t)c[i])) return 0;
    return 1;
}

/* HFS Plus name (HFSUniStr255: length, UTF-16BE): the names looked up
 * here are ASCII */
static int uni_equal(const uint8_t *u, const char *c)
{
    size_t n = strlen(c);
    if (be16(u) != n) return 0;
    for (size_t i = 0; i < n; i++) {
        uint16_t ch = be16(u + 2 + 2 * i);
        if (ch > 127 || lower(ch) != lower((uint8_t)c[i])) return 0;
    }
    return 1;
}

/* catalog B*-tree: find the record whose key is (parent, name), walking
 * the leaves in order. HFS keys: length (8 bits), reserved, parent, Pascal
 * name; data from the next even offset. HFS Plus keys: length (16 bits),
 * parent, HFSUniStr255; data right after. Nodes up to 32 KB (HFS Plus). */
static uint8_t node_buf[32768];

static int catalog_find(const volume *v, const fork *cat, uint32_t parent, const char *name,
                        uint8_t *rec_out, uint32_t rec_max)
{
    uint8_t hdr[512];
    if (fork_read(v, cat, 0, hdr, sizeof hdr)) return -1;
    uint32_t node = be32(hdr + 14 + 10);          /* first leaf */
    uint16_t node_size = be16(hdr + 14 + 18);
    if (node_size < 512 || node_size > sizeof node_buf) return -1;
    for (uint32_t guard = 0; node && guard < (1u << 22); guard++) {
        if (fork_read(v, cat, (uint64_t)node * node_size, node_buf, node_size)) return -1;
        if ((int8_t)node_buf[8] != -1) return -1;  /* not a leaf */
        uint16_t nrecs = be16(node_buf + 10);
        for (uint16_t i = 0; i < nrecs; i++) {
            uint16_t off = be16(node_buf + node_size - 2 * (i + 1));
            if (off + 8u > node_size) return -1;
            const uint8_t *k = node_buf + off;
            uint32_t data;
            if (v->plus) {
                uint16_t klen = be16(k);
                if (klen < 6 || off + 2u + klen > node_size) continue;
                if (be32(k + 2) != parent || 8u + 2 * be16(k + 6) > 2u + klen
                    || !uni_equal(k + 6, name)) continue;
                data = (uint32_t)off + 2 + klen;
            } else {
                uint8_t klen = k[0];
                if (klen < 6 || off + 1u + klen > node_size) continue;
                if (be32(k + 2) != parent || !names_equal(k + 6, name)) continue;
                data = (uint32_t)off + 1 + klen;
                data += data & 1;
            }
            if (data > node_size) return -1;
            uint32_t n = node_size - data < rec_max ? node_size - data : rec_max;
            memset(rec_out, 0, rec_max);
            memcpy(rec_out, node_buf + data, n);
            return 0;
        }
        node = be32(node_buf);                     /* fLink */
    }
    return -1;
}

/* a catalog file record, and its forks */
static int is_file(const volume *v, const uint8_t *rec)
{
    return v->plus ? be16(rec) == CAT_FILE : rec[0] == CAT_FILE;
}

static void data_fork(const volume *v, const uint8_t *rec, fork *f)
{
    if (v->plus) plus_fork(f, rec + 88);
    else extents(f, rec + 74, be32(rec + 26));
}

static void rsrc_fork(const volume *v, const uint8_t *rec, fork *f)
{
    if (v->plus) plus_fork(f, rec + 168);
    else extents(f, rec + 86, be32(rec + 36));
}

static int bcd(uint8_t b) { return (b >> 4) * 10 + (b & 15); }

/* 'vers' 1 from the System file's resource fork */
static uint8_t map_buf[65536];

static int system_version(const volume *v, const fork *rsrc, mc_disc_info *info)
{
    uint8_t h[16];
    if (fork_read(v, rsrc, 0, h, 16)) return -1;
    uint32_t data_off = be32(h), map_off = be32(h + 4), map_len = be32(h + 12);
    if (map_len < 30 || map_len > sizeof map_buf) return -1;
    if (fork_read(v, rsrc, map_off, map_buf, map_len)) return -1;
    uint16_t types = be16(map_buf + 24);
    if (types + 2u > map_len) return -1;
    int ntypes = be16(map_buf + types) + 1;
    for (int t = 0; t < ntypes; t++) {
        const uint8_t *e = map_buf + types + 2 + 8 * t;
        if (e + 8 > map_buf + map_len) return -1;
        if (memcmp(e, "vers", 4)) continue;
        int nres = be16(e + 4) + 1;
        const uint8_t *ref = map_buf + types + be16(e + 6);
        for (int r = 0; r < nres; r++, ref += 12) {
            if (ref + 12 > map_buf + map_len) return -1;
            if ((int16_t)be16(ref) != 1) continue;
            uint32_t at = data_off + (be32(ref + 4) & 0xffffff);
            uint8_t d[4 + 6 + 32];
            uint32_t len;
            if (fork_read(v, rsrc, at, d, 4)) return -1;
            len = be32(d);
            if (len < 7) return -1;
            if (len > sizeof d - 4) len = sizeof d - 4;
            if (fork_read(v, rsrc, at + 4, d + 4, len)) return -1;
            info->major = bcd(d[4]);
            info->region = (int)be16(d + 8);
            info->minor = d[5] >> 4;
            info->bugfix = d[5] & 15;
            uint8_t n = d[10];
            if (n > len - 7) n = (uint8_t)(len - 7);
            if (n >= sizeof info->version) n = sizeof info->version - 1;
            memcpy(info->version, d + 11, n);
            info->version[n] = 0;
            return 0;
        }
    }
    return -1;
}

int mc_disc_version_ok(int major, int minor, int bugfix)
{
    if (major != 9) return major > 9;
    return minor > 0 || bugfix >= 4;
}

/* where the volume starts: bare (MDB or HFS Plus volume header at 1024)
 * or in an Apple_HFS partition of an Apple partition map with 512- or
 * 2048-byte blocks. Returns 0 (found), 1 (not a Mac volume), -1. */
static int find_volume(mc_read_fn read, void *ctx, uint64_t *where)
{
    uint8_t b[512];
    if (read(ctx, 1024, b, 2)) return -1;
    if ((b[0] == 'B' && b[1] == 'D') || (b[0] == 'H' && (b[1] == '+' || b[1] == 'X'))) {
        *where = 0;
        return 0;
    }
    if (read(ctx, 0, b, 512) || b[0] != 'E' || b[1] != 'R') return 1;
    static const uint32_t strides[] = { 512, 2048 };
    for (int s = 0; s < 2; s++) {
        for (uint32_t i = 1; i < 64; i++) {
            if (read(ctx, (uint64_t)strides[s] * i, b, 512) || b[0] != 'P' || b[1] != 'M') break;
            if (memcmp(b + 48, "Apple_HFS", 9)) continue;
            for (int u = 0; u < 2; u++) {
                uint64_t at = (uint64_t)be32(b + 8) * strides[u];
                uint8_t sig[2];
                if (read(ctx, at + 1024, sig, 2)) continue;
                if ((sig[0] == 'B' && sig[1] == 'D') || (sig[0] == 'H' && (sig[1] == '+' || sig[1] == 'X'))) {
                    *where = at;
                    return 0;
                }
            }
        }
    }
    return 1;
}

/* Open the volume: HFS, HFS Plus, or HFS Plus inside an HFS wrapper
 * (TN1150: drEmbedSigWord 'H+', drEmbedExtent in wrapper blocks from
 * drAlBlSt). Fills the volume, its catalog, the blessed folder and the
 * volume name. Returns 0, 1 (not a Mac volume) or -1 (unreadable). */
static int open_volume(mc_read_fn read, void *ctx, volume *v, fork *cat, uint32_t *blessed,
                       char *name, size_t name_max)
{
    uint8_t h[512];
    uint64_t at;
    int r = find_volume(read, ctx, &at);
    if (r) return r;
    if (read(ctx, at + 1024, h, 512)) return -1;
    memset(v, 0, sizeof *v);
    v->read = read;
    v->ctx = ctx;
    name[0] = 0;
    if (h[0] == 'B' && h[1] == 'D') {
        uint8_t n = h[36] > 27 ? 27 : h[36];
        if (n >= name_max) n = (uint8_t)(name_max - 1);
        memcpy(name, h + 37, n);
        name[n] = 0;
        if (be16(h + 124) != 0x482b) {             /* plain HFS */
            v->vol = at;
            v->alloc_start = (uint64_t)be16(h + 28) * 512;
            v->block_size = be32(h + 20);
            if (v->block_size < 512 || v->block_size % 512) return 1;
            extents(cat, h + 150, be32(h + 146));
            *blessed = be32(h + 92);
            return 0;
        }
        at += (uint64_t)be16(h + 28) * 512 + (uint64_t)be16(h + 126) * be32(h + 20);
        if (read(ctx, at + 1024, h, 512)) return -1;
        if (h[0] != 'H' || (h[1] != '+' && h[1] != 'X')) return 1;
    }
    v->plus = 1;
    v->vol = at;
    v->block_size = be32(h + 40);
    if (v->block_size < 512 || v->block_size % 512) return 1;
    plus_fork(cat, h + 272);
    *blessed = be32(h + 80);
    /* the name: the root folder's thread (parent 2, empty name) */
    uint8_t rec[600];
    if (!catalog_find(v, cat, 2, "", rec, sizeof rec) && be16(rec) == 3) {
        uint16_t n = be16(rec + 8);
        size_t o = 0;
        for (uint16_t i = 0; i < n && i < 255 && o + 1 < name_max && o < 27; i++) {
            uint16_t ch = be16(rec + 10 + 2 * i);
            name[o++] = ch < 128 ? (char)ch : '?';
        }
        name[o] = 0;
    }
    return 0;
}

void mc_disc_check(mc_read_fn read, void *ctx, mc_disc_info *info)
{
    memset(info, 0, sizeof *info);
    info->region = -1;
    volume v;
    fork cat;
    uint32_t blessed;
    int r = open_volume(read, ctx, &v, &cat, &blessed, info->volume, sizeof info->volume);
    if (r < 0) { info->status = MC_DISC_UNREADABLE; return; }
    if (r > 0) { info->status = MC_DISC_NOT_MAC; return; }
    info->volume_offset = v.vol;
    uint8_t rec[256];
    if (!blessed || catalog_find(&v, &cat, blessed, "System", rec, sizeof rec) || !is_file(&v, rec)) {
        info->status = MC_DISC_NO_SYSTEM;
        return;
    }
    fork rsrc;
    rsrc_fork(&v, rec, &rsrc);
    if (system_version(&v, &rsrc, info)) info->version[0] = 0;
    if (catalog_find(&v, &cat, blessed, "Mac OS ROM", rec, sizeof rec) || !is_file(&v, rec)) {
        info->status = MC_DISC_NO_ROM;
        return;
    }
    /* the ROM file starts with its Open Firmware boot script; some
       damaged copies of install CDs hold only zeros there */
    fork rom;
    uint8_t head[12];
    data_fork(&v, rec, &rom);
    if (fork_read(&v, &rom, 0, head, sizeof head) || memcmp(head, "<CHRP-BOOT>", 11)) {
        info->status = MC_DISC_DAMAGED;
        return;
    }
    if (!info->version[0] || !mc_disc_version_ok(info->major, info->minor, info->bugfix)) {
        info->status = MC_DISC_OLD_VERSION;
        return;
    }
    info->status = MC_DISC_OK;
}

/* copy part of a fork out through write, in node_buf-sized pieces */
static int copy_out(const volume *v, const fork *f, uint64_t off, uint64_t len,
                    mc_write_fn write, void *wctx)
{
    while (len) {
        uint32_t n = len < sizeof node_buf ? (uint32_t)len : (uint32_t)sizeof node_buf;
        if (fork_read(v, f, off, node_buf, n) || write(wctx, node_buf, n)) return -1;
        off += n;
        len -= n;
    }
    return 0;
}

long mc_disc_read_rom(mc_read_fn read, void *ctx, mc_write_fn write, void *wctx)
{
    volume v;
    fork cat, rom;
    uint32_t blessed;
    char name[32];
    if (open_volume(read, ctx, &v, &cat, &blessed, name, sizeof name)) return -1;
    uint8_t rec[256];
    if (!blessed || catalog_find(&v, &cat, blessed, "Mac OS ROM", rec, sizeof rec) || !is_file(&v, rec))
        return -1;
    data_fork(&v, rec, &rom);
    if (rom.length > 0x7fffffff) return -1;
    /* node_buf is free again once the catalog lookup is done */
    if (copy_out(&v, &rom, 0, rom.length, write, wctx)) return -1;
    return (long)rom.length;
}

/* The resource fork for the System file of an HFS wrapper (TN1150), built
 * from the blessed System file: its 'boot' 22460 becomes 'boot' 2, the
 * startup code that finds the embedded HFS Plus volume and starts up from
 * its System file; 'KCHR' 0, 'itlb' 0 and 'itlc' 0 (keyboard and script)
 * come along when present; then EncoreOS's own 'vers' 1. Layout: Inside
 * Macintosh: More Macintosh Toolbox, "Resource File Format". */
long mc_disc_read_wrapper_system(mc_read_fn read, void *ctx, mc_write_fn write, void *wctx)
{
    static const struct { char type[5]; int16_t id, new_id; int required; } want[] = {
        { "boot", 22460, 2, 1 }, { "KCHR", 0, 0, 0 }, { "itlb", 0, 0, 0 }, { "itlc", 0, 0, 0 },
    };
    enum { NWANT = 4 };
    static const uint8_t vers[] = {
        0x01, 0x00, 0x80, 0x00, 0x00, 0x00,
        3, '1', '.', '0',
        25, '1', '.', '0', ',', ' ', 'E', 'n', 'c', 'o', 'r', 'e', 'O', 'S', ' ',
            'H', 'F', 'S', ' ', 'w', 'r', 'a', 'p', 'p', 'e', 'r',
    };
    volume v;
    fork cat, rsrc;
    uint32_t blessed;
    char name[32];
    if (open_volume(read, ctx, &v, &cat, &blessed, name, sizeof name)) return -1;
    uint8_t rec[256];
    if (!blessed || catalog_find(&v, &cat, blessed, "System", rec, sizeof rec) || !is_file(&v, rec))
        return -1;
    rsrc_fork(&v, rec, &rsrc);

    /* find the resources in the System file's map */
    uint8_t h[16];
    if (fork_read(&v, &rsrc, 0, h, 16)) return -1;
    uint32_t data_off = be32(h), map_off = be32(h + 4), map_len = be32(h + 12);
    if (map_len < 30 || map_len > sizeof map_buf || fork_read(&v, &rsrc, map_off, map_buf, map_len))
        return -1;
    uint16_t types = be16(map_buf + 24);
    if (types + 2u > map_len) return -1;
    int ntypes = be16(map_buf + types) + 1;
    uint32_t at[NWANT], len[NWANT];
    uint8_t attr[NWANT];
    int have[NWANT] = { 0 }, count = 0;
    for (int t = 0; t < ntypes; t++) {
        const uint8_t *e = map_buf + types + 2 + 8 * t;
        if (e + 8 > map_buf + map_len) return -1;
        int nres = be16(e + 4) + 1;
        const uint8_t *ref = map_buf + types + be16(e + 6);
        for (int r = 0; r < nres; r++, ref += 12) {
            if (ref + 12 > map_buf + map_len) return -1;
            for (int w = 0; w < NWANT; w++) {
                if (have[w] || memcmp(e, want[w].type, 4) || (int16_t)be16(ref) != want[w].id) continue;
                uint8_t l[4];
                at[w] = data_off + (be32(ref + 4) & 0xffffff);
                if (fork_read(&v, &rsrc, at[w], l, 4)) return -1;
                len[w] = be32(l);
                if (len[w] > (1u << 20) || at[w] + 4ull + len[w] > rsrc.length) return -1;
                at[w] += 4;
                attr[w] = ref[4];
                have[w] = 1;
                count++;
            }
        }
    }
    for (int w = 0; w < NWANT; w++)
        if (want[w].required && !have[w]) return -1;

    /* the new fork: header, 240 reserved bytes, the data (each resource
     * with its length first), the map (header copy, reserved, attributes,
     * type and name list offsets, the type list, the reference lists) */
    int n = count + 1;                              /* with our 'vers' */
    uint32_t dlen = 4 + (uint32_t)sizeof vers;
    for (int w = 0; w < NWANT; w++) if (have[w]) dlen += 4 + len[w];
    uint32_t tlist = 2 + 8 * (uint32_t)n, mlen = 28 + tlist + 12 * (uint32_t)n;
    uint8_t head[256];
    memset(head, 0, sizeof head);
    uint8_t *hp = head;
    hp[0] = 0; hp[1] = 0; hp[2] = 1; hp[3] = 0;      /* data at 256 */
    uint32_t moff = 256 + dlen;
    hp[4] = (uint8_t)(moff >> 24); hp[5] = (uint8_t)(moff >> 16); hp[6] = (uint8_t)(moff >> 8); hp[7] = (uint8_t)moff;
    hp[8] = (uint8_t)(dlen >> 24); hp[9] = (uint8_t)(dlen >> 16); hp[10] = (uint8_t)(dlen >> 8); hp[11] = (uint8_t)dlen;
    hp[12] = (uint8_t)(mlen >> 24); hp[13] = (uint8_t)(mlen >> 16); hp[14] = (uint8_t)(mlen >> 8); hp[15] = (uint8_t)mlen;
    if (write(wctx, head, sizeof head)) return -1;

    uint8_t map[28 + 2 + 8 * 5 + 12 * 5];
    memset(map, 0, sizeof map);
    memcpy(map, head, 16);
    map[24] = 0; map[25] = 28;                      /* type list */
    map[26] = (uint8_t)((28 + tlist + 12 * (uint32_t)n) >> 8); map[27] = (uint8_t)(28 + tlist + 12 * (uint32_t)n);
    map[28] = (uint8_t)((n - 1) >> 8); map[29] = (uint8_t)(n - 1);
    uint32_t doff = 0;
    int k = 0;
    for (int w = 0; w <= NWANT; w++) {
        if (w < NWANT && !have[w]) continue;
        const char *type = w < NWANT ? want[w].type : "vers";
        int16_t id = w < NWANT ? want[w].new_id : 1;
        uint32_t l = w < NWANT ? len[w] : (uint32_t)sizeof vers;
        uint8_t *te = map + 30 + 8 * k;             /* one type, one resource each */
        memcpy(te, type, 4);
        te[4] = 0; te[5] = 0;
        uint16_t ro = (uint16_t)(tlist + 12 * (uint32_t)k);
        te[6] = (uint8_t)(ro >> 8); te[7] = (uint8_t)ro;
        uint8_t *re = map + 28 + ro;
        re[0] = (uint8_t)((uint16_t)id >> 8); re[1] = (uint8_t)id;
        re[2] = 0xff; re[3] = 0xff;                 /* no name */
        re[4] = w < NWANT ? attr[w] : 0;
        re[5] = (uint8_t)(doff >> 16); re[6] = (uint8_t)(doff >> 8); re[7] = (uint8_t)doff;
        uint8_t lb[4] = { (uint8_t)(l >> 24), (uint8_t)(l >> 16), (uint8_t)(l >> 8), (uint8_t)l };
        if (write(wctx, lb, 4)) return -1;
        if (w < NWANT) { if (copy_out(&v, &rsrc, at[w], l, write, wctx)) return -1; }
        else if (write(wctx, vers, sizeof vers)) return -1;
        doff += 4 + l;
        k++;
    }
    if (write(wctx, map, mlen)) return -1;
    return (long)(moff + mlen);
}
