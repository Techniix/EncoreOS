/*
 * Firmament: what the peoples are like, how a town is laid out, and what
 * people do all day (sim.h).
 *
 *   - eight peoples, each with its own appetite, pace, working day, hours
 *     of sleep and taste for company;
 *   - town planning: every building has the room its picture takes, so
 *     that none stands on another; a square before the hall is kept free;
 *     one of each public building to a town, more only as it grows and
 *     then in another quarter; fields lie together in blocks;
 *   - days: people go to their work, work there, carry what they made to
 *     where it is kept, rest, meet by the fire or at the tavern in the
 *     evening, and sleep at home; children play; the Grimlings' day is
 *     the others' night;
 *   - fishing boats that go out from a dock and come home full.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "simint.h"

#include <string.h>

/* eat farm wood mine fish | births most vigour | diligence company play | steadfast | sleep wake */
const FwRace fw_races[FW_RACES] = {
    { 100, 100, 100, 100, 100, 3, 90, 100, 5, 5, 5, 100, 760, 1080, "" },
    { 100, 115, 100, 100, 100, 3, 90, 100, 5, 5, 5, 100, 780, 1080, "Early to rise, busy until dusk, and a neighbour to everyone." },
    { 80, 90, 130, 50, 100, 5, 72, 105, 4, 4, 3, 180, 830, 1040, "Unhurried. They sit in the shade, sing in the evening and sleep little." },
    { 110, 80, 90, 170, 50, 4, 80, 90, 9, 7, 1, 150, 800, 1050, "They work until it is finished, then go to the tavern together." },
    { 90, 75, 100, 90, 90, 2, 105, 110, 2, 6, 9, 65, 180, 470, "Quick, loud and never still. They sleep through the noon." },
    { 125, 60, 115, 115, 80, 3, 88, 100, 4, 7, 7, 95, 790, 1060, "They work hard for short whiles and wrestle in between." },
    { 250, 70, 190, 160, 70, 8, 34, 85, 6, 3, 0, 85, 720, 1110, "One tree, one nap. Supper takes the whole evening." },
    { 75, 80, 80, 70, 120, 6, 54, 115, 5, 4, 6, 110, 830, 1020, "They work in the mornings and ride the wind until it is dark." },
    { 90, 45, 60, 20, 240, 4, 74, 75, 5, 6, 6, 120, 770, 1070, "In and out of the water all day. They sing to the tide at dusk." },
};

