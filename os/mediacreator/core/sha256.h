/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MC_SHA256_H
#define MC_SHA256_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t h[8];
    uint64_t len;
    uint8_t buf[64];
    size_t fill;
} mc_sha256;

void mc_sha256_init(mc_sha256 *s);
void mc_sha256_update(mc_sha256 *s, const void *data, size_t n);
void mc_sha256_final(mc_sha256 *s, uint8_t out[32]);

#endif
