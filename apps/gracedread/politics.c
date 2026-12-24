/*
 * Grace & Dread: politics, war and chaos (sim.h).
 *
 * - Alliances: kingdoms that share an enemy, a creed or a root culture
 *   join in pacts; members keep the peace among themselves and follow
 *   each other to war; pacts break when a member betrays them.
 * - Plots: the ambitious scheme. Coups, assassinations, secessions, holy
 *   wars, betrayals and unions ripen with support (unrest, a weak ruler,
 *   the era, a god's Discord) and then succeed or fail.
 * - Armies: a kingdom at war musters its soldiers under a captain, marches
 *   on an enemy town and besieges it until it falls or the war ends.
 * - Chaos: outlaws leave restless towns and barbarians come out of the
 *   wild; their bands raid towns for food and gold.
 * - The Forsaken: a town struck again and again by its own god may raise
 *   a vengeful being that hunts that god's faithful and drains its Grace
 *   until someone brings it down.
 * - Eras: the world's mood for a while, chosen by what is happening in it.
 * - The Reckoning: every people marches to the god's mark and fights.
 *
 * Runs from fw_tick: politics() and eras_step() every 50 ticks,
 * armies_step() every 10. World laws (w->laws) can stop each of these.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "simint.h"

#include <stdio.h>
#include <string.h>

extern uint8_t gContact[FW_MAX_KINGDOMS][FW_MAX_KINGDOMS];

static int dist(int ax, int ay, int bx, int by)
{
    return iabs(ax - bx) + iabs(ay - by);
}

static FwCreature *ruler(FwWorld *w, int k)
{
    return w->kin[k].alive ? live(w, w->kin[k].king) : NULL;
}

static void declare_war(FwWorld *w, int a, int b, int holy)
{
    if (a == b || !w->kin[a].alive || !w->kin[b].alive || w->rel[a][b] == 1 || w->rel[a][b] >= 10 || !fw_law(w, LAW_WAR))
        return;
    w->rel[a][b] = w->rel[b][a] = 1;
    w->stats_wars++;
    if (holy != 2)                       /* who follows an ally is in the Inspector, not in the news */
        chronicle(w, holy ? EV_HOLY_WAR : EV_WAR, 0, a + 1, b + 1, 0, 0, 0);
}

/* ---------------------------------------------------------- alliances */

static int pact_members(const FwWorld *w, int p)
{
    int n = 0;
    for (int k = 0; k < FW_MAX_KINGDOMS; k++)
        n += (int)((w->pact[p].members >> k) & 1) && w->kin[k].alive;
    return n;
}

static void leave_pact(FwWorld *w, int k)
{
    int p = w->kin[k].alliance;
    if (!p)
        return;
    w->pact[p - 1].members &= ~(1ull << k);
    w->kin[k].alliance = 0;
    if (pact_members(w, p - 1) < 2) {
        for (int j = 0; j < FW_MAX_KINGDOMS; j++)
            if (w->kin[j].alliance == p) w->kin[j].alliance = 0;
        w->pact[p - 1].alive = 0;
        chronicle(w, EV_PACT_END, 0, p, k + 1, 0, 0, 0);
    }
}

static void join_pact(FwWorld *w, int p, int k)
{
    if (w->kin[k].alliance)
        leave_pact(w, k);
    w->pact[p].members |= 1ull << k;
    w->kin[k].alliance = (uint8_t)(p + 1);
    /* allies are friends */
    for (int j = 0; j < FW_MAX_KINGDOMS; j++)
        if (j != k && ((w->pact[p].members >> j) & 1)) {
            if (w->rel[k][j] == 1) w->rel[k][j] = w->rel[j][k] = 0;
            w->rel[k][j] = w->rel[j][k] = 2;
        }
    chronicle(w, EV_PACT_JOIN, 0, p + 1, k + 1, 0, 0, 0);
}

static void found_pact(FwWorld *w, int a, int b)
{
    static const char *const kind[4] = { "Pact", "League", "Accord", "Concord" };
    for (int p = 0; p < FW_MAX_ALLIANCES; p++)
        if (!w->pact[p].alive) {
            FwAlliance *P = &w->pact[p];
            uint32_t r = fw_rand(w, (uint32_t)a, (uint32_t)b, 0x40);
            char word[16];
            const FwKingdom *A = &w->kin[a];
            memset(P, 0, sizeof *P);
            P->alive = 1;
            P->leader = (uint8_t)((w->kin[a].pop >= w->kin[b].pop ? a : b) + 1);
            P->founded = w->tick;
            fw_word(w, A->culture ? w->cul[A->culture - 1].language : 0, A->race, r, 2, word, sizeof word);
            snprintf(P->name, sizeof P->name, "The %s %s", word, kind[(r >> 12) % 4]);
            chronicle(w, EV_PACT, 0, p + 1, 0, 0, 0, 0);
            join_pact(w, p, a);
            join_pact(w, p, b);
            return;
        }
}

static int common_enemy(const FwWorld *w, int a, int b)
{
    for (int j = 0; j < FW_MAX_KINGDOMS; j++)
        if (w->kin[j].alive && w->rel[a][j] == 1 && w->rel[b][j] == 1)
            return j + 1;
    return 0;
}

static int root_culture(const FwWorld *w, int c)
{
    for (int n = 0; c && w->cul[c - 1].parent && n < 16; n++)
        c = w->cul[c - 1].parent;
    return c;
}