/*            -  Folk Sylv Stou Grim Orc Ogre Sky Mer */
const int8_t fw_race_like[FW_RACES][FW_RACES] = {
    { 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    /* Folk   */ { 0, 2, 0, 1, -1, 0, -1, 0, 2 },
    /* Sylvan */ { 0, 0, 2, -1, -1, -2, 0, 2, 1 },
    /* Stout  */ { 0, 1, -1, 2, -2, 0, 1, 0, -1 },
    /* Grim   */ { 0, -1, -1, -2, 1, 1, 0, -1, -1 },
    /* Orc    */ { 0, 0, -2, 0, 1, 1, 1, 0, -1 },
    /* Ogre   */ { 0, -1, 0, 1, 0, 1, 2, -2, 0 },
    /* Sky    */ { 0, 0, 2, 0, -1, 0, -2, 2, 1 },
    /* Mer    */ { 0, 2, 1, -1, -1, -1, 0, 1, 2 },
};

/* ------------------------------------------------------------- the ground */

/* the room each building takes on the screen, in sixteenths of a tile from
   the middle of its foot: to the left, to the right, and up. Homes: the
   largest of all the peoples' */
static const struct { uint8_t l, r, up; } kRoom[BL_COUNT] = {
    [BL_HUT] = { 15, 17, 26 }, [BL_HOUSE] = { 21, 21, 26 }, [BL_HALL] = { 27, 32, 44 }, [BL_TOWER] = { 10, 11, 36 },
    [BL_TUMOR] = { 10, 10, 10 }, [BL_SHRINE] = { 9, 10, 18 }, [BL_TEMPLE] = { 18, 25, 26 }, [BL_CATHEDRAL] = { 20, 22, 38 },
    [BL_GRANARY] = { 12, 13, 26 }, [BL_MINE] = { 17, 17, 18 }, [BL_LUMBER] = { 17, 19, 16 }, [BL_SMITHY] = { 16, 19, 26 },
    [BL_BARRACKS] = { 21, 25, 24 }, [BL_MARKET] = { 19, 20, 16 }, [BL_DOCK] = { 19, 20, 12 }, [BL_LIBRARY] = { 17, 19, 23 },
    [BL_WALL] = { 7, 7, 8 }, [BL_MILL] = { 18, 19, 36 }, [BL_BARN] = { 20, 22, 24 }, [BL_WELL] = { 9, 10, 16 },
    [BL_TAVERN] = { 20, 24, 28 }, [BL_FISHERY] = { 19, 22, 20 }, [BL_HEALER] = { 16, 18, 24 }, [BL_MONUMENT] = { 11, 11, 26 },
    [BL_SCAFFOLD] = { 21, 21, 46 }, [BL_WONDER] = { 21, 21, 46 },
};
#define REACH 4      /* no building's room goes further than this many tiles */

static int clash(int ax, int ay, int a, int bx, int by, int b)
{
    int dx = (bx - ax) * 16, dy = (by - ay) * 16;
    if (dx >= 0 ? kRoom[a].r + kRoom[b].l <= dx : kRoom[a].l + kRoom[b].r <= -dx)
        return 0;
    /* the one in front may hide a fifth of the other's height, as things do */
    return dy >= 0 ? dy < kRoom[b].up * 4 / 5 + 3 : -dy < kRoom[a].up * 4 / 5 + 3;
}

int site_free(const FwWorld *w, int x, int y, int building)
{
    /* a home may grow: it is given a house's room from the start */
    int b = building == BL_HUT ? BL_HOUSE : building;
    for (int dy = -REACH; dy <= REACH; dy++)
        for (int dx = -REACH; dx <= REACH; dx++) {
            const FwTile *t;
            int o;
            if ((!dx && !dy) || !fw_in(w, x + dx, y + dy))
                continue;
            t = fw_ctile(w, x + dx, y + dy);
            o = t->building == BL_HUT ? BL_HOUSE : t->building;
            if (o && o != BL_RUIN && !(o == BL_WALL && b == BL_WALL) && clash(x, y, b, x + dx, y + dy, o))
                return 0;
            /* nor on a road's edge */
            if ((t->flags & TF_ROAD) && !dy && iabs(dx) <= 1 && b != BL_WALL && b != BL_WELL)
                return 0;
        }
    for (int i = 0; i < FW_MAX_WARDS; i++) {
        const FwWard *W = &w->pan.ward[i];
        if (W->alive && iabs(W->x - x) <= REACH && iabs(W->y - y) <= REACH && clash(x, y, b, W->x, W->y, BL_SHRINE))
            return 0;
    }
    for (int i = 0; i < FW_MAX_SEALS; i++)
        if (w->pan.seal[i].alive && iabs(w->pan.seal[i].x - x) <= 3 && iabs(w->pan.seal[i].y - y) <= 3)
            return 0;
    for (int i = 0; i < FW_MAX_RIFTS; i++)
        if (w->pan.rift[i].alive && iabs(w->pan.rift[i].x - x) <= 4 && iabs(w->pan.rift[i].y - y) <= 3)
            return 0;
    return 1;
}

/* room for something great where there is none: the place with the fewest
   homes in the way, which are given up for it. 1: it was found and cleared */
int make_room(FwWorld *w, int v, uint32_t r, int building, int *ox, int *oy)
{
    const FwVillage *V = &w->vil[v];
    int best = 6, bx = -1, by = -1;
    for (int pass = 0; pass < 2; pass++)
        for (int k = 0; k < (pass ? 1 : 300); k++) {
            uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k * 59);
            int x = pass ? bx : V->cx + (int)(q % 21) - 10, y = pass ? by : V->cy + (int)((q >> 8) % 21) - 10, n = 0, bad = 0;
            const FwTile *t;
            if (!fw_in(w, x, y) || (!pass && clash(x, y, building, V->cx, V->cy, BL_HALL)))
                continue;
            t = fw_ctile(w, x, y);
            if (t->village != v + 1 || is_water(t->terrain) || t->terrain == T_LAVA || (t->flags & (TF_ROAD | TF_RIVER)) || !ground_for(w, x, y, V->race))
                continue;
            for (int dy = -REACH; dy <= REACH && !bad; dy++)
                for (int dx = -REACH; dx <= REACH; dx++) {
                    FwTile *o;
                    if (!fw_in(w, x + dx, y + dy) || !(o = fw_tile(w, x + dx, y + dy))->building || o->building == BL_RUIN ||
                        ((dx || dy) && !clash(x, y, building, x + dx, y + dy, o->building == BL_HUT ? BL_HOUSE : o->building)))
                        continue;
                    if (o->building == BL_HUT || o->building == BL_HOUSE || o->building == BL_WALL || o->building == BL_TOWER) {
                        n++;
                        if (pass) o->building = BL_NONE;
                    } else {
                        bad = 1;
                        break;
                    }
                }
            for (int i = 0; i < FW_MAX_WARDS && !bad; i++)
                bad = w->pan.ward[i].alive && iabs(w->pan.ward[i].x - x) <= REACH && iabs(w->pan.ward[i].y - y) <= REACH &&
                      clash(x, y, building, w->pan.ward[i].x, w->pan.ward[i].y, BL_SHRINE);
            if (!pass && !bad && n < best) best = n, bx = x, by = y;
            if (pass) {
                *ox = x, *oy = y;
                return 1;
            }
        }
    return 0;
}

