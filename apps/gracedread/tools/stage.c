/*
 * Grace & Dread: grows the world that lies behind the title (art/stage.world).
 * Needed again only when an older world can no longer be loaded, or for
 * another view (STAGE_X, STAGE_Y in title.c).
 *
 *   cc -O2 -I.. -o stage stage.c ../sim.c ../society.c ../politics.c ../pantheon.c \
 *      ../life.c ../plan.c ../names.c ../world.c -lpthread && ./stage ../art/stage.world
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "simint.h"

#include <stdio.h>
#include <stdlib.h>

#define SEED 31
#define DAYS 24

static FwWorld w;

int main(int argc, char **argv)
{
    /* where the three first towns are looked for */
    const int bx = 148, by = 152, tw = 66, th = 45;
    uint8_t *out = malloc(fw_save_bound());
    size_t len;
    FILE *f;
    if (argc != 2 || !out) return 1;
    fw_generate(&w, SEED, SZ_MEDIUM);
    for (int n = 0, k = 0; k < 60000 && n < 3; k++) {
        uint32_t q = (uint32_t)fw_mix((uint64_t)k * 7919u + SEED);
        int x = bx + (int)(q % (unsigned)tw), y = by + (int)((q >> 12) % (unsigned)th), clear = home_land(&w, x, y, K_FOLK);
        for (int i = 0; i < w.ncr && clear; i++)
            if (FW_IS_PERSON(w.cr[i].kind) && abs(w.cr[i].x - x) + abs(w.cr[i].y - y) < 34) clear = 0;
        if (!clear) continue;
        for (int i = 0; i < 10; i++) {
            FwCreature *p = spawn(&w, K_FOLK, x, y);
            if (p) p->age = 20;
        }
        n++;
    }
    w.laws &= ~(1u << LAW_WAR | 1u << LAW_DISASTERS | 1u << LAW_OUTLAWS | 1u << LAW_MONSTERS);
    /* until just before a dawn */
    while (w.tick < DAYS * 1200 + 1070) fw_tick(&w, 2), w.nfx = 0;
    len = fw_save(&w, out, fw_save_bound());
    if (!len || !(f = fopen(argv[1], "wb"))) return 1;
    fwrite(out, 1, len, f);
    return fclose(f) != 0;
}