static void alliances(FwWorld *w)
{
    for (int a = 0; a < FW_MAX_KINGDOMS; a++) {
        FwKingdom *A = &w->kin[a];
        if (!A->alive)
            continue;
        for (int b = a + 1; b < FW_MAX_KINGDOMS; b++) {
            FwKingdom *B = &w->kin[b];
            uint32_t q;
            int want;
            if (!B->alive || w->rel[a][b] == 1 || (A->alliance && A->alliance == B->alliance))
                continue;
            if (!gContact[a][b] && !common_enemy(w, a, b))
                continue;
            q = fw_rand(w, (uint32_t)a, (uint32_t)b, 0x41);
            want = (common_enemy(w, a, b) ? 20 : 0) + (A->creed && A->creed == B->creed ? 12 : 0) +
                   (root_culture(w, A->culture) && root_culture(w, A->culture) == root_culture(w, B->culture) ? 8 : 0) +
                   (A->race == B->race ? 3 : 0) + fw_race_like[A->race][B->race] * 5 - (A->alliance && B->alliance ? 15 : 0);
            if ((int)(q % 600) >= want)
                continue;
            if (A->alliance && !B->alliance && pact_members(w, A->alliance - 1) < 6)
                join_pact(w, A->alliance - 1, b);
            else if (B->alliance && !A->alliance && pact_members(w, B->alliance - 1) < 6)
                join_pact(w, B->alliance - 1, a);
            else if (!A->alliance && !B->alliance)
                found_pact(w, a, b);
        }
    }
    /* allies follow each other to war */
    for (int a = 0; a < FW_MAX_KINGDOMS; a++) {
        FwKingdom *A = &w->kin[a];
        if (!A->alive || !A->alliance)
            continue;
        for (int e = 0; e < FW_MAX_KINGDOMS; e++)
            if (w->rel[a][e] == 1)
                for (int b = 0; b < FW_MAX_KINGDOMS; b++)
                    if (b != a && b != e && w->kin[b].alive && w->kin[b].alliance == A->alliance && w->rel[b][e] == 0 &&
                        fw_rand(w, (uint32_t)b, (uint32_t)e, 0x42) % 18 == 0)
                        declare_war(w, b, e, 2);
    }
    for (int p = 0; p < FW_MAX_ALLIANCES; p++)
        if (w->pact[p].alive && pact_members(w, p) < 2) {
            for (int k = 0; k < FW_MAX_KINGDOMS; k++)
                if (w->kin[k].alliance == p + 1) w->kin[k].alliance = 0;
            w->pact[p].alive = 0;
            chronicle(w, EV_PACT_END, 0, p + 1, 0, 0, 0, 0);
        }
}

/* --------------------------------------------------------------- land */

/* which stretch of land each tile belongs to (walking, without peaks):
   armies only march on towns they can reach */
static uint16_t gRegion[FW_MAX_W * FW_MAX_H];
static uint32_t gRegionTick = 0xffffffffu;
static const FwWorld *gRegionWorld;
static int gStack[FW_MAX_W * FW_MAX_H];

static int region_land(const FwTile *t)
{
    return !is_water(t->terrain) && t->terrain != T_LAVA && t->terrain != T_MOUNTAIN && t->terrain != T_SNOW;
}

static void regions(FwWorld *w)
{
    uint16_t next = 1;
    /* worked out afresh for each world and tick: a cache would differ
       between a machine that has run all along and one that just joined */
    if (gRegionTick == w->tick && gRegionWorld == w)
        return;
    gRegionTick = w->tick;
    gRegionWorld = w;
    memset(gRegion, 0, sizeof(uint16_t) * (size_t)(w->w * w->h));
    for (int i = 0; i < w->w * w->h; i++) {
        int sp = 0;
        if (gRegion[i] || !region_land(&w->tiles[i]))
            continue;
        gRegion[i] = next;
        gStack[sp++] = i;
        while (sp) {
            int j = gStack[--sp], x = j % w->w, y = j / w->w;
            for (int d = 0; d < 4; d++) {
                int nx = x + (d == 0) - (d == 1), ny = y + (d == 2) - (d == 3), n;
                if (!fw_in(w, nx, ny))
                    continue;
                n = ny * w->w + nx;
                if (!gRegion[n] && region_land(&w->tiles[n])) {
                    gRegion[n] = next;
                    gStack[sp++] = n;
                }
            }
        }
        if (next < 65535) next++;
    }
}

static int same_land(const FwWorld *w, int x0, int y0, int x1, int y1)
{
    return gRegion[y0 * w->w + x0] && gRegion[y0 * w->w + x0] == gRegion[y1 * w->w + x1];
}

/* --------------------------------------------------------------- plots */

static int new_plot(FwWorld *w, int type, int kingdom, uint32_t schemer, uint32_t target, int need)
{
    for (int p = 0; p < FW_MAX_PLOTS; p++) {
        FwPlot *P = &w->plot[p];
        if (P->alive && P->type == type && P->kingdom == kingdom && P->target == target)
            return 0;            /* one of a kind at a time */
    }
    for (int p = 0; p < FW_MAX_PLOTS; p++)
        if (!w->plot[p].alive) {
            FwPlot *P = &w->plot[p];
            memset(P, 0, sizeof *P);
            P->alive = 1;
            P->type = (uint8_t)type;
            P->kingdom = (uint16_t)kingdom;
            P->schemer = schemer;
            P->target = target;
            P->need = (uint16_t)need;
            P->started = w->tick;
            return p + 1;
        }
    return 0;
}

