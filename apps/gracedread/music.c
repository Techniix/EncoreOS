/*
 * Grace & Dread's music: sixteen recordings (music/, Ogg Vorbis), fetched
 * from the pack and unpacked while they play, a couple of seconds at a time.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT (this file; for the recordings see music/README.md)
 */
#include "music.h"
#include "pack.h"

#include <stdio.h>
#include <stdlib.h>

#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#include "third_party/stb_vorbis.c"
#pragma GCC diagnostic pop

const char *const music_names[MU_COUNT] = {
    "Grace & Dread", "Before the Shores", "The Sky Is Not Big Enough", "The Same Mountain", "Eaten from Her Hand", "What They Would Do", "Nobody Prays Out Loud",
    "Never Once Late", "Before the Others Arrived", "Barley Bridge", "The Road Out of the Sea", "What They Left Running", "Lanterns",
    "Something Beats, a Long Way Down", "Ice from the Poles", "Quick to War",
};

struct MuPiece {
    PackFile f;
    stb_vorbis *v;
};

MuPiece *music_open(int which)
{
    char name[24];
    MuPiece *p = calloc(1, sizeof *p);
    snprintf(name, sizeof name, "%02d.ogg", which + 1);
    if (p && !pack_begin(&p->f, name)) free(p), p = NULL;
    return p;
}

int music_ready(MuPiece *p, int most)
{
    int r = p->v ? 1 : pack_more(&p->f, most);
    if (r != 1 || p->v) return r;
    p->v = stb_vorbis_open_memory(p->f.data, p->f.size, NULL, NULL);
    return p->v && stb_vorbis_get_info(p->v).sample_rate == MU_RATE && stb_vorbis_get_info(p->v).channels == 2 ? 1 : -1;
}

int music_read(MuPiece *p, int16_t *out, int frames)
{
    int n = 0;
    while (n < frames) {
        int k = stb_vorbis_get_samples_short_interleaved(p->v, 2, out + n * 2, (frames - n) * 2);
        if (k <= 0) break;
        n += k;
    }
    return n;
}

void music_shut(MuPiece *p)
{
    if (!p) return;
    if (p->v) stb_vorbis_close(p->v);
    pack_end(&p->f);
    free(p);
}
