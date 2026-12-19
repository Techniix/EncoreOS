/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EncoreOS Media Creator: sector-aligned devices, BIN images, .dmg (see blockio.h). */
#include "blockio.h"

#include <stdlib.h>
#include <string.h>

int mc_block_init(mc_block *b, const mc_io *io, void *h, uint32_t sector, uint64_t size,
                  uint32_t cache_bytes)
{
    memset(b, 0, sizeof *b);
    if (!sector || cache_bytes < sector) return -1;
    cache_bytes -= cache_bytes % sector;
    /* over-allocate so the window can be aligned to 4 KiB in memory too
       (raw devices on some systems want aligned buffers as well) */
    uint8_t *raw = malloc((size_t)cache_bytes + 4096 + sizeof(void *));
    if (!raw) return -1;
    uintptr_t p = ((uintptr_t)raw + sizeof(void *) + 4095) & ~(uintptr_t)4095;
    ((void **)p)[-1] = raw;
    b->cache = (uint8_t *)p;
    b->io = io;
    b->h = h;
    b->sector = sector;
    b->size = size;
    b->cap = cache_bytes;
    return 0;
}

void mc_block_free(mc_block *b)
{
    if (b->cache) free(((void **)b->cache)[-1]);
    b->cache = NULL;
}

static int block_read(void *h, uint64_t off, void *buf, uint32_t len)
{
    mc_block *b = h;
    uint8_t *out = buf;
    if (off + len > b->size) return -1;
    while (len) {
        /* in the cached window? */
        if (b->have && off >= b->at && off < b->at + b->have) {
            uint32_t in = (uint32_t)(off - b->at), n = b->have - in;
            if (n > len) n = len;
            memcpy(out, b->cache + in, n);
            out += n; off += n; len -= n;
            continue;
        }
        /* whole sectors straight into the caller's buffer when it can take
           them (aligned offset, at least one sector, 4 KiB-aligned memory) */
        if (off % b->sector == 0 && len >= b->sector && ((uintptr_t)out & 4095) == 0) {
            uint32_t n = len - len % b->sector;
            if (n > (1u << 24)) n = 1u << 24;
            if (b->io->read(b->h, off, out, n)) return -1;
            out += n; off += n; len -= n;
            continue;
        }
        /* otherwise fill the window around off */
        uint64_t at = off - off % b->sector;
        uint32_t n = b->cap;
        if (at + n > b->size) n = (uint32_t)(b->size - at);
        n -= n % b->sector;
        if (!n) return -1;
        if (b->io->read(b->h, at, b->cache, n)) { b->have = 0; return -1; }
        b->at = at;
        b->have = n;
    }
    return 0;
}

const mc_io mc_block_io = { block_read, NULL, NULL };

/* ---- BIN images: raw 2352-byte sectors ---- */

static const uint8_t sync[12] = { 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0 };

int mc_raw2352_detect(const mc_io *io, void *h, uint64_t size, mc_raw2352 *r)
{
    uint8_t s[24];
    memset(r, 0, sizeof *r);
    if (size < 2352 * 16 || size % 2352) return -1;
    /* sector 16 holds the volume descriptor or the HFS area's start; check
       sync on the first sectors and read the mode from the first */
    for (int i = 0; i < 4; i++) {
        if (io->read(h, (uint64_t)i * 2352, s, sizeof s) || memcmp(s, sync, 12)) return -1;
    }
    if (io->read(h, 0, s, sizeof s)) return -1;
    if (s[15] == 1) r->data_at = 16;
    else if (s[15] == 2 && !(s[18] & 0x20)) r->data_at = 24;   /* Mode 2 Form 1 */
    else return -1;
    r->io = io;
    r->h = h;
    r->sectors = size / 2352;
    return 0;
}

uint64_t mc_raw2352_size(const mc_raw2352 *r) { return r->sectors * 2048; }

static int raw_read(void *h, uint64_t off, void *buf, uint32_t len)
{
    mc_raw2352 *r = h;
    uint8_t *out = buf;
    if (off + len > r->sectors * 2048) return -1;
    while (len) {
        uint64_t sec = off / 2048;
        uint32_t in = (uint32_t)(off % 2048), n = 2048 - in;
        if (n > len) n = len;
        if (r->io->read(r->h, sec * 2352 + r->data_at + in, out, n)) return -1;
        out += n; off += n; len -= n;
    }
    return 0;
}

const mc_io mc_raw2352_io = { raw_read, NULL, NULL };

int mc_is_udif(const mc_io *io, void *h, uint64_t size)
{
    uint8_t t[4];
    if (size < 512 || io->read(h, size - 512, t, 4)) return 0;
    return !memcmp(t, "koly", 4);
}