/* a kingdom splits: a town becomes a kingdom of its own, at war with the old */
static void secede(FwWorld *w, int v, uint32_t leader)
{
    FwVillage *V = &w->vil[v];
    int old = V->kingdom, nk;
    FwCreature *L = live(w, leader);
    if (!old || V->capital)
        return;
    nk = new_kingdom(w, V->race, leader);
    if (!nk)
        return;
    if (w->kin[old - 1].villages) w->kin[old - 1].villages--;
    V->kingdom = (uint16_t)nk;
    V->capital = 1;
    V->loyalty = 100;
    V->unrest = 10;
    w->kin[nk - 1].villages = 1;
    w->kin[nk - 1].capital = (uint16_t)(v + 1);
    w->kin[nk - 1].culture = V->culture;
    w->kin[nk - 1].creed = V->creed;
    if (L) {
        L->flags |= CF_RULER;
        w->kin[nk - 1].clan = L->clan;
    }
    declare_war(w, old - 1, nk - 1, 0);
    chronicle(w, EV_REBEL, 0, old, nk, V->cx, V->cy, leader);
}

/* the best schemer of a kingdom: ambitious, of a rival clan, able */
static FwCreature *schemer_of(FwWorld *w, int k, uint32_t r)
{
    FwCreature *best = NULL;
    int bs = 0;
    for (int n = 0; n < 64; n++) {
        FwCreature *c = &w->cr[(r + (uint32_t)n * 2654435761u) % (uint32_t)(w->ncr ? w->ncr : 1)];
        int s;
        if (!FW_IS_PERSON(c->kind) || !c->village || w->vil[c->village - 1].kingdom != k + 1 ||
            (c->flags & (CF_RULER | CF_PROPHET)) || c->age < 16)
            continue;
        s = ((c->traits & TR_AMBITIOUS) ? 40 : 0) + ((c->traits & TR_GREEDY) ? 15 : 0) + c->level * 5 +
            (c->clan && c->clan != w->kin[k].clan ? 10 : 0) + (100 - c->mood) / 4;
        if (s > bs) {
            bs = s;
            best = c;
        }
    }
    return bs >= 40 ? best : NULL;
}

static void hatch_plots(FwWorld *w)
{
    for (int k = 0; k < FW_MAX_KINGDOMS; k++) {
        FwKingdom *K = &w->kin[k];
        FwCreature *king, *s;
        uint32_t r;
        int unrest = 0, towns = 0;
        if (!K->alive)
            continue;
        r = fw_rand(w, (uint32_t)k, 0, 0x43);
        for (int v = 0; v < FW_MAX_VILLAGES; v++)
            if (w->vil[v].alive && w->vil[v].kingdom == k + 1) {
                unrest += w->vil[v].unrest;
                towns++;
            }
        unrest = towns ? unrest / towns : 0;
        king = ruler(w, k);
        /* a coup, or a blade in the dark, when the realm is restless */
        if (king && (int)(r % 1000) < unrest + (w->era == ERA_CHAOS ? 25 : 0) && (s = schemer_of(w, k, r >> 4))) {
            int type = (s->traits & TR_GREEDY) || (r >> 10) % 3 == 0 ? PL_ASSASSINATE : PL_COUP;
            new_plot(w, type, k + 1, s->id, king->id, type == PL_COUP ? 220 : 160);
        }
        /* a restless far town schemes to break away */
        for (int v = 0; v < FW_MAX_VILLAGES; v++) {
            FwVillage *V = &w->vil[v];
            if (V->alive && V->kingdom == k + 1 && !V->capital && V->loyalty < 25 && V->unrest > 40 && V->pop >= 8 &&
                fw_rand(w, (uint32_t)v, 0, 0x44) % 30 == 0 && gNSeen[v]) {
                FwCreature *c = &w->cr[gSeen[v][0]];
                new_plot(w, PL_SECEDE, k + 1, c->id, (uint32_t)(v + 1), 150);
            }
        }
        /* zealots of one god eye a neighbour who worships another */
        if (K->creed && (w->creed[K->creed - 1].doctrines & DO_ZEALOUS) && (r >> 12) % 12 == 0)
            for (int j = 0; j < FW_MAX_KINGDOMS; j++) {
                FwKingdom *J = &w->kin[j];
                if (J->alive && j != k && gContact[k][j] && J->creed && w->creed[J->creed - 1].god != w->creed[K->creed - 1].god &&
                    w->rel[k][j] != 1 && king) {
                    new_plot(w, PL_HOLY_WAR, k + 1, king->id, (uint32_t)(j + 1), 120);
                    break;
                }
            }
        /* a greedy ruler turns on an ally */
        if (K->alliance && king && (king->traits & TR_GREEDY) && (r >> 16) % 40 == 0)
            for (int j = 0; j < FW_MAX_KINGDOMS; j++)
                if (j != k && w->kin[j].alive && w->kin[j].alliance == K->alliance && gContact[k][j]) {
                    new_plot(w, PL_BETRAY, k + 1, king->id, (uint32_t)(j + 1), 180);
                    break;
                }
        /* two kingdoms of one people, one culture and one creed may unite */
        if (king && !(king->traits & TR_GREEDY) && (r >> 20) % 50 == 0)
            for (int j = 0; j < FW_MAX_KINGDOMS; j++) {
                FwKingdom *J = &w->kin[j];
                if (J->alive && j != k && gContact[k][j] && J->race == K->race && J->culture == K->culture &&
                    J->creed == K->creed && w->rel[k][j] != 1 && J->pop < K->pop) {
                    new_plot(w, PL_UNITE, k + 1, king->id, (uint32_t)(j + 1), 200);
                    break;
                }
            }
    }
}

static void merge_kingdom(FwWorld *w, int into, int from)
{
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        if (w->vil[v].alive && w->vil[v].kingdom == from + 1) {
            w->vil[v].kingdom = (uint16_t)(into + 1);
            w->vil[v].capital = 0;
            w->kin[into].villages++;
        }
    for (int i = 0; i < w->ncr; i++)
        if (w->cr[i].kingdom == from + 1) w->cr[i].kingdom = (uint16_t)(into + 1);
    leave_pact(w, from);
    w->kin[from].alive = 0;
    w->kin[from].villages = 0;
}

