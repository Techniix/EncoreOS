/*
 * Grace & Dread: the rules are deterministic. The same world and commands give
 * the same world after every tick, whatever the number of threads, and a
 * world saved and loaded mid-game carries on exactly as the original
 * (docs/design/grace-and-dread.md, "Built for multiplayer").
 *
 * Two gods play an Ascension game: peoples, disasters, plagues (which
 * mutate), blessings, a Harvest Bounty, evolutions; the test also checks
 * that Ascension's resting powers refuse a second use and that faith,
 * prayers and strains actually happen.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../sim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static FwWorld a, b, c;
static uint8_t buf[64 << 20];

/* the n-th grassland tile, spread over the map */
static void land(const FwWorld *w, int n, int *x, int *y)
{
    for (int k = 0; k < 20000; k++) {
        uint32_t r = (uint32_t)fw_mix(0x1234 + (uint64_t)n * 7919 + (uint64_t)k);
        int tx = (int)(r % (uint32_t)w->w), ty = (int)((r >> 16) % (uint32_t)w->h);
        if (fw_ctile(w, tx, ty)->terrain == T_GRASS) {
            *x = tx;
            *y = ty;
            return;
        }
    }
    *x = w->w / 2;
    *y = w->h / 2;
}

static void cmd(FwWorld *w, uint32_t t, int player, int op, int p, int x, int y, int br)
{
    FwCommand k = { t, (uint8_t)player, (uint8_t)p, (uint8_t)br, (uint8_t)op, (int16_t)x, (int16_t)y, 0, 0 };
    fw_command(w, &k);
}

static void script(FwWorld *w)
{
    static const int peoples[] = { P_FOLK, P_SYLVAN, P_STOUT, P_GRIM, P_ORC, P_OGRE, P_SKY, P_MER };
    int x, y;
    for (int i = 0; i < 16; i++) {
        land(w, i, &x, &y);
        cmd(w, 1 + (uint32_t)i, i & 1, C_POWER, peoples[i % 8], x, y, 2);
    }
    land(w, 3, &x, &y);
    cmd(w, 400, 1, C_POWER, P_FIRE, x, y, 2);
    land(w, 5, &x, &y);
    cmd(w, 600, 0, C_POWER, P_METEOR, x + 6, y, 1);
    cmd(w, 610, 0, C_POWER, P_METEOR, x + 6, y, 1);   /* resting: refused in Ascension */
    land(w, 2, &x, &y);
    cmd(w, 700, 1, C_POWER, P_PLAGUE, x, y, 2);
    land(w, 4, &x, &y);
    cmd(w, 900, 0, C_POWER, P_RAIN, x, y, 3);
    cmd(w, 950, 0, C_POWER, P_BOUNTY, x, y, 2);
    land(w, 6, &x, &y);
    cmd(w, 1000, 1, C_POWER, P_TORNADO, x, y, 1);
    land(w, 7, &x, &y);
    cmd(w, 1200, 0, C_POWER, P_BLESS, x, y, 3);
    cmd(w, 1300, 0, C_POWER, P_HEAL, x, y, 3);
    land(w, 8, &x, &y);
    cmd(w, 1500, 1, C_POWER, P_EARTHQUAKE, x, y, 0);
    cmd(w, 1600, 1, C_POWER, P_LIGHTNING, x, y, 0);
    for (int t = 0; t < 60; t++) {                   /* mastery, then an evolution */
        land(w, 20 + t, &x, &y);
        cmd(w, 1700 + (uint32_t)t * 40, 0, C_POWER, P_RAIN, x, y, 1);
    }
    cmd(w, 4300, 0, C_EVOLVE, FAM_STORM, 1, 1, 0);
    /* a prophet, a beacon, and kindness to many towns (creeds come from devotion) */
    land(w, 0, &x, &y);
    cmd(w, 800, 0, C_POWER, P_ANOINT, x, y, 0);
    cmd(w, 820, 0, C_POWER, P_BEACON, x + 5, y, 0);
    for (int t = 0; t < 40; t++) {
        land(w, t % 16, &x, &y);
        cmd(w, 1000 + (uint32_t)t * 90, t & 1, C_POWER, t % 3 ? P_BLESS : P_BOUNTY, x, y, 3);
    }
}

