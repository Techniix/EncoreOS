/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * mkhfs: make a blank HFS (Mac OS Standard) volume in a disk image.
 *
 *   mkhfs [-l NAME] [-a MAC:PATH=MACBINARY ...] IMAGE SIZE_MB
 *
 * The EncoreOS session uses it at first start: the user's Mac OS is
 * installed onto this volume ("Macintosh HD") by Apple's own installer
 * running in macrt. Written from the published HFS format (Inside
 * Macintosh: Files, "Data Organization on Volumes"); the layout choices
 * match hfsutils' hformat, which the tests compare against:
 *
 *   sector 0-1   boot blocks (zero: Mac OS writes its own when it blesses
 *                a System Folder)
 *   sector 2     master directory block (MDB); a copy at size - 1024
 *   sector 3..   volume bitmap, one bit per allocation block
 *   alloc blocks extents overflow B*-tree, then catalog B*-tree, each
 *                1/128 of the volume; the rest is free
 *
 * Allocation blocks: the smallest multiple of 512 bytes that keeps the
 * count within HFS's 16-bit limit. HFS volumes are limited to 2 GB here
 * (65535 blocks of up to 32 KB), which is what Mac OS 9's installer
 * expects on a disk it did not initialise itself.
 *
 * Both trees use 512-byte nodes: a header node, map nodes chained from it
 * when the tree has more than 2048 nodes, and for the catalog one leaf
 * holding the root folder's record and its thread.
 *
 * -a puts a file on the new volume: MAC:PATH is its place, folders
 * separated by ':' and created as needed ("System Folder:Extensions:
 * EncoreOS Display"), and MACBINARY a MacBinary (I/II/III) file giving its
 * type, creator, Finder flags and both forks. The session uses it to place
 * EncoreOS's own Mac programs before Apple's installer runs: the
 * installer installs into an existing System Folder and keeps what is
 * already there (checked with the 9.2.2 eMac disc). The forks follow the
 * trees, each in one extent; the catalog then has several leaves under one
 * index node (enough for a few dozen files). The System Folder is not
 * blessed: Apple's installer does that.
 */
#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define SECTOR 512
#define NODE 512
#define HDR_MAP_BYTES 256   /* map record in the header node */
#define MAP_NODE_BYTES 492  /* map record in a map node */

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

static int fd;

/* ---- files added with -a ---- */

#define MAX_ITEMS 64
struct item {
    uint32_t id, parent;
    char name[32];               /* Mac Roman, at most 31 */
    int folder;
    uint16_t valence;
    uint8_t finfo[16];           /* type, creator, flags (files) */
    const uint8_t *data, *rsrc;
    uint32_t dlen, rlen;
    uint16_t dstart, dblocks, rstart, rblocks;
};
static struct item items[MAX_ITEMS];
static int nitems;
static uint32_t next_id = 16;
static uint32_t cat_block_size;

/* HFS orders names without regard to case (ASCII here; Mac Roman accents
 * keep their byte order) */
static int name_cmp(const char *a, const char *b)
{
    for (;; a++, b++) {
        int ca = (unsigned char)*a, cb = (unsigned char)*b;
        if (ca >= 'a' && ca <= 'z') ca -= 32;
        if (cb >= 'a' && cb <= 'z') cb -= 32;
        if (ca != cb || !ca) return ca - cb;
    }
}

static struct item *find_child(uint32_t parent, const char *name)
{
    for (int i = 0; i < nitems; i++)
        if (items[i].parent == parent && !name_cmp(items[i].name, name)) return &items[i];
    return NULL;
}

static uint8_t *read_all(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t *buf = NULL;
    size_t cap = 0, n = 0, r;
    do {
        if (n == cap && !(buf = realloc(buf, cap = cap ? 2 * cap : 65536))) { fclose(f); return NULL; }
        r = fread(buf + n, 1, cap - n, f);
        n += r;
    } while (r);
    fclose(f);
    *len = n;
    return buf;
}

static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/* "A:B:C=file.bin" -> folders A and B under the root, file C from the
 * MacBinary file */
static int add_file(const char *arg)
{
    const char *eq = strchr(arg, '=');
    if (!eq || eq == arg) { fprintf(stderr, "mkhfs: -a wants MAC:PATH=MACBINARY\n"); return -1; }
    size_t len;
    uint8_t *mb = read_all(eq + 1, &len);
    if (!mb) { perror(eq + 1); return -1; }
    if (len < 128 || mb[0] || mb[1] < 1 || mb[1] > 63 || mb[74] || mb[82]) {
        fprintf(stderr, "mkhfs: %s is not a MacBinary file\n", eq + 1);
        return -1;
    }
    uint32_t dlen = get32(mb + 83), rlen = get32(mb + 87);
    uint32_t dpad = (dlen + 127) & ~127u;
    if (128 + (uint64_t)dpad + rlen > len) {
        fprintf(stderr, "mkhfs: %s is cut short\n", eq + 1);
        return -1;
    }
    uint32_t parent = 2;
    const char *p = arg;
    for (;;) {
        const char *end = p;
        while (end < eq && *end != ':') end++;
        size_t n = (size_t)(end - p);
        if (n < 1 || n > 31) { fprintf(stderr, "mkhfs: bad name in %.*s\n", (int)(eq - arg), arg); return -1; }
        char name[32];
        memcpy(name, p, n);
        name[n] = 0;
        struct item *it = find_child(parent, name);
        if (end == eq) {                          /* the file */
            if (it) { fprintf(stderr, "mkhfs: %s is there twice\n", name); return -1; }
            if (nitems == MAX_ITEMS) { fprintf(stderr, "mkhfs: too many files\n"); return -1; }
            it = &items[nitems++];
            memset(it, 0, sizeof *it);
            it->id = next_id++;
            it->parent = parent;
            memcpy(it->name, name, n + 1);
            memcpy(it->finfo, mb + 65, 8);        /* type, creator */
            it->finfo[8] = mb[73];                /* Finder flags, high byte */
            it->finfo[9] = mb[101];               /* MacBinary II: low byte */
            it->finfo[8] &= (uint8_t)~0x01;       /* not "on desktop" */
            it->finfo[9] &= (uint8_t)~0x01;       /* not "inited": the Finder places it */
            it->data = mb + 128;
            it->dlen = dlen;
            it->rsrc = mb + 128 + dpad;
            it->rlen = rlen;
            return 0;
        }
        if (!it) {
            if (nitems == MAX_ITEMS) { fprintf(stderr, "mkhfs: too many files\n"); return -1; }
            it = &items[nitems++];
            memset(it, 0, sizeof *it);
            it->id = next_id++;
            it->parent = parent;
            it->folder = 1;
            memcpy(it->name, name, n + 1);
        } else if (!it->folder) {
            fprintf(stderr, "mkhfs: %s is a file, not a folder\n", name);
            return -1;
        }
        parent = it->id;
        p = end + 1;
    }
}

/* catalog record: key (parent, name) then data, padded to even */
struct rec { uint32_t parent; char name[32]; uint8_t body[102]; uint16_t blen; };

static int rec_cmp(const void *x, const void *y)
{
    const struct rec *a = x, *b = y;
    if (a->parent != b->parent) return a->parent < b->parent ? -1 : 1;
    return name_cmp(a->name, b->name);
}

/* key as stored in leaves: length padded so the record starts even */
static uint16_t put_key(uint8_t *at, uint32_t parent, const char *name)
{
    size_t n = strlen(name);
    uint8_t klen = (uint8_t)(6 + n);
    if (!(klen & 1)) klen++;
    memset(at, 0, (size_t)klen + 1);
    at[0] = klen;
    put32(at + 2, parent);
    at[6] = (uint8_t)n;
    memcpy(at + 7, name, n);
    return (uint16_t)(klen + 1);
}

static int wr(uint64_t at, const void *buf, size_t len)
{
    return pwrite(fd, buf, len, (off_t)at) == (ssize_t)len ? 0 : -1;
}

/* node descriptor: fLink, bLink, kind, height, number of records; the
 * record offsets go at the end of the node, last first */
static void descriptor(uint8_t *n, uint32_t flink, uint32_t blink, int8_t kind, uint8_t height,
                       uint16_t nrecs)
{
    put32(n, flink);
    put32(n + 4, blink);
    n[8] = (uint8_t)kind;
    n[9] = height;
    put16(n + 10, nrecs);
}

static void offsets(uint8_t *n, const uint16_t *offs, int count)
{
    for (int i = 0; i < count; i++) put16(n + NODE - 2 * (i + 1), offs[i]);
}

/* Write a B*-tree of total_nodes nodes at byte offset base: header node 0,
 * the map nodes it needs, then (catalog only) the leaf. Returns the number
 * of nodes in use. */
static int write_tree(uint64_t base, uint32_t total_nodes, uint16_t max_key, const uint8_t *leaf)
{
    uint8_t n[NODE];
    uint32_t map_nodes = 0;
    if (total_nodes > HDR_MAP_BYTES * 8u) {
        uint32_t rest = total_nodes - HDR_MAP_BYTES * 8u;
        map_nodes = (rest + MAP_NODE_BYTES * 8u - 1) / (MAP_NODE_BYTES * 8u);
    }
    uint32_t used = 1 + map_nodes + (leaf ? 1 : 0);
    uint32_t leaf_node = leaf ? 1 + map_nodes : 0;

    /* the used-node bitmap: nodes 0 .. used-1 */
    uint8_t *bits = calloc(1, HDR_MAP_BYTES + map_nodes * MAP_NODE_BYTES);
    if (!bits) return -1;
    for (uint32_t i = 0; i < used; i++) bits[i / 8] |= (uint8_t)(0x80 >> (i % 8));

    memset(n, 0, NODE);
    descriptor(n, map_nodes ? 1 : 0, 0, 1, 0, 3);
    uint8_t *h = n + 14;                        /* header record */
    put16(h, leaf ? 1 : 0);                     /* depth */
    put32(h + 2, leaf_node);                    /* root */
    put32(h + 6, leaf ? 2 : 0);                 /* leaf records */
    put32(h + 10, leaf_node);                   /* first leaf */
    put32(h + 14, leaf_node);                   /* last leaf */
    put16(h + 18, NODE);
    put16(h + 20, max_key);
    put32(h + 22, total_nodes);
    put32(h + 26, total_nodes - used);          /* free nodes */
    memcpy(n + 248, bits, HDR_MAP_BYTES);       /* map record */
    const uint16_t hoffs[] = { 14, 120, 248, 504 };
    offsets(n, hoffs, 4);
    int r = wr(base, n, NODE);

    for (uint32_t m = 0; m < map_nodes && !r; m++) {
        memset(n, 0, NODE);
        descriptor(n, m + 1 < map_nodes ? m + 2 : 0, m, 2, 0, 1);
        memcpy(n + 14, bits + HDR_MAP_BYTES + m * MAP_NODE_BYTES, MAP_NODE_BYTES);
        const uint16_t moffs[] = { 14, 14 + MAP_NODE_BYTES };
        offsets(n, moffs, 2);
        r = wr(base + (uint64_t)(m + 1) * NODE, n, NODE);
    }
    if (leaf && !r) r = wr(base + (uint64_t)leaf_node * NODE, leaf, NODE);
    free(bits);
    return r;
}

static uint32_t map_nodes_for(uint32_t total_nodes)
{
    if (total_nodes <= HDR_MAP_BYTES * 8u) return 0;
    uint32_t rest = total_nodes - HDR_MAP_BYTES * 8u;
    return (rest + MAP_NODE_BYTES * 8u - 1) / (MAP_NODE_BYTES * 8u);
}

static void mac_name(uint8_t *at, const char *name)   /* Str31 */
{
    size_t n = strlen(name);
    at[0] = (uint8_t)n;
    memcpy(at + 1, name, n);
}

static uint16_t children(uint32_t dir)
{
    uint16_t n = 0;
    for (int i = 0; i < nitems; i++) n += items[i].parent == dir;
    return n;
}

/* The catalog with the added files: records sorted by key, packed into
 * leaves, and an index node over the leaves when there is more than one.
 * Writes the whole tree (header and map nodes too) at base. */
static int write_catalog(uint64_t base, uint32_t total_nodes, const char *vname, uint32_t mac_now)
{
    static struct rec recs[2 * MAX_ITEMS + 2];
    int nr = 0;
    struct rec *r;

    r = &recs[nr++];                              /* the root folder */
    memset(r, 0, sizeof *r);
    r->parent = 1;
    snprintf(r->name, sizeof r->name, "%s", vname);
    r->body[0] = 1;
    put16(r->body + 4, children(2));
    put32(r->body + 6, 2);
    put32(r->body + 10, mac_now);
    put32(r->body + 14, mac_now);
    r->blen = 70;
    r = &recs[nr++];                              /* its thread */
    memset(r, 0, sizeof *r);
    r->parent = 2;
    r->body[0] = 3;
    put32(r->body + 10, 1);
    mac_name(r->body + 14, vname);
    r->blen = 46;
    for (int i = 0; i < nitems; i++) {
        struct item *it = &items[i];
        r = &recs[nr++];
        memset(r, 0, sizeof *r);
        r->parent = it->parent;
        memcpy(r->name, it->name, sizeof r->name);
        if (it->folder) {
            r->body[0] = 1;
            put16(r->body + 4, children(it->id));
            put32(r->body + 6, it->id);
            put32(r->body + 10, mac_now);
            put32(r->body + 14, mac_now);
            r->blen = 70;
            r = &recs[nr++];                      /* folder thread */
            memset(r, 0, sizeof *r);
            r->parent = it->id;
            r->body[0] = 3;
            put32(r->body + 10, it->parent);
            mac_name(r->body + 14, it->name);
            r->blen = 46;
        } else {
            uint8_t *b = r->body;
            b[0] = 2;
            memcpy(b + 4, it->finfo, 16);
            put32(b + 20, it->id);
            /* filStBlk/filRStBlk (24, 34) stay 0: obsolete, and Apple's
             * checkers (Disk First Aid, fsck_hfs) report anything else as
             * damaged reserved fields; the extent records say where */
            put32(b + 26, it->dlen);
            put32(b + 30, (uint32_t)it->dblocks * cat_block_size);
            put32(b + 36, it->rlen);
            put32(b + 40, (uint32_t)it->rblocks * cat_block_size);
            put32(b + 44, mac_now);
            put32(b + 48, mac_now);
            if (it->dblocks) { put16(b + 74, it->dstart); put16(b + 76, it->dblocks); }
            if (it->rblocks) { put16(b + 86, it->rstart); put16(b + 88, it->rblocks); }
            r->blen = 102;
        }
    }
    qsort(recs, (size_t)nr, sizeof recs[0], rec_cmp);

    uint32_t maps = map_nodes_for(total_nodes);
    uint32_t first_leaf = 1 + maps;
    enum { MAX_LEAVES = 11 };                     /* one index node: 11 x 42 bytes */
    static uint8_t leaves[MAX_LEAVES][NODE];
    int nleaf = 0, first_rec[MAX_LEAVES];
    for (int i = 0; i < nr;) {
        if (nleaf == MAX_LEAVES) { fprintf(stderr, "mkhfs: too many files for the catalog\n"); return -1; }
        uint8_t *n = leaves[nleaf];
        memset(n, 0, NODE);
        uint16_t offs[64], at = 14;
        int k = 0;
        first_rec[nleaf] = i;
        while (i < nr) {
            uint8_t tmp[NODE];
            uint16_t kl = put_key(tmp, recs[i].parent, recs[i].name);
            uint16_t need = (uint16_t)(kl + recs[i].blen);
            if (at + need + 2 * (k + 2) > NODE) break;
            memcpy(n + at, tmp, kl);
            memcpy(n + at + kl, recs[i].body, recs[i].blen);
            offs[k++] = at;
            at = (uint16_t)(at + need);
            i++;
        }
        offs[k] = at;                             /* free space */
        offsets(n, offs, k + 1);
        nleaf++;
        descriptor(n, 0, 0, -1, 1, (uint16_t)k);
    }
    for (int l = 0; l < nleaf; l++)              /* sibling links */
        descriptor(leaves[l], l + 1 < nleaf ? first_leaf + l + 1 : 0, l ? first_leaf + l - 1 : 0,
                   -1, 1, (uint16_t)((l + 1 < nleaf ? first_rec[l + 1] : nr) - first_rec[l]));

    uint8_t index[NODE];
    uint32_t index_node = first_leaf + nleaf, used = 1 + maps + nleaf;
    if (nleaf > 1) {
        memset(index, 0, NODE);
        uint16_t offs[MAX_LEAVES + 1], at = 14;
        for (int l = 0; l < nleaf; l++) {         /* fixed-length keys (37) */
            const struct rec *fr = &recs[first_rec[l]];
            index[at] = 37;
            put32(index + at + 2, fr->parent);
            mac_name(index + at + 6, fr->name);
            put32(index + at + 38, first_leaf + l);
            offs[l] = at;
            at = (uint16_t)(at + 42);
        }
        offs[nleaf] = at;
        offsets(index, offs, nleaf + 1);
        descriptor(index, 0, 0, 0, 2, (uint16_t)nleaf);
        used++;
    }

    uint8_t *bits = calloc(1, HDR_MAP_BYTES + maps * MAP_NODE_BYTES);
    if (!bits) return -1;
    for (uint32_t i = 0; i < used; i++) bits[i / 8] |= (uint8_t)(0x80 >> (i % 8));
    uint8_t n[NODE];
    memset(n, 0, NODE);
    descriptor(n, maps ? 1 : 0, 0, 1, 0, 3);
    uint8_t *h = n + 14;
    put16(h, nleaf > 1 ? 2 : 1);                  /* depth */
    put32(h + 2, nleaf > 1 ? index_node : first_leaf);
    put32(h + 6, (uint32_t)nr);
    put32(h + 10, first_leaf);
    put32(h + 14, first_leaf + nleaf - 1);
    put16(h + 18, NODE);
    put16(h + 20, 37);
    put32(h + 22, total_nodes);
    put32(h + 26, total_nodes - used);
    memcpy(n + 248, bits, HDR_MAP_BYTES);
    const uint16_t hoffs[] = { 14, 120, 248, 504 };
    offsets(n, hoffs, 4);
    int rc = wr(base, n, NODE);
    for (uint32_t m = 0; m < maps && !rc; m++) {
        memset(n, 0, NODE);
        descriptor(n, m + 1 < maps ? m + 2 : 0, m, 2, 0, 1);
        memcpy(n + 14, bits + HDR_MAP_BYTES + m * MAP_NODE_BYTES, MAP_NODE_BYTES);
        const uint16_t moffs[] = { 14, 14 + MAP_NODE_BYTES };
        offsets(n, moffs, 2);
        rc = wr(base + (uint64_t)(m + 1) * NODE, n, NODE);
    }
    for (int l = 0; l < nleaf && !rc; l++) rc = wr(base + (uint64_t)(first_leaf + l) * NODE, leaves[l], NODE);
    if (nleaf > 1 && !rc) rc = wr(base + (uint64_t)index_node * NODE, index, NODE);
    free(bits);
    return rc;
}

int main(int argc, char **argv)
{
    const char *name = "Macintosh HD";
    int a = 1;
    for (;;) {
        if (argc - a > 2 && !strcmp(argv[a], "-l")) { name = argv[a + 1]; a += 2; }
        else if (argc - a > 2 && !strcmp(argv[a], "-a")) {
            if (add_file(argv[a + 1])) return 2;
            a += 2;
        } else break;
    }
    if (argc - a != 2) {
        fprintf(stderr, "usage: mkhfs [-l NAME] [-a MAC:PATH=MACBINARY ...] IMAGE SIZE_MB\n");
        return 2;
    }
    size_t name_len = strlen(name);
    long size_mb = atol(argv[a + 1]);
    if (name_len < 1 || name_len > 27 || strchr(name, ':')) {
        fprintf(stderr, "mkhfs: the name must be 1 to 27 characters, without ':'\n");
        return 2;
    }
    if (size_mb < 1 || size_mb > 2047) {
        fprintf(stderr, "mkhfs: size must be 1 to 2047 MB\n");
        return 2;
    }
    uint64_t bytes = (uint64_t)size_mb << 20;
    uint64_t sectors = bytes / SECTOR;

    /* allocation block size: the smallest multiple of 512 that keeps the
     * block count within 16 bits; then the bitmap only as long as the
     * blocks need, which may leave room for a few more blocks */
    uint32_t bitmap_sectors = 16, al_start = 0, per_block = 0, block_size, nblocks = 0;
    for (int pass = 0; pass < 4; pass++) {
        al_start = 3 + bitmap_sectors;
        uint64_t usable = sectors - al_start - 2;   /* alternate MDB + last sector */
        if (!per_block) per_block = (uint32_t)((usable + 65534) / 65535);
        if (per_block < 1) per_block = 1;
        nblocks = (uint32_t)(usable / per_block);
        if (nblocks > 65535) nblocks = 65535;
        uint32_t need = (nblocks + 4095) / 4096;
        if (need == bitmap_sectors) break;
        bitmap_sectors = need;
    }
    block_size = per_block * SECTOR;
    uint32_t tree_blocks = nblocks / 128 ? nblocks / 128 : 1;
    if (2 * tree_blocks + 1 > nblocks) {
        fprintf(stderr, "mkhfs: volume too small\n");
        return 2;
    }
    uint32_t tree_bytes = tree_blocks * block_size;
    uint32_t tree_nodes = tree_bytes / NODE;

    fd = open(argv[a], O_RDWR | O_CREAT | O_TRUNC, 0644);
    if (fd < 0 || ftruncate(fd, (off_t)bytes)) { perror(argv[a]); return 1; }

    /* Mac dates: seconds since 1904-01-01, local time like the Mac clock */
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    uint32_t mac_now = (uint32_t)(now + lt.tm_gmtoff + 2082844800u);

    /* the added files' forks follow the two trees, one extent each */
    cat_block_size = block_size;
    uint32_t next_block = 2 * tree_blocks, file_cnt = 0, dir_cnt = 0;
    for (int i = 0; i < nitems; i++) {
        struct item *it = &items[i];
        if (it->folder) { dir_cnt++; continue; }
        file_cnt++;
        it->dblocks = (uint16_t)((it->dlen + block_size - 1) / block_size);
        it->rblocks = (uint16_t)((it->rlen + block_size - 1) / block_size);
        it->dstart = it->dblocks ? (uint16_t)next_block : 0;
        next_block += it->dblocks;
        it->rstart = it->rblocks ? (uint16_t)next_block : 0;
        next_block += it->rblocks;
    }
    if (next_block > nblocks) {
        fprintf(stderr, "mkhfs: the files do not fit\n");
        return 2;
    }

    /* catalog leaf: root folder (parent 1, the volume name) and its thread */
    uint8_t leaf[NODE];
    memset(leaf, 0, NODE);
    descriptor(leaf, 0, 0, -1, 1, 2);
    uint16_t at = 14, roffs[3];
    roffs[0] = at;
    /* key: length (padded so the record starts on an even offset), reserved,
     * parent ID, name */
    uint8_t klen = (uint8_t)(6 + name_len);
    if (!(klen & 1)) klen++;
    leaf[at] = klen;
    put32(leaf + at + 2, 1);
    leaf[at + 6] = (uint8_t)name_len;
    memcpy(leaf + at + 7, name, name_len);
    at = (uint16_t)(at + 1 + klen);
    leaf[at] = 1;                               /* folder record */
    put32(leaf + at + 6, 2);                    /* folder ID 2: the root */
    put32(leaf + at + 10, mac_now);             /* created */
    put32(leaf + at + 14, mac_now);             /* modified */
    at = (uint16_t)(at + 70);
    roffs[1] = at;
    leaf[at] = 7;                               /* thread key: parent 2, no name */
    put32(leaf + at + 2, 2);
    at = (uint16_t)(at + 8);
    leaf[at] = 3;                               /* folder thread record */
    put32(leaf + at + 10, 1);                   /* parent of the root */
    leaf[at + 14] = (uint8_t)name_len;
    memcpy(leaf + at + 15, name, name_len);
    at = (uint16_t)(at + 46);
    roffs[2] = at;                              /* free space */
    offsets(leaf, roffs, 3);

    /* master directory block */
    uint8_t mdb[SECTOR];
    memset(mdb, 0, SECTOR);
    put16(mdb, 0x4244);                         /* 'BD' */
    put32(mdb + 2, mac_now);
    put32(mdb + 6, mac_now);
    put16(mdb + 10, 0x0100);                    /* unmounted cleanly */
    put16(mdb + 14, 3);                         /* bitmap start */
    put16(mdb + 16, next_block);                /* next allocation search */
    put16(mdb + 18, nblocks);
    put32(mdb + 20, block_size);
    put32(mdb + 24, 4 * block_size);            /* default clump */
    put16(mdb + 28, al_start);
    put16(mdb + 34, nblocks - next_block);      /* free blocks */
    put32(mdb + 30, next_id);                   /* next catalog node ID */
    put16(mdb + 12, 0);                         /* files in the root */
    uint16_t root_dirs = 0;                     /* folders in the root */
    for (int i = 0; i < nitems; i++) root_dirs += items[i].parent == 2 && items[i].folder;
    put16(mdb + 82, root_dirs);
    put32(mdb + 84, file_cnt);
    put32(mdb + 88, dir_cnt);
    for (int i = 0; i < nitems; i++)
        if (items[i].parent == 2 && !items[i].folder) mdb[13]++;
    mdb[36] = (uint8_t)name_len;
    memcpy(mdb + 37, name, name_len);
    put32(mdb + 74, tree_bytes);                /* extents clump */
    put32(mdb + 78, tree_bytes);                /* catalog clump */
    put32(mdb + 130, tree_bytes);               /* extents file */
    put16(mdb + 134, 0);
    put16(mdb + 136, tree_blocks);
    put32(mdb + 146, tree_bytes);               /* catalog file */
    put16(mdb + 150, tree_blocks);
    put16(mdb + 152, tree_blocks);

    /* volume bitmap: the two trees */
    uint8_t *bitmap = calloc(bitmap_sectors, SECTOR);
    if (!bitmap) return 1;
    for (uint32_t i = 0; i < next_block; i++) bitmap[i / 8] |= (uint8_t)(0x80 >> (i % 8));

    uint64_t alloc = (uint64_t)al_start * SECTOR;
    int r = wr(2 * SECTOR, mdb, SECTOR)
         || wr(3 * SECTOR, bitmap, (size_t)bitmap_sectors * SECTOR)
         || write_tree(alloc, tree_nodes, 7, NULL)
         || (nitems ? write_catalog(alloc + tree_bytes, tree_nodes, name, mac_now)
                    : write_tree(alloc + tree_bytes, tree_nodes, 37, leaf))
         || wr(bytes - 2 * SECTOR, mdb, SECTOR);
    for (int i = 0; i < nitems && !r; i++) {
        struct item *it = &items[i];
        if (it->dblocks) r = wr(alloc + (uint64_t)it->dstart * block_size, it->data, it->dlen);
        if (it->rblocks && !r) r = wr(alloc + (uint64_t)it->rstart * block_size, it->rsrc, it->rlen);
    }
    free(bitmap);
    if (r || fsync(fd) || close(fd)) { perror(argv[a]); return 1; }
    return 0;
}
