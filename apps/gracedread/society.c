/*
 * Grace & Dread: societies (sim.h). Towns and their work, stores and
 * buildings; cultures and the languages they speak; creeds and the gods
 * they worship; clans and dynasties; kingdoms and their faith. Runs from
 * fw_tick (sim.c): villages() every 10 ticks, kingdoms() every 50.
 *
 * A town's people take up work as the town needs it (farmers, woodcutters,
 * miners, builders, smiths, priests, soldiers, traders, fishers, hunters,
 * scholars) and walk to it; their work fills the stores, and the stores
 * raise buildings: homes, then a granary, a mine, a lumber camp, a smithy,
 * barracks, a market, a dock, a library, and places of worship from a
 * shrine to a temple to a cathedral.
 *
 * Every town has a culture (two of eight ways), which speaks a language;
 * names come from the language's syllables, so a culture that grows apart
 * from its kin begins to name things differently. A town whose god it
 * loves founds or joins a creed; priests carry the creed to other towns;
 * big creeds split. People belong to clans, and kingdoms pass along a
 * ruling clan: a dynasty.
 *
 * A god's prophet preaches its creed and makes its powers
 * stronger nearby; its beacon gathers its followers; its followers' number
 * is its strength (Grace from worshippers).
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "simint.h"

#include <stdio.h>
#include <string.h>

int gSeen[FW_MAX_VILLAGES][SEEN];
uint8_t gNSeen[FW_MAX_VILLAGES];
uint16_t gSick[FW_MAX_VILLAGES], gBlessed[FW_MAX_VILLAGES], gThreat[FW_MAX_VILLAGES];
uint16_t gOccupier[FW_MAX_VILLAGES], gSoldiers[FW_MAX_VILLAGES];
uint8_t gWell[FW_MAX_VILLAGES];
uint16_t gJobs[FW_MAX_VILLAGES][JOB_COUNT];
static uint8_t gSkiffs[FW_MAX_VILLAGES];
uint8_t gContact[FW_MAX_KINGDOMS][FW_MAX_KINGDOMS];

enum { TE_HOUSES, TE_FARMS, TE_FERTILE, TE_FOREST, TE_STONE, TE_ORE, TE_GOLD, TE_BURNING, TE_SHORE, TE_TILES,
       TE_STAR, TE_MOUNTAIN, TE_WET, TE_COUNT };
static uint16_t gTerr[FW_MAX_VILLAGES][TE_COUNT];
static uint8_t gHas[FW_MAX_VILLAGES][BL_COUNT];

void society_reset_seen(void)
{
    memset(gNSeen, 0, sizeof gNSeen);
    memset(gSick, 0, sizeof gSick);
    memset(gBlessed, 0, sizeof gBlessed);
    memset(gThreat, 0, sizeof gThreat);
    memset(gOccupier, 0, sizeof gOccupier);
    memset(gSoldiers, 0, sizeof gSoldiers);
    memset(gWell, 0, sizeof gWell);
    memset(gJobs, 0, sizeof gJobs);
}

static int dist(int ax, int ay, int bx, int by)
{
    return iabs(ax - bx) + iabs(ay - by);
}

/* ---------------------------------------------------------- languages */

static int new_language(FwWorld *w, int race, int parent)
{
    for (int l = 0; l < FW_MAX_LANGUAGES; l++)
        if (!w->lang[l].alive) {
            FwLanguage *L = &w->lang[l];
            uint32_t r = fw_rand(w, (uint32_t)l, (uint32_t)race, 0x1a);
            memset(L, 0, sizeof *L);
            L->alive = 1;
            L->race = (uint8_t)race;
            L->parent = (uint8_t)parent;
            L->founded = w->tick;
            if (parent) {
                /* a dialect: most of its parent's sounds, a few new ones */
                memcpy(L->syl, w->lang[parent - 1].syl, sizeof L->syl);
                for (int k = 0; k < 3; k++)
                    L->syl[(r >> (k * 5)) % FW_LANG_SYLLABLES] = (uint8_t)((r >> (k * 7 + 3)) % FW_SYLLABLE_POOL);
            } else {
                for (int k = 0; k < FW_LANG_SYLLABLES; k++)
                    L->syl[k] = (uint8_t)(fw_mix(r + (uint32_t)k) % FW_SYLLABLE_POOL);
            }
            fw_word(w, l + 1, race, r >> 4, 2, L->name, sizeof L->name);
            if (parent)
                chronicle(w, EV_LANGUAGE, race, l + 1, parent, 0, 0, 0);
            return l + 1;
        }
    return parent;           /* no room: they keep speaking as before */
}

/* ----------------------------------------------------------- cultures */

int new_culture(FwWorld *w, int race, int parent, int origin)
{
    static const uint8_t lean[FW_RACES] = { 0, CT_BUILDERS | CT_MERCANTILE, CT_PIOUS | CT_SCHOLARLY,
                                     CT_BUILDERS | CT_MARTIAL, CT_MARTIAL | CT_NOMADIC, CT_MARTIAL | CT_NOMADIC,
                                     CT_BUILDERS | CT_XENOPHOBIC, CT_SCHOLARLY | CT_PIOUS, CT_SEAFARING | CT_MERCANTILE };
    for (int k = 0; k < FW_MAX_CULTURES; k++)
        if (!w->cul[k].alive) {
            FwCulture *C = &w->cul[k];
            uint32_t r = fw_rand(w, (uint32_t)k, (uint32_t)origin, 0x1c);
            static const char *const end[FW_RACES] = { "", "ish", "ian", "ic", "ar", "ai", "um", "ea", "ani" };
            char word[16];
            memset(C, 0, sizeof *C);
            C->alive = 1;
            C->race = (uint8_t)race;
            C->parent = (uint8_t)parent;
            C->origin = (uint16_t)origin;
            C->founded = w->tick;
            if (parent) {
                const FwCulture *P = &w->cul[parent - 1];
                /* a daughter culture keeps one way and takes up a new one */
                int keep = P->tenets & -P->tenets;
                int add = 1 << (r % FW_CULTURE_TENETS);
                C->tenets = (uint8_t)(keep | add);
                if (C->tenets == P->tenets) C->tenets ^= (uint8_t)(1 << ((r >> 4) % FW_CULTURE_TENETS));
                /* far enough, and they begin to speak differently too */
                C->language = (uint8_t)((r >> 8) % 2 ? new_language(w, race, P->language) : P->language);
            } else {
                int a = 1 << (r % FW_CULTURE_TENETS);
                C->tenets = (uint8_t)(((r >> 4) % 3 ? (lean[race < FW_RACES ? race : 0] & -(lean[race < FW_RACES ? race : 0])) : 0) | a);
                if (!(C->tenets & (C->tenets - 1)))
                    C->tenets |= (uint8_t)(1 << ((r >> 8) % FW_CULTURE_TENETS));
                C->language = (uint8_t)new_language(w, race, 0);
            }
            fw_word(w, C->language, race, r >> 12, 2, word, sizeof word);
            snprintf(C->name, sizeof C->name, "%s%s", word, end[race < FW_RACES ? race : 0]);
            chronicle(w, EV_CULTURE, race, k + 1, parent, 0, 0, 0);
            return k + 1;
        }
    return parent;
}

static int culture_has(const FwWorld *w, int culture, int tenet)
{
    return culture && (w->cul[culture - 1].tenets & tenet);
}

/* -------------------------------------------------------------- clans */

int new_clan(FwWorld *w, int race, uint32_t founder)
{
    /* a slot: an empty one, or the oldest clan with no one left */
    for (int k = 0; k < FW_MAX_CLANS; k++)
        if (!w->clan[k].alive) {
            FwClan *C = &w->clan[k];
            uint32_t r = fw_rand(w, (uint32_t)k, founder, 0x1d);
            memset(C, 0, sizeof *C);
            C->alive = 1;
            C->race = (uint8_t)race;
            C->founder = founder;
            C->founded = w->tick;
            for (int again = 0, same = 1; again < 8 && same; again++) {
                same = 0;
                fw_family_name(r + (uint32_t)again * 7919u, race, C->name, sizeof C->name);
                for (int o = 0; o < FW_MAX_CLANS && !same; o++) same = o != k && w->clan[o].alive && !strcmp(w->clan[o].name, C->name);
            }
            return k + 1;
        }
    return 0;
}

/* a newborn joins its parent's family, town, culture and creed */
void person_born(FwWorld *w, FwCreature *c, const FwCreature *parent, int village)
{
    const FwVillage *V = village ? &w->vil[village - 1] : NULL;
    c->village = (uint16_t)village;
    if (parent) {
        c->parent = parent->id;
        c->clan = parent->clan;
    }
    if (!c->clan && (c->clan = (uint16_t)new_clan(w, c->kind, c->id)) != 0)
        w->clan[c->clan - 1].founder = c->id;
    if (c->clan)
        w->clan[c->clan - 1].members++;
    if (V) {
        c->culture = V->culture;
        c->creed = V->creed;
        if (culture_has(w, V->culture, CT_SCHOLARLY) && has_building(V, BL_LIBRARY) &&
            fw_rand(w, c->id, 9, 0x31) % 4 == 0)
            c->traits |= TR_WISE;
        if (V->creed && fw_rand(w, c->id, 9, 0x32) % 6 == 0)
            c->traits |= TR_DEVOUT;
    }
}

/* a year of a person's life: their mood follows their town's fortunes */
void person_year(FwWorld *w, FwCreature *c)
{
    int target = 55;
    if (c->village) {
        const FwVillage *V = &w->vil[c->village - 1];
        target += V->temple >= BL_SHRINE ? (V->temple - BL_SHRINE + 1) * 5 : 0;
        target += V->res[RES_FOOD] > 60 ? 10 : V->res[RES_FOOD] < 10 ? -25 : 0;
        if (V->kingdom && w->war_ticks[V->kingdom - 1]) target -= 10;
        if (V->creed && c->creed && V->creed != c->creed) target -= 10;
        if (V->raided < 300) target -= 15;
        if (c->x >= 0 && fw_ctile(w, c->x, c->y)->biome == B_BLOSSOM) target += 10;       /* flowers everywhere */
    } else if (!(c->flags & CF_OUTLAW)) {
        target -= 10;
    }
    if (c->traits & TR_BLESSED) target += 10;
    if (c->traits & TR_CURSED) target -= 15;
    if (c->strain) target -= 15;
    if (w->era == ERA_WONDERS) target += 10;
    if (w->era == ERA_TWILIGHT || w->era == ERA_CHAOS) target -= 10;
    c->mood = (uint8_t)clampi(c->mood + (target - c->mood) / 4, 0, 100);
    /* those who share their town's creed hold it; others may come round */
    if (c->village && w->vil[c->village - 1].creed != c->creed && fw_rand(w, c->id, 10, 0x33) % 5 == 0)
        c->creed = w->vil[c->village - 1].creed;
}

/* ------------------------------------------------------------- creeds */