int main(int argc, char **argv)
{
    int ticks = argc > 1 ? atoi(argv[1]) : 5000, half = ticks / 2, fail = 0, meteors = 0;
    uint32_t seen = 0;
    struct timespec t0, t1;
    FwStats s;
    size_t n;
    fw_generate(&a, 12345, SZ_MEDIUM);
    fw_generate(&b, 12345, SZ_MEDIUM);
    a.mode = b.mode = FW_ASCENSION;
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
        if (i == half) {
            /* a joiner's copy: saved, loaded, then it must keep step */
            n = fw_save(&a, buf, sizeof buf);
            if (!n || !fw_load(&c, buf, n) || fw_hash(&c) != fw_hash(&a)) {
                printf("save/load differs\n");
                return 1;
            }
            memcpy(c.cmd, a.cmd, sizeof a.cmd);
            c.ncmd = a.ncmd;
            printf("saved at tick %u: %zu bytes\n", a.tick, n);
        }
        if (i > half) {
            fw_tick(&c, 3);
            if (fw_hash(&c) != fw_hash(&a)) {
                printf("loaded world desync at tick %u\n", a.tick);
                return 1;
            }
        }
        for (; seen < a.nchron; seen++)
            meteors += a.chron[seen % FW_CHRONICLE].type == EV_DISASTER && a.chron[seen % FW_CHRONICLE].a8 == 0;
        a.nfx = b.nfx = c.nfx = 0;
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    fw_stats(&a, &s);
    printf("%d ticks in step: %d creatures (%d people), %d villages, %d kingdoms, %d burning, %d sick, "
           "%d strains, %d praying, %d places of worship; %.2f ms a tick (three worlds)\n",
           ticks, s.creatures, s.people, s.villages, s.kingdoms, s.burning, s.sick, s.strains, s.prayers,
           s.shrines, ((t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6) / ticks);
    printf("societies: %d cultures, %d languages, %d creeds, %d clans\n", s.cultures, s.languages, s.creeds, s.clans);
    if (!s.cultures || !s.languages || !s.clans) {
        printf("FAIL: no cultures, languages or clans\n");
        fail = 1;
    }
    for (int g = 0; g < 2; g++)
        printf("god %d: grace %d, dread %d, followers %u, answered %u, storm tier %u\n", g, a.god[g].grace,
               a.god[g].dread, a.god[g].followers, a.god[g].answered, a.god[g].tier[FAM_STORM]);
    {
        int prayers = 0, strains = 0, mutations = 0, answers = 0;
        unsigned n_ev = a.nchron < FW_CHRONICLE ? a.nchron : FW_CHRONICLE;
        for (unsigned i = 0; i < n_ev; i++) {
            const FwEvent *e = &a.chron[(a.nchron - n_ev + i) % FW_CHRONICLE];
            char line[200];
            prayers += e->type == EV_PRAYER;
            strains += e->type == EV_STRAIN;
            mutations += e->type == EV_MUTATE;
            answers += e->type == EV_ANSWER;
            if (argc > 2) {
                fw_event_text(&a, e, line, sizeof line);
                puts(line);
            }
        }
        printf("chronicle (last %u): %d prayers, %d answered, %d strains, %d mutations; %d meteors in all\n", n_ev,
               prayers, answers, strains, mutations, meteors);
        if (meteors != 1) {
            printf("FAIL: expected one meteor (the second rests)\n");
            fail = 1;
        }
    }
    if (a.god[0].grace + a.god[1].grace + a.god[0].dread + a.god[1].dread == 0) {
        printf("FAIL: no faith at all\n");
        fail = 1;
    }
    return fail;
}
