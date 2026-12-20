/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * mkhfs: make a blank HFS (Mac OS Standard) volume in a disk image.
 *
 *   mkhfs [-p] [-r] [-l NAME] [-a MAC:PATH=MACBINARY ...] IMAGE SIZE_MB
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
 *
 * -p makes an HFS Plus (Mac OS Extended) volume instead, 8 MB to 2 TB,
 * inside the HFS wrapper Mac OS 9 needs to start up from it (see
 * write_wrapper and make_hfsplus; TN1150). -w RSRC gives the resource fork
 * of the wrapper's System file, the startup code taken from the user's own
 * disc (write_wrapper says why).
 *
 * -G MAX_MB (with -p) leaves room to grow the volume later to MAX_MB: the
 * wrapper's allocation blocks and the HFS Plus allocation file are sized
 * for that size. The live system kept on a stick makes its Macintosh HD
 * this way, so installing on a PC can copy it and grow it there.
 *
 *   mkhfs -g [-r] IMAGE NEW_MB
 *
 * grows such a volume (unmounted) to NEW_MB: the image is extended, the
 * wrapper's block count, embedded extent and bad-block record, the HFS
 * Plus volume's block count, free count and allocation bitmap follow, and
 * the alternate MDB and volume header move to the new end. Nothing a Mac
 * OS wrote is moved. Refused for volumes made without room (-G).
 *
 * -r reserves the image's space on the PC's disk (fallocate) instead of
 * leaving it sparse, so Mac OS never counts on free space the PC does not
 * have. Instant on ext4 (unwritten extents); refused where the file
 * system cannot reserve without writing.
 */
#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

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
static int reserve;             /* -r */
static uint64_t grow_max;       /* -G: room to grow to, bytes */
static const uint8_t *wrap_rsrc; /* -w: the wrapper System file's resource fork */
static size_t wrap_rsrc_len;

/* size the new image: sparse, or with -r its space reserved */
static int size_image(const char *path, uint64_t bytes)
{
    fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { perror(path); return -1; }
    if (reserve) {
        int e = fallocate(fd, 0, 0, (off_t)bytes);
        if (e) {
            fprintf(stderr, "mkhfs: cannot reserve %llu MB for %s: %s\n",
                    (unsigned long long)(bytes >> 20), path, strerror(errno));
            close(fd);
            unlink(path);
            return -1;
        }
        return 0;
    }
    if (ftruncate(fd, (off_t)bytes)) { perror(path); return -1; }
    return 0;
}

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
    uint32_t data_block, rsrc_block;    /* HFS Plus: first allocation block */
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

/* byte offset of the volume being written inside the image: 0, except for
 * the HFS Plus volume embedded in its HFS wrapper */
static uint64_t vol_base;

