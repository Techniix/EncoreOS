/*
 * Grace & Dread: the state of a match after every hundred ticks, as a number.
 * Two builds (another compiler, another number of threads) must print the
 * same: network games depend on it. It once found random numbers drawn
 * inside one call's arguments, whose order C leaves open.
 *
 *   gracedread-steptest [threads [ticks]]
 *
 * SPDX-License-Identifier: MIT
 */
#include "../sim.h"

#include <stdio.h>
#include <stdlib.h>

static FwWorld w;

int main(int argc, char **argv)
{
    int threads = argc > 1 ? atoi(argv[1]) : 1, ticks = argc > 2 ? atoi(argv[2]) : 3000;
    const uint8_t deity[8] = { D_MAREN, D_PIM, D_BRANNOC, D_OMBRINE, D_YSOLDE, D_KAZMAR, D_SOLENNE, D_VORR }, ai[8] = { 1, 2, 3, 1, 2, 3, 1, 2 };
    fw_generate(&w, 7727524, SZ_SMALL);
    fw_match_begin(&w, FW_ASCENSION, RS_NIGHTLY, 30 * 600, deity, ai);
    for (int t = 0; t < ticks; t++) {
        fw_tick(&w, threads);
        w.nfx = 0;
        if (w.tick % 100 == 0) printf("%u %016llx\n", w.tick, (unsigned long long)fw_hash(&w));
    }
    return 0;
}