int under_building(const FwWorld *w, int x, int y)
{
    for (int dy = 0; dy <= REACH; dy++)
        for (int dx = -2; dx <= 2; dx++) {
            int b;
            if (!fw_in(w, x + dx, y + dy))
                continue;
            b = fw_ctile(w, x + dx, y + dy)->building;
            if (!b || b == BL_WALL)
                continue;
            /* the tile's middle against the building's room */
            if (dy * 16 < kRoom[b].up - 4 && (dx <= 0 ? kRoom[b].r > -dx * 16 - 4 : kRoom[b].l > dx * 16 - 4))
                return 1;
        }
    return 0;
}

/* put it up: what grew there goes, and rubble under it */
void raise_building(FwWorld *w, int x, int y, int building)
{
    for (int dy = -REACH; dy <= 0; dy++)
        for (int dx = -2; dx <= 2; dx++) {
            FwTile *t;
            if (!fw_in(w, x + dx, y + dy))
                continue;
            t = fw_tile(w, x + dx, y + dy);
            if (-dy * 16 >= kRoom[building].up || (dx < 0 ? kRoom[building].l <= -dx * 16 - 6 : kRoom[building].r <= dx * 16 - 6))
                continue;
            if (t->terrain == T_FOREST || t->terrain == T_FARM) t->terrain = T_GRASS;
            if (t->building == BL_RUIN) t->building = BL_NONE;
        }
    fw_tile(w, x, y)->building = (uint8_t)building;
}

int ground_for(const FwWorld *w, int x, int y, int race)
{
    int t = fw_ctile(w, x, y)->terrain;
    if (t == T_GRASS || t == T_SAND || t == T_HILLS || t == T_FARM || t == T_SWAMP || t == T_FOREST)
        return 1;
    return (race == K_MER && t == T_SHALLOW) || ((race == K_OGRE || race == K_SKY) && t == T_SNOW) || (race == K_SKY && t == T_MOUNTAIN) ||
           (race == K_ORC && t == T_ASH);
}

/* how far from the middle of the town each building would like to be */
static int wants(int b)
{
    switch (b) {
    case BL_WELL: case BL_MONUMENT: return 3;
    case BL_MARKET: case BL_TAVERN: return 4;
    case BL_SHRINE: case BL_TEMPLE: case BL_CATHEDRAL: case BL_HEALER: case BL_LIBRARY: return 5;
    case BL_GRANARY: case BL_SMITHY: return 6;
    case BL_BARN: case BL_MILL: case BL_BARRACKS: return 9;
    case BL_TOWER: return 10;
    case BL_WONDER: return 6;
    }
    return 7;
}