static int new_creed(FwWorld *w, int god, int village, int parent)
{
    for (int k = 0; k < FW_MAX_CREEDS; k++)
        if (!w->creed[k].alive) {
            FwCreed *C = &w->creed[k];
            const FwVillage *V = &w->vil[village - 1];
            uint32_t r = fw_rand(w, (uint32_t)k, (uint32_t)village, 0x1e);
            /* doctrines follow what the god is known for */
            static const uint8_t by_aspect[FAM_COUNT] = {
                [FAM_EARTH] = DO_ASCETIC | DO_ANCESTRAL, [FAM_STORM] = DO_ZEALOUS | DO_CHARITY,
                [FAM_FIRE] = DO_ZEALOUS | DO_APOCALYPTIC, [FAM_SKY] = DO_APOCALYPTIC | DO_ASCETIC,
                [FAM_PLAGUE] = DO_APOCALYPTIC | DO_ZEALOUS, [FAM_LIFE] = DO_CHARITY | DO_PACIFIST,
                [FAM_HOST] = DO_ANCESTRAL | DO_ZEALOUS,
            };
            uint8_t pool = by_aspect[aspect(w, god - 1)];
            memset(C, 0, sizeof *C);
            C->alive = 1;
            C->god = (uint8_t)god;
            C->parent = (uint8_t)parent;
            C->holy = (uint16_t)village;
            C->founded = w->tick;
            if (gNSeen[village - 1])
                C->founder = w->cr[gSeen[village - 1][0]].id;
            if (parent) {
                /* a schism keeps one doctrine and quarrels over the other */
                int keep = w->creed[parent - 1].doctrines & -w->creed[parent - 1].doctrines;
                C->doctrines = (uint8_t)(keep | (1 << (r % FW_DOCTRINES)));
                if (C->doctrines == w->creed[parent - 1].doctrines)
                    C->doctrines ^= (uint8_t)(1 << ((r >> 3) % FW_DOCTRINES));
            } else {
                C->doctrines = (uint8_t)(((r >> 3) % 3 ? pool & -pool : pool & (pool - 1)) | (1 << (r % FW_DOCTRINES)));
            }
            if (C->doctrines & DO_PACIFIST) C->doctrines &= (uint8_t)~DO_ZEALOUS;
            for (int again = 0, same = 1; again < 12 && same; again++) {
                /* a name of its own; the god's name only for the first of a faith */
                uint32_t q = (r >> 5) + (uint32_t)again * 7919u;
                if (parent && (q % 6 == 1 || q % 6 == 2)) q += 2;
                same = 0;
                fw_creed_name(w, q, god - 1, V->language, C->name, sizeof C->name);
                for (int o = 0; o < FW_MAX_CREEDS && !same; o++) same = o != k && w->creed[o].alive && !strcmp(w->creed[o].name, C->name);
            }
            chronicle(w, parent ? EV_SCHISM : EV_CREED, god - 1, k + 1, parent, V->cx, V->cy, C->founder);
            return k + 1;
        }
    return 0;
}

/* the largest creed of a god, near a place if there is one near */
static int creed_of_god(const FwWorld *w, int god, int x, int y)
{
    int best = 0, bs = -1;
    for (int k = 0; k < FW_MAX_CREEDS; k++) {
        const FwCreed *C = &w->creed[k];
        int s;
        if (!C->alive || C->god != god)
            continue;
        s = (int)C->towns * 4 + (int)C->followers / 8;
        if (C->holy && w->vil[C->holy - 1].alive && dist(x, y, w->vil[C->holy - 1].cx, w->vil[C->holy - 1].cy) < 50)
            s += 100;
        if (s > bs) {
            bs = s;
            best = k + 1;
        }
    }
    return best;
}

static void join_creed(FwWorld *w, int v, int creed)
{
    FwVillage *V = &w->vil[v];
    V->creed = (uint8_t)creed;
    if (creed) {
        V->patron = w->creed[creed - 1].god;
        if (V->faith < 30) V->faith = 30;
    }
}

/* a missionary has walked to a town: it preaches */
void missionary_arrive(FwWorld *w, FwCreature *c)
{
    int t = fw_in(w, c->tx, c->ty) ? fw_ctile(w, c->tx, c->ty)->village : 0;
    c->task = TASK_WANDER;
    c->flags &= (uint8_t)~CF_MISSION;
    if (!t || !c->creed || !w->creed[c->creed - 1].alive)
        return;
    {
        FwVillage *T = &w->vil[t - 1];
        const FwCreed *C = &w->creed[c->creed - 1];
        uint32_t r = fw_rand(w, c->id, (uint32_t)t, 0x34);
        int strength = 30 + ((c->traits & TR_DEVOUT) ? 20 : 0) + ((c->traits & TR_WISE) ? 10 : 0) +
                       (C->doctrines & DO_ZEALOUS ? 15 : 0) + (w->era == ERA_FAITH ? 15 : 0);
        if (T->creed == c->creed)
            return;
        fx(w, FX_PREACH, T->cx, T->cy, 3, C->god ? C->god - 1 : 0, 0);
        if (!T->creed || T->faith < 20) {
            if ((int)(r % 100) < strength + 20) {
                join_creed(w, t - 1, c->creed);
                chronicle(w, EV_MISSION, C->god - 1, t, c->creed, T->cx, T->cy, c->id);
            }
        } else {
            /* a town of another creed listens, a little */
            T->faith = (uint8_t)clampi(T->faith - strength / 3, 0, 100);
            if (!T->faith) {
                join_creed(w, t - 1, c->creed);
                chronicle(w, EV_MISSION, C->god - 1, t, c->creed, T->cx, T->cy, c->id);
            }
        }
    }
}

/* a god's prophet preaches where it walks */
void prophet_preach(FwWorld *w, FwCreature *c)
{
    int god = -1;
    for (int g = 0; g < FW_MAX_GODS; g++)
        if (w->god[g].prophet == c->id)
            god = g;
    if (god < 0) {
        c->flags &= (uint8_t)~CF_PROPHET;
        return;
    }
    w->god[god].grace += 1;
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        FwVillage *V = &w->vil[v];
        if (!V->alive || dist(V->cx, V->cy, c->x, c->y) > 10)
            continue;
        sway(w, v, god, 3 * leaning(V->race, aspect(w, god)) / 2);
        if (V->patron == god + 1 && V->creed && w->creed[V->creed - 1].god != god + 1)
            V->creed = 0;
        if (V->patron == god + 1 && !V->creed) {
            int k = creed_of_god(w, god + 1, V->cx, V->cy);
            if (!k && V->faith >= 30) k = new_creed(w, god + 1, v + 1, 0);
            if (k) join_creed(w, v, k);
        }
    }
    fx(w, FX_PREACH, c->x, c->y, 2, god, 0);
}

/* ------------------------------------------------------ kingdoms, towns */

/* the colours of kingdoms, far enough apart to be told from each other as
   roofs, clothes and borders, and for each three that go beside it on a flag */
#define COLOURS 16
static const uint8_t kColour[COLOURS][3] = {
    { 204, 48, 44 }, { 40, 148, 84 }, { 232, 184, 46 }, { 128, 68, 200 }, { 138, 28, 54 }, { 70, 72, 88 }, { 84, 164, 232 }, { 30, 156, 160 },
    { 228, 118, 34 }, { 48, 82, 200 }, { 204, 62, 158 }, { 236, 226, 196 }, { 134, 84, 48 }, { 240, 138, 158 }, { 150, 190, 52 }, { 176, 156, 232 },
};
static const uint8_t kPartner[COLOURS][3] = {
    { 11, 2, 5 }, { 11, 2, 0 }, { 0, 9, 5 }, { 2, 11, 15 }, { 2, 11, 13 }, { 11, 2, 6 }, { 11, 9, 2 }, { 11, 2, 5 },
    { 5, 11, 9 }, { 2, 11, 6 }, { 11, 2, 5 }, { 0, 9, 1 }, { 2, 11, 14 }, { 4, 11, 5 }, { 5, 1, 11 }, { 3, 11, 9 },
};

/* the one a new kingdom takes: its people's own if nobody near wears it, or
   else the one worn least, and furthest away */
static int free_colour(const FwWorld *w, int k, int race, int x, int y, uint32_t r)
{
    static const uint8_t own[FW_RACES] = { 0, 0, 1, 2, 3, 4, 5, 6, 7 };
    int best = 0, least = INT32_MAX;
    for (int c = 0; c < COLOURS; c++) {
        int worn = c == own[race % FW_RACES] ? 0 : 60 + (int)(fw_mix(((uint64_t)r << 8) + (uint64_t)c) % 40);
        for (int j = 0; j < FW_MAX_KINGDOMS; j++) {
            const FwKingdom *O = &w->kin[j];
            int d = 200;
            if (j == k || !O->alive || O->r != kColour[c][0] || O->g != kColour[c][1] || O->b != kColour[c][2]) continue;
            if (O->capital && x >= 0) {
                const FwVillage *V = &w->vil[O->capital - 1];
                d = iabs(V->cx - x) + iabs(V->cy - y);
            }
            worn += 150 + (d < 400 ? 400 - d : 0);
        }
        if (worn < least) least = worn, best = c;
    }
    return best;
}

int new_kingdom(FwWorld *w, int race, uint32_t king)
{
    for (int k = 0; k < FW_MAX_KINGDOMS; k++)
        if (!w->kin[k].alive) {
            FwKingdom *K = &w->kin[k];
            uint32_t r = fw_rand(w, (uint32_t)k, (uint32_t)race, 3);
            const FwCreature *founder = king ? fw_find(w, king) : NULL;
            int hue = free_colour(w, k, race, founder ? founder->x : -1, founder ? founder->y : -1, r);
            memset(K, 0, sizeof *K);
            K->alive = 1;
            K->race = (uint8_t)race;
            K->r = kColour[hue][0], K->g = kColour[hue][1], K->b = kColour[hue][2];
            hue = kPartner[hue][(r >> 18) % 3];
            K->r2 = kColour[hue][0], K->g2 = kColour[hue][1], K->b2 = kColour[hue][2];
            K->flag = (uint8_t)((r >> 27) % 8);
            K->king = king;
            K->founded = w->tick;
            if (founder) {
                K->clan = founder->clan;
                K->culture = founder->culture;
                K->creed = founder->creed;
                if (K->clan) w->clan[K->clan - 1].kingdom = (uint16_t)(k + 1);
            }
            for (int again = 0, same = 1; again < 12 && same; again++) {
                same = 0;
                fw_realm_name(w, (r >> 3) + (uint32_t)again * 7919u, race, K->culture ? w->cul[K->culture - 1].language : 0, K->name, sizeof K->name);
                for (int o = 0; o < FW_MAX_KINGDOMS && !same; o++) same = &w->kin[o] != K && w->kin[o].alive && !strcmp(w->kin[o].name, K->name);
            }
            for (int j = 0; j < FW_MAX_KINGDOMS; j++)
                w->rel[k][j] = w->rel[j][k] = 0;
            w->war_ticks[k] = 0;
            chronicle(w, EV_KINGDOM, race, k + 1, 0, 0, 0, king);
            return k + 1;
        }
    return 0;
}

/* how far from a town another may be founded: there is country between any
   two, and more of it between peoples who cannot stand each other */
int settle_gap(int race, const FwVillage *o)
{
    int like = fw_race_like[race % FW_RACES][o->race % FW_RACES];
    /* a town's own land reaches 13 to 17 tiles: what is left between two is wild */
    return race == o->race ? 36 : like > 0 ? 37 : like == 0 ? 42 : 42 - 8 * like;
}

/* somewhere a people would like to live, far enough from everyone */
int settle_here(const FwWorld *w, int x, int y, int race)
{
    if (!home_land(w, x, y, race) || fw_ctile(w, x, y)->village)
        return 0;
    if (x < 9 || y < 9 || x >= w->w - 9 || y >= w->h - 9)
        return 0;                         /* half a town would lie outside the world */
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        if (w->vil[v].alive && dist(w->vil[v].cx, w->vil[v].cy, x, y) < settle_gap(race, &w->vil[v])) return 0;
    return 1;
}

static int found(FwWorld *w, FwCreature *c, int anywhere);
int found_village(FwWorld *w, FwCreature *c) { return found(w, c, 0); }
/* a god's first towns, set down where there is room rather than where they would choose */
int found_village_here(FwWorld *w, FwCreature *c) { return found(w, c, 1); }