static void ripen_plots(FwWorld *w)
{
    for (int p = 0; p < FW_MAX_PLOTS; p++) {
        FwPlot *P = &w->plot[p];
        FwCreature *s, *t;
        int k, gain;
        uint32_t r;
        if (!P->alive)
            continue;
        k = P->kingdom - 1;
        s = live(w, P->schemer);
        if (!s || !w->kin[k].alive || w->tick - P->started > 6000) {
            P->alive = 0;        /* the schemer is gone, or the moment passed */
            continue;
        }
        r = fw_rand(w, (uint32_t)p, P->schemer, 0x45);
        /* support: the realm's unrest, the schemer's gifts, the age */
        gain = 5 + (int)(r % 10) + (w->era == ERA_CHAOS ? 10 : 0) + ((s->traits & TR_WISE) ? 4 : 0);
        if (s->village) gain += w->vil[s->village - 1].unrest / 8;
        P->backers = (uint16_t)(P->backers + (r >> 8) % 3);
        P->progress = (uint16_t)(P->progress + gain);
        if (P->progress < P->need)
            continue;
        P->alive = 0;
        t = P->type == PL_COUP || P->type == PL_ASSASSINATE ? live(w, P->target) : NULL;
        switch (P->type) {
        case PL_COUP:
        case PL_ASSASSINATE: {
            /* the guards may catch it: a brave or lucky ruler survives */
            int odds = 55 + P->backers * 2 - (t && (t->traits & (TR_BRAVE | TR_LUCKY)) ? 25 : 0) -
                       (w->vil[w->kin[k].capital ? w->kin[k].capital - 1 : 0].unrest < 20 ? 15 : 0);
            if (!t) break;
            if ((int)((r >> 12) % 100) < odds) {
                chronicle(w, EV_PLOT, P->type, k + 1, 0, t->x, t->y, s->id);
                kill(w, t);
                if (P->type == PL_COUP) {
                    /* the schemer takes the throne, and its clan with it */
                    w->kin[k].king = s->id;
                    s->flags |= CF_RULER;
                    if (s->clan && s->clan != w->kin[k].clan) {
                        w->kin[k].clan = s->clan;
                        w->clan[s->clan - 1].kingdom = (uint16_t)(k + 1);
                        chronicle(w, EV_DYNASTY, 0, k + 1, s->clan, 0, 0, s->id);
                    }
                } else {
                    w->kin[k].king = 0;          /* succession follows (society.c) */
                }
                if (s->clan) w->clan[s->clan - 1].prestige += 20;
            } else {
                chronicle(w, EV_PLOT_FAIL, P->type, k + 1, 0, s->x, s->y, s->id);
                kill(w, s);                     /* the plotter pays */
            }
            break;
        }
        case PL_SECEDE:
            if (P->target && P->target <= FW_MAX_VILLAGES && w->vil[P->target - 1].alive &&
                w->vil[P->target - 1].kingdom == k + 1 && w->vil[P->target - 1].loyalty < 40)
                secede(w, (int)P->target - 1, s->id);
            break;
        case PL_HOLY_WAR:
            if (P->target && P->target <= FW_MAX_KINGDOMS)
                declare_war(w, k, (int)P->target - 1, 1);
            break;
        case PL_BETRAY: {
            int j = (int)P->target - 1;
            if (j >= 0 && j < FW_MAX_KINGDOMS && w->kin[j].alive && w->kin[k].alliance && w->kin[k].alliance == w->kin[j].alliance) {
                chronicle(w, EV_PLOT, PL_BETRAY, k + 1, j + 1, 0, 0, s->id);
                leave_pact(w, k);
                w->rel[k][j] = w->rel[j][k] = 0;
                declare_war(w, k, j, 0);
            }
            break;
        }
        case PL_UNITE: {
            int j = (int)P->target - 1;
            if (j >= 0 && j < FW_MAX_KINGDOMS && w->kin[j].alive && w->rel[k][j] != 1) {
                chronicle(w, EV_PLOT, PL_UNITE, k + 1, j + 1, 0, 0, s->id);
                merge_kingdom(w, k, j);
            }
            break;
        }
        }
    }
}

/* -------------------------------------------------------------- armies */

static int new_army(FwWorld *w, int kingdom, FwCreature *captain, int home, int target)
{
    for (int a = 0; a < FW_MAX_ARMIES; a++)
        if (!w->army[a].alive) {
            FwArmy *A = &w->army[a];
            uint32_t r = fw_rand(w, (uint32_t)a, captain->id, 0x46);
            char word[16];
            static const char *const host[4] = { "Host", "Legion", "Guard", "Spears" };
            static const char *const band[4] = { "Reavers", "Raiders", "Wolves", "Band" };
            memset(A, 0, sizeof *A);
            A->alive = 1;
            A->kingdom = (uint16_t)kingdom;
            A->captain = captain->id;
            A->home = (uint16_t)home;
            A->target = (uint16_t)target;
            A->state = AR_GATHER;
            A->x = captain->x;
            A->y = captain->y;
            A->formed = w->tick;
            fw_word(w, captain->culture ? w->cul[captain->culture - 1].language : 0, captain->kind, r, 2, word, sizeof word);
            snprintf(A->name, sizeof A->name, "The %s %s", word, kingdom ? host[(r >> 12) % 4] : band[(r >> 12) % 4]);
            captain->flags |= kingdom ? CF_CAPTAIN : CF_CHIEF;
            captain->army = (uint8_t)(a + 1);
            captain->task = TASK_ARMY;
            return a + 1;
        }
    return 0;
}

static void disband(FwWorld *w, int a);