/* the best free place in a town for a building, or NULL */
FwTile *site(FwWorld *w, int v, uint32_t r, int b, int (*ok)(const FwWorld *, int, int), int *ox, int *oy)
{
    const FwVillage *V = &w->vil[v];
    int rad = clampi(5 + V->houses / 3, 5, 12), best = 1 << 30, bx = 0, by = 0;
    if (b == BL_LUMBER || b == BL_MINE || b == BL_DOCK || b == BL_FISHERY) rad = 13;
    for (int k = 0; k < (b == BL_WONDER ? 600 : 48); k++) {
        uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k * 131);
        int x = V->cx + (int)(q % (uint32_t)(2 * rad + 1)) - rad, y = V->cy + (int)((q >> 8) % (uint32_t)(2 * rad + 1)) - rad;
        int d, s, home = b == BL_HUT, near = 0;
        const FwTile *t;
        if (!fw_in(w, x, y) || (x == V->cx && y == V->cy))
            continue;
        t = fw_ctile(w, x, y);
        if (t->village != v + 1 || (t->building && t->building != BL_RUIN) || t->fire || (t->flags & (TF_ROAD | TF_RIVER)) ||
            !ground_for(w, x, y, V->race) || (ok && !ok(w, x, y)))
            continue;
        /* the Merfolk live in the water, but a mill or a barn wants dry ground */
        if (is_water(t->terrain) && b != BL_HUT && b != BL_SHRINE && b != BL_TEMPLE && b != BL_CATHEDRAL && b != BL_MONUMENT)
            continue;
        /* the square: the hall's own room and what lies before it */
        if (clash(x, y, b, V->cx, V->cy, BL_HALL) || (iabs(x - V->cx) <= 2 && y > V->cy && y <= V->cy + 2))
            continue;
        d = iabs(x - V->cx) > iabs(y - V->cy) ? iabs(x - V->cx) : iabs(y - V->cy);
        s = home ? d * 4 : iabs(d - wants(b)) * 8;
        s += (int)(q >> 16 & 7) + (t->terrain == T_FARM ? 6 : 0) + (t->terrain == T_FOREST ? 3 : 0);
        if (s >= best || !site_free(w, x, y, b))
            continue;
        /* never two of a kind side by side, homes apart */
        if (!home)
            for (int dy = -7; dy <= 7 && !near; dy++)
                for (int dx = -7; dx <= 7 && !near; dx++)
                    near = fw_in(w, x + dx, y + dy) && fw_ctile(w, x + dx, y + dy)->building == b;
        /* mills stand in the wind over the fields, barns beside them */
        if (b == BL_MILL || b == BL_BARN) {
            int fields = 0;
            for (int dy = -3; dy <= 3; dy++)
                for (int dx = -3; dx <= 3; dx++)
                    fields += fw_in(w, x + dx, y + dy) && fw_ctile(w, x + dx, y + dy)->terrain == T_FARM;
            s -= fields * 6;
        }
        if (near || s >= best)
            continue;
        best = s, bx = x, by = y;
    }
    if (best == 1 << 30)
        return NULL;
    if (ox) *ox = bx;
    if (oy) *oy = by;
    return fw_tile(w, bx, by);
}

/* a new field: beside the ones there are, clear of every roof and road */
FwTile *field_site(FwWorld *w, int v, uint32_t r)
{
    const FwVillage *V = &w->vil[v];
    int rad = clampi(6 + V->houses / 3, 6, 13), best = -1;
    FwTile *f = NULL;
    for (int k = 0; k < 40; k++) {
        uint32_t q = (uint32_t)fw_mix(r + 5000 + (uint32_t)k * 37);
        int x = V->cx + (int)(q % (uint32_t)(2 * rad + 1)) - rad, y = V->cy + (int)((q >> 8) % (uint32_t)(2 * rad + 1)) - rad, s = 1;
        FwTile *t;
        if (!fw_in(w, x, y))
            continue;
        t = fw_tile(w, x, y);
        if (t->village != v + 1 || t->terrain != T_GRASS || t->building || t->fire || (t->flags & (TF_ROAD | TF_RIVER)) ||
            iabs(x - V->cx) + iabs(y - V->cy) < 5)
            continue;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++)
                if ((dx || dy) && fw_in(w, x + dx, y + dy)) {
                    const FwTile *o = fw_ctile(w, x + dx, y + dy);
                    s += o->terrain == T_FARM ? (dx && dy ? 3 : 8) : o->building == BL_BARN || o->building == BL_MILL ? 4 : 0;
                }
        if (iabs(x - V->cx) + iabs(y - V->cy) > 7) s += 2;
        if (s > best && !under_building(w, x, y)) best = s, f = t;
    }
    return f;
}

/* ------------------------------------------------------------------ days */