static int found(FwWorld *w, FwCreature *c, int anywhere)
{
    int kingdom = kingdom_of(w, c);
    const FwTile *t = fw_ctile(w, c->x, c->y);
    if (t->village || t->terrain == T_ROCK || t->terrain == T_ASH || is_water(t->terrain) || (c->flags & CF_OUTLAW))
        return 0;
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        const FwVillage *o = &w->vil[v];
        if (!anywhere && o->alive && dist(o->cx, o->cy, c->x, c->y) < settle_gap(c->kind, o))
            return 0;
    }
    if (kingdom && !w->kin[kingdom - 1].alive)
        kingdom = 0;
    /* a people with no culture yet makes one, and a language with it */
    if (!c->culture)
        c->culture = (uint8_t)new_culture(w, c->kind, 0, 0);
    if (!c->clan && (c->clan = (uint16_t)new_clan(w, c->kind, c->id)) != 0)
        w->clan[c->clan - 1].members++;
    if (!kingdom && !(kingdom = new_kingdom(w, c->kind, c->id)))
        return 0;
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        if (!w->vil[v].alive) {
            FwVillage *V = &w->vil[v];
            uint32_t r = fw_rand(w, (uint32_t)v, c->id, 4);
            memset(V, 0, sizeof *V);
            V->alive = 1;
            V->race = c->kind;
            V->kingdom = (uint16_t)kingdom;
            V->cx = c->x;
            V->cy = c->y;
            V->res[RES_FOOD] = 40;
            V->res[RES_WOOD] = 10;
            V->loyalty = 100;
            V->founded = w->tick;
            V->raided = 60000;
            V->culture = c->culture;
            V->language = c->culture ? w->cul[c->culture - 1].language : 0;
            V->creed = c->creed && w->creed[c->creed - 1].alive ? c->creed : 0;
            if (V->creed) {
                V->patron = w->creed[V->creed - 1].god;
                V->faith = 40;
            }
            if (c->carry_kind) {                 /* a chosen people keeps its god */
                V->patron = c->carry_kind;
                V->faith = 100;
            }
            for (int again = 0, same = 1; again < 16 && same; again++) {       /* no two towns of one name */
                same = 0;
                fw_place_name(w, r + (uint32_t)again * 7919u, c->kind, V->language, V->name, sizeof V->name);
                for (int o = 0; o < FW_MAX_VILLAGES && !same; o++) same = o != v && w->vil[o].alive && !strcmp(w->vil[o].name, V->name);
            }
            if (V->culture) w->cul[V->culture - 1].origin = w->cul[V->culture - 1].origin ? w->cul[V->culture - 1].origin : (uint16_t)(v + 1);
            w->kin[kingdom - 1].villages++;
            if (!w->kin[kingdom - 1].capital) {
                w->kin[kingdom - 1].capital = (uint16_t)(v + 1);
                V->capital = 1;
            }
            if (c->village && w->vil[c->village - 1].pop)
                w->vil[c->village - 1].pop--;
            c->village = (uint16_t)(v + 1);
            c->kingdom = 0;
            V->pop = 1;
            fw_tile(w, c->x, c->y)->building = BL_HUT;
            /* the ground is worked: level in the middle, gentler towards the edge,
               so that a town stands on a terrace or two, not across ten */
            for (int dy = -15; dy <= 15; dy++)
                for (int dx = -15; dx <= 15; dx++) {
                    int d = iabs(dx) > iabs(dy) ? iabs(dx) : iabs(dy), keep = d <= 5 ? 0 : (d - 5) * 26;
                    FwTile *g;
                    if (!fw_in(w, c->x + dx, c->y + dy) || dx * dx + dy * dy > 225)
                        continue;
                    g = fw_tile(w, c->x + dx, c->y + dy);
                    if (is_water(g->terrain) || g->terrain == T_MOUNTAIN || g->terrain == T_SNOW || g->height < 98 || t->height < 98)
                        continue;
                    if (keep > 256) keep = 256;
                    g->height = (uint8_t)clampi((g->height * keep + t->height * (256 - keep)) / 256, 98, 255);
                }
            /* the square is cleared first */
            for (int dy = -2; dy <= 3; dy++)
                for (int dx = -2; dx <= 2; dx++)
                    if (fw_in(w, c->x + dx, c->y + dy) && fw_ctile(w, c->x + dx, c->y + dy)->terrain == T_FOREST)
                        fw_tile(w, c->x + dx, c->y + dy)->terrain = T_GRASS;
            for (int i = 0; i < w->ncr; i++) {
                FwCreature *o = &w->cr[i];
                if (o->kind == c->kind && !o->village && o->x >= 0 && !(o->flags & CF_OUTLAW) &&
                    dist(o->x, o->y, c->x, c->y) < 10) {
                    o->village = (uint16_t)(v + 1);
                    o->kingdom = 0;
                    o->task = TASK_WANDER;
                    if (!o->culture) o->culture = c->culture;
                    if (!o->clan) {
                        o->clan = c->clan;
                        if (o->clan) w->clan[o->clan - 1].members++;
                    }
                    V->pop++;
                }
            }
            chronicle(w, EV_VILLAGE, c->kind, v + 1, 0, c->x, c->y, 0);
            return v + 1;
        }
    return 0;
}

