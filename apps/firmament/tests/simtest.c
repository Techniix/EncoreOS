/*
 * Firmament: the rules are deterministic. The same world and commands give
 * the same world after every tick, whatever the number of threads
 * (docs/design/firmament.md, "Built for multiplayer").
 *
 * SPDX-License-Identifier: MIT
 */
#include "../sim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static FwWorld a, b;

static void script(FwWorld *w)
{
    static const struct { uint32_t t; int p, x, y, br; } cmds[] = {
        { 1, P_FOLK, 140, 90, 2 }, { 1, P_GRIM, 190, 110, 2 }, { 2, P_SYLVAN, 120, 120, 2 },
        { 3, P_STOUT, 200, 80, 2 }, { 5, P_WOLF, 160, 100, 1 }, { 300, P_FIRE, 150, 95, 2 },
        { 600, P_METEOR, 180, 100, 1 }, { 650, P_RAIN, 150, 95, 3 }, { 900, P_LAVA, 130, 100, 1 },
        { 1200, P_RAISE, 100, 60, 3 }, { 1300, P_LOWER, 220, 140, 3 }, { 1500, P_LIGHTNING, 160, 90, 0 },
    };
    for (size_t i = 0; i < sizeof cmds / sizeof cmds[0]; i++) {
        FwCommand c = { cmds[i].t, 0, (uint8_t)cmds[i].p, (uint8_t)cmds[i].br, 0,
                        (int16_t)cmds[i].x, (int16_t)cmds[i].y };
        fw_command(w, &c);
    }
}

int main(int argc, char **argv)
{
    int ticks = argc > 1 ? atoi(argv[1]) : 3000;
    struct timespec t0, t1;
    FwStats s;
    fw_generate(&a, 12345);
    fw_generate(&b, 12345);
    script(&a);
    script(&b);
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int i = 0; i < ticks; i++) {
        fw_tick(&a, 1);
        fw_tick(&b, 7);
        if (fw_hash(&a) != fw_hash(&b)) {
            printf("desync at tick %u\n", a.tick);
            return 1;
        }
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    fw_stats(&a, &s);
    printf("%d ticks in step: %d creatures (%d people), %d villages, %d kingdoms, %d burning; "
           "%.2f ms a tick (both worlds)\n", ticks, s.creatures, s.people, s.villages, s.kingdoms,
           s.burning, ((t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6) / ticks);
    return 0;
}