/* the nearest building of a kind in the town (or of the second kind) */
static int place_of(const FwWorld *w, const FwVillage *V, int v, int b, int b2, int *x, int *y)
{
    int bd = 1 << 30;
    if (!has_building(V, b) && !(b2 && has_building(V, b2)))
        return 0;
    for (int dy = -13; dy <= 13; dy++)
        for (int dx = -13; dx <= 13; dx++) {
            const FwTile *t;
            int d = iabs(dx) + iabs(dy);
            if (d >= bd || !fw_in(w, V->cx + dx, V->cy + dy))
                continue;
            t = fw_ctile(w, V->cx + dx, V->cy + dy);
            if (t->village == v + 1 && t->building && (t->building == b || t->building == b2))
                bd = d, *x = V->cx + dx, *y = V->cy + dy;
        }
    return bd < 1 << 30;
}

/* where someone lives: always the same house while it stands */
static void home_of(const FwWorld *w, const FwCreature *c, const FwVillage *V, int *x, int *y)
{
    int rad = clampi(5 + V->houses / 3, 5, 12);
    for (int k = 0; k < 40; k++) {
        uint32_t q = (uint32_t)fw_mix(c->id * 31u + (uint32_t)k * 977u);
        int hx = V->cx + (int)(q % (uint32_t)(2 * rad + 1)) - rad, hy = V->cy + (int)((q >> 8) % (uint32_t)(2 * rad + 1)) - rad;
        int b;
        if (!fw_in(w, hx, hy) || fw_ctile(w, hx, hy)->village != c->village)
            continue;
        b = fw_ctile(w, hx, hy)->building;
        if (b == BL_HUT || b == BL_HOUSE || b == BL_HALL) {
            *x = hx, *y = hy;
            return;
        }
    }
    *x = V->cx, *y = V->cy;
}

/* where a day's work is taken */
static int store_of(int job)
{
    switch (job) {
    case JOB_FARMER: return BL_GRANARY;
    case JOB_WOODCUTTER: return BL_LUMBER;
    case JOB_MINER: return BL_SMITHY;
    case JOB_FISHER: return BL_FISHERY;
    case JOB_HUNTER: case JOB_TRADER: return BL_MARKET;
    case JOB_SMITH: return BL_BARRACKS;
    }
    return 0;
}

