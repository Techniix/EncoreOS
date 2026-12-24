/*
 * Grace & Dread: what makes a shared game possible (net.h). The state of a world
 * is laid out the same whatever compiles it (sizes and places are written
 * down here), and the same world with the same commands comes out the same:
 * a match and a Long Night of the computer's gods, worked out to numbers
 * that are written down with the version of the rules.
 *
 * When the rules change on purpose this test fails: raise FW_RULES (sim.h)
 * if a build with the old number has ever been given to anyone, and put the
 * numbers it prints below.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "../sim.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define EXPECT_RULES 6
#define EXPECT_MATCH 0x3387af2cbf0a14d6ull
#define EXPECT_NIGHT 0x9603a5fbfd6c08cull

/* a build whose worlds others could not read does not compile */
#define SAME(what, n) _Static_assert((what) == (n), #what)
SAME(sizeof(FwTile), 12);
SAME(sizeof(FwCreature), 52);
SAME(sizeof(FwVillage), 92);
SAME(sizeof(FwKingdom), 52);
SAME(sizeof(FwGod), 808);
SAME(sizeof(FwPantheon), 20372);
SAME(sizeof(FwCommand), 16);
SAME(offsetof(FwWorld, vil), 9568296);
SAME(offsetof(FwWorld, pan), 9723232);
SAME(FW_STATE_END, 9743604);
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "worlds and messages are little-endian"
#endif

static FwWorld w;

static uint64_t play(int mode, uint64_t seed, int ticks)
{
    uint8_t deity[8] = { D_MAREN, D_VORR, D_BRANNOC, D_OMBRINE }, ai[8] = { 3, 2, 3, 1 };
    fw_generate(&w, seed, SZ_SMALL);
    fw_match_begin(&w, mode, RS_NIGHTLY, 18000, deity, ai);
    for (int t = 0; t < ticks; t++) {
        fw_tick(&w, 2);
        w.nfx = 0;
    }
    return fw_hash(&w);
}

int main(void)
{
    uint64_t a = play(FW_ASCENSION, 7001, 3000), b = play(FW_NIGHT, 7002, 2400);
    if (FW_RULES == EXPECT_RULES && a == EXPECT_MATCH && b == EXPECT_NIGHT) {
        printf("the rules are those of version %d\n", FW_RULES);
        return 0;
    }
    printf("the rules have changed: FW_RULES is %d, the numbers are\n#define EXPECT_MATCH 0x%llxull\n#define EXPECT_NIGHT 0x%llxull\n", FW_RULES,
           (unsigned long long)a, (unsigned long long)b);
    return 1;
}