static int wr(uint64_t at, const void *buf, size_t len)
{
    return pwrite(fd, buf, len, (off_t)(vol_base + at)) == (ssize_t)len ? 0 : -1;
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
static int write_tree(uint64_t base, uint32_t total_nodes, uint16_t max_key, const uint8_t *leaf,
                      uint32_t leaf_recs)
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
    put32(h + 6, leaf ? leaf_recs : 0);         /* leaf records */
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


/* ---- HFS Plus (-p) ----
 *
 * Mac OS 9 starts from HFS Plus volumes larger than HFS's 2 GB, and its
 * installer installs onto them. Written from Apple's Technical Note
 * TN1150 "HFS Plus Volume Format": 4 KB allocation blocks; the volume
 * header at 1024 and its copy at the end; the allocation file, then an
 * empty extents overflow B-tree, then the catalog B-tree (4 KB nodes,
 * variable-length index keys), then the added files' forks. Every file
 * and folder has a thread record, as Mac OS creates them. Names here are
 * ASCII, so the catalog's case-insensitive order is a simple fold.
 */
/* An HFS catalog leaf holding only the root folder (parent 1, the volume
 * name) and its thread: an empty volume. */
static void root_leaf(uint8_t *leaf, const char *name, uint32_t mac_now)
{
    size_t name_len = strlen(name);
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
}

/* The HFS wrapper around an HFS Plus volume (TN1150, "HFS Wrapper").
 * Mac OS 9 starts up only from HFS Plus volumes inside a wrapper: the
 * Start Manager looks for an HFS master directory block and follows its
 * drEmbedSigWord/drEmbedExtent to the real volume. A bare HFS Plus volume
 * mounts fine as a second disk but shows the blinking "?" at startup
 * (tested with Mac OS 9.2.2 on the paravirt machine). Drive Setup always
 * writes the wrapper for this reason.
 *
 * Layout, in 512-byte sectors:
 *   0-1   boot blocks (left empty; Apple's installer writes them)
 *   2     master directory block
 *   3..   volume bitmap: every wrapper block in use
 *   24    allocation block 0 (24 x 512 = 12 KB keeps the blocks 4 KB
 *         aligned, so the embedded volume's 4 KB blocks are too)
 * Allocation block 0 is the extents tree, 1 the catalog, 2.. the resource
 * fork of the wrapper's System file, then the embedded HFS Plus volume. The embedded extent is
 * also recorded as bad blocks (file ID 5) in the extents tree, as TN1150
 * describes, so nothing that only knows HFS ever reuses that space. The
 * wrapper is marked software-locked, like Apple's.
 *
 * The wrapper's blessed root holds an invisible System file (type 'zsys',
 * creator 'MACS') and an empty invisible Finder file (TN1150, "Read Me and
 * System Files": the Finder file keeps old Finders from un-blessing the
 * root). Mac OS starts up through that System file: its 'boot' 2 resource
 * is the code that "locates and mounts the embedded HFS Plus volume and
 * continues booting from its System file" (TN1150). Tested with 9.2.2:
 * without it the startup stops at the Happy Mac.
 *
 * That code is Apple's, so EncoreOS never ships it: with -w the session
 * passes a resource fork built at first start from the user's own disc
 * (macdisc --wrapper-system: the System file's own wrapper code, 'boot'
 * 22460, as 'boot' 2, with its keyboard and international resources).
 * Without -w the System file holds only our own 'vers' resource: a volume
 * that Disk First Aid and Apple's installer accept, mounts everywhere,
 * but cannot be started up from. Returns the embedded volume's byte
 * offset and size. */
static int write_wrapper(uint64_t bytes, const char *name, uint32_t mac_now,
                         uint64_t *emb_off, uint64_t *emb_len)
{
    const uint32_t al_start = 24;
    uint64_t usable = bytes - (uint64_t)al_start * SECTOR - 2 * SECTOR;
    uint64_t room = grow_max > bytes ? grow_max - (uint64_t)al_start * SECTOR - 2 * SECTOR : usable;
    uint64_t per = (room + 65535ull * 4096 - 1) / (65535ull * 4096);
    uint32_t bsize = (uint32_t)(per * 4096);
    uint32_t nblocks = (uint32_t)(usable / bsize);
    if (nblocks < 64 || nblocks > 65535) return -1;
    uint32_t bitmap_sectors = (nblocks + 4095) / 4096;  /* at most 16: 3..18 < 24 */
    uint32_t nodes = bsize / NODE;

    /* the System file's resource fork (Inside Macintosh: More Macintosh
     * Toolbox, 1-121): a 256-byte header, one resource ('vers' 1, our own
     * version text) and the map. Disk First Aid reads this fork itself
     * and hangs on a map with no types at all (tested), so it holds one. */
    static const char vshort[] = "1.0", vlong[] = "1.0, EncoreOS HFS wrapper";
    static uint8_t sysrsrc[256 + 4 + 64 + 50];
    memset(sysrsrc, 0, sizeof sysrsrc);
    uint8_t *v = sysrsrc + 260;                 /* 'vers' (Inside Macintosh: Toolbox Essentials 7-67) */
    v[0] = 0x01; v[1] = 0x00; v[2] = 0x80;      /* 1.0, final */
    size_t vl = 6;
    v[vl] = (uint8_t)strlen(vshort); memcpy(v + vl + 1, vshort, v[vl]); vl += 1 + v[vl];
    v[vl] = (uint8_t)strlen(vlong); memcpy(v + vl + 1, vlong, v[vl]); vl += 1 + v[vl];
    put32(sysrsrc + 256, (uint32_t)vl);         /* the data: length, then the resource */
    uint32_t dlen = 4 + (uint32_t)vl, moff = 256 + dlen;
    put32(sysrsrc, 256); put32(sysrsrc + 4, moff); put32(sysrsrc + 8, dlen); put32(sysrsrc + 12, 50);
    uint8_t *mp = sysrsrc + moff;
    memcpy(mp, sysrsrc, 16);                    /* the map: header copy, reserved */
    put16(mp + 24, 28);                         /* type list */
    put16(mp + 26, 50);                         /* name list (empty) */
    put16(mp + 28, 0);                          /* one type, less one */
    memcpy(mp + 30, "vers", 4);
    put16(mp + 34, 0);                          /* one resource, less one */
    put16(mp + 36, 10);                         /* its reference list */
    put16(mp + 38, 1);                          /* ID 1 */
    put16(mp + 40, 0xFFFF);                     /* no name; attributes 0, data at 0 */
    size_t sysrlen = moff + 50;
    const uint8_t *sysfork = sysrsrc;
    if (wrap_rsrc) { sysfork = wrap_rsrc; sysrlen = wrap_rsrc_len; }
    uint32_t sys_blocks = (uint32_t)((sysrlen + bsize - 1) / bsize);
    const uint16_t emb_start = (uint16_t)(2 + sys_blocks);
    if (emb_start + 64u > nblocks) return -1;
    uint16_t emb_count = (uint16_t)(nblocks - emb_start);

    uint8_t mdb[SECTOR];
    memset(mdb, 0, SECTOR);
    put16(mdb, 0x4244);                         /* 'BD' */
    put32(mdb + 2, mac_now);
    put32(mdb + 6, mac_now);
    put16(mdb + 10, 0x8300);                    /* software lock, spared blocks,
                                                 * unmounted cleanly (without it
                                                 * the installer refuses the disk) */
    put16(mdb + 14, 3);                         /* bitmap start */
    put16(mdb + 18, nblocks);
    put32(mdb + 20, bsize);
    put32(mdb + 24, bsize);                     /* default clump */
    put16(mdb + 12, 2);                         /* files in the root: System, Finder */
    put16(mdb + 16, emb_start);                 /* next allocation search */
    put16(mdb + 28, al_start);
    put32(mdb + 30, 18);                        /* next catalog node ID */
    put16(mdb + 34, 0);                         /* free blocks: none */
    size_t name_len = strlen(name);
    mdb[36] = (uint8_t)name_len;
    memcpy(mdb + 37, name, name_len);
    put32(mdb + 74, bsize);                     /* extents clump */
    put32(mdb + 78, bsize);                     /* catalog clump */
    put16(mdb + 0x7C, 0x482B);                  /* drEmbedSigWord 'H+' */
    put32(mdb + 84, 2);                         /* files on the volume */
    put32(mdb + 92, 2);                         /* blessed folder: the root */
    put16(mdb + 0x7E, emb_start);               /* drEmbedExtent */
    put16(mdb + 0x80, emb_count);
    put32(mdb + 130, bsize);                    /* extents file: block 0 */
    put16(mdb + 134, 0);
    put16(mdb + 136, 1);
    put32(mdb + 146, bsize);                    /* catalog file: block 1 */
    put16(mdb + 150, 1);
    put16(mdb + 152, 1);

    uint8_t *bitmap = calloc(bitmap_sectors, SECTOR);
    if (!bitmap) return -1;
    for (uint32_t i = 0; i < nblocks; i++) bitmap[i / 8] |= (uint8_t)(0x80 >> (i % 8));

    /* extents leaf: the bad-block record for the embedded volume. Key:
     * length 7, data fork, file ID 5, first block 0; then three extents. */
    uint8_t xleaf[NODE];
    memset(xleaf, 0, NODE);
    descriptor(xleaf, 0, 0, -1, 1, 1);
    xleaf[14] = 7;
    put32(xleaf + 16, 5);
    put16(xleaf + 22, emb_start);
    put16(xleaf + 24, emb_count);
    const uint16_t xoffs[] = { 14, 34 };
    offsets(xleaf, xoffs, 2);

    /* the catalog, written by write_catalog with the System file as the
     * only item (the -a items wait for the HFS Plus volume) */
    static struct item saved[MAX_ITEMS];
    int saved_n = nitems;
    memcpy(saved, items, sizeof items);
    struct item *sys = &items[0];
    memset(sys, 0, sizeof *sys);
    sys->id = 16;
    sys->parent = 2;
    strcpy(sys->name, "System");
    memcpy(sys->finfo, "zsysMACS", 8);
    sys->finfo[8] = 0x40;                       /* invisible */
    sys->rsrc = sysfork;
    sys->rlen = (uint32_t)sysrlen;
    sys->rstart = 2;
    sys->rblocks = (uint16_t)sys_blocks;
    struct item *fndr = &items[1];
    memset(fndr, 0, sizeof *fndr);
    fndr->id = 17;
    fndr->parent = 2;
    strcpy(fndr->name, "Finder");
    memcpy(fndr->finfo, "FNDRMACS", 8);
    fndr->finfo[8] = 0x40;                      /* invisible */
    nitems = 2;
    cat_block_size = bsize;

    uint64_t alloc = (uint64_t)al_start * SECTOR;
    int r = wr(2 * SECTOR, mdb, SECTOR)
         || wr(3 * SECTOR, bitmap, (size_t)bitmap_sectors * SECTOR)
         || write_tree(alloc, nodes, 7, xleaf, 1)
         || write_catalog(alloc + bsize, nodes, name, mac_now)
         || wr(alloc + 2ull * bsize, sysfork, sysrlen)
         || wr(bytes - 2 * SECTOR, mdb, SECTOR);
    nitems = saved_n;
    memcpy(items, saved, sizeof items);
    free(bitmap);
    *emb_off = alloc + (uint64_t)emb_start * bsize;
    *emb_len = (uint64_t)emb_count * bsize;
    return r ? -1 : 0;
}

#define PB 4096u          /* allocation block and B-tree node size */

static void put64(uint8_t *p, uint64_t v) { put32(p, (uint32_t)(v >> 32)); put32(p + 4, (uint32_t)v); }

struct prec { uint32_t parent; char name[32]; uint8_t body[248]; uint16_t blen; };
static int prec_cmp(const void *x, const void *y)
{
    const struct prec *a = x, *b = y;
    if (a->parent != b->parent) return a->parent < b->parent ? -1 : 1;
    return name_cmp(a->name, b->name);
}

/* HFSPlusCatalogKey: keyLength, parentID, HFSUniStr255; returns its size */
static uint16_t pkey(uint8_t *at, uint32_t parent, const char *name)
{
    size_t n = strlen(name);
    put16(at, (uint16_t)(6 + 2 * n));
    put32(at + 2, parent);
    put16(at + 6, (uint16_t)n);
    for (size_t i = 0; i < n; i++) put16(at + 8 + 2 * i, (unsigned char)name[i]);
    return (uint16_t)(8 + 2 * n);
}

static uint16_t uni(uint8_t *at, const char *name)    /* HFSUniStr255 */
{
    size_t n = strlen(name);
    put16(at, (uint16_t)n);
    for (size_t i = 0; i < n; i++) put16(at + 2 + 2 * i, (unsigned char)name[i]);
    return (uint16_t)(2 + 2 * n);
}

static void pfork(uint8_t *f, uint64_t logical, uint32_t start, uint32_t blocks)
{
    put64(f, logical);
    put32(f + 12, blocks);
    if (blocks) { put32(f + 16, start); put32(f + 20, blocks); }
}

/* a B-tree header node; map bits for nodes 0..used-1 */
static void pheader(uint8_t *n, uint16_t depth, uint32_t root, uint32_t leafrecs, uint32_t first,
                    uint32_t last, uint16_t maxkey, uint32_t total, uint32_t used, uint32_t attrs,
                    uint32_t clump)
{
    memset(n, 0, PB);
    put32(n, 0); n[8] = 1; put16(n + 10, 3);
    uint8_t *h = n + 14;
    put16(h, depth); put32(h + 2, root); put32(h + 6, leafrecs); put32(h + 10, first);
    put32(h + 14, last); put16(h + 18, PB); put16(h + 20, maxkey); put32(h + 22, total);
    put32(h + 26, total - used); put32(h + 32, clump); h[36] = 0; h[37] = 0; put32(h + 38, attrs);
    for (uint32_t i = 0; i < used; i++) n[248 + i / 8] |= (uint8_t)(0x80 >> (i % 8));
    put16(n + PB - 2, 14); put16(n + PB - 4, 120); put16(n + PB - 6, 248); put16(n + PB - 8, PB - 8);
}

static int make_hfsplus(const char *path, uint64_t disk_bytes, const char *vname)
{
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    uint32_t gmt = (uint32_t)(now + 2082844800u), local = (uint32_t)(now + lt.tm_gmtoff + 2082844800u);

    if (size_image(path, disk_bytes)) return 1;
    uint64_t emb_off, bytes;
    vol_base = 0;
    if (write_wrapper(disk_bytes, vname, local, &emb_off, &bytes)) {
        fprintf(stderr, "mkhfs: cannot write the HFS wrapper\n");
        return 1;
    }
    vol_base = emb_off;                     /* from here on, inside the wrapper */
    uint64_t total = bytes / PB;
    if (total < 64 || total > 0xFFFFFFFFull) { fprintf(stderr, "mkhfs: bad HFS Plus size\n"); return 2; }
    uint32_t nb = (uint32_t)total;
    uint64_t max_nb = grow_max > disk_bytes ? grow_max / PB : nb;
    uint32_t alloc_blocks = (uint32_t)((max_nb / 8 + PB - 1) / PB);
    uint32_t ext_blocks = 64;                                   /* 256 KB */
    uint32_t cat_blocks = nb / 1024 < 1024 ? 1024 : (nb / 1024 > 16384 ? 16384 : nb / 1024);
    if (cat_blocks > nb / 4) cat_blocks = nb / 4;
    if ((cat_blocks * PB - 256) * 8 < cat_blocks) return 2;    /* map fits the header node */
    uint32_t a0 = 1, e0 = a0 + alloc_blocks, c0 = e0 + ext_blocks, next = c0 + cat_blocks;
    uint32_t files = 0, dirs = 0;
    for (int i = 0; i < nitems; i++) {
        struct item *it = &items[i];
        if (it->folder) { dirs++; continue; }
        files++;
        /* block counts in the HFS fields (forks here are far below 256 MB),
         * start blocks in the 32-bit ones */
        uint32_t db = (it->dlen + PB - 1) / PB, rb = (it->rlen + PB - 1) / PB;
        it->dblocks = (uint16_t)db;
        it->rblocks = (uint16_t)rb;
        it->data_block = db ? next : 0; next += db;
        it->rsrc_block = rb ? next : 0; next += rb;
    }
    if (next + 1 > nb) { fprintf(stderr, "mkhfs: the files do not fit\n"); return 2; }

    /* catalog records */
    static struct prec recs[3 * MAX_ITEMS + 2];
    int nr = 0;
    struct prec *r;
#define NEWREC(par, nm) (r = &recs[nr++], memset(r, 0, sizeof *r), r->parent = (par), \
                         snprintf(r->name, sizeof r->name, "%s", (nm)))
    NEWREC(1, vname);                               /* root folder */
    put16(r->body, 1); put32(r->body + 4, children(2)); put32(r->body + 8, 2);
    for (int k = 12; k <= 24; k += 4) put32(r->body + k, gmt);
    r->blen = 88;
    NEWREC(2, "");                                  /* its thread */
    put16(r->body, 3); put32(r->body + 4, 1); r->blen = (uint16_t)(8 + uni(r->body + 8, vname));
    for (int i = 0; i < nitems; i++) {
        struct item *it = &items[i];
        NEWREC(it->parent, it->name);
        if (it->folder) {
            put16(r->body, 1); put32(r->body + 4, children(it->id)); put32(r->body + 8, it->id);
            for (int k = 12; k <= 24; k += 4) put32(r->body + k, gmt);
            r->blen = 88;
        } else {
            uint8_t *b = r->body;
            put16(b, 2); put16(b + 2, 0x0002);      /* kHFSThreadExistsMask */
            put32(b + 8, it->id);
            for (int k = 12; k <= 24; k += 4) put32(b + k, gmt);
            memcpy(b + 48, it->finfo, 16);
            pfork(b + 88, it->dlen, it->data_block, it->dblocks);
            pfork(b + 168, it->rlen, it->rsrc_block, it->rblocks);
            r->blen = 248;
        }
        NEWREC(it->id, "");                         /* thread */
        put16(r->body, it->folder ? 3 : 4); put32(r->body + 4, it->parent);
        r->blen = (uint16_t)(8 + uni(r->body + 8, it->name));
    }
    qsort(recs, (size_t)nr, sizeof recs[0], prec_cmp);

    /* leaves from node 1, then one index node */
    enum { MAXL = 64 };
    static uint8_t leaves[MAXL][PB];
    int nleaf = 0, first[MAXL];
    for (int i = 0; i < nr;) {
        if (nleaf == MAXL) { fprintf(stderr, "mkhfs: too many files for the catalog\n"); return 2; }
        uint8_t *n = leaves[nleaf];
        memset(n, 0, PB);
        uint16_t at = 14;
        int k = 0;
        first[nleaf] = i;
        while (i < nr) {
            uint8_t tmp[PB];
            uint16_t kl = pkey(tmp, recs[i].parent, recs[i].name);
            if ((uint32_t)(at + kl + recs[i].blen + 2 * (k + 2)) > PB) break;
            memcpy(n + at, tmp, kl);
            memcpy(n + at + kl, recs[i].body, recs[i].blen);
            put16(n + PB - 2 * (k + 1), at);
            at = (uint16_t)(at + kl + recs[i].blen);
            k++; i++;
        }
        put16(n + PB - 2 * (k + 1), at);
        n[8] = 0xFF; n[9] = 1; put16(n + 10, (uint16_t)k);
        nleaf++;
    }
    for (int l = 0; l < nleaf; l++) {
        put32(leaves[l], l + 1 < nleaf ? (uint32_t)l + 2 : 0);
        put32(leaves[l] + 4, l ? (uint32_t)l : 0);
    }
    uint8_t index[PB];
    uint32_t used = 1 + nleaf, root = 1;
    if (nleaf > 1) {
        if (nleaf * 80 > (int)PB - 64) { fprintf(stderr, "mkhfs: too many files for the catalog\n"); return 2; }
        memset(index, 0, PB);
        uint16_t at = 14;
        for (int l = 0; l < nleaf; l++) {
            const struct prec *fr = &recs[first[l]];
            uint16_t kl = pkey(index + at, fr->parent, fr->name);
            put32(index + at + kl, (uint32_t)l + 1);
            put16(index + PB - 2 * (l + 1), at);
            at = (uint16_t)(at + kl + 4);
        }
        put16(index + PB - 2 * (nleaf + 1), at);
        index[8] = 0; index[9] = 2; put16(index + 10, (uint16_t)nleaf);
        root = 1 + nleaf;
        used++;
    }
    uint8_t node[PB];

    int rc = 0;
    /* catalog: header, leaves, index */
    pheader(node, nleaf > 1 ? 2 : 1, root, (uint32_t)nr, 1, (uint32_t)nleaf, 516, cat_blocks,
            used, 6 /* big keys, variable index keys */, cat_blocks * PB);
    rc |= wr((uint64_t)c0 * PB, node, PB);
    for (int l = 0; l < nleaf; l++) rc |= wr((uint64_t)(c0 + 1 + l) * PB, leaves[l], PB);
    if (nleaf > 1) rc |= wr((uint64_t)(c0 + 1 + nleaf) * PB, index, PB);
    /* extents overflow: empty */
    pheader(node, 0, 0, 0, 0, 0, 10, ext_blocks, 1, 2 /* big keys */, ext_blocks * PB);
    rc |= wr((uint64_t)e0 * PB, node, PB);
    /* forks */
    for (int i = 0; i < nitems && !rc; i++) {
        struct item *it = &items[i];
        if (it->folder) continue;
        if (it->dblocks) rc |= wr((uint64_t)it->data_block * PB, it->data, it->dlen);
        if (it->rblocks) rc |= wr((uint64_t)it->rsrc_block * PB, it->rsrc, it->rlen);
    }
    /* allocation file: blocks 0..next-1 and the last block (alternate header) */
    uint8_t *bm = calloc(alloc_blocks, PB);
    if (!bm) return 1;
    for (uint32_t i = 0; i < next; i++) bm[i / 8] |= (uint8_t)(0x80 >> (i % 8));
    bm[(nb - 1) / 8] |= (uint8_t)(0x80 >> ((nb - 1) % 8));
    rc |= wr((uint64_t)a0 * PB, bm, (size_t)alloc_blocks * PB);
    free(bm);
    /* volume header and its copy */
    uint8_t vh[512];
    memset(vh, 0, sizeof vh);
    put16(vh, 0x482B); put16(vh + 2, 4);
    put32(vh + 4, 1u << 8);                                     /* unmounted cleanly */
    memcpy(vh + 8, "8.10", 4);                                  /* as Mac OS 9 writes it */
    put32(vh + 16, local); put32(vh + 20, gmt); put32(vh + 28, gmt);
    put32(vh + 32, files); put32(vh + 36, dirs);
    put32(vh + 40, PB); put32(vh + 44, nb); put32(vh + 48, nb - next - 1);
    put32(vh + 52, next); put32(vh + 56, 65536); put32(vh + 60, 65536);
    put32(vh + 64, next_id); put64(vh + 72, 1);                 /* Mac Roman names */
    pfork(vh + 112, (uint64_t)alloc_blocks * PB, a0, alloc_blocks);
    put32(vh + 112 + 8, alloc_blocks * PB);
    pfork(vh + 192, (uint64_t)ext_blocks * PB, e0, ext_blocks);
    put32(vh + 192 + 8, ext_blocks * PB);
    pfork(vh + 272, (uint64_t)cat_blocks * PB, c0, cat_blocks);
    put32(vh + 272 + 8, cat_blocks * PB);
    rc |= wr(1024, vh, sizeof vh);
    rc |= wr(bytes - 1024, vh, sizeof vh);
    if (rc || fsync(fd) || close(fd)) { perror(path); return 1; }
    return 0;
}