int day_of_life(const FwWorld *w, const FwCreature *c, uint32_t r, uint8_t *task, int *tx, int *ty)
{
    int v = c->village - 1;
    const FwVillage *V = &w->vil[v];
    const FwRace *R = &fw_races[c->kind < FW_RACES ? c->kind : 0];
    /* no two keep quite the same hours */
    int now = (int)((w->tick + (c->id % 13) * 9) % 1200), at = c->x == c->tx && c->y == c->ty;
    int asleep = now >= R->sleep && now < R->wake, dusk = now >= R->sleep - 130 && now < R->sleep;
    int far = iabs(c->x - V->cx) + iabs(c->y - V->cy);
    uint32_t q = r >> 4;
    if (R->sleep < 600) dusk = now >= 1010 && now < 1140;          /* the Grimlings meet before dawn */
    if (c->job == JOB_SOLDIER && (c->id & 3)) asleep = 0;           /* the watch */
    if (c->flags & CF_RULER) asleep = asleep && (c->id & 1);
    if (far > 30 && c->task != TASK_GO) {
        *task = TASK_WANDER;
        *tx = V->cx, *ty = V->cy;
        return 1;
    }
    if (asleep) {
        if (*task != TASK_SLEEP) {
            *task = TASK_SLEEP;
            home_of(w, c, V, tx, ty);
        }
        return !at || *tx != c->x || *ty != c->y;
    }
    if (*task == TASK_SLEEP) {
        if (q % 24) return 0;                                       /* one by one they come out */
        *task = TASK_REST;
        *tx = c->x + (int)((r >> 12) % 3) - 1, *ty = c->y + 1;
        return 1;
    }
    if (c->age < 6) {
        /* children: never where one left them */
        *task = TASK_PLAY;
        if (at || q % 24 == 0) {
            if ((r >> 10) % 3 == 0 && at) return 0;
            *tx = V->cx + (int)((r >> 12) % 13) - 6, *ty = V->cy + (int)((r >> 20) % 11) - 4;
        }
        return 1;
    }
    if (dusk && *task != TASK_SOCIAL && q % 16 == 0) {
        /* company: the tavern, the fire on the square, or the temple */
        int x = V->cx + (int)((r >> 12) % 9) - 4, y = V->cy + 1 + (int)((r >> 20) % 4);
        if ((r >> 9) % 10 < R->company + 1u) {
            if ((c->traits & TR_DEVOUT) || c->job == JOB_PRIEST ? place_of(w, V, v, BL_TEMPLE, V->temple, &x, &y)
                                                                : (c->id & 1) && place_of(w, V, v, BL_TAVERN, 0, &x, &y))
                x += (int)((r >> 12) % 5) - 2, y += 1 + (int)((r >> 20) % 2);
            *task = TASK_SOCIAL;
            *tx = x, *ty = y;
            return 1;
        }
    }
    switch (*task) {
    case TASK_SOCIAL:
        if (!at) return 1;
        if (dusk ? q % 120 : q % 40) return 0;
        *task = TASK_WANDER;
        break;
    case TASK_REST:
        if (!at) return 1;
        if (q % (uint32_t)(20 + 8 * (9 - R->play))) return 0;
        *task = TASK_WANDER;
        break;
    case TASK_GO:
        if (!at) {
            if (q % 200 == 0) *task = TASK_WANDER;                  /* no way there */
            return 1;
        }
        *task = TASK_WORK;
        return 0;
    case TASK_WORK: {
        int x = 0, y = 0;
        if (q % (uint32_t)(25 + 12 * R->diligence)) return 0;
        if (store_of(c->job) && (place_of(w, V, v, store_of(c->job), BL_BARN, &x, &y) || (x = V->cx, y = V->cy + 1))) {
            *task = TASK_HAUL;
            *tx = x, *ty = fw_walkable(w, x, y + 1, c->kind) ? y + 1 : y;
            return 1;
        }
        *task = TASK_REST;
        return 0;
    }
    case TASK_HAUL:
        if (!at) {
            if (q % 200 == 0) *task = TASK_WANDER;
            return 1;
        }
        *task = TASK_REST;
        return 0;
    }
    /* nothing in hand: to work, or a turn about the town, or stand and look */
    if (!at && c->task == TASK_WANDER && q % 40)
        return 1;
    if (c->job && q % 10 < 4u + R->diligence / 2u) {
        work_target(w, c, r, tx, ty);
        *task = TASK_GO;
        return 1;
    }
    if (q % 10 < 6u + R->play / 3u && (r >> 9) % 4 == 0) {
        *task = TASK_WANDER;
        *tx = V->cx + (int)((r >> 12) % 15) - 7, *ty = V->cy + (int)((r >> 20) % 15) - 6;
        return 1;
    }
    *task = (r >> 10) % 10 < R->company ? TASK_SOCIAL : TASK_REST;
    *tx = c->x, *ty = c->y;
    return 0;
}

/* ----------------------------------------------------------- fishing boats */

/* parent: the dock it belongs to (x | y << 16); carry: fish aboard;
   task: out (GO), fishing (WORK), home (HAUL); hp aside, age is patience */
void skiff_step(FwWorld *w, FwCreature *c, uint32_t r)
{
    int hx = (int)(c->parent & 0xffff), hy = (int)(c->parent >> 16), nx, ny;
    if (!fw_in(w, hx, hy) || fw_ctile(w, hx, hy)->building != BL_DOCK || !c->village || !w->vil[c->village - 1].alive) {
        if (++c->age > 200) c->kind = K_NONE;        /* its harbour is gone */
        return;
    }
    if (c->task == TASK_WORK) {
        /* the nets: better over a reef */
        if (r % 24 == 0) {
            c->carry = (uint8_t)clampi(c->carry + (fw_ctile(w, c->x, c->y)->biome == B_CORAL ? 2 : 1), 0, 12);
            fx(w, FX_SPLASH, c->x, c->y, 0, 0, 0);
        }
        if (c->carry >= 8 || (r >> 6) % 500 == 0) c->task = TASK_HAUL, c->age = 0;
        return;
    }
    if (c->task == TASK_HAUL) {
        c->tx = (int16_t)hx, c->ty = (int16_t)hy;
        if (iabs(c->x - hx) <= 1 && iabs(c->y - hy) <= 1) {
            if (c->carry) {
                w->vil[c->village - 1].res[RES_FOOD] += c->carry * 3;
                c->carry = 0;
                c->age = 0;
            }
            /* tied up at night, and for a while between trips */
            if (w->tick % 1200 < 640 && (r >> 8) % 60 == 0) {
                for (int k = 0; k < 12; k++) {
                    uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k);
                    int x = hx + (int)(q % 23) - 11, y = hy + (int)((q >> 8) % 23) - 11;
                    if (fw_in(w, x, y) && is_water(fw_ctile(w, x, y)->terrain) && iabs(x - hx) + iabs(y - hy) > 4) {
                        c->tx = (int16_t)x, c->ty = (int16_t)y;
                        c->task = TASK_GO;
                        break;
                    }
                }
            }
            return;
        }
    } else if (c->x == c->tx && c->y == c->ty) {
        c->task = TASK_WORK;
        return;
    }
    if (r % 16 >= 8)
        return;
    nx = c->x + sgn(c->tx - c->x), ny = c->y + sgn(c->ty - c->y);
    if (!fw_walkable(w, nx, ny, K_SKIFF)) {
        if (fw_walkable(w, nx, c->y, K_SKIFF) && nx != c->x) ny = c->y;
        else if (fw_walkable(w, c->x, ny, K_SKIFF) && ny != c->y) nx = c->x;
        else {
            nx = c->x + (int)((r >> 8) % 3) - 1, ny = c->y + (int)((r >> 12) % 3) - 1;
            if (++c->age > 60) c->age = 0, c->task = c->task == TASK_GO ? TASK_WORK : TASK_HAUL;
        }
    }
    if ((nx != c->x || ny != c->y) && fw_walkable(w, nx, ny, K_SKIFF)) {
        if (nx != c->x) c->dir = nx > c->x;
        c->x = (int16_t)nx, c->y = (int16_t)ny;
        c->step++;
    }
}

