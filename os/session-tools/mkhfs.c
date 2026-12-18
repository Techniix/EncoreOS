/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * mkhfs: make a blank HFS (Mac OS Standard) volume in a disk image.
 *
 *   mkhfs [-l NAME] IMAGE SIZE_MB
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

int main(int argc, char **argv)
{
    const char *name = "Macintosh HD";
    int a = 1;
    if (argc > 2 && !strcmp(argv[1], "-l")) { name = argv[2]; a = 3; }
    if (argc - a != 2) {
        fprintf(stderr, "usage: mkhfs [-l NAME] IMAGE SIZE_MB\n");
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
    put16(mdb + 16, 2 * tree_blocks);           /* next allocation search */
    put16(mdb + 18, nblocks);
    put32(mdb + 20, block_size);
    put32(mdb + 24, 4 * block_size);            /* default clump */
    put16(mdb + 28, al_start);
    put32(mdb + 30, 16);                        /* next catalog node ID */
    put16(mdb + 34, nblocks - 2 * tree_blocks); /* free blocks */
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
    for (uint32_t i = 0; i < 2 * tree_blocks; i++) bitmap[i / 8] |= (uint8_t)(0x80 >> (i % 8));

    uint64_t alloc = (uint64_t)al_start * SECTOR;
    int r = wr(2 * SECTOR, mdb, SECTOR)
         || wr(3 * SECTOR, bitmap, (size_t)bitmap_sectors * SECTOR)
         || write_tree(alloc, tree_nodes, 7, NULL)
         || write_tree(alloc + tree_bytes, tree_nodes, 37, leaf)
         || wr(bytes - 2 * SECTOR, mdb, SECTOR);
    free(bitmap);
    if (r || fsync(fd) || close(fd)) { perror(argv[a]); return 1; }
    return 0;
}
