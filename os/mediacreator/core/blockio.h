/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Media Creator: reading discs that come in other shapes, as an
 * mc_io the disc check and the media job read like any file.
 *
 *  - A raw device (a CD drive on Windows or Mac OS X) can only be read in
 *    whole sectors at sector offsets; mc_block gives byte-exact reads on
 *    top of it, through a small cache.
 *  - A BIN image ("BIN/CUE", raw 2352-byte CD sectors: 12 sync bytes, a
 *    4-byte header, 2048 data bytes, error correction) is read as the
 *    2048-byte sectors the Mac sees; Mode 1 and Mode 2 Form 1 tracks
 *    (ECMA-130).
 *  - A compressed Mac disk image (.dmg, UDIF, with its "koly" trailer) is
 *    recognised so the user can be told to convert it; it is not read.
 */
#ifndef MC_BLOCKIO_H
#define MC_BLOCKIO_H

#include <stdint.h>

#include "media.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const mc_io *io;        /* the device: reads in whole sectors only */
    void *h;
    uint32_t sector;        /* 512 or 2048 */
    uint64_t size;          /* device size in bytes */
    uint8_t *cache;         /* cap bytes, sector-aligned window at `at` */
    uint32_t cap, have;
    uint64_t at;
} mc_block;

/* cache_bytes: a multiple of sector; returns 0, or -1 without memory */
int mc_block_init(mc_block *b, const mc_io *io, void *h, uint32_t sector, uint64_t size,
                  uint32_t cache_bytes);
void mc_block_free(mc_block *b);
extern const mc_io mc_block_io;     /* read only; the handle is the mc_block */

typedef struct {
    const mc_io *io;
    void *h;
    uint32_t data_at;       /* 16 (Mode 1) or 24 (Mode 2 Form 1) */
    uint64_t sectors;
} mc_raw2352;

/* is this a raw 2352-byte-sector image? 0 = yes, r is set up */
int mc_raw2352_detect(const mc_io *io, void *h, uint64_t size, mc_raw2352 *r);
extern const mc_io mc_raw2352_io;   /* read only; the handle is the mc_raw2352 */
uint64_t mc_raw2352_size(const mc_raw2352 *r);

/* a compressed UDIF .dmg (trailer "koly" in the last 512 bytes)? */
int mc_is_udif(const mc_io *io, void *h, uint64_t size);

#ifdef __cplusplus
}
#endif

#endif