/* what the new buildings do for a town, every tenth tick */
void town_life(FwWorld *w, int v, uint32_t r, int skiffs, const uint8_t *has)
{
    FwVillage *V = &w->vil[v];
    int x = 0, y = 0;
    if (has[BL_DOCK] && skiffs < 1 + gJobs[v][JOB_FISHER] / 4 + (has[BL_FISHERY] ? 1 : 0) && skiffs < 4 && V->res[RES_WOOD] >= 12 &&
        (r >> 5) % 12 == 0 && place_of(w, V, v, BL_DOCK, 0, &x, &y)) {
        for (int d = 0; d < 8; d++) {
            int nx = x + (d % 4 == 0) - (d % 4 == 1), ny = y + (d % 4 == 2) - (d % 4 == 3);
            FwCreature *b;
            if (d > 3) nx = x + (d & 1 ? 1 : -1), ny = y + (d & 2 ? 1 : -1);
            if (!fw_in(w, nx, ny) || !is_water(fw_ctile(w, nx, ny)->terrain) || !(b = spawn(w, K_SKIFF, nx, ny)))
                continue;
            b->village = (uint16_t)(v + 1);
            b->parent = (uint32_t)x | (uint32_t)y << 16;
            b->task = TASK_HAUL;
            V->res[RES_WOOD] -= 12;
            break;
        }
    }
    /* a barn keeps animals about it */
    if (has[BL_BARN] && (r >> 7) % 40 == 0 && fw_law(w, LAW_ANIMALS) && place_of(w, V, v, BL_BARN, 0, &x, &y)) {
        static const uint8_t stock[FW_RACES] = { K_COW, K_COW, K_GOAT, K_GOAT, K_BOAR, K_BOAR, K_ELK, K_CHICKEN, K_TURTLE };
        int kind = (r >> 14) % 3 == 0 ? K_CHICKEN : (r >> 14) % 3 == 1 ? K_SHEEP : stock[V->race % FW_RACES], n = 0;
        for (int i = 0; i < w->ncr; i++)
            n += FW_IS_ANIMAL(w->cr[i].kind) && iabs(w->cr[i].x - x) <= 5 && iabs(w->cr[i].y - y) <= 5;
        if (n < 5) spawn(w, kind, x + 1, y + 1);
    }
    /* the healer: someone sick is better; the tavern: hearts are lighter */
    if (has[BL_HEALER])
        for (int s = 0; s < gNSeen[v]; s++) {
            FwCreature *c = &w->cr[gSeen[v][s]];
            if (c->kind && c->strain && fw_rand(w, c->id, 21, 0x4ea) % 12 == 0) cure(w, c, 0);
        }
    if (has[BL_TAVERN] && V->unrest && (r >> 9) % 4 == 0) V->unrest--;
    if (has[BL_MONUMENT] && V->loyalty < 100 && (r >> 11) % 6 == 0) V->loyalty++;
}