static void muster(FwWorld *w)
{
    for (int k = 0; k < FW_MAX_KINGDOMS; k++) {
        FwKingdom *K = &w->kin[k];
        int armies = 0, home = -1, target = -1, bd = 1 << 30;
        if (!K->alive || !w->war_ticks[k] || fw_rand(w, (uint32_t)k, 0, 0x52) % 4)
            continue;
        for (int a = 0; a < FW_MAX_ARMIES; a++)
            armies += w->army[a].alive && w->army[a].kingdom == k + 1;
        if (armies >= 1 + K->villages / 12)
            continue;
        /* the town nearest an enemy town musters; that enemy town is the target */
        for (int v = 0; v < FW_MAX_VILLAGES; v++) {
            const FwVillage *V = &w->vil[v];
            if (!V->alive || V->kingdom != k + 1 || gJobs[v][JOB_SOLDIER] < 3)
                continue;
            for (int u = 0; u < FW_MAX_VILLAGES; u++) {
                const FwVillage *U = &w->vil[u];
                int d;
                if (!U->alive || !U->kingdom || w->rel[k][U->kingdom - 1] != 1)
                    continue;
                d = dist(U->cx, U->cy, V->cx, V->cy);
                if (d < bd && d < 120 && same_land(w, V->cx, V->cy, U->cx, U->cy)) {
                    bd = d;
                    home = v;
                    target = u;
                }
            }
        }
        if (home < 0)
            continue;
        {
            FwCreature *cap = NULL;
            int best = -1, a, n = 0;
            for (int i = 0; i < w->ncr; i++) {
                FwCreature *c = &w->cr[i];
                int s;
                if (c->village != home + 1 || c->job != JOB_SOLDIER || c->army || !FW_IS_PERSON(c->kind))
                    continue;
                s = c->level * 10 + c->kills + ((c->traits & TR_BRAVE) ? 20 : 0) + ((c->traits & TR_STRONG) ? 10 : 0);
                if (s > best) {
                    best = s;
                    cap = c;
                }
            }
            if (!cap || !(a = new_army(w, k + 1, cap, home + 1, target + 1)))
                continue;
            equip(w, cap);
            for (int i = 0; i < w->ncr && n < 40; i++) {
                FwCreature *c = &w->cr[i];
                if (c != cap && c->kind && !c->army && c->job == JOB_SOLDIER && c->village &&
                    w->vil[c->village - 1].kingdom == k + 1 &&
                    dist(w->vil[c->village - 1].cx, w->vil[c->village - 1].cy, w->vil[home].cx, w->vil[home].cy) < 40) {
                    c->army = (uint8_t)a;
                    c->task = TASK_ARMY;
                    equip(w, c);
                    n++;
                }
            }
            w->army[a - 1].size = (uint16_t)(n + 1);
            if (n + 1 < 5) {
                disband(w, a - 1);        /* too few to march */
                continue;
            }
            chronicle(w, EV_ARMY, 0, k + 1, target + 1, w->vil[home].cx, w->vil[home].cy, cap->id);
        }
    }
}

static void disband(FwWorld *w, int a)
{
    for (int i = 0; i < w->ncr; i++) {
        FwCreature *c = &w->cr[i];
        if (c->army == a + 1) {
            c->army = 0;
            c->flags &= (uint8_t)~(CF_CAPTAIN | CF_CHIEF);
            if (c->task == TASK_ARMY) c->task = TASK_WANDER;
        }
    }
    w->army[a].alive = 0;
}

/* the end of a kingdom, however it came: its word, its wars and its soldiers go with it */
void kingdom_falls(FwWorld *w, int k, int x, int y)
{
    w->kin[k].alive = 0;
    leave_pact(w, k);
    for (int a = 0; a < FW_MAX_ARMIES; a++)
        if (w->army[a].alive && w->army[a].kingdom == k + 1) disband(w, a);
    for (int j = 0; j < FW_MAX_KINGDOMS; j++) w->rel[k][j] = w->rel[j][k] = 0;
    chronicle(w, EV_FALL, 0, k + 1, 0, x, y, 0);
}

/* Skyborn do not wait for the end of a siege: some of them fly off and begin again
   on other heights, a long way away */
static void take_wing(FwWorld *w, int v)
{
    FwVillage *V = &w->vil[v];
    uint32_t r = fw_rand(w, (uint32_t)v, 0, 0x4b);
    int x = -1, y = 0, n = 0;
    for (int k = 0; k < 300 && x < 0; k++) {
        uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k);
        int tx = (int)(q % (uint32_t)w->w), ty = (int)((q >> 14) % (uint32_t)w->h);
        if (dist(tx, ty, V->cx, V->cy) >= (k < 200 ? 40 : 24) && settle_here(w, tx, ty, K_SKY) && fw_walkable(w, tx, ty, K_SKY)) x = tx, y = ty;
    }
    if (x < 0) return;
    for (int i = 0; i < w->ncr && n < 8 && n < V->pop / 2; i++) {
        FwCreature *c = &w->cr[i];
        if (c->kind != K_SKY || c->village != v + 1 || c->army || c->x < 0 || c->age < 6 || (c->flags & (CF_RULER | CF_PROPHET | CF_DEAD))) continue;
        c->x = (int16_t)x, c->y = (int16_t)y;
        c->tx = c->x, c->ty = c->y;
        c->task = TASK_FOUND;
        c->kingdom = V->kingdom;
        n++;
    }
    if (!n) return;
    fx(w, FX_DUST, V->cx, V->cy, 4, 0, 0);
    fx(w, FX_DUST, x, y, 4, 0, 0);
    chronicle(w, EV_WING, 0, v + 1, 0, x, y, 0);
}