/* ---- growing an HFS Plus volume made with -G (see the top) ---- */

static uint32_t g32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint16_t g16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint64_t g64(const uint8_t *p) { return (uint64_t)g32(p) << 32 | g32(p + 4); }

static int rd(uint64_t at, void *buf, size_t len)
{
    return pread(fd, buf, len, (off_t)at) == (ssize_t)len ? 0 : -1;
}

static int grow_hfsplus(const char *path, uint64_t new_bytes)
{
    uint8_t mdb[SECTOR], vh[512], node[NODE];
    struct stat st;
    fd = open(path, O_RDWR);
    if (fd < 0 || fstat(fd, &st)) { perror(path); return 1; }
    uint64_t old_bytes = (uint64_t)st.st_size;
    if (new_bytes < old_bytes) { fprintf(stderr, "mkhfs: %s is already larger\n", path); return 2; }
    if (new_bytes == old_bytes) return 0;
    if (rd(2 * SECTOR, mdb, SECTOR) || g16(mdb) != 0x4244 || g16(mdb + 0x7C) != 0x482B) {
        fprintf(stderr, "mkhfs: %s is not an HFS Plus volume in an HFS wrapper\n", path);
        return 2;
    }
    uint32_t bsize = g32(mdb + 20), al_start = g16(mdb + 28), nblocks = g16(mdb + 18);
    uint32_t emb_start = g16(mdb + 0x7E), emb_count = g16(mdb + 0x80);
    uint64_t usable = new_bytes - (uint64_t)al_start * SECTOR - 2 * SECTOR, nb_new = usable / bsize;
    if (!bsize || bsize % PB || emb_start + emb_count != nblocks) {
        fprintf(stderr, "mkhfs: the wrapper's layout is not one mkhfs made\n");
        return 2;
    }
    if (nb_new > 65535) {
        fprintf(stderr, "mkhfs: this volume was made without room to grow to %llu MB (mkhfs -G)\n",
                (unsigned long long)(new_bytes >> 20));
        return 2;
    }
    uint64_t alloc = (uint64_t)al_start * SECTOR, emb_off = alloc + (uint64_t)emb_start * bsize;
    if (rd(emb_off + 1024, vh, 512) || g16(vh) != 0x482B || g32(vh + 40) != PB) {
        fprintf(stderr, "mkhfs: no HFS Plus volume header inside the wrapper\n");
        return 2;
    }
    uint32_t nb = g32(vh + 44), freeb = g32(vh + 48);
    uint64_t vbytes_new = (nb_new - emb_start) * (uint64_t)bsize;
    uint32_t nb2 = (uint32_t)(vbytes_new / PB);
    uint64_t alloc_logical = g64(vh + 112);
    uint32_t a_start = g32(vh + 112 + 16), a_count = g32(vh + 112 + 20);
    if (!(g32(vh + 4) & (1u << 8))) {
        fprintf(stderr, "mkhfs: the volume was not unmounted cleanly; start and shut down Mac OS first\n");
        return 2;
    }
    if (alloc_logical * 8 < nb2 || (uint64_t)a_count * PB < alloc_logical) {
        fprintf(stderr, "mkhfs: this volume was made without room to grow to %llu MB (mkhfs -G)\n",
                (unsigned long long)(new_bytes >> 20));
        return 2;
    }
    /* the image first */
    if (reserve ? fallocate(fd, 0, 0, (off_t)new_bytes) : ftruncate(fd, (off_t)new_bytes)) {
        fprintf(stderr, "mkhfs: cannot extend %s to %llu MB: %s\n", path, (unsigned long long)(new_bytes >> 20),
                strerror(errno));
        return 1;
    }
    /* the HFS Plus allocation bitmap: the old alternate header's block is
       free now, the new last block holds the new one, blocks between are free */
    uint64_t bm = emb_off + (uint64_t)a_start * PB;
    uint8_t byte;
    uint32_t old_last = nb - 1, new_last = nb2 - 1;
    if (rd(bm + old_last / 8, &byte, 1)) return 1;
    byte &= (uint8_t)~(0x80 >> (old_last % 8));
    if (wr(bm + old_last / 8, &byte, 1)) return 1;
    {
        /* bits past the old end: clear them (nothing may be there), then
           mark the new last block */
        uint8_t z[4096];
        memset(z, 0, sizeof z);
        uint64_t from = (uint64_t)nb, to = nb2;
        while (from < to && (from % 8)) {
            if (rd(bm + from / 8, &byte, 1)) return 1;
            byte &= (uint8_t)~(0x80 >> (from % 8));
            if (wr(bm + from / 8, &byte, 1)) return 1;
            from++;
        }
        for (uint64_t at = from / 8; at < (to + 7) / 8;) {
            size_t take = (size_t)((to + 7) / 8 - at);
            if (take > sizeof z) take = sizeof z;
            if (wr(bm + at, z, take)) return 1;
            at += take;
        }
        if (rd(bm + new_last / 8, &byte, 1)) return 1;
        byte |= (uint8_t)(0x80 >> (new_last % 8));
        if (wr(bm + new_last / 8, &byte, 1)) return 1;
    }
    put32(vh + 44, nb2);
    put32(vh + 48, freeb + (nb2 - nb));         /* +1 old last block, -1 new last block */
    if (wr(emb_off + 1024, vh, 512) || wr(emb_off + vbytes_new - 1024, vh, 512)) return 1;
    /* the wrapper: its blocks (all in use), the embedded extent, the
       bad-block record that keeps HFS from touching the embedded volume */
    {
        uint32_t bitmap_sectors = (uint32_t)((nb_new + 4095) / 4096);
        if (3 + bitmap_sectors > al_start) { fprintf(stderr, "mkhfs: the wrapper's bitmap does not fit\n"); return 2; }
        uint8_t *wb = calloc(bitmap_sectors, SECTOR);
        if (!wb) return 1;
        for (uint32_t i = 0; i < nb_new; i++) wb[i / 8] |= (uint8_t)(0x80 >> (i % 8));
        int r = wr(3 * SECTOR, wb, (size_t)bitmap_sectors * SECTOR);
        free(wb);
        if (r) return 1;
    }
    if (rd(alloc, node, NODE)) return 1;            /* the extents tree's header node */
    {
        uint32_t root = g32(node + 14 + 2);
        if (!root || rd(alloc + (uint64_t)root * NODE, node, NODE) || (int8_t)node[8] != -1 || node[14] != 7 ||
            g32(node + 16) != 5 || g16(node + 22) != emb_start || g16(node + 24) != emb_count) {
            fprintf(stderr, "mkhfs: the wrapper's bad-block record is not where mkhfs put it\n");
            return 2;
        }
        put16(node + 24, (uint32_t)(nb_new - emb_start));
        if (wr(alloc + (uint64_t)root * NODE, node, NODE)) return 1;
    }
    put16(mdb + 18, (uint32_t)nb_new);
    put16(mdb + 0x80, (uint32_t)(nb_new - emb_start));
    if (wr(2 * SECTOR, mdb, SECTOR) || wr(new_bytes - 2 * SECTOR, mdb, SECTOR)) return 1;
    if (fsync(fd) || close(fd)) { perror(path); return 1; }
    return 0;
}