static void road_step(FwWorld *w, int v, int u)
{
    /* the first tile without a road on the line from one town to the other;
       at each town's edge the road joins the streets there (plan.c) */
    int x0 = w->vil[v].cx, y0 = w->vil[v].cy, x1 = w->vil[u].cx, y1 = w->vil[u].cy, xs = x0, ys = y0;
    int in = clampi(dist(x0, y0, x1, y1) / 2 - 2, 4, 11);
    int dx = iabs(x1 - x0), dy = -iabs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (int n = 0; n < 200; n++) {
        FwTile *t;
        int e2;
        if (!fw_in(w, x0, y0))
            return;
        t = fw_tile(w, x0, y0);
        if (is_water(t->terrain) || t->terrain == T_LAVA || t->terrain == T_MOUNTAIN)
            return;                       /* roads stop at water and peaks */
        if (iabs(x0 - xs) < in && iabs(y0 - ys) < in) {
            /* its own streets */
        } else if (iabs(x0 - x1) < in && iabs(y0 - y1) < in) {
            return;
        } else if (t->building && !(t->flags & TF_ROAD)) {
            /* a road goes round behind a house rather than through it: this tile stays unpaved */
        } else if (!(t->flags & TF_ROAD)) {
            t->flags |= TF_ROAD;
            if (t->terrain == T_FOREST || t->terrain == T_FARM) t->terrain = T_GRASS;
            if (iabs(x0 - xs) <= in && iabs(y0 - ys) <= in) plan_path(w, v, x0, y0);
            if (iabs(x0 - x1) <= in && iabs(y0 - y1) <= in) plan_path(w, u, x0, y0);
            return;
        }
        if (x0 == x1 && y0 == y1)
            return;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static uint8_t gNear[FW_MAX_KINGDOMS][FW_MAX_KINGDOMS];       /* 66 less the tiles between their nearest towns */

static void contact(FwWorld *w, int v, int u)
{
    int a = w->vil[v - 1].kingdom, b = w->vil[u - 1].kingdom, d;
    if (!a || !b || a == b || (d = dist(w->vil[v - 1].cx, w->vil[v - 1].cy, w->vil[u - 1].cx, w->vil[u - 1].cy)) >= 66)
        return;
    gContact[a - 1][b - 1] = gContact[b - 1][a - 1] = 1;
    if (66 - d > gNear[a - 1][b - 1]) gNear[a - 1][b - 1] = gNear[b - 1][a - 1] = (uint8_t)(66 - d);
}

/* no town's land touches another's: a strip of nobody's lies between */
static int beside_another(const FwWorld *w, int x, int y, int v)
{
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++)
            if (fw_in(w, x + dx, y + dy) && fw_ctile(w, x + dx, y + dy)->village && fw_ctile(w, x + dx, y + dy)->village != v) return 1;
    return 0;
}

static void abandon(FwWorld *w, int v)
{
    FwVillage *V = &w->vil[v];
    for (int i = 0; i < w->w * w->h; i++)
        if (w->tiles[i].village == v + 1) {
            if (w->tiles[i].building && w->tiles[i].building != BL_TUMOR) w->tiles[i].building = BL_RUIN;
            w->tiles[i].village = 0;
        }
    V->alive = 0;
    chronicle(w, EV_RUIN, 0, v + 1, 0, V->cx, V->cy, 0);
    if (V->kingdom) {
        FwKingdom *K = &w->kin[V->kingdom - 1];
        if (K->villages) K->villages--;
        if (K->capital == v + 1) K->capital = 0;
        if (!K->villages && K->alive) kingdom_falls(w, V->kingdom - 1, V->cx, V->cy);
    }
}

static void prayers(FwWorld *w, int v, uint32_t r)
{
    FwVillage *V = &w->vil[v];
    int want = PR_NONE;
    if (V->prayer) {
        if (V->prayer_left > 10) {
            V->prayer_left = (uint16_t)(V->prayer_left - 10);
            if (V->prayer_left % 60 == 0)
                fx(w, FX_PRAYER, V->cx, V->cy, V->prayer, 0, 0);
        } else {
            /* unanswered: faith fades */
            V->prayer = PR_NONE;
            V->prayer_left = 0;
            V->faith = (uint8_t)clampi(V->faith - 10, 0, 100);
            if (!V->faith) V->patron = 0, V->creed = 0;
        }
        return;
    }
    if (V->pop < 3 || (r >> 24) % (w->era == ERA_FAITH ? 8 : 16))
        return;
    if (gSick[v] >= 2)
        want = PR_HEAL;
    else if (gThreat[v])
        want = PR_SMITE;
    else if (gTerr[v][TE_BURNING] >= 2 || V->res[RES_FOOD] < 15)
        want = PR_RAIN;
    else if (V->kingdom && w->war_ticks[V->kingdom - 1] > 3000 && (r >> 8) % 8 == 0)
        want = PR_VICTORY;
    if (want) {
        V->prayer = (uint8_t)want;
        V->prayer_left = 400;
        if (pan_patient(w, V->patron)) V->prayer_left = 700;
        if (V->patron || V->pop >= 30)
            chronicle(w, EV_PRAYER, want, v + 1, 0, V->cx, V->cy, 0);
        fx(w, FX_PRAYER, V->cx, V->cy, want, 0, 0);
    }
}

/* --- gear --- */

/* the best metal a town can work */
static int town_metal(const FwWorld *w, int v)
{
    const FwVillage *V = &w->vil[v];
    if (gTerr[v][TE_STAR] && has_building(V, BL_SMITHY)) return MAT_STAR;
    if (has_building(V, BL_SMITHY) && (has_building(V, BL_LIBRARY) || V->res[RES_IRON] > 80)) return MAT_STEEL;
    if (V->res[RES_IRON] > 10 || has_building(V, BL_SMITHY)) return MAT_IRON;
    if (has_building(V, BL_MINE)) return MAT_BRONZE;
    return gTerr[v][TE_STONE] ? MAT_STONE : MAT_WOOD;
}

/* soldiers and hunters take weapons and armour from the town's stores */
void equip(FwWorld *w, FwCreature *c)
{
    FwVillage *V = c->village ? &w->vil[c->village - 1] : NULL;
    int mat;
    if (!V)
        return;
    mat = town_metal(w, c->village - 1);
    if (c->job == JOB_HUNTER) {
        if (!c->weapon)
            c->weapon = FW_WEAPON(WP_BOW, MAT_WOOD);
        return;
    }
    if ((!c->weapon || FW_WEAPON_MAT(c->weapon) < mat) && (V->res[RES_WEAPONS] > 0 || mat <= MAT_STONE)) {
        static const uint8_t types[5] = { WP_SPEAR, WP_SWORD, WP_AXE, WP_BOW, WP_HAMMER };
        uint32_t q = fw_rand(w, c->id, 0, 0x47);
        int type = mat <= MAT_STONE ? (q % 2 ? WP_CLUB : WP_SPEAR) : types[q % 5];
        if (culture_has(w, V->culture, CT_MARTIAL) && type == WP_SPEAR) type = WP_SWORD;
        if (mat > MAT_STONE) V->res[RES_WEAPONS]--;
        c->weapon = FW_WEAPON(type, mat);
    }
    if (!c->armor && V->res[RES_ARMOR] > 0) {
        V->res[RES_ARMOR]--;
        c->armor = (uint8_t)(1 + (mat > MAT_IRON ? mat : MAT_IRON));
    }
}

/* a master smith forges a named weapon for a town's hero */
static void forge_legend(FwWorld *w, int v, uint32_t r)
{
    FwVillage *V = &w->vil[v];
    FwCreature *hero = NULL;
    int slot = -1;
    if (!has_building(V, BL_SMITHY) || !gJobs[v][JOB_SMITH] || V->res[RES_IRON] < 40 || V->res[RES_GOLD] < 30)
        return;
    for (int s = 0; s < gNSeen[v]; s++) {
        FwCreature *c = &w->cr[gSeen[v][s]];
        if (c->kind && !c->item && (c->level >= 5 || (c->flags & (CF_HERO | CF_RULER | CF_CAPTAIN))))
            hero = c;
    }
    for (int i = 0; i < FW_MAX_ITEMS && slot < 0; i++)
        if (!w->item[i].alive) slot = i;
    if (!hero || slot < 0)
        return;
    {
        static const char *const title[12] = { "Early Riser", "the Red", "Kept Promise", "the Argument", "the Last Word",
                                                "Stormcaller", "the Unbroken", "Heartseeker", "Crownbiter",
                                                "the Patient", "Ashmaker", "Godspeaker" };
        FwItem *I = &w->item[slot];
        char word[16];
        int mat = town_metal(w, v) < MAT_STEEL ? MAT_STEEL : town_metal(w, v);
        int type = WP_SWORD + (int)(r % 4);
        if (type > WP_HAMMER) type = WP_AXE;
        memset(I, 0, sizeof *I);
        I->alive = 1;
        I->weapon = FW_WEAPON(type, mat);
        I->owner = hero->id;
        I->made = w->tick;
        I->town = (uint16_t)(v + 1);
        if (gNSeen[v]) I->maker = w->cr[gSeen[v][0]].id;
        fw_word(w, V->language, V->race, r >> 4, 2, word, sizeof word);
        snprintf(I->name, sizeof I->name, "%s, %s", word, title[(r >> 12) % 12]);
        hero->item = (uint16_t)(slot + 1);
        hero->weapon = I->weapon;
        V->res[RES_IRON] -= 40;
        V->res[RES_GOLD] -= 30;
        chronicle(w, EV_ITEM, 0, slot + 1, v + 1, V->cx, V->cy, hero->id);
    }
}

/* --- work --- */

/* where a worker goes: a tile of the kind its work needs, near its town */
void work_target(const FwWorld *w, const FwCreature *c, uint32_t r, int *tx, int *ty)
{
    const FwVillage *V = &w->vil[c->village - 1];
    int rad = 5 + V->houses / 3;
    if (rad > 17) rad = 17;
    if (c->job == JOB_HUNTER) rad += 8;
    if (c->job == JOB_SOLDIER) {
        /* soldiers walk the town's edge */
        int a = (int)(r >> 8) % 8;
        static const int ex[8] = { 1, 1, 0, -1, -1, -1, 0, 1 }, ey[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
        *tx = V->cx + ex[a] * rad;
        *ty = V->cy + ey[a] * rad;
        return;
    }
    if (c->job == JOB_TRADER && V->kingdom && w->kin[V->kingdom - 1].capital) {
        /* traders walk the road to the capital and back */
        const FwVillage *C = &w->vil[w->kin[V->kingdom - 1].capital - 1];
        if (C != V && (r >> 9) & 1) {
            *tx = C->cx;
            *ty = C->cy;
            return;
        }
    }
    for (int k = 0; k < 40; k++) {
        uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k * 977);
        int x = V->cx + (int)(q % (uint32_t)(2 * rad + 1)) - rad, y = V->cy + (int)((q >> 10) % (uint32_t)(2 * rad + 1)) - rad;
        const FwTile *t;
        int ok;
        if (!fw_in(w, x, y))
            continue;
        t = fw_ctile(w, x, y);
        switch (c->job) {
        case JOB_FARMER: ok = t->terrain == T_FARM; break;
        case JOB_WOODCUTTER: ok = t->terrain == T_FOREST || t->building == BL_LUMBER; break;
        case JOB_MINER: ok = t->building == BL_MINE || t->terrain == T_HILLS || t->terrain == T_MOUNTAIN ||
                             (t->flags & (TF_ORE | TF_GOLD)); break;
        case JOB_BUILDER: ok = t->building && t->building != BL_WALL && t->building != BL_TUMOR; break;
        case JOB_SMITH: ok = t->building == BL_SMITHY; break;
        case JOB_NONE: ok = t->building == BL_WELL || t->building == BL_MILL || t->building == BL_BARN || t->building == BL_HEALER; break;
        case JOB_PRIEST: ok = t->building >= BL_SHRINE && t->building <= BL_CATHEDRAL; break;
        case JOB_FISHER: ok = t->terrain == T_SHALLOW || t->building == BL_DOCK; break;
        case JOB_SCHOLAR: ok = t->building == BL_LIBRARY; break;
        case JOB_TRADER: ok = t->building == BL_MARKET || (t->flags & TF_ROAD); break;
        case JOB_HUNTER: ok = t->terrain == T_FOREST || t->terrain == T_GRASS; break;
        default: ok = 1;
        }
        if (ok && fw_walkable(w, x, y, c->kind)) {
            /* before a building, not in it */
            if (t->building && fw_walkable(w, x, y + 1, c->kind) && !fw_ctile(w, x, y + 1)->building) y++, x += (int)((q >> 20) % 3) - 1;
            *tx = x;
            *ty = y;
            return;
        }
        if (ok && c->job == JOB_FISHER) {
            /* fishers stand on the shore by the water */
            for (int d = 0; d < 4; d++) {
                int nx = x + (d == 0) - (d == 1), ny = y + (d == 2) - (d == 3);
                if (fw_walkable(w, nx, ny, c->kind)) {
                    *tx = nx;
                    *ty = ny;
                    return;
                }
            }
        }
    }
    *tx = V->cx + (int)((r >> 12) % 9) - 4;
    *ty = V->cy + (int)((r >> 20) % 9) - 4;
}

/* how many of each work a town wants, given what it has */
static void wanted_jobs(const FwWorld *w, int v, int want[JOB_COUNT])
{
    const FwVillage *V = &w->vil[v];
    const uint16_t *g = gTerr[v];
    int adults = 0, war = V->kingdom && w->war_ticks[V->kingdom - 1];
    for (int j = 0; j < JOB_COUNT; j++)
        adults += gJobs[v][j];
    memset(want, 0, sizeof(int) * JOB_COUNT);
    want[JOB_SOLDIER] = adults * (war ? 20 : 5) / 100 + (culture_has(w, V->culture, CT_MARTIAL) ? adults / 15 : 0) +
                        (gHas[v][BL_BARRACKS] ? adults / 20 : 0) + (V->raided < 500 ? adults / 10 : 0);
    want[JOB_PRIEST] = V->temple ? 1 + adults * (culture_has(w, V->culture, CT_PIOUS) ? 8 : 4) / 100 * (V->temple - BL_SHRINE + 1) : 0;
    want[JOB_SMITH] = gHas[v][BL_SMITHY] ? 1 + adults / 25 : 0;
    want[JOB_MINER] = gHas[v][BL_MINE] ? 1 + adults / 10 : (g[TE_STONE] > 2 ? adults / 20 : 0);
    want[JOB_WOODCUTTER] = g[TE_FOREST] ? 1 + adults / (gHas[v][BL_LUMBER] ? 7 : 10) : 0;
    want[JOB_FISHER] = V->race == K_MER ? adults * 45 / 100 : gHas[v][BL_DOCK] ? 1 + adults * (culture_has(w, V->culture, CT_SEAFARING) ? 15 : 8) / 100 :
                       (g[TE_SHORE] ? adults / 25 : 0);
    want[JOB_TRADER] = gHas[v][BL_MARKET] ? 1 + adults * (culture_has(w, V->culture, CT_MERCANTILE) ? 10 : 5) / 100 : 0;
    want[JOB_HUNTER] = V->res[RES_FOOD] < 300 ? adults / 15 : 0;
    want[JOB_BUILDER] = 1 + adults * (culture_has(w, V->culture, CT_BUILDERS) ? 10 : 5) / 100;
    want[JOB_SCHOLAR] = gHas[v][BL_LIBRARY] ? 1 + adults / 30 : 0;
    {
        int rest = adults;
        for (int j = JOB_WOODCUTTER; j < JOB_COUNT; j++)
            rest -= want[j];
        want[JOB_FARMER] = rest > 1 ? rest : 1;
    }
}

/* a few people change their work towards what the town needs */
static void assign_jobs(FwWorld *w, int v)
{
    int want[JOB_COUNT];
    wanted_jobs(w, v, want);
    for (int s = 0; s < gNSeen[v]; s++) {
        FwCreature *c = &w->cr[gSeen[v][s]];
        int best = -1, bd = 0, cur = c->job;
        if (!c->kind || c->age < 6 || c->task == TASK_ARMY || c->task == TASK_MISSION || (c->flags & CF_PROPHET))
            continue;
        if (cur && gJobs[v][cur] <= want[cur])
            continue;                 /* its work is still needed */
        /* the town's needs in order: defence and faith, then the crafts, then the fields */
        {
            static const uint8_t order[JOB_COUNT - 1] = { JOB_SOLDIER, JOB_PRIEST, JOB_BUILDER, JOB_SMITH, JOB_MINER,
                                                          JOB_WOODCUTTER, JOB_FISHER, JOB_TRADER, JOB_SCHOLAR,
                                                          JOB_HUNTER, JOB_FARMER };
            for (int o = 0; o < JOB_COUNT - 1 && best < 0; o++) {
                int j = order[o];
                if (want[j] - gJobs[v][j] > bd)
                    best = j;
            }
        }
        if (best > 0) {
            if (cur && gJobs[v][cur]) gJobs[v][cur]--;
            gJobs[v][best]++;
            c->job = (uint8_t)best;
            if (best == JOB_SOLDIER || best == JOB_HUNTER)
                equip(w, c);
        }
    }
}

static int rock_ok(const FwWorld *w, int x, int y)
{
    int t = fw_ctile(w, x, y)->terrain;
    return t == T_HILLS || t == T_MOUNTAIN || t == T_ROCK;
}

static int shore_ok(const FwWorld *w, int x, int y)
{
    if (is_water(fw_ctile(w, x, y)->terrain))
        return 0;
    for (int d = 0; d < 4; d++) {
        int nx = x + (d == 0) - (d == 1), ny = y + (d == 2) - (d == 3);
        if (fw_in(w, nx, ny) && fw_ctile(w, nx, ny)->terrain == T_SHALLOW)
            return 1;
    }
    return 0;
}

static int forest_edge_ok(const FwWorld *w, int x, int y)
{
    if (is_water(fw_ctile(w, x, y)->terrain))
        return 0;
    for (int d = 0; d < 4; d++) {
        int nx = x + (d == 0) - (d == 1), ny = y + (d == 2) - (d == 3);
        if (fw_in(w, nx, ny) && fw_ctile(w, nx, ny)->terrain == T_FOREST)
            return 1;
    }
    return 0;
}

static int pay(FwVillage *V, int wood, int stone, int gold)
{
    if (V->res[RES_WOOD] < wood || V->res[RES_STONE] < stone || V->res[RES_GOLD] < gold)
        return 0;
    V->res[RES_WOOD] -= wood;
    V->res[RES_STONE] -= stone;
    V->res[RES_GOLD] -= gold;
    return 1;
}

/* one building a turn, the most needed first: each public building once,
   and again only when the town has grown, in another quarter (life.c) */
static int build(FwWorld *w, int v, uint32_t r)
{
    FwVillage *V = &w->vil[v];
    const uint16_t *g = gTerr[v];
    const uint8_t *has = gHas[v];
    int war = V->kingdom && w->war_ticks[V->kingdom - 1], x = 0, y = 0;
    static const struct { uint8_t b, pop, wood, stone, gold; } works[] = {
        { BL_WELL, 6, 4, 6, 0 },       { BL_LUMBER, 10, 25, 0, 0 },    { BL_DOCK, 10, 30, 0, 0 },     { BL_MINE, 12, 30, 0, 0 },
        { BL_GRANARY, 14, 40, 10, 0 }, { BL_BARN, 16, 40, 0, 0 },      { BL_MILL, 20, 45, 20, 0 },    { BL_SMITHY, 20, 30, 30, 0 },
        { BL_FISHERY, 20, 35, 10, 0 }, { BL_TAVERN, 24, 45, 15, 5 },   { BL_BARRACKS, 25, 40, 50, 0 }, { BL_HEALER, 28, 30, 20, 10 },
        { BL_MARKET, 30, 40, 30, 10 }, { BL_LIBRARY, 35, 30, 60, 20 }, { BL_MONUMENT, 40, 0, 90, 30 },
        /* a second quarter's */
        { BL_GARDEN, 34, 10, 10, 0 },  { BL_FOUNTAIN, 48, 0, 80, 10 }, { BL_LIGHTHOUSE, 40, 40, 90, 0 }, { BL_ARENA, 60, 80, 160, 40 },
        { BL_WELL, 45, 4, 12, 0 },     { BL_TAVERN, 70, 60, 30, 20 },
    };
    /* worship: a shrine for a devout town, a temple for a creed's town, a cathedral for its heart */
    if (V->patron && V->faith >= 50 && !V->temple && site(w, v, r, BL_TEMPLE, NULL, &x, &y) && pay(V, 0, 20, 0)) {
        raise_building(w, x, y, BL_SHRINE);
        V->temple = BL_SHRINE;
        chronicle(w, EV_SHRINE, V->patron - 1, v + 1, 0, x, y, 0);
        return 1;
    }
    if ((V->temple == BL_SHRINE && V->creed && V->pop >= 20 && V->faith >= 40) ||
        (V->temple == BL_TEMPLE && V->creed && (w->creed[V->creed - 1].holy == v + 1 || w->creed[V->creed - 1].towns >= 6) &&
         V->pop >= 35 && w->creed[V->creed - 1].temples < 64)) {
        int next = V->temple + 1, big = next == BL_CATHEDRAL;
        for (int dy = -13; dy <= 13; dy++)
            for (int dx = -13; dx <= 13; dx++) {
                FwTile *t;
                if (!fw_in(w, V->cx + dx, V->cy + dy))
                    continue;
                t = fw_tile(w, V->cx + dx, V->cy + dy);
                if (t->village != v + 1 || t->building != V->temple)
                    continue;
                /* where the smaller one stood, or if that has become too tight, elsewhere */
                x = V->cx + dx, y = V->cy + dy;
                if (!site_free(w, x, y, next)) {
                    if (!site(w, v, r, next, NULL, &x, &y)) goto works;
                }
                if (!pay(V, big ? 60 : 20, big ? 200 : 80, big ? 80 : 20)) goto works;
                t->building = BL_NONE;
                raise_building(w, x, y, next);
                V->temple = (uint8_t)next;
                chronicle(w, EV_TEMPLE, V->patron ? V->patron - 1 : 0, v + 1, next, x, y, 0);
                return 1;
            }
    }
works:
    for (size_t k = 0; k < sizeof works / sizeof works[0]; k++) {
        int b = works[k].b, second = k >= sizeof works / sizeof works[0] - 2;
        int (*ok)(const FwWorld *, int, int) = NULL;
        if (has[b] > second || V->pop * 90 < works[k].pop * fw_races[V->race % FW_RACES].most)
            continue;
        switch (b) {
        case BL_LUMBER: if (g[TE_FOREST] < 8) continue; ok = forest_edge_ok; break;
        case BL_MINE: if (g[TE_STONE] < 3 || V->race == K_MER) continue; ok = rock_ok; break;
        case BL_DOCK: if (!g[TE_SHORE]) continue; ok = shore_ok; break;
        case BL_LIGHTHOUSE: if (!has[BL_DOCK]) continue; ok = shore_ok; break;
        case BL_ARENA: if (!culture_has(w, V->culture, CT_MARTIAL) && !V->capital) continue; break;
        case BL_FOUNTAIN: {
            /* the well on the square becomes one */
            FwTile *t = fw_in(w, V->cx - 3, V->cy + 2) ? fw_tile(w, V->cx - 3, V->cy + 2) : NULL;
            if (!t || t->building != BL_WELL || V->res[RES_STONE] < 80 || V->res[RES_GOLD] < 10) continue;
            pay(V, 0, 80, 10);
            t->building = BL_FOUNTAIN;
            return 1;
        }
        case BL_FISHERY: if (!has[BL_DOCK] && V->race != K_MER) continue; break;
        case BL_BARN: case BL_MILL: if (g[TE_FARMS] < 6) continue; break;
        case BL_SMITHY: if (V->res[RES_IRON] < 5) continue; break;
        case BL_BARRACKS: if (!war && V->raided >= 600 && !culture_has(w, V->culture, CT_MARTIAL)) continue; break;
        case BL_LIBRARY: if (!culture_has(w, V->culture, CT_SCHOLARLY) && V->temple < BL_TEMPLE) continue; break;
        }
        if (V->res[RES_WOOD] < works[k].wood || V->res[RES_STONE] < works[k].stone || V->res[RES_GOLD] < works[k].gold)
            continue;
        if (!site(w, v, r + (uint32_t)k, b, ok, &x, &y))
            continue;
        pay(V, works[k].wood, works[k].stone, works[k].gold);
        raise_building(w, x, y, b);
        return 1;
    }
    /* watch towers on different sides, in a war */
    if (war && has[BL_TOWER] < 2 + V->houses / 14 && V->res[RES_STONE] >= 30 && (r >> 12) % 4 == 0 &&
        site(w, v, r >> 3, BL_TOWER, NULL, &x, &y) && pay(V, 0, 30, 0)) {
        raise_building(w, x, y, BL_TOWER);
        return 1;
    }
    /* walls: one ring at the edge of a large town's land, with gates for its roads */
    if (V->pop >= 40 && V->houses >= 20 && (V->capital || culture_has(w, V->culture, CT_BUILDERS) || V->raided < 800 || war) && V->res[RES_STONE] >= 60) {
        int what = BL_WALL;
        FwTile *t = plan_wall(w, v, &what);
        if (!t && V->capital && V->pop >= 55 && plan_moat(w, v)) return 1;
        if (t && pay(V, 0, what == BL_WALL ? 5 : 20, 0)) {
            if (t->terrain == T_FOREST || t->terrain == T_FARM) t->terrain = T_GRASS;
            t->building = (uint8_t)what;
            return 1;
        }
    }
    return 0;
}

static int active_strains(const FwWorld *w)
{
    int n = 0;
    for (int i = 0; i < FW_MAX_STRAINS; i++)
        n += w->strain[i].alive && !w->strain[i].god;
    return n;
}

/* --- the towns, every tenth tick --- */

void villages(FwWorld *w)
{
    memset(gTerr, 0, sizeof gTerr);
    memset(gHas, 0, sizeof gHas);
    memset(gContact, 0, sizeof gContact);
    memset(gNear, 0, sizeof gNear);
    memset(gSkiffs, 0, sizeof gSkiffs);
    for (int i = 0; i < w->ncr; i++)
        if (w->cr[i].kind == K_SKIFF && w->cr[i].village) gSkiffs[w->cr[i].village - 1]++;
    for (int y = 0; y < w->h; y++)
        for (int x = 0; x < w->w; x++) {
            const FwTile *t = fw_ctile(w, x, y);
            int v = t->village;
            uint16_t *g;
            if (!v)
                continue;
            g = gTerr[v - 1];
            g[TE_TILES]++;
            if (t->building == BL_HUT) g[TE_HOUSES] += 1;
            else if (t->building == BL_HOUSE) g[TE_HOUSES] += 2;
            else if (t->building == BL_MANOR) g[TE_HOUSES] += 3;
            else if (t->building == BL_HALL) g[TE_HOUSES] += 4;
            else if (t->building == BL_KEEP) g[TE_HOUSES] += 7;
            if (t->building < BL_COUNT && gHas[v - 1][t->building] < 255) gHas[v - 1][t->building]++;
            if (t->terrain == T_FARM) g[TE_FARMS]++, g[TE_WET] = (uint16_t)(g[TE_WET] + (t->wet > 40));
            if (t->terrain == T_GRASS || t->terrain == T_SWAMP) g[TE_FERTILE]++;
            if (t->flags & TF_RIVER) g[TE_FERTILE] += 3;    /* river land is rich */
            if (t->terrain == T_FOREST) g[TE_FOREST]++;
            if (t->terrain == T_HILLS || t->terrain == T_MOUNTAIN || t->terrain == T_ROCK) g[TE_STONE]++;
            if (t->flags & (TF_ORE | TF_STAR)) g[TE_ORE]++;
            if (t->flags & TF_GOLD) g[TE_GOLD]++;
            if (t->flags & TF_STAR) g[TE_STAR]++;
            if (t->terrain == T_MOUNTAIN) g[TE_MOUNTAIN]++;
            if (t->fire) g[TE_BURNING]++;
            if (t->building == BL_DOCK || (x + 1 < w->w && fw_ctile(w, x + 1, y)->terrain == T_SHALLOW)) g[TE_SHORE]++;
        }
    /* kingdoms that meet: their towns are a walk apart */
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        for (int u = v + 1; u < FW_MAX_VILLAGES && w->vil[v].alive; u++)
            if (w->vil[u].alive && w->vil[u].kingdom != w->vil[v].kingdom) contact(w, v + 1, u + 1);
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        FwVillage *V = &w->vil[v];
        uint16_t *g = gTerr[v];
        uint16_t *J = gJobs[v];
        uint32_t r;
        int cap, eat, built;
        if (!V->alive)
            continue;
        r = fw_rand(w, (uint32_t)v, 0, 5);
        V->houses = g[TE_HOUSES];
        V->buildings = 0;
        for (int b = 0; b < 32 && b < BL_COUNT; b++)
            if (gHas[v][b]) V->buildings |= 1u << b;
        /* the place of worship the town really has (fire and wrath can take it) */
        if (V->temple && !gHas[v][V->temple])
            V->temple = gHas[v][BL_CATHEDRAL] ? BL_CATHEDRAL : gHas[v][BL_TEMPLE] ? BL_TEMPLE : gHas[v][BL_SHRINE] ? BL_SHRINE : 0;
        if (V->raided < 60000) V->raided = (uint16_t)(V->raided + 10 > 60000 ? 60000 : V->raided + 10);
        if (V->pop == 0) {
            abandon(w, v);
            continue;
        }
        /* conquest: a nearly empty town held by enemy soldiers changes hands */
        if (gOccupier[v] && V->pop <= 3 && gSoldiers[v] >= 3 && gSoldiers[v] > V->pop * 2 && V->kingdom &&
            gOccupier[v] != V->kingdom && w->kin[gOccupier[v] - 1].alive) {
            int old = V->kingdom;
            if (w->kin[old - 1].villages) w->kin[old - 1].villages--;
            if (w->kin[old - 1].capital == v + 1) w->kin[old - 1].capital = 0;
            V->kingdom = gOccupier[v];
            V->capital = 0;
            V->loyalty = 30;
            w->kin[V->kingdom - 1].villages++;
            chronicle(w, EV_CONQUER, 0, old, V->kingdom, V->cx, V->cy, (uint32_t)(v + 1));
            if (!w->kin[old - 1].villages && w->kin[old - 1].alive) kingdom_falls(w, old - 1, V->cx, V->cy);
        }
        /* work, then what it brings in */
        assign_jobs(w, v);
        {
            int farm = J[JOB_FARMER] < g[TE_FARMS] ? J[JOB_FARMER] : g[TE_FARMS];
            int boost = w->era == ERA_WONDERS ? 2 : 1, frost = w->era == ERA_FROST;
            /* farms feed most; fishers, foragers (the idle and the young) and wild land the rest */
            const FwRace *R = &fw_races[V->race % FW_RACES];
            int field = (farm * (frost ? 3 : 4) + (J[JOB_FARMER] - farm) * 2) * R->farm / 100;
            if (g[TE_FARMS]) field += field * g[TE_WET] / g[TE_FARMS] / 4;       /* after a good rain */
            field += field * (gHas[v][BL_MILL] ? 25 : 0) / 100 + (gHas[v][BL_BARN] ? 3 : 0);
            V->res[RES_FOOD] += 3 + field + g[TE_FERTILE] / 20 +
                                J[JOB_FISHER] * (gHas[v][BL_DOCK] || V->race == K_MER ? 4 : 3) * R->fish / 100 *
                                    (gHas[v][BL_FISHERY] ? 5 : 4) / 4 + J[JOB_NONE] / 2;
            V->res[RES_WOOD] += g[TE_FOREST] ? (J[JOB_WOODCUTTER] * (gHas[v][BL_LUMBER] ? 3 : 2) * R->wood / 100 + 1) * boost : 1;
            if (g[TE_STONE]) V->res[RES_STONE] += (J[JOB_MINER] * (gHas[v][BL_MINE] ? 2 : 1) * R->mine / 100 + 1) * boost;
            else V->res[RES_STONE] += (J[JOB_BUILDER] + J[JOB_MINER] + 2) / 2;   /* fieldstone, gathered */
            if (g[TE_ORE]) V->res[RES_IRON] += J[JOB_MINER] * (gHas[v][BL_MINE] ? 2 : 1) / 2 + (gHas[v][BL_MINE] ? 1 : 0);
            V->res[RES_GOLD] += g[TE_GOLD] * (J[JOB_MINER] ? 2 : 0) + J[JOB_TRADER] * (gHas[v][BL_MARKET] ? 2 : 1) +
                                (culture_has(w, V->culture, CT_MERCANTILE) ? 1 : 0);
            /* smiths make weapons and armour from iron and wood */
            for (int s = 0; s < J[JOB_SMITH] && gHas[v][BL_SMITHY]; s++) {
                if (V->res[RES_IRON] >= 2 && V->res[RES_WOOD] >= 1 && V->res[RES_WEAPONS] < 150) {
                    V->res[RES_IRON] -= 2;
                    V->res[RES_WOOD] -= 1;
                    V->res[RES_WEAPONS]++;
                } else if (V->res[RES_IRON] >= 3 && V->res[RES_ARMOR] < 150) {
                    V->res[RES_IRON] -= 3;
                    V->res[RES_ARMOR]++;
                }
            }
            /* priests keep the faith */
            if (V->patron && J[JOB_PRIEST])
                V->faith = (uint8_t)clampi(V->faith + 1 + (J[JOB_PRIEST] > 2), 0, 100);
            eat = V->pop * R->eat / 200;
            if (V->creed && (w->creed[V->creed - 1].doctrines & DO_ASCETIC)) eat = V->pop * R->eat / 300;
            V->res[RES_FOOD] -= eat;
            cap = gHas[v][BL_GRANARY] ? 1600 : 600;
            if (V->res[RES_FOOD] > cap) V->res[RES_FOOD] = cap;
            if (V->res[RES_FOOD] < 0) V->res[RES_FOOD] = 0;
            for (int k = RES_WOOD; k < RES_COUNT; k++)
                if (V->res[k] > 2000) V->res[k] = 2000;
        }
        /* homes: huts first, then houses, a hall for a town */
        cap = V->houses * 3 + 2;
        built = 0;
        if (V->race == K_OGRE) cap = V->houses * 3 / 2 + 3;      /* a house holds fewer of them */
        if (V->pop + 4 > cap && V->res[RES_WOOD] >= 4) {
            int x, y;
            if (site(w, v, r, BL_HUT, NULL, &x, &y)) {
                raise_building(w, x, y, BL_HUT);
                V->res[RES_WOOD] -= 4;
                built = 1;
            }
        } else if (g[TE_FARMS] * 2 < V->pop * fw_races[V->race % FW_RACES].farm / 100 + 2) {
            FwTile *t = field_site(w, v, r);
            if (t) {
                t->terrain = T_FARM;
                g[TE_FARMS]++;
                built = 1;
            }
        }
        for (int k = 0; k < 6 && !built; k++) {
            uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k);
            int rad = 5 + V->houses / 3;
            int x = V->cx + (int)(q % (uint32_t)(2 * rad + 1)) - rad, y = V->cy + (int)((q >> 8) % (uint32_t)(2 * rad + 1)) - rad;
            FwTile *t;
            if (!fw_in(w, x, y))
                continue;
            t = fw_tile(w, x, y);
            if (t->village != v + 1 || t->fire)
                continue;
            if (t->building == BL_HOUSE && V->pop >= 30 && gHas[v][BL_MANOR] * 4 < gHas[v][BL_HOUSE] && iabs(x - V->cx) + iabs(y - V->cy) <= 11 &&
                V->res[RES_WOOD] >= 60 && V->res[RES_STONE] >= 40 && site_free(w, x, y, BL_MANOR)) {
                raise_building(w, x, y, BL_MANOR);
                V->res[RES_WOOD] -= 40, V->res[RES_STONE] -= 20;
                built = 1;
            } else if (t->building == BL_HUT && V->res[RES_WOOD] >= 15 && V->pop > 6 && site_free(w, x, y, BL_HOUSE)) {
                raise_building(w, x, y, BL_HOUSE);
                V->res[RES_WOOD] -= 15;
                built = 1;
            } else if (t->building == BL_RUIN && V->res[RES_WOOD] >= 5) {
                /* built up again, or cleared away */
                t->building = BL_NONE;
                if (ground_for(w, x, y, V->race) && !(t->flags & TF_ROAD) && site_free(w, x, y, BL_HUT)) raise_building(w, x, y, BL_HUT);
                V->res[RES_WOOD] -= 5;
                built = 1;
            }
        }
        if (V->pop >= 25 && V->res[RES_STONE] >= 40) {
            FwTile *t = fw_tile(w, V->cx, V->cy);
            if (t->building == BL_HALL || t->building == BL_KEEP) {
                /* the hall of a capital, or of a very large town, grows into a keep */
                if (t->building == BL_HALL && (V->capital ? V->pop >= 45 : V->pop >= 75) && V->res[RES_STONE] >= 160 && V->res[RES_WOOD] >= 100 &&
                    site_free(w, V->cx, V->cy, BL_KEEP)) {
                    raise_building(w, V->cx, V->cy, BL_KEEP);
                    V->res[RES_STONE] -= 120, V->res[RES_WOOD] -= 60;
                }
            } else if (site_free(w, V->cx, V->cy, BL_HALL)) {
                raise_building(w, V->cx, V->cy, BL_HALL);
                V->res[RES_STONE] -= 40;
            }
        }
        if ((gHas[v][BL_HALL] || gHas[v][BL_KEEP]) && (r >> 9) % 4 == 0) plan_square(w, v);
        /* builders put up the town's works; more builders, more often */
        if ((r >> 10) % 8 < 2 + (unsigned)J[JOB_BUILDER] + (w->era == ERA_WONDERS ? 2 : 0)) {
            int b = build(w, v, r >> 3);
            if (b)
                fx(w, FX_BUILD, V->cx, V->cy, 1, 0, 0);
        }
        /* a child: traits from two parents, with the odd new one */
        if (fw_law(w, LAW_GROWTH) && V->res[RES_FOOD] > 30 && V->pop < cap && V->pop < fw_races[V->race % FW_RACES].most &&
            (r >> 16) % fw_races[V->race % FW_RACES].births == 0) {
            FwCreature *c = spawn(w, V->race, V->cx, V->cy);
            if (c) {
                const FwCreature *pa = gNSeen[v] >= 1 ? &w->cr[gSeen[v][0]] : NULL;
                const FwCreature *pb = gNSeen[v] >= 2 ? &w->cr[gSeen[v][1]] : NULL;
                uint16_t keep = TR_INHERITED;
                if (V->patron && EVO(V->patron - 1, FAM_LIFE, 1, 0))
                    keep |= TR_BLESSED;                   /* Birthright */
                c->traits = (uint16_t)((c->traits & TR_INHERITED) |
                                       (((pa ? pa->traits : 0) | (pb ? pb->traits : 0)) & ((r >> 3) | (r >> 13)) & keep));
                c->hp = (uint16_t)max_hp(c);
                person_born(w, c, pa, v + 1);
                V->pop++;
                V->res[RES_FOOD] -= 25;
            }
        }
        town_life(w, v, r, gSkiffs[v], gHas[v]);
        /* settlers leave a crowded town; by sea from the coast */
        if (V->pop * 90 >= (culture_has(w, V->culture, CT_NOMADIC) ? 12 : 16) * fw_races[V->race % FW_RACES].most && (r >> 20) % 12 == 0 && gNSeen[v] >= 3) {
            int reach = culture_has(w, V->culture, CT_NOMADIC) ? 84 : 68;
            int tx = clampi(V->cx + (int)((r >> 4) % (uint32_t)(2 * reach + 1)) - reach, 0, w->w - 1);
            int ty = clampi(V->cy + (int)((r >> 12) % (uint32_t)(2 * reach + 1)) - reach, 0, w->h - 1);
            /* somewhere they would like, if they know of it */
            for (int k = 0; k < 60 && !settle_here(w, tx, ty, V->race); k++) {
                uint32_t q = (uint32_t)fw_mix(r + 70 + (uint32_t)k);
                tx = clampi(V->cx + (int)(q % (uint32_t)(2 * reach + 1)) - reach, 0, w->w - 1);
                ty = clampi(V->cy + (int)((q >> 12) % (uint32_t)(2 * reach + 1)) - reach, 0, w->h - 1);
            }
            if (settle_here(w, tx, ty, V->race) && fw_walkable(w, tx, ty, V->race)) {
                for (int s = 0; s < 3 && s < gNSeen[v]; s++) {
                    FwCreature *c = &w->cr[gSeen[v][s]];
                    if (c->kind && AT_LEISURE(c->task) && !(c->flags & (CF_RULER | CF_PROPHET))) {
                        c->task = TASK_FOUND;
                        c->tx = (int16_t)tx;
                        c->ty = (int16_t)ty;
                        c->kingdom = V->kingdom;
                    }
                }
            } else if (V->pop >= 20 && V->res[RES_WOOD] >= 30 && !V->boats_out &&
                       (gHas[v][BL_DOCK] || culture_has(w, V->culture, CT_SEAFARING) || (r >> 6) % 3 == 0)) {
                /* the shore: a boat with up to four settlers */
                for (int k = 0; k < 24; k++) {
                    uint32_t q = (uint32_t)fw_mix(r + 100 + (uint32_t)k);
                    int x = V->cx + (int)(q % 17) - 8, y = V->cy + (int)((q >> 8) % 17) - 8;
                    FwCreature *b;
                    int took = 0;
                    if (!fw_in(w, x, y) || fw_ctile(w, x, y)->terrain != T_SHALLOW)
                        continue;
                    if (!(b = spawn(w, K_BOAT, x, y)))
                        break;
                    for (int s = 0; s < gNSeen[v] && took < 4; s++) {
                        FwCreature *c = &w->cr[gSeen[v][s]];
                        if (c->kind && c->village == v + 1 && !c->strain && !(c->flags & (CF_RULER | CF_PROPHET))) {
                            if (c->clan && w->clan[c->clan - 1].members) w->clan[c->clan - 1].members--;
                            kill(w, c);       /* aboard: they leave the town */
                            w->stats_dead--;
                            took++;
                        }
                    }
                    b->carry = (uint8_t)took;
                    b->carry_kind = V->race;
                    b->kingdom = V->kingdom;
                    b->level = V->culture;    /* the settlers' culture sails with them */
                    b->tx = (int16_t)((q >> 16) % (uint32_t)w->w);
                    b->ty = (int16_t)((q >> 4) % (uint32_t)w->h);
                    V->res[RES_WOOD] -= 30;
                    V->boats_out = 1;
                    if ((r >> 24) % 6 == 0) chronicle(w, EV_BOAT, 0, v + 1, 0, x, y, 0);      /* not every sail is news */
                    break;
                }
            }
        }
        if (V->boats_out && (r >> 8) % 50 == 0)
            V->boats_out = 0;
        /* a road towards the capital */
        if (V->kingdom && !V->capital && w->kin[V->kingdom - 1].capital) {
            const FwVillage *C = &w->vil[w->kin[V->kingdom - 1].capital - 1];
            if (C->alive && dist(C->cx, C->cy, V->cx, V->cy) < 90)
                road_step(w, v, w->kin[V->kingdom - 1].capital - 1);
        }
        /* faith: it fades without a place of worship; the troubled pray */
        if (V->faith && !V->temple && (r >> 28) % 15 == 0 && !--V->faith)
            V->patron = 0, V->creed = 0;
        /* a town whose god changed leaves its old creed for the new god's */
        if (V->creed && (!w->creed[V->creed - 1].alive || w->creed[V->creed - 1].god != V->patron))
            V->creed = V->patron ? (uint8_t)creed_of_god(w, V->patron, V->cx, V->cy) : 0;
        /* a devout town with a shrine and no creed founds one, or joins its god's */
        if (V->patron && !V->creed && V->temple && V->faith >= 60) {
            int k = creed_of_god(w, V->patron, V->cx, V->cy);
            if (k && dist(V->cx, V->cy, w->vil[w->creed[k - 1].holy ? w->creed[k - 1].holy - 1 : v].cx,
                          w->vil[w->creed[k - 1].holy ? w->creed[k - 1].holy - 1 : v].cy) > 80 && (r >> 4) % 3 == 0)
                k = 0;                   /* too far from the faith's heart: something new */
            join_creed(w, v, k ? k : new_creed(w, V->patron, v + 1, 0));
        }
        /* priests go out as missionaries */
        if (V->creed && J[JOB_PRIEST] >= 2 && (r >> 6) % (w->era == ERA_FAITH ? 15 : 30) == 0 && gNSeen[v]) {
            int best = -1, bd = 60;
            const FwCreed *C = &w->creed[V->creed - 1];
            for (int u = 0; u < FW_MAX_VILLAGES; u++) {
                const FwVillage *U = &w->vil[u];
                int d;
                if (!U->alive || u == v || U->creed == V->creed)
                    continue;
                if (U->kingdom && V->kingdom && U->kingdom != V->kingdom &&
                    w->rel[U->kingdom - 1][V->kingdom - 1] == 1 && !(C->doctrines & DO_ZEALOUS))
                    continue;
                d = dist(U->cx, U->cy, V->cx, V->cy);
                if (d < bd) {
                    bd = d;
                    best = u;
                }
            }
            for (int s = 0; best >= 0 && s < gNSeen[v]; s++) {
                FwCreature *c = &w->cr[gSeen[v][s]];
                if (c->job == JOB_PRIEST && AT_LEISURE(c->task)) {
                    c->task = TASK_MISSION;
                    c->flags |= CF_MISSION;
                    c->creed = V->creed;
                    c->tx = w->vil[best].cx;
                    c->ty = w->vil[best].cy;
                    break;
                }
            }
        }
        /* a town far from its culture's heart grows its own ways */
        if (V->culture && (r >> 14) % 3000 == 0 && w->cul[V->culture - 1].towns >= 4) {
            const FwCulture *C = &w->cul[V->culture - 1];
            const FwVillage *O = C->origin ? &w->vil[C->origin - 1] : NULL;
            if (O && O != V && w->tick - C->founded > 3000 && (!O->alive || dist(O->cx, O->cy, V->cx, V->cy) > 70)) {
                int nc = new_culture(w, V->race, V->culture, v + 1);
                if (nc && nc != V->culture) {
                    V->culture = (uint8_t)nc;
                    V->language = w->cul[nc - 1].language;
                }
            }
        }
        /* unrest: hungry, sick, raided, at odds with its rulers' creed */
        {
            int want = 10 + (V->res[RES_FOOD] < 10 ? 30 : 0) + (gSick[v] > 2 ? 15 : 0) + (V->raided < 500 ? 15 : 0) +
                       (V->kingdom && w->kin[V->kingdom - 1].creed && V->creed != w->kin[V->kingdom - 1].creed ? 15 : 0) +
                       (V->loyalty < 40 ? 20 : 0) + (w->era == ERA_CHAOS ? 20 : 0) - (V->temple ? 10 : 0);
            V->unrest = (uint8_t)clampi(V->unrest + (want - V->unrest) / 8, 0, 100);
        }
        prayers(w, v, r);
        if ((r >> 3) % 300 == 0)
            forge_legend(w, v, r);
        /* soldiers re-arm as the town's smiths get better */
        if ((r >> 7) % 20 == 0)
            for (int s = 0; s < gNSeen[v]; s++)
                if (w->cr[gSeen[v][s]].job == JOB_SOLDIER) equip(w, &w->cr[gSeen[v][s]]);
        /* a market sends caravans to the capital */
        if (gHas[v][BL_MARKET] && V->kingdom && w->kin[V->kingdom - 1].capital && w->kin[V->kingdom - 1].capital != v + 1 &&
            (r >> 9) % 40 == 0) {
            const FwVillage *C = &w->vil[w->kin[V->kingdom - 1].capital - 1];
            FwCreature *cv = spawn(w, K_CARAVAN, V->cx, V->cy);
            if (cv) {
                cv->tx = C->cx;
                cv->ty = C->cy;
                cv->carry = (uint8_t)(10 + J[JOB_TRADER] * 3 + (culture_has(w, V->culture, CT_MERCANTILE) ? 10 : 0));
                cv->parent = (uint32_t)(v + 1);
            }
        }
        /* deep mines wake what sleeps in the mountain */
        if (gHas[v][BL_MINE] && g[TE_MOUNTAIN] >= 4 && fw_law(w, LAW_MONSTERS) && (uint32_t)fw_mix(r ^ 0x5a) % 6000 == 0) {
            FwCreature *gl = spawn(w, K_GOLEM, V->cx + 6, V->cy + 6);
            if (gl) chronicle(w, EV_MONSTER, 0, 0, 0, gl->x, gl->y, gl->id);
        }
        /* a crowded town breeds a plague of its own now and then */
        if (fw_law(w, LAW_PLAGUES) && V->pop >= 40 && gNSeen[v] && active_strains(w) < 4 &&
            (uint32_t)fw_mix(r ^ 0x77) % (w->era == ERA_PLAGUES ? 15000u : 60000u) == 0) {
            int s = new_strain(w, 0, -1, r);
            if (s) {
                infect(w, &w->cr[gSeen[v][0]], s);
                chronicle(w, EV_STRAIN, 0, s, (uint16_t)(v + 1), V->cx, V->cy, 0);
            }
        }
    }
    /* territory: around each town; land already claimed stays its own */
    for (int i = 0; i < w->w * w->h; i++) {
        int v = w->tiles[i].village;
        if (v && !w->vil[v - 1].alive)
            w->tiles[i].village = 0;
    }
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        FwVillage *V = &w->vil[v];
        int rad;
        if (!V->alive)
            continue;
        rad = clampi(6 + V->houses / 3, 6, 13);
        if (V->houses > 21) rad = clampi(13 + (V->houses - 21) / 4, 13, 17);          /* a city's fields lie beyond its wall */
        for (int dy = -rad; dy <= rad; dy++)
            for (int dx = -rad; dx <= rad; dx++) {
                int x = V->cx + dx, y = V->cy + dy;
                FwTile *t;
                if (!fw_in(w, x, y) || dx * dx + dy * dy > rad * rad)
                    continue;
                t = fw_tile(w, x, y);
                if (!t->village && !beside_another(w, x, y, v + 1) && (!is_water(t->terrain) || (V->race == K_MER && t->terrain == T_SHALLOW)))
                    t->village = (uint16_t)(v + 1);
                /* holy ground round a temple */
                if (V->temple >= BL_TEMPLE && dx * dx + dy * dy <= 9)
                    t->flags |= TF_HOLY;
            }
    }
}