/* every tenth tick: armies and bands move, besiege, raid */
void armies_step(FwWorld *w)
{
    for (int a = 0; a < FW_MAX_ARMIES; a++) {
        FwArmy *A = &w->army[a];
        FwCreature *cap;
        FwVillage *T;
        int size = 0;
        if (!A->alive)
            continue;
        cap = live(w, A->captain);
        for (int i = 0; i < w->ncr; i++)
            size += w->cr[i].kind && w->cr[i].army == a + 1;
        A->size = (uint16_t)size;
        if (!cap || cap->army != a + 1) {
            /* the captain fell: another takes the lead, or the army breaks */
            FwCreature *next = NULL;
            for (int i = 0; i < w->ncr && !next; i++)
                if (w->cr[i].kind && w->cr[i].army == a + 1) next = &w->cr[i];
            if (!next || size < 3) {
                disband(w, a);
                continue;
            }
            A->captain = next->id;
            next->flags |= A->kingdom ? CF_CAPTAIN : CF_CHIEF;
            cap = next;
        }
        A->x = cap->x;
        A->y = cap->y;
        T = A->target ? &w->vil[A->target - 1] : NULL;
        if (A->kingdom) {
            int k = A->kingdom - 1;
            /* the war is over, or the target is no longer an enemy's: home */
            if (!T || !T->alive || !T->kingdom || w->rel[k][T->kingdom - 1] != 1) {
                if (A->state != AR_RETURN) A->state = AR_RETURN;
                if (!A->home || !w->vil[A->home - 1].alive ||
                    dist(cap->x, cap->y, w->vil[A->home - 1].cx, w->vil[A->home - 1].cy) < 5 || w->tick - A->formed > 8000)
                    disband(w, a);
                continue;
            }
            if (A->state == AR_GATHER && w->tick - A->formed >= 100)
                A->state = AR_MARCH;
            if (A->state == AR_MARCH && w->tick - A->formed > 1800) {
                A->state = AR_RETURN;             /* the march failed: no way through */
                continue;
            }
            if (A->state == AR_MARCH && dist(cap->x, cap->y, T->cx, T->cy) <= 5) {
                A->state = AR_SIEGE;
                chronicle(w, EV_SIEGE, 0, A->kingdom, A->target, T->cx, T->cy, cap->id);
            }
            if (A->state == AR_SIEGE) {
                int defenders = gJobs[A->target - 1][JOB_SOLDIER];
                fx(w, FX_CLASH, T->cx, T->cy, 2, 0, 0);
                if (T->race == K_SKY && T->pop >= 8 && fw_rand(w, (uint32_t)a, 1, 0x4a) % 12 == 0) take_wing(w, A->target - 1);
                /* a town that cannot hold out against an army twice its guard opens its gates */
                if (size >= 2 * defenders + 3 && fw_rand(w, (uint32_t)a, 0, 0x48) % 15 == 0) {
                    int old = T->kingdom;
                    if (w->kin[old - 1].villages) w->kin[old - 1].villages--;
                    if (w->kin[old - 1].capital == A->target) w->kin[old - 1].capital = 0;
                    T->kingdom = A->kingdom;
                    T->capital = 0;
                    T->loyalty = 30;
                    T->res[RES_GOLD] /= 2;
                    w->kin[k].villages++;
                    chronicle(w, EV_CONQUER, 0, old, A->kingdom, T->cx, T->cy, A->target);
                    if (!w->kin[old - 1].villages && w->kin[old - 1].alive) {
                        kingdom_falls(w, old - 1, T->cx, T->cy);
                    }
                    if (cap->clan) w->clan[cap->clan - 1].prestige += 15;
                    cap->level = (uint8_t)(cap->level < 10 ? cap->level + 1 : 10);
                    A->state = AR_RETURN;
                }
            }
        } else {
            /* a band of outlaws: it picks a town, raids it, and moves on */
            if (!T || !T->alive || A->state == AR_RETURN) {
                int best = -1, bd = 50;
                for (int v = 0; v < FW_MAX_VILLAGES; v++)
                    if (w->vil[v].alive && dist(w->vil[v].cx, w->vil[v].cy, cap->x, cap->y) < bd &&
                        w->vil[v].raided > 600) {
                        bd = dist(w->vil[v].cx, w->vil[v].cy, cap->x, cap->y);
                        best = v;
                    }
                A->target = (uint16_t)(best + 1);
                A->state = best >= 0 ? AR_MARCH : AR_GATHER;
                if (best < 0) {
                    /* nothing near: the chief wanders */
                    uint32_t r = fw_rand(w, (uint32_t)a, 0, 0x49);
                    cap->tx = (int16_t)clampi(cap->x + (int)(r % 31) - 15, 0, w->w - 1);
                    cap->ty = (int16_t)clampi(cap->y + (int)((r >> 8) % 31) - 15, 0, w->h - 1);
                }
                continue;
            }
            if (dist(cap->x, cap->y, T->cx, T->cy) <= 4) {
                /* the raid: food and gold carried off, a fire set */
                int food = T->res[RES_FOOD] / 3, gold = T->res[RES_GOLD] / 2;
                T->res[RES_FOOD] -= food;
                T->res[RES_GOLD] -= gold;
                T->raided = 0;
                T->unrest = (uint8_t)clampi(T->unrest + 15, 0, 100);
                for (int k = 0; k < 3; k++) {
                    uint32_t q = fw_rand(w, (uint32_t)a, (uint32_t)k, 0x4a);
                    int x = T->cx + (int)(q % 7) - 3, y = T->cy + (int)((q >> 8) % 7) - 3;
                    if (fw_in(w, x, y) && flammable(fw_ctile(w, x, y)))
                        fw_tile(w, x, y)->fire = 20;
                }
                chronicle(w, EV_RAID, 0, A->target, a + 1, T->cx, T->cy, cap->id);
                A->state = AR_RETURN;
                cap->tx = (int16_t)clampi(cap->x + sgn(cap->x - T->cx) * 25, 0, w->w - 1);
                cap->ty = (int16_t)clampi(cap->y + sgn(cap->y - T->cy) * 25, 0, w->h - 1);
            } else {
                cap->tx = T->cx;
                cap->ty = T->cy;
            }
        }
    }
}