int main(int argc, char **argv)
{
    const char *name = "Macintosh HD";
    int a = 1, plus = 0, grow = 0;
    for (;;) {
        if (argc - a > 2 && !strcmp(argv[a], "-l")) { name = argv[a + 1]; a += 2; }
        else if (argc - a > 2 && !strcmp(argv[a], "-p")) { plus = 1; a += 1; }
        else if (argc - a > 2 && !strcmp(argv[a], "-r")) { reserve = 1; a += 1; }
        else if (argc - a > 2 && !strcmp(argv[a], "-g")) { grow = 1; a += 1; }
        else if (argc - a > 3 && !strcmp(argv[a], "-G")) { grow_max = (uint64_t)atol(argv[a + 1]) << 20; a += 2; }
        else if (argc - a > 3 && !strcmp(argv[a], "-w")) {
            wrap_rsrc = read_all(argv[a + 1], &wrap_rsrc_len);
            if (!wrap_rsrc) { perror(argv[a + 1]); return 2; }
            if (wrap_rsrc_len < 286 || wrap_rsrc_len > (1u << 20) || get32(wrap_rsrc) != 256) {
                fprintf(stderr, "mkhfs: %s is not a resource fork\n", argv[a + 1]);
                return 2;
            }
            a += 2;
        }
        else if (argc - a > 2 && !strcmp(argv[a], "-a")) {
            if (add_file(argv[a + 1])) return 2;
            a += 2;
        } else break;
    }
    if (argc - a != 2) {
        fprintf(stderr, "usage: mkhfs [-p [-w RSRC] [-G MAX_MB]] [-r] [-l NAME] [-a MAC:PATH=MACBINARY ...] IMAGE SIZE_MB\n"
                        "       mkhfs -g [-r] IMAGE NEW_MB\n");
        return 2;
    }
    if (grow) {
        long mb = atol(argv[a + 1]);
        if (mb < 8 || mb > 2 * 1024 * 1024) { fprintf(stderr, "mkhfs: -g size must be 8 MB to 2 TB\n"); return 2; }
        return grow_hfsplus(argv[a], (uint64_t)mb << 20);
    }
    if (plus) {
        long mb = atol(argv[a + 1]);
        if (mb < 8 || mb > 2 * 1024 * 1024 || strlen(name) < 1 || strlen(name) > 27 || strchr(name, ':')) {
            fprintf(stderr, "mkhfs: -p size must be 8 MB to 2 TB, name 1 to 27 characters\n");
            return 2;
        }
        for (const char *c = name; *c; c++)
            if ((unsigned char)*c > 126) { fprintf(stderr, "mkhfs: ASCII names only\n"); return 2; }
        return make_hfsplus(argv[a], (uint64_t)mb << 20, name);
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

    if (size_image(argv[a], bytes)) return 1;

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

    uint8_t leaf[NODE];
    root_leaf(leaf, name, mac_now);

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
         || write_tree(alloc, tree_nodes, 7, NULL, 0)
         || (nitems ? write_catalog(alloc + tree_bytes, tree_nodes, name, mac_now)
                    : write_tree(alloc + tree_bytes, tree_nodes, 37, leaf, 2))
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