/* --- kingdoms and faith, every fiftieth tick --- */

static void count_societies(FwWorld *w)
{
    for (int k = 0; k < FW_MAX_CULTURES; k++) w->cul[k].pop = 0, w->cul[k].towns = 0;
    for (int k = 0; k < FW_MAX_LANGUAGES; k++) w->lang[k].speakers = 0;
    for (int k = 0; k < FW_MAX_CREEDS; k++) w->creed[k].followers = 0, w->creed[k].towns = 0, w->creed[k].temples = 0;
    for (int k = 0; k < FW_MAX_CLANS; k++) w->clan[k].members = 0;
    for (int i = 0; i < w->ncr; i++) {
        const FwCreature *c = &w->cr[i];
        if (!FW_IS_PERSON(c->kind))
            continue;
        if (c->culture) {
            w->cul[c->culture - 1].pop++;
            if (w->cul[c->culture - 1].language) w->lang[w->cul[c->culture - 1].language - 1].speakers++;
        }
        if (c->creed) w->creed[c->creed - 1].followers++;
        if (c->clan) w->clan[c->clan - 1].members++;
    }
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        const FwVillage *V = &w->vil[v];
        if (!V->alive)
            continue;
        if (V->culture) w->cul[V->culture - 1].towns++;
        if (V->creed) {
            w->creed[V->creed - 1].towns++;
            if (V->temple >= BL_TEMPLE) w->creed[V->creed - 1].temples++;
        }
    }
    /* the dead: a culture, language, creed or clan with no one left fades away */
    for (int k = 0; k < FW_MAX_CULTURES; k++)
        if (w->cul[k].alive && !w->cul[k].pop && !w->cul[k].towns && w->tick - w->cul[k].founded > 500) w->cul[k].alive = 0;
    for (int k = 0; k < FW_MAX_LANGUAGES; k++)
        if (w->lang[k].alive && !w->lang[k].speakers && w->tick - w->lang[k].founded > 500) {
            int used = 0;
            for (int c = 0; c < FW_MAX_CULTURES && !used; c++)
                used = w->cul[c].alive && w->cul[c].language == k + 1;
            if (!used) w->lang[k].alive = 0;
        }
    for (int k = 0; k < FW_MAX_CREEDS; k++)
        if (w->creed[k].alive && !w->creed[k].towns && !w->creed[k].followers) w->creed[k].alive = 0;
    for (int k = 0; k < FW_MAX_CLANS; k++)
        if (w->clan[k].alive && !w->clan[k].members && w->tick - w->clan[k].founded > 200) w->clan[k].alive = 0;
}

