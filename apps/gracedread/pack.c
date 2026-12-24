/*
 * The pack (pack.h).
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "pack.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

long (*pack_read)(long offset, void *buf, long len);

static unsigned char *gTable;
static int gCount = -1;

static uint32_t r32(const unsigned char *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

int pack_begin(PackFile *f, const char *name)
{
    memset(f, 0, sizeof *f);
    if (gCount < 0) {
        unsigned char h[8];
        gCount = 0;
        if (pack_read && pack_read(0, h, 8) == 8 && !memcmp(h, "FwPk", 4) && r32(h + 4) < 4096) {
            int n = (int)r32(h + 4);
            gTable = malloc((size_t)n * 32 + 1);
            if (gTable && pack_read(8, gTable, n * 32L) == n * 32L) gCount = n;
        }
    }
    for (int i = 0; i < gCount; i++) {
        const unsigned char *e = gTable + i * 32;
        if (strncmp((const char *)e, name, 24)) continue;
        f->at = (long)r32(e + 24), f->size = (int)r32(e + 28);
        f->data = f->size > 0 && f->size < 1 << 26 ? malloc((size_t)f->size) : NULL;
        return f->data != NULL;
    }
    return 0;
}

int pack_more(PackFile *f, int most)
{
    int want = f->size - f->got < most ? f->size - f->got : most;
    if (!f->data) return -1;
    if (want > 0) {
        long n = pack_read(f->at + f->got, f->data + f->got, want);
        if (n <= 0) return -1;
        f->got += (int)n;
    }
    return f->got >= f->size;
}

void pack_end(PackFile *f)
{
    free(f->data);
    memset(f, 0, sizeof *f);
}