/* ---------------------------------------------------- outlaws, barbarians */

static void outlaws(FwWorld *w)
{
    uint32_t r = fw_rand(w, 0, 0, 0x4b);
    int bands = 0, chance;
    if (!fw_law(w, LAW_OUTLAWS))
        return;
    for (int a = 0; a < FW_MAX_ARMIES; a++)
        bands += w->army[a].alive && !w->army[a].kingdom;
    /* restless towns lose people to the roads */
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        FwVillage *V = &w->vil[v];
        if (!V->alive || V->unrest < 70 || !gNSeen[v] || fw_rand(w, (uint32_t)v, 0, 0x4c) % 12)
            continue;
        {
            FwCreature *c = &w->cr[gSeen[v][0]];
            if (c->kind && !(c->flags & (CF_RULER | CF_PROPHET)) && !c->army) {
                if (V->pop) V->pop--;
                c->village = 0;
                c->job = JOB_NONE;
                c->flags |= CF_OUTLAW;
                c->task = TASK_WANDER;
                /* it joins the nearest band, if there is one */
                for (int a = 0; a < FW_MAX_ARMIES; a++)
                    if (w->army[a].alive && !w->army[a].kingdom && dist(w->army[a].x, w->army[a].y, c->x, c->y) < 40) {
                        c->army = (uint8_t)(a + 1);
                        break;
                    }
                if (!c->army && bands < 12) {
                    new_army(w, 0, c, 0, 0);
                    chronicle(w, EV_BAND, c->kind, 0, 0, c->x, c->y, c->id);
                    bands++;
                }
            }
        }
    }
    /* barbarians come out of the wild, more in a chaotic age */
    chance = w->era == ERA_CHAOS ? 45 : w->era == ERA_TWILIGHT ? 25 : 14;
    if (bands < 8 && (int)(r % 1000) < chance) {
        for (int tries = 0; tries < 30; tries++) {
            uint32_t q = (uint32_t)fw_mix(r + (uint32_t)tries);
            int x = (int)(q % (uint32_t)w->w), y = (int)((q >> 16) % (uint32_t)w->h);
            int race = K_FOLK + (int)((q >> 8) % 6), near = 0;
            FwCreature *chief;
            if (!fw_walkable(w, x, y, race) || fw_ctile(w, x, y)->village)
                continue;
            for (int v = 0; v < FW_MAX_VILLAGES && !near; v++)
                near = w->vil[v].alive && dist(w->vil[v].cx, w->vil[v].cy, x, y) < 20;
            if (near)
                continue;
            if (!(chief = spawn(w, race, x, y)))
                break;
            chief->flags |= CF_OUTLAW;
            chief->age = 25;
            chief->level = 3;
            chief->traits |= TR_BRAVE | TR_STRONG;
            chief->weapon = FW_WEAPON(WP_AXE, MAT_IRON);
            chief->clan = (uint16_t)new_clan(w, race, chief->id);
            chief->hp = (uint16_t)max_hp(chief);
            {
                int a = new_army(w, 0, chief, 0, 0);
                for (int m = 0; m < 4 + (int)(q % 6) && a; m++) {
                    FwCreature *c = spawn(w, race, x, y);
                    if (!c) break;
                    c->flags |= CF_OUTLAW;
                    c->age = 20;
                    c->army = (uint8_t)a;
                    c->clan = chief->clan;
                    c->weapon = FW_WEAPON(m % 2 ? WP_CLUB : WP_SPEAR, MAT_WOOD);
                }
            }
            chronicle(w, EV_BAND, race, 1, 0, x, y, chief->id);
            break;
        }
    }
}

/* --------------------------------------------------------- the Forsaken */

/* a town struck once too often by its own god may raise a vengeful being */
void forsaken_check(FwWorld *w, int god, int v)
{
    FwVillage *V = &w->vil[v];
    FwGod *G = &w->god[god];
    FwCreature *f;
    if (!fw_law(w, LAW_FORSAKEN) || V->betrayed < 60 || live(w, G->forsaken) ||
        (V->creed && (w->creed[V->creed - 1].doctrines & DO_APOCALYPTIC)) ||
        fw_rand(w, (uint32_t)v, (uint32_t)god, 0x4d) % 3)
        return;
    if (!(f = spawn(w, K_FORSAKEN, V->cx, V->cy)))
        return;
    f->carry_kind = (uint8_t)(god + 1);
    f->level = (uint8_t)clampi(G->betrayals, 0, 10);
    f->hp = (uint16_t)max_hp(f);
    G->forsaken = f->id;
    G->betrayals = (uint8_t)(G->betrayals < 255 ? G->betrayals + 1 : 255);
    chronicle(w, EV_FORSAKEN, god, v + 1, 0, V->cx, V->cy, f->id);
    fx(w, FX_DREAD, V->cx, V->cy, 10, god, 0);
    fx(w, FX_FLASH, V->cx, V->cy, 2, 0, 0);
    V->faith = 0;
    V->patron = 0;
    V->creed = 0;
    V->betrayed = 0;
}

/* -------------------------------------------------------------- eras */

static void set_era(FwWorld *w, int era)
{
    w->era = (uint8_t)era;
    w->era_since = w->tick;
    chronicle(w, EV_ERA, era, 0, 0, 0, 0, 0);
    fx(w, FX_ERA, w->w / 2, w->h / 2, 0, era, 0);
}

