/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Media Creator: check the user's Mac OS disc image.
 *
 * Formats, from Inside Macintosh: Files (HFS: master directory block,
 * catalog B*-tree, extent records) and Inside Macintosh: More Macintosh
 * Toolbox (resource fork layout), Technical Note TN1150 (HFS+ wrapper),
 * and Inside Macintosh: Devices (Apple partition map). The checks match
 * tools/encoreos/pipeline/inspect.py: the blessed System Folder must
 * hold a System file of Mac OS 9.0.4 or later and a "Mac OS ROM" file.
 */
#include "disc.h"

#include <string.h>

#define CAT_FILE 2

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

typedef struct {
    mc_read_fn read;
    void *ctx;
    uint64_t vol;           /* volume start in the image */
    uint64_t alloc_start;   /* first allocation block, from the volume start */
    uint32_t block_size;    /* allocation block size */
} volume;

typedef struct {
    uint16_t start[3], count[3];
    uint32_t length;        /* logical length of the fork */
} fork;

static void extents(fork *f, const uint8_t *rec, uint32_t length)
{
    for (int i = 0; i < 3; i++) {
        f->start[i] = be16(rec + 4 * i);
        f->count[i] = be16(rec + 4 * i + 2);
    }
    f->length = length;
}

/* read from a fork, through its first three extents (enough for the
 * catalog and System file of an install CD; more needs the extents
 * overflow file and is reported as a failure) */
