/*
 * Grace & Dread's effects and background sounds: the files of sounds/ (made by
 * sounds/tools/bake.py), fetched from the pack and unpacked when wanted.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT (this file; for the sounds see sounds/README.md)
 */
#include "bank.h"
#include "pack.h"

#include <stdlib.h>
#include <string.h>

#define STB_VORBIS_HEADER_ONLY
#include "third_party/stb_vorbis.c"

#define NAME(n, k) k,
#define SOUND(n, k, file)
#define BED(n, file)
static const uint8_t kTakes[SN_COUNT] = {
#include "sounds/bank.h"
};
#undef NAME
#undef SOUND
#undef BED

int bank_takes(int which) { return which >= 0 && which < SN_COUNT ? kTakes[which] : 0; }

static const char *file_of(int which, int take, int bed)
{
#define NAME(n, k)
#define SOUND(n, k, file) if (!bed && which == SN_##n && take == k - 1) return file;
#define BED(n, file) if (bed && which == BED_##n) return file;
#include "sounds/bank.h"
    return "";
}

int16_t *bank_sound(int which, int take, int *n)
{
    int channels = 0, rate = 0;
    PackFile f;
    short *s = NULL;
    *n = pack_begin(&f, file_of(which, take, 0)) && pack_more(&f, f.size) == 1 ? stb_vorbis_decode_memory(f.data, f.size, &channels, &rate, &s) : 0;
    pack_end(&f);
    if (*n <= 0 || channels != 1 || rate != BANK_RATE) {
        free(s);
        return NULL;
    }
    return s;
}

struct Bed {
    PackFile f;
    stb_vorbis *v;
};

Bed *bed_open(int which)
{
    Bed *b = calloc(1, sizeof *b);
    if (b && !pack_begin(&b->f, file_of(which, 0, 1))) free(b), b = NULL;
    return b;
}

int bed_ready(Bed *b, int most)
{
    int r = b->v ? 1 : pack_more(&b->f, most);
    if (r != 1 || b->v) return r;
    if (!(b->v = stb_vorbis_open_memory(b->f.data, b->f.size, NULL, NULL)) || stb_vorbis_get_info(b->v).channels != 2) return -1;
    /* not from its beginning every time */
    stb_vorbis_seek(b->v, stb_vorbis_stream_length_in_samples(b->v) / 97 * (unsigned)(rand() % 97));
    return 1;
}

void bed_read(Bed *b, int16_t *out, int frames)
{
    for (int n = 0, dry = 0; n < frames && dry < 2;) {
        int k = stb_vorbis_get_samples_short_interleaved(b->v, 2, out + n * 2, (frames - n) * 2);
        if (k > 0) n += k, dry = 0;
        else if (++dry < 2) stb_vorbis_seek_start(b->v);
        else memset(out + n * 2, 0, (size_t)(frames - n) * 4);
    }
}

void bed_shut(Bed *b)
{
    if (!b) return;
    if (b->v) stb_vorbis_close(b->v);
    pack_end(&b->f);
    free(b);
}