void eras_step(FwWorld *w)
{
    uint32_t r = fw_rand(w, 0, 0, 0x50);
    /* towns forget old betrayals slowly */
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        if (w->vil[v].betrayed) w->vil[v].betrayed--;
    if (fw_law(w, LAW_ERAS) && w->tick - w->era_since > 5000 && r % 24 == 0) {
        FwStats s;
        int weight[ERA_COUNT], total = 0, pick;
        fw_stats(w, &s);
        weight[ERA_DAWN] = 2;
        weight[ERA_EMBERS] = 3 + s.wars * 3;
        weight[ERA_FROST] = 4;
        weight[ERA_PLAGUES] = 2 + s.sick / 20 + s.villages / 20;
        weight[ERA_WONDERS] = 3 + s.villages / 10;
        weight[ERA_TWILIGHT] = 2 + s.monsters / 10;
        weight[ERA_FAITH] = 2 + s.creeds * 2 + s.shrines / 3;
        weight[ERA_CHAOS] = 2 + s.plots * 3 + s.outlaws / 10;
        weight[w->era] = 0;
        for (int e = 0; e < ERA_COUNT; e++)
            total += weight[e];
        pick = (int)((r >> 8) % (uint32_t)total);
        for (int e = 0; e < ERA_COUNT; e++) {
            if (pick < weight[e]) {
                set_era(w, e);
                break;
            }
            pick -= weight[e];
        }
    }
    /* what the age does on its own */
    if (w->era == ERA_FROST) {
        /* ice and snow creep from the poles */
        for (int k = 0; k < 40; k++) {
            uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k * 31);
            int x = (int)(q % (uint32_t)w->w), band = w->h / 6, y = (int)((q >> 16) % (uint32_t)band);
            FwTile *t;
            if ((q >> 12) & 1) y = w->h - 1 - y;
            t = fw_tile(w, x, y);
            if (t->terrain == T_SHALLOW) t->terrain = T_ICE;
            else if (t->terrain == T_GRASS || t->terrain == T_FARM) t->terrain = T_SNOW;
            t->biome = B_TUNDRA;
        }
    } else if (w->era == ERA_TWILIGHT && fw_law(w, LAW_MONSTERS) && r % 4 == 0) {
        /* the dead walk out of ruins and battlefields */
        for (int k = 0; k < 20; k++) {
            uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k * 77);
            int x = (int)(q % (uint32_t)w->w), y = (int)((q >> 16) % (uint32_t)w->h);
            if (fw_ctile(w, x, y)->building == BL_RUIN) {
                spawn(w, (q >> 8) % 3 ? K_SKELETON : K_WRAITH, x, y);
                break;
            }
        }
    }
    /* now and then the world itself strikes */
    if (fw_law(w, LAW_DISASTERS) && (r >> 4) % (w->era == ERA_EMBERS ? 120u : 300u) == 0) {
        uint32_t q = (uint32_t)fw_mix(r + 991);
        int x = (int)(q % (uint32_t)w->w), y = (int)((q >> 16) % (uint32_t)w->h);
        FwCreature *m;
        switch ((q >> 8) % 3) {
        case 0:
            if ((m = spawn(w, K_METEOR, x, y))) {
                m->x = (int16_t)x;
                m->y = (int16_t)y;
                m->carry = 12;
            }
            break;
        case 1:
            if ((m = spawn(w, K_TORNADO, x, y))) m->carry = 100;
            break;
        default:
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                    if (fw_in(w, x + dx, y + dy) && flammable(fw_ctile(w, x + dx, y + dy)))
                        fw_tile(w, x + dx, y + dy)->fire = 20;
            fx(w, FX_BOLT, x, y, 2, 0, 0);
            break;
        }
    }
}

/* ---------------------------------------------------------- the Reckoning */

static void armageddon(FwWorld *w)
{
    if (!w->armageddon || w->tick - w->armageddon > 3000)
        return;
    /* every kingdom against every other; alliances break */
    if (w->tick - w->armageddon < 50)
        for (int a = 0; a < FW_MAX_KINGDOMS; a++) {
            if (!w->kin[a].alive)
                continue;
            leave_pact(w, a);
            for (int b = a + 1; b < FW_MAX_KINGDOMS; b++)
                if (w->kin[b].alive && w->rel[a][b] != 1) {
                    w->rel[a][b] = w->rel[b][a] = 1;
                    w->stats_wars++;
                }
        }
}

/* ------------------------------------------------------------ the turn */

void politics(FwWorld *w)
{
    regions(w);
    alliances(w);
    if (fw_law(w, LAW_PLOTS)) {
        hatch_plots(w);
        ripen_plots(w);
    }
    muster(w);
    outlaws(w);
    armageddon(w);
    /* fallen heroes' weapons are found by whoever passes */
    for (int i = 0; i < FW_MAX_ITEMS; i++) {
        FwItem *I = &w->item[i];
        int g;
        if (!I->alive || I->owner || !fw_in(w, I->x, I->y))
            continue;
        g = (I->y / CELL) * GW + I->x / CELL;
        for (int j = gHead[g]; j >= 0; j = gNextC[j]) {
            FwCreature *c = &w->cr[j];
            if (c->kind && FW_IS_PERSON(c->kind) && !c->item && iabs(c->x - I->x) <= 2 && iabs(c->y - I->y) <= 2) {
                I->owner = c->id;
                c->item = (uint16_t)(i + 1);
                if (I->kills >= 8 || (c->flags & (CF_RULER | CF_PROPHET | CF_HERO))) chronicle(w, EV_ITEM, 1, i + 1, 0, c->x, c->y, c->id);
                break;
            }
        }
    }
}