static int fork_read(const volume *v, const fork *f, uint64_t off, void *buf, uint32_t len)
{
    uint8_t *out = buf;
    if (off + len > f->length) return -1;
    while (len) {
        uint64_t base = 0;
        int done = 0;
        for (int i = 0; i < 3 && !done; i++) {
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

static int names_equal(const uint8_t *pstr, const char *c)
{
    size_t n = strlen(c);
    return pstr[0] == n && memcmp(pstr + 1, c, n) == 0;
}

/* catalog B*-tree: find the record whose key is (parent, name) */
static uint8_t node_buf[4096];

static int catalog_find(const volume *v, const fork *cat, uint32_t parent, const char *name,
                        uint8_t *rec_out, uint32_t rec_max)
{
    uint8_t hdr[512];
    if (fork_read(v, cat, 0, hdr, sizeof hdr)) return -1;
    uint32_t node = be32(hdr + 14 + 10);          /* first leaf */
    uint16_t node_size = be16(hdr + 14 + 18);
    if (node_size < 512 || node_size > sizeof node_buf) return -1;
    for (int guard = 0; node && guard < 65536; guard++) {
        if (fork_read(v, cat, (uint64_t)node * node_size, node_buf, node_size)) return -1;
        if ((int8_t)node_buf[8] != -1) return -1;  /* not a leaf */
        uint16_t nrecs = be16(node_buf + 10);
        for (uint16_t i = 0; i < nrecs; i++) {
            uint16_t off = be16(node_buf + node_size - 2 * (i + 1));
            if (off + 7u > node_size) return -1;
            const uint8_t *k = node_buf + off;
            uint8_t klen = k[0];
            if (klen < 6 || off + 1u + klen > node_size) continue;
            if (be32(k + 2) != parent || !names_equal(k + 6, name)) continue;
            uint32_t data = (uint32_t)off + 1 + klen;
            data += data & 1;
            uint32_t n = node_size - data < rec_max ? node_size - data : rec_max;
            memcpy(rec_out, node_buf + data, n);
            return 0;
        }
        node = be32(node_buf);                     /* fLink */
    }
    return -1;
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

/* where the HFS volume starts: bare (MDB at 1024) or in an Apple_HFS
 * partition of an Apple partition map with 512- or 2048-byte blocks */
static int find_volume(mc_read_fn read, void *ctx, uint64_t *where)
{
    uint8_t b[512];
    if (read(ctx, 1024, b, 2)) return -1;
    if (b[0] == 'B' && b[1] == 'D') { *where = 0; return 0; }
    if (read(ctx, 0, b, 512) || b[0] != 'E' || b[1] != 'R') return 1;
    static const uint32_t strides[] = { 512, 2048 };
    for (int s = 0; s < 2; s++) {
        for (uint32_t i = 1; i < 64; i++) {
            if (read(ctx, (uint64_t)strides[s] * i, b, 512) || b[0] != 'P' || b[1] != 'M') break;
            if (memcmp(b + 48, "Apple_HFS", 9)) continue;
            for (int u = 0; u < 2; u++) {
                uint64_t at = (uint64_t)be32(b + 8) * strides[u];
                uint8_t sig[2];
                if (!read(ctx, at + 1024, sig, 2) && sig[0] == 'B' && sig[1] == 'D') {
                    *where = at;
                    return 0;
                }
                if (!read(ctx, at + 1024, sig, 2) && sig[0] == 'H' && (sig[1] == '+' || sig[1] == 'X')) {
                    *where = at;
                    return 2;
                }
            }
        }
    }
    return 1;
}

void mc_disc_check(mc_read_fn read, void *ctx, mc_disc_info *info)
{
    memset(info, 0, sizeof *info);
    uint8_t mdb[512];
    uint64_t at;
    int r = find_volume(read, ctx, &at);
    if (r < 0) { info->status = MC_DISC_UNREADABLE; return; }
    if (r == 1) { info->status = MC_DISC_NOT_MAC; return; }
    if (r == 2) { info->status = MC_DISC_HFS_PLUS; info->volume_offset = at; return; }
    if (read(ctx, at + 1024, mdb, 512)) { info->status = MC_DISC_UNREADABLE; return; }
    info->volume_offset = at;
    uint8_t n = mdb[36] > 27 ? 27 : mdb[36];
    memcpy(info->volume, mdb + 37, n);
    info->volume[n] = 0;
    if (be16(mdb + 124) == 0x482b) {   /* HFS wrapper around an HFS+ volume */
        info->status = MC_DISC_HFS_PLUS;
        return;
    }
    volume v = { read, ctx, at, (uint64_t)be16(mdb + 28) * 512, be32(mdb + 20) };
    if (v.block_size < 512 || v.block_size % 512) { info->status = MC_DISC_NOT_MAC; return; }
    fork cat;
    extents(&cat, mdb + 150, be32(mdb + 146));
    uint32_t blessed = be32(mdb + 92);
    uint8_t rec[128];
    if (!blessed || catalog_find(&v, &cat, blessed, "System", rec, sizeof rec) || rec[0] != CAT_FILE) {
        info->status = MC_DISC_NO_SYSTEM;
        return;
    }
    fork rsrc;
    extents(&rsrc, rec + 86, be32(rec + 36));
    if (system_version(&v, &rsrc, info)) info->version[0] = 0;
    if (catalog_find(&v, &cat, blessed, "Mac OS ROM", rec, sizeof rec) || rec[0] != CAT_FILE) {
        info->status = MC_DISC_NO_ROM;
        return;
    }
    /* the ROM file starts with its Open Firmware boot script; some
       damaged copies of install CDs hold only zeros there */
    fork rom;
    uint8_t head[12];
    extents(&rom, rec + 74, be32(rec + 26));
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

long mc_disc_read_rom(mc_read_fn read, void *ctx, mc_write_fn write, void *wctx)
{
    uint8_t mdb[512];
    uint64_t at;
    if (find_volume(read, ctx, &at) != 0 || read(ctx, at + 1024, mdb, 512)) return -1;
    volume v = { read, ctx, at, (uint64_t)be16(mdb + 28) * 512, be32(mdb + 20) };
    if (v.block_size < 512 || v.block_size % 512) return -1;
    fork cat, rom;
    extents(&cat, mdb + 150, be32(mdb + 146));
    uint8_t rec[128];
    uint32_t blessed = be32(mdb + 92);
    if (!blessed || catalog_find(&v, &cat, blessed, "Mac OS ROM", rec, sizeof rec) || rec[0] != CAT_FILE)
        return -1;
    extents(&rom, rec + 74, be32(rec + 26));
    /* node_buf is free again once the catalog lookup is done */
    for (uint32_t off = 0; off < rom.length;) {
        uint32_t n = rom.length - off < sizeof node_buf ? rom.length - off : (uint32_t)sizeof node_buf;
        if (fork_read(&v, &rom, off, node_buf, n) || write(wctx, node_buf, n)) return -1;
        off += n;
    }
    return (long)rom.length;
}