/* the kingdom's ruler dies: the eldest of the ruling clan takes the throne,
   or a new dynasty begins */
static void succession(FwWorld *w, int k)
{
    FwKingdom *K = &w->kin[k];
    uint32_t pick = 0;
    int age = -1, same = 0, ancestral = K->creed && (w->creed[K->creed - 1].doctrines & DO_ANCESTRAL);
    for (int i = 0; i < w->ncr; i++) {
        const FwCreature *c = &w->cr[i];
        int s, in_clan;
        if (!FW_IS_PERSON(c->kind) || !c->village || w->vil[c->village - 1].kingdom != k + 1 || c->age < 16)
            continue;
        in_clan = K->clan && c->clan == K->clan;
        /* the ruling clan first (strongly so under an ancestral creed), then the capital's eldest */
        s = c->age + (in_clan ? (ancestral ? 400 : 120) : 0) + (c->village == K->capital ? 30 : 0) +
            ((c->traits & TR_AMBITIOUS) ? 20 : 0) + c->level * 4;
        if (s > age) {
            age = s;
            pick = c->id;
            same = in_clan;
        }
    }
    if (pick) {
        FwCreature *nk = live(w, pick);
        K->king = pick;
        nk->flags |= CF_RULER;
        if (!same && nk->clan) {
            K->clan = nk->clan;
            w->clan[nk->clan - 1].kingdom = (uint16_t)(k + 1);
            chronicle(w, EV_DYNASTY, 0, k + 1, nk->clan, 0, 0, pick);
        } else {
            chronicle(w, EV_KING, 0, k + 1, 0, 0, 0, pick);
        }
        if (nk->clan) w->clan[nk->clan - 1].prestige += 10;
    }
}

