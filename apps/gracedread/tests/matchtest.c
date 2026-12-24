/*
 * Grace & Dread: whole matches between gods the computer plays, with nothing
 * drawn. Every deity must be able to do well, no strength of play may
 * stall, two runs (one saved and loaded half way, on another number of
 * threads) must agree, the Long Night must be neither hopeless nor safe,
 * and the trials must start.
 *
 *   gracedread-matchtest [matches [minutes]]
 *
 * SPDX-License-Identifier: MIT
 */
#include "../sim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FwWorld w, c;
static uint8_t buf[64 << 20];

static int faithful(const FwWorld *q)
{
    int n = 0;
    for (int v = 0; v < FW_MAX_VILLAGES; v++) n += q->vil[v].alive && q->vil[v].patron;
    return n;
}

int main(int argc, char **argv)
{
    int matches = argc > 1 ? atoi(argv[1]) : 2, minutes = argc > 2 ? atoi(argv[2]) : 30, gods = argc > 3 ? atoi(argv[3]) : 4, fail = 0;
    int wins[D_COUNT] = { 0 }, played[D_COUNT] = { 0 }, place[D_COUNT] = { 0 };
    long glory[D_COUNT] = { 0 }, total[CN_COUNT] = { 0 }, by[D_COUNT][CN_COUNT + 3] = { { 0 } };
    uint32_t sealed = 0, shut = 0;
    int works[4] = { 0 };
    for (int m = 0; m < matches; m++) {
        uint8_t deity[8] = { 0 }, ai[8] = { 0 };
        uint32_t length = (uint32_t)minutes * 600;
        int order[8], n, line = 0;
        uint32_t seen = 0;
        for (int g = 0; g < gods && g < 8; g++) {
            deity[g] = (uint8_t)(1 + (m * 4 + g * (1 + m / 2 % 3 * 2) + m / 2) % 8);
            for (int k = 0; k < g; k++)
                if (deity[k] == deity[g]) deity[g] = (uint8_t)(deity[g] % 8 + 1), k = -1;
            ai[g] = 2;
        }
        fw_generate(&w, 4000 + (uint64_t)m, gods > 4 ? SZ_MEDIUM : SZ_SMALL);
        fw_match_begin(&w, FW_ASCENSION, m % 4, length, deity, ai);
        for (int g = 0; g < gods && g < 8; g++) {
            int has = 0;
            for (int k = 0; k < w.ncr; k++) has |= w.cr[k].carry_kind == g + 1 && FW_IS_PERSON(w.cr[k].kind);
            if (!has) printf("FAIL: %s begins with nobody\n", fw_deities[deity[g]].name), fail = 1;
        }
        for (uint32_t t = 0; t < length + 10 && !w.pan.over; t++) {
            fw_tick(&w, 2);
            w.nfx = 0;
            for (; seen < w.nchron; seen++)
                if (w.chron[seen % FW_CHRONICLE].type == EV_WONDER) works[w.chron[seen % FW_CHRONICLE].b & 3]++;
            if (m == 0 && t == length / 2) {
                size_t z = fw_save(&w, buf, sizeof buf);
                if (!z || !fw_load(&c, buf, z)) printf("FAIL: save or load\n"), fail = 1;
                line = 1;
            } else if (line && t < length / 2 + 1500) {
                fw_tick(&c, 5);
                c.nfx = 0;
                if (fw_hash(&c) != fw_hash(&w)) {
                    printf("FAIL: the loaded match differs at tick %u\n", w.tick);
                    return 1;
                }
            }
        }
        n = fw_standings(&w, order);
        printf("match %d (rifts %s): %s after %u min, %d towns;", m + 1, fw_rift_settings[w.pan.rifts],
               w.pan.over ? "decided" : "NOT DECIDED", (w.tick - w.pan.start) / 600, faithful(&w));
        for (int k = 0; k < n; k++) {
            const FwPanGod *P = &w.pan.god[order[k]];
            printf(" %s %d (%u towns, %d grace, %u works)", fw_deities[P->deity].name, P->glory, w.god[order[k]].followers, w.god[order[k]].grace, P->wonders);
            fflush(stdout);
            wins[P->deity] += k == 0;
            played[P->deity]++;
            place[P->deity] += k + 1;
            glory[P->deity] += P->glory;
            for (int j = 0; j < CN_COUNT; j++) total[j] += P->count[j], by[P->deity][j] += P->count[j];
            by[P->deity][CN_COUNT] += (long)w.god[order[k]].followers, by[P->deity][CN_COUNT + 1] += P->wonders;
            for (int v = 0; v < FW_MAX_VILLAGES; v++) by[P->deity][CN_COUNT + 2] += w.vil[v].alive && w.vil[v].patron == order[k] + 1 ? w.vil[v].pop : 0;
        }
        printf("\n");
        sealed += w.pan.sealed;
        shut += w.pan.let_through;
        if (!w.pan.over || n != gods || !w.winner) fail = 1, printf("FAIL: the match did not end\n");
    }
    printf("counts:");
    {
        static const char *const cn[CN_COUNT] = { "answers", "kind", "wrath", "seals", "slain", "converts", "wards", "events",
                                                  "tasks", "lies", "gifts", "healed", "combos" };
        for (int j = 0; j < CN_COUNT; j++) printf(" %s %ld", cn[j], total[j]);
    }
    printf("; rifts sealed %u, closed by themselves %u; great works begun %d, finished %d, lost %d\n", sealed, shut, works[0], works[1], works[2]);
    for (int d = 1; d < D_ALL; d++)
        if (played[d])
            printf("%-8s played %2d won %2d average place %.1f glory %.0f\n", fw_deities[d].name, played[d], wins[d],
                   (double)place[d] / played[d], (double)glory[d] / played[d]);
    printf("a match, on average:  answers  kind wrath seals slain convert wards event tasks  lies gifts healed combo | towns works people\n");
    for (int d = 1; d < D_ALL; d++)
        if (played[d]) {
            printf("%-20s", fw_deities[d].name);
            for (int j = 0; j < CN_COUNT + 3; j++) printf("%s%6.1f", j == CN_COUNT ? " |" : "", (double)by[d][j] / played[d]);
            printf("\n");
        }
    if (!total[CN_TASKS] || !total[CN_WARDS] || !total[CN_ANSWERS] || !total[CN_CONVERTS] || !total[CN_EVENTS]) {
        printf("FAIL: something never happened\n");
        fail = 1;
    }
    for (int lvl = 0; lvl <= 3; lvl += 3) {
        int held = 0;
        for (int k = 0; k < 3; k++) {
            uint8_t deity[8] = { D_VORR, D_SOLENNE }, ai[8] = { (uint8_t)lvl, (uint8_t)lvl };
            fw_generate(&w, 77 + (uint64_t)k * 5, SZ_SMALL);
            fw_match_begin(&w, FW_NIGHT, 0, 0, deity, ai);
            while (!w.pan.over && w.tick < 13000) fw_tick(&w, 2), w.nfx = 0;
            printf("the Long Night, %s: %s on night %u with %d towns; rifts sealed %u, closed %u\n", lvl ? "two able gods" : "nobody at home",
                   w.pan.over == 1 ? "held" : w.pan.over == 2 ? "lost" : "still going", w.pan.night, faithful(&w), w.pan.sealed, w.pan.let_through);
            if (!w.pan.over) fail = 1;
            held += w.pan.over == 1;
        }
        if (!lvl && held > 1) printf("FAIL: the Long Night holds itself\n"), fail = 1;
        if (lvl && held < 2) printf("FAIL: able gods cannot hold the Long Night\n"), fail = 1;
    }
    for (int t = 0; t < FW_TRIALS; t++) {
        int need = 0;
        fw_trial_begin(&w, t, 2);
        for (int k = 0; k < 700; k++) fw_tick(&w, 2), w.nfx = 0;
        printf("trial %2d %-22s %d of ", t + 1, fw_trials[t].name, fw_trial_have(&w, &need));
        printf("%d%s\n", need, w.pan.over ? w.pan.over == 1 ? " passed by itself" : " lost at once" : "");
        if (w.pan.over || !w.god[0].followers) fail = 1, printf("FAIL: this trial cannot be played\n");
    }
    return fail;
}