/* peace, and with it a truce that no one breaks for two days. Those who
   only came to help go home as well */
static void make_peace(FwWorld *w, int a, int b)
{
    int pa = w->kin[a].alliance, pb = w->kin[b].alliance;
    chronicle(w, EV_PEACE, 0, a + 1, b + 1, 0, 0, 0);
    for (int i = 0; i < FW_MAX_KINGDOMS; i++)
        for (int j = 0; j < FW_MAX_KINGDOMS; j++)
            if (w->rel[i][j] == 1 && (i == a || (pa && w->kin[i].alliance == pa)) && (j == b || (pb && w->kin[j].alliance == pb)))
                w->rel[i][j] = w->rel[j][i] = FW_TRUCE;
}

void kingdoms(FwWorld *w)
{
    count_societies(w);
    for (int k = 0; k < FW_MAX_KINGDOMS; k++) {
        FwKingdom *K = &w->kin[k];
        uint32_t r;
        const FwCreature *king;
        if (!K->alive)
            continue;
        r = fw_rand(w, (uint32_t)k, 0, 11);
        K->pop = 0;
        /* a capital, if it lost its own */
        if (!K->capital || !w->vil[K->capital - 1].alive || w->vil[K->capital - 1].kingdom != k + 1) {
            int best = 0;
            for (int v = 0; v < FW_MAX_VILLAGES; v++)
                if (w->vil[v].alive && w->vil[v].kingdom == k + 1 &&
                    (!best || w->vil[v].pop > w->vil[best - 1].pop))
                    best = v + 1;
            K->capital = (uint16_t)best;
            for (int v = 0; v < FW_MAX_VILLAGES; v++)
                if (w->vil[v].kingdom == k + 1)
                    w->vil[v].capital = (uint8_t)(v + 1 == best);
            if (!best) {
                kingdom_falls(w, k, 0, 0);
                continue;
            }
        }
        /* its culture and creed are its capital's */
        K->culture = w->vil[K->capital - 1].culture;
        K->creed = w->vil[K->capital - 1].creed;
        /* a ruler: succession keeps a dynasty when it can */
        king = K->king ? fw_find(w, K->king) : NULL;
        if (king && (!king->kind || !king->village || w->vil[king->village - 1].kingdom != k + 1))
            king = NULL;
        if (!king)
            succession(w, k);
        king = K->king ? fw_find(w, K->king) : NULL;
        for (int v = 0; v < FW_MAX_VILLAGES; v++)
            if (w->vil[v].alive && w->vil[v].kingdom == k + 1)
                K->pop += w->vil[v].pop;
        /* diplomacy with the kingdoms it meets */
        for (int j = 0; j < FW_MAX_KINGDOMS; j++) {
            FwKingdom *J = &w->kin[j];
            uint32_t q;
            if (j == k || !J->alive)
                continue;
            q = (uint32_t)fw_mix(r + (uint32_t)j * 77);
            if (w->rel[k][j] >= 10) {
                /* a truce runs its days, then it is peace like any other */
                if (k < j) w->rel[k][j] = w->rel[j][k] = (uint8_t)(w->rel[k][j] == 10 ? (q % 4 == 0 && fw_race_like[K->race % FW_RACES][J->race % FW_RACES] >= 0 ? 2 : 0) : w->rel[k][j] - 1);   /* or it was the beginning of a friendship */
                continue;
            }
            /* wars end: the sooner where the two are not even neighbours */
            if (w->rel[k][j] == 1 && w->war_ticks[k] > 1500 && q % (gContact[k][j] ? 40 : 10) == 0) {
                make_peace(w, k, j);
                continue;
            }
            if (!gContact[k][j] || !fw_law(w, LAW_WAR))
                continue;
            if (w->rel[k][j] == 0) {
                int chance = (K->race != J->race ? 12 : 4) - 5 * fw_race_like[K->race % FW_RACES][J->race % FW_RACES] + (king && (king->traits & TR_GREEDY) ? 10 : 0) -
                             (king && (king->traits & TR_PEACEFUL) ? 8 : 0) +
                             (culture_has(w, K->culture, CT_MARTIAL) ? 6 : 0) +
                             (culture_has(w, K->culture, CT_XENOPHOBIC) && K->race != J->race ? 10 : 0) +
                             (K->creed && J->creed && K->creed == J->creed ? -8 : 0) +
                             (K->creed && (w->creed[K->creed - 1].doctrines & DO_PACIFIST) ? -10 : 0) +
                             (K->alliance && K->alliance == J->alliance ? -50 : 0) +
                             (w->era == ERA_EMBERS ? 8 : 0);
                /* peoples who dislike each other and live close: warnings, then war */
                int like = fw_race_like[K->race % FW_RACES][J->race % FW_RACES];
                if (like < 0 && gNear[k][j] > 6) {
                    chance += -like * (gNear[k][j] - 6) / 3;
                    if ((q >> 12) % 24 == 0) {
                        const FwVillage *C = K->capital ? &w->vil[K->capital - 1] : NULL;
                        chronicle(w, EV_BORDER, 0, k + 1, j + 1, C ? C->cx : 0, C ? C->cy : 0, 0);
                    }
                }
                if (w->tick - w->pan.start < 2400 && chance > 0) chance = (chance + 3) / 4;       /* they have only just met */
                if ((int)(q % 400) < chance) {
                    w->rel[k][j] = w->rel[j][k] = 1;
                    w->stats_wars++;
                    chronicle(w, EV_WAR, 0, k + 1, j + 1, 0, 0, 0);
                }
            }
        }
        {
            int at_war = 0;
            for (int j = 0; j < FW_MAX_KINGDOMS; j++)
                at_war |= w->kin[j].alive && w->rel[k][j] == 1;
            w->war_ticks[k] = at_war ? (uint16_t)(w->war_ticks[k] + 50 > 60000 ? 60000 : w->war_ticks[k] + 50) : 0;
        }
        /* loyalty: far from the capital, long wars, hunger and unrest wear it down */
        if (K->capital) {
            const FwVillage *C = &w->vil[K->capital - 1];
            for (int v = 0; v < FW_MAX_VILLAGES; v++) {
                FwVillage *V = &w->vil[v];
                int d, loss;
                if (!V->alive || V->kingdom != k + 1 || V->capital)
                    continue;
                d = dist(V->cx, V->cy, C->cx, C->cy);
                loss = d / 40 + (w->war_ticks[k] > 3000) + (V->res[RES_FOOD] < 10) - (K->villages < 4) + V->unrest / 30 +
                       (V->culture != K->culture) - (V->creed && V->creed == K->creed);
                V->loyalty = (uint8_t)clampi(V->loyalty - loss + (d < 30), 0, 100);
            }
        }
    }
    /* charity: towns of a charitable creed feed their hungry brethren */
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        FwVillage *V = &w->vil[v];
        if (!V->alive || !V->creed || V->res[RES_FOOD] >= 20 || !(w->creed[V->creed - 1].doctrines & DO_CHARITY))
            continue;
        for (int u = 0; u < FW_MAX_VILLAGES; u++) {
            FwVillage *U = &w->vil[u];
            if (U->alive && U->creed == V->creed && U->res[RES_FOOD] > 200 && dist(U->cx, U->cy, V->cx, V->cy) < 60) {
                U->res[RES_FOOD] -= 60;
                V->res[RES_FOOD] += 60;
                break;
            }
        }
    }
    /* big creeds split (holy towns far apart, a restless faith) */
    for (int k = 0; k < FW_MAX_CREEDS; k++) {
        FwCreed *C = &w->creed[k];
        uint32_t q;
        if (!C->alive || C->towns < 8 || w->tick - C->founded < 4000 || !C->holy || !w->vil[C->holy - 1].alive)
            continue;
        q = fw_rand(w, (uint32_t)k, 0, 0x35);
        if (q % 60 == 0) {
            const FwVillage *H = &w->vil[C->holy - 1];
            int far = -1, fd = 0;
            for (int v = 0; v < FW_MAX_VILLAGES; v++)
                if (w->vil[v].alive && w->vil[v].creed == k + 1 && dist(w->vil[v].cx, w->vil[v].cy, H->cx, H->cy) > fd) {
                    fd = dist(w->vil[v].cx, w->vil[v].cy, H->cx, H->cy);
                    far = v;
                }
            if (far >= 0 && fd > 50) {
                int nk = new_creed(w, C->god, far + 1, k + 1);
                if (nk)
                    for (int v = 0; v < FW_MAX_VILLAGES; v++)
                        if (w->vil[v].alive && w->vil[v].creed == k + 1 &&
                            dist(w->vil[v].cx, w->vil[v].cy, w->vil[far].cx, w->vil[far].cy) < 25)
                            w->vil[v].creed = (uint8_t)nk;
            }
        }
    }
    /* faith: worshippers are a god's strength; temples multiply it */
    for (int g = 0; g < FW_MAX_GODS; g++)
        w->god[g].followers = 0;
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        FwVillage *V = &w->vil[v];
        FwGod *G;
        int lean, mult;
        if (!V->alive || !V->patron)
            continue;
        G = &w->god[V->patron - 1];
        G->followers++;
        lean = leaning(V->race, aspect(w, V->patron - 1));
        mult = V->temple == BL_CATHEDRAL ? 4 : V->temple == BL_TEMPLE ? 3 : V->temple == BL_SHRINE ? 2 : 1;
        {
            /* about one Grace in seven fiftieths for a faithful town of forty with a shrine */
            uint32_t num = (uint32_t)(V->pop * V->faith * mult * lean) * (w->era == ERA_FAITH ? 2u : 1u);
            G->grace += (int32_t)(num / 100000 + (fw_rand(w, (uint32_t)v, 0, 0x37) % 100000 < num % 100000));
        }
        if (EVO(V->patron - 1, FAM_LIFE, 2, 0) && gBlessed[v]) {         /* Prophets */
            G->grace += gBlessed[v] / 2 < 4 ? gBlessed[v] / 2 : 4 + gBlessed[v] / 16;    /* the blessed have blessed children: it levels off */
            V->faith = (uint8_t)clampi(V->faith + 1, 0, 100);
        }
        if (V->creed && (w->creed[V->creed - 1].doctrines & DO_APOCALYPTIC))
            G->dread += fw_rand(w, (uint32_t)v, 0, 0x38) % 400 < V->pop;   /* they worship in fear too */
    }
    /* Ascension: a god who holds most of the world long enough wins */
    if (w->mode == FW_ASCENSION && !w->winner && !w->pan.over) {
        int nv = 0;
        for (int v = 0; v < FW_MAX_VILLAGES; v++)
            nv += w->vil[v].alive;
        int gods = 0, share;
        for (int g = 0; g < FW_MAX_GODS; g++) gods += w->pan.god[g].joined;
        share = gods == 2 ? FW_ASCEND_SHARE_TWO : FW_ASCEND_SHARE;
        for (int g = 0; g < FW_MAX_GODS; g++) {
            FwGod *G = &w->god[g];
            /* not in the first half of a match: there is time yet to turn it */
            if (G->alive && nv && G->followers >= FW_ASCEND_MIN && G->followers * 100 >= (uint32_t)(nv * share) &&
                (!w->pan.length || w->tick - w->pan.start >= w->pan.length / 2)) {
                if (!G->ascend) chronicle(w, EV_ASCENDING, g, (int)G->followers, nv, 0, 0, 0);
                G->ascend += 50;
                if (G->ascend >= FW_ASCEND_TICKS) {
                    w->winner = (uint8_t)(g + 1);
                    chronicle(w, EV_ASCEND, g, (int)G->followers, nv, 0, 0, 0);
                    fx(w, FX_EVOLVE, w->w / 2, w->h / 2, 255, FAM_COUNT, g);
                }
            } else {
                G->ascend = 0;
            }
        }
    }
}

/* towers shoot at enemies in reach; walls hold them */
void towers(FwWorld *w)
{
    for (int y = 0; y < w->h; y++)
        for (int x = 0; x < w->w; x++) {
            FwTile *t = fw_tile(w, x, y);
            FwCreature probe;
            int e;
            if (t->building != BL_TOWER || !t->village)
                continue;
            memset(&probe, 0, sizeof probe);
            probe.kind = w->vil[t->village - 1].race;
            probe.village = t->village;
            probe.x = (int16_t)x;
            probe.y = (int16_t)y;
            e = nearest_enemy(w, &probe, 7);
            if (e >= 0 && w->cr[e].kind) {
                hurt(w, &w->cr[e], 14);
                fx(w, FX_SPARK, x, y, 1, w->cr[e].x, w->cr[e].y);
            }
        }
}
