/*
 * Firmament: the world and its rules (sim.h, docs/design/firmament.md).
 *
 * A tick:
 *   1. the commands for this tick, in the order they were given;
 *   2. the land (fire, growth, lava, rain), every tile computed from the
 *      previous tick's land, in bands on every core;
 *   3. the creatures decide, in parallel, from the previous tick's world;
 *   4. their decisions are carried out in creature order (one core);
 *   5. every tenth tick the villages: food, births, houses, farms,
 *      settlers, territory (one core).
 * Integer arithmetic only, so the result is the same on every machine.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "sim.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const fw_power_names[P_COUNT] = {
    "Inspect", "Raise Land", "Lower Land", "Forest", "Water", "Lava", "Rain", "Fire",
    "Lightning", "Meteor", "Folk", "Sylvans", "Stoutkin", "Grimlings", "Sheep", "Wolves",
};
const char *const fw_kind_names[K_COUNT] = {
    "nothing", "Folk", "Sylvan", "Stoutkin", "Grimling", "sheep", "wolf",
};

enum { TASK_WANDER, TASK_FOUND, TASK_ATTACK };
enum { ACT_NONE, ACT_MOVE, ACT_ATTACK, ACT_FOUND };

static const char *const kSyllables[] = {
    "al", "bar", "cor", "dun", "el", "fen", "gar", "hol", "is", "jor", "kel", "lin",
    "mor", "nor", "or", "pel", "quin", "ros", "sel", "tor", "ul", "vel", "wyn", "yr",
};

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int iabs(int v) { return v < 0 ? -v : v; }
static int sgn(int v) { return (v > 0) - (v < 0); }

static void make_name(uint32_t r, char *out, int cap, int len)
{
    char buf[32] = "";
    for (int i = 0; i < len; i++) {
        strncat(buf, kSyllables[r % 24], sizeof buf - strlen(buf) - 1);
        r = (uint32_t)fw_mix(r + 77);
    }
    buf[0] = (char)(buf[0] - 32);
    snprintf(out, (size_t)cap, "%s", buf);
}

/* ------------------------------------------------------------------ land */

static uint8_t terrain_for(int h)
{
    if (h < 72) return T_DEEP;
    if (h < 90) return T_SHALLOW;
    if (h < 97) return T_SAND;
    if (h < 165) return T_GRASS;
    if (h < 188) return T_HILLS;
    if (h < 214) return T_MOUNTAIN;
    return T_SNOW;
}

static int is_water(int t) { return t == T_DEEP || t == T_SHALLOW; }
static int flammable(const FwTile *t)
{
    return t->house || t->terrain == T_GRASS || t->terrain == T_FOREST || t->terrain == T_FARM;
}

/* set a tile's height, and its terrain unless it is lava, or land that
   keeps its kind (forest, farm, rock, ash) while it stays lowland */
static void set_height(FwTile *t, int h)
{
    int base;
    t->height = (uint8_t)clampi(h, 0, 255);
    base = terrain_for(t->height);
    if (t->terrain == T_LAVA)
        return;
    if (is_water(base)) {
        t->terrain = (uint8_t)base;
        t->house = 0;
        t->fire = 0;
        return;
    }
    if ((t->terrain == T_FOREST || t->terrain == T_FARM || t->terrain == T_ASH ||
         t->terrain == T_ROCK) && base == T_GRASS)
        return;
    t->terrain = (uint8_t)base;
    if (base != T_GRASS && base != T_SAND)
        t->house = 0;
}

int fw_walkable(const FwWorld *w, int x, int y, int kind)
{
    const FwTile *t;
    if (x < 0 || y < 0 || x >= FW_W || y >= FW_H)
        return 0;
    t = &w->tiles[y * FW_W + x];
    if (is_water(t->terrain) || t->terrain == T_LAVA || t->terrain == T_SNOW)
        return 0;
    if (t->terrain == T_MOUNTAIN && kind != K_STOUT)
        return 0;
    return 1;
}

/* value noise: a lattice of hashed heights, bilinear, 8.8 fixed point */
static int noise(uint64_t seed, int x, int y, int cell)
{
    int gx = x / cell, gy = y / cell, fx = (x % cell) * 256 / cell, fy = (y % cell) * 256 / cell;
    int v00 = (int)(fw_mix(seed ^ ((uint64_t)gx << 32 ^ (uint64_t)(uint32_t)gy)) & 255);
    int v10 = (int)(fw_mix(seed ^ ((uint64_t)(gx + 1) << 32 ^ (uint64_t)(uint32_t)gy)) & 255);
    int v01 = (int)(fw_mix(seed ^ ((uint64_t)gx << 32 ^ (uint64_t)(uint32_t)(gy + 1))) & 255);
    int v11 = (int)(fw_mix(seed ^ ((uint64_t)(gx + 1) << 32 ^ (uint64_t)(uint32_t)(gy + 1))) & 255);
    /* smoothstep */
    fx = fx * fx * (768 - 2 * fx) / 65536;
    fy = fy * fy * (768 - 2 * fy) / 65536;
    int a = v00 * (256 - fx) + v10 * fx, b = v01 * (256 - fx) + v11 * fx;
    return (a * (256 - fy) + b * fy) / 65536;
}

static void kingdom_colour(FwKingdom *k, int race, uint32_t r)
{
    static const uint8_t base[5][3] = {
        { 0, 0, 0 }, { 220, 60, 50 }, { 60, 170, 80 }, { 200, 150, 40 }, { 130, 70, 190 },
    };
    k->r = (uint8_t)clampi(base[race][0] + (int)(r & 63) - 32, 0, 255);
    k->g = (uint8_t)clampi(base[race][1] + (int)((r >> 6) & 63) - 32, 0, 255);
    k->b = (uint8_t)clampi(base[race][2] + (int)((r >> 12) & 63) - 32, 0, 255);
}

void fw_generate(FwWorld *w, uint64_t seed)
{
    memset(w, 0, sizeof *w);
    w->magic = 0x46774c64;        /* 'FwLd' */
    w->version = 1;
    w->seed = seed;
    w->next_id = 1;
    for (int y = 0; y < FW_H; y++)
        for (int x = 0; x < FW_W; x++) {
            FwTile *t = &w->tiles[y * FW_W + x];
            int h = (noise(seed, x, y, 64) * 8 + noise(seed + 1, x, y, 32) * 4 +
                     noise(seed + 2, x, y, 16) * 2 + noise(seed + 3, x, y, 8)) / 15;
            /* islands: the land falls away towards the edges */
            int dx = (x - FW_W / 2) * 256 / (FW_W / 2), dy = (y - FW_H / 2) * 256 / (FW_H / 2);
            int d2 = (dx * dx + dy * dy) / 256;          /* 0 at the centre, 256 at the edge */
            h = h + 14 - d2 * 118 / 256;
            t->terrain = terrain_for(clampi(h, 0, 255));
            t->height = (uint8_t)clampi(h, 0, 255);
            if (t->terrain == T_GRASS && noise(seed + 9, x, y, 24) > 150)
                t->terrain = T_FOREST;
        }
    /* a few sheep to start with */
    for (int i = 0; i < 40; i++) {
        uint32_t r = (uint32_t)fw_mix(seed + 1000 + (uint64_t)i);
        int x = (int)(r % FW_W), y = (int)((r >> 16) % FW_H);
        if (fw_walkable(w, x, y, K_SHEEP) && w->ncr < FW_MAX_CREATURES) {
            FwCreature *c = &w->cr[w->ncr++];
            memset(c, 0, sizeof *c);
            c->id = w->next_id++;
            c->kind = K_SHEEP;
            c->hp = 40;
            c->x = c->tx = (int16_t)x;
            c->y = c->ty = (int16_t)y;
        }
    }
}

/* ------------------------------------------------------------- commands */

void fw_command(FwWorld *w, const FwCommand *c)
{
    if (w->ncmd < FW_MAX_COMMANDS)
        w->cmd[w->ncmd++] = *c;
}

static FwCreature *spawn(FwWorld *w, int kind, int x, int y)
{
    FwCreature *c;
    int found = 0;
    if (w->ncr >= FW_MAX_CREATURES)
        return NULL;
    /* the nearest place it can stand, a few tiles at most */
    for (int r = 0; r <= 4 && !found; r++)
        for (int dy = -r; dy <= r && !found; dy++)
            for (int dx = -r; dx <= r && !found; dx++)
                if ((iabs(dx) == r || iabs(dy) == r) && fw_walkable(w, x + dx, y + dy, kind)) {
                    x += dx;
                    y += dy;
                    found = 1;
                }
    if (!found)
        return NULL;
    c = &w->cr[w->ncr++];
    memset(c, 0, sizeof *c);
    c->id = w->next_id++;
    c->kind = (uint8_t)kind;
    c->hp = FW_IS_PERSON(kind) ? 100 : kind == K_WOLF ? 70 : 40;
    c->food = 50;
    c->x = c->tx = (int16_t)x;
    c->y = c->ty = (int16_t)y;
    return c;
}

static void kill(FwWorld *w, FwCreature *c)
{
    if (c->village && w->vil[c->village - 1].pop)
        w->vil[c->village - 1].pop--;
    c->kind = K_NONE;
}

static void hurt_area(FwWorld *w, int x, int y, int r, int dmg)
{
    for (int i = 0; i < w->ncr; i++) {
        FwCreature *c = &w->cr[i];
        if (c->kind && iabs(c->x - x) <= r && iabs(c->y - y) <= r) {
            if (c->hp <= dmg)
                kill(w, c);
            else
                c->hp = (uint8_t)(c->hp - dmg);
        }
    }
}

static void apply_command(FwWorld *w, const FwCommand *c)
{
    static const int radius[4] = { 0, 1, 3, 6 };
    int r = radius[c->brush & 3], k;
    for (int dy = -r * 2; dy <= r * 2; dy++)
        for (int dx = -r * 2; dx <= r * 2; dx++) {
            int x = c->x + dx, y = c->y + dy, d2 = dx * dx + dy * dy;
            FwTile *t;
            int wide = c->power == P_RAIN;    /* rain covers twice the brush */
            if (x < 0 || y < 0 || x >= FW_W || y >= FW_H)
                continue;
            if (d2 > (wide ? 4 * r * r + 2 : r * r + (r ? 1 : 0)))
                continue;
            t = &w->tiles[y * FW_W + x];
            switch (c->power) {
            case P_RAISE: set_height(t, t->height + 6 - (r ? d2 * 4 / (r * r + 1) : 0)); break;
            case P_LOWER: set_height(t, t->height - 6 + (r ? d2 * 4 / (r * r + 1) : 0)); break;
            case P_FOREST:
                if (t->terrain == T_GRASS || t->terrain == T_ASH || t->terrain == T_SAND ||
                    t->terrain == T_FARM)
                    t->terrain = T_FOREST, t->house = 0;
                break;
            case P_WATER:
                if (t->terrain == T_LAVA)
                    t->terrain = T_ROCK;
                set_height(t, t->height > 84 ? 84 : t->height);
                t->fire = 0;
                break;
            case P_LAVA:
                if (!is_water(t->terrain))
                    t->terrain = T_LAVA, t->house = 0, t->fire = 0;
                break;
            case P_RAIN:
                t->wet = 200;
                t->fire = 0;
                if (t->terrain == T_LAVA)
                    t->terrain = T_ROCK;
                break;
            case P_FIRE:
                if (flammable(t))
                    t->fire = 30;
                break;
            }
        }
    switch (c->power) {
    case P_LIGHTNING:
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++) {
                int x = c->x + dx, y = c->y + dy;
                if (x >= 0 && y >= 0 && x < FW_W && y < FW_H && flammable(&w->tiles[y * FW_W + x]))
                    w->tiles[y * FW_W + x].fire = 20;
            }
        hurt_area(w, c->x, c->y, 1, 80);
        break;
    case P_METEOR: {
        int mr = 3 + r;
        for (int dy = -mr - 2; dy <= mr + 2; dy++)
            for (int dx = -mr - 2; dx <= mr + 2; dx++) {
                int x = c->x + dx, y = c->y + dy, d2 = dx * dx + dy * dy;
                FwTile *t;
                if (x < 0 || y < 0 || x >= FW_W || y >= FW_H)
                    continue;
                t = &w->tiles[y * FW_W + x];
                if (d2 <= mr * mr) {
                    set_height(t, t->height - 40 + d2 * 30 / (mr * mr));
                    if (!is_water(t->terrain))
                        t->terrain = d2 <= 2 ? T_LAVA : T_ROCK;
                    t->house = 0;
                } else if (d2 <= (mr + 2) * (mr + 2) && flammable(t)) {
                    t->fire = 25;
                }
            }
        hurt_area(w, c->x, c->y, mr, 255);
        break;
    }
    case P_FOLK: case P_SYLVAN: case P_STOUT: case P_GRIM: case P_SHEEP: case P_WOLF:
        k = c->power == P_FOLK ? K_FOLK : c->power == P_SYLVAN ? K_SYLVAN :
            c->power == P_STOUT ? K_STOUT : c->power == P_GRIM ? K_GRIM :
            c->power == P_SHEEP ? K_SHEEP : K_WOLF;
        for (int i = 0; i < 1 + (c->brush & 3) * 2; i++) {
            uint32_t q = fw_rand(w, (uint32_t)c->x, (uint32_t)c->y, 0x5000u + (uint32_t)i);
            int x = c->x + (int)(q % (uint32_t)(2 * r + 1)) - r;
            int y = c->y + (int)((q >> 8) % (uint32_t)(2 * r + 1)) - r;
            spawn(w, k, x, y);
        }
        break;
    }
}

/* ------------------------------------------------------- parallel parts */

typedef struct {
    FwWorld *w;
    void (*fn)(FwWorld *w, int from, int to, void *ctx);
    void *ctx;
    int from, to;
} Job;

static void *job_main(void *arg)
{
    Job *j = arg;
    j->fn(j->w, j->from, j->to, j->ctx);
    return NULL;
}

/* fn over [0, n) in bands, one per thread; deterministic as long as fn
   writes only what belongs to its own band */
static void parallel(FwWorld *w, int n, int threads, void (*fn)(FwWorld *, int, int, void *), void *ctx)
{
    pthread_t th[64];
    Job jobs[64];
    int k = threads < 1 ? 1 : threads > 64 ? 64 : threads;
    if (n < 64)
        k = 1;
    for (int i = 0; i < k; i++) {
        jobs[i] = (Job){ w, fn, ctx, (int)((long)n * i / k), (int)((long)n * (i + 1) / k) };
        if (i == k - 1 || pthread_create(&th[i], NULL, job_main, &jobs[i]) != 0) {
            job_main(&jobs[i]);
            th[i] = 0;
        }
    }
    for (int i = 0; i < k - 1; i++)
        if (th[i])
            pthread_join(th[i], NULL);
}

/* --- the land --- */

static FwTile gNext[FW_W * FW_H];

static void land_rows(FwWorld *w, int y0, int y1, void *ctx)
{
    (void)ctx;
    for (int y = y0; y < y1; y++)
        for (int x = 0; x < FW_W; x++) {
            const FwTile *o = &w->tiles[y * FW_W + x];
            FwTile n = *o;
            uint32_t r = fw_rand(w, (uint32_t)x, (uint32_t)y, 1);
            if (n.wet)
                n.wet--;
            if (o->fire) {
                n.fire = o->wet ? 0 : (uint8_t)(o->fire - 1);
                if (!n.fire) {
                    n.house = 0;
                    if (n.terrain == T_GRASS || n.terrain == T_FOREST || n.terrain == T_FARM)
                        n.terrain = T_ASH;
                }
            } else if (flammable(o) && !o->wet) {
                int heat = 0;
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        int xx = x + dx, yy = y + dy;
                        if ((dx || dy) && xx >= 0 && yy >= 0 && xx < FW_W && yy < FW_H) {
                            const FwTile *t = &w->tiles[yy * FW_W + xx];
                            heat += t->fire ? 2 : t->terrain == T_LAVA ? 3 : 0;
                        }
                    }
                if (heat) {
                    int chance = o->terrain == T_FOREST ? 9 : o->house ? 7 : 4;
                    if ((int)(r % 100) < heat * chance)
                        n.fire = (uint8_t)(o->terrain == T_FOREST ? 28 : 16);
                }
            }
            if (!n.fire) {
                switch (n.terrain) {
                case T_ASH:
                    if (r % (o->wet ? 150 : 700) == 0)
                        n.terrain = T_GRASS;
                    break;
                case T_LAVA:
                    if (r % 900 == 0)
                        n.terrain = T_ROCK;
                    break;
                case T_ROCK:
                    if (r % 6000 == 0 && n.height >= 97 && n.height < 165)
                        n.terrain = T_GRASS;
                    break;
                case T_GRASS:
                    if (!n.house && r % 2000 < (o->wet ? 6u : 1u)) {
                        int f = 0;
                        for (int dy = -1; dy <= 1; dy++)
                            for (int dx = -1; dx <= 1; dx++) {
                                int xx = x + dx, yy = y + dy;
                                if (xx >= 0 && yy >= 0 && xx < FW_W && yy < FW_H &&
                                    w->tiles[yy * FW_W + xx].terrain == T_FOREST)
                                    f++;
                            }
                        if (f && !o->village)
                            n.terrain = T_FOREST;
                    }
                    break;
                }
            }
            gNext[y * FW_W + x] = n;
        }
}

/* --- creatures: where they are, then what they do --- */

#define CELL 8
#define GW (FW_W / CELL)
#define GH (FW_H / CELL)
static int gHead[GW * GH];
static int gNextC[FW_MAX_CREATURES];

typedef struct {
    uint8_t act;
    int8_t dx, dy;
    int target;
    int16_t tx, ty;
    uint8_t task;
} Intent;

static Intent gIntent[FW_MAX_CREATURES];

static int enemies(int a, int b)
{
    if (!a || !b)
        return 0;
    if (FW_IS_PERSON(a) && FW_IS_PERSON(b))
        return a != b;
    if (a == K_WOLF)
        return b != K_WOLF;
    if (b == K_WOLF)
        return FW_IS_PERSON(a);
    return 0;
}

static int nearest_enemy(const FwWorld *w, const FwCreature *c, int range)
{
    int best = -1, bd = 1 << 30;
    int cx0 = clampi((c->x - range) / CELL, 0, GW - 1), cx1 = clampi((c->x + range) / CELL, 0, GW - 1);
    int cy0 = clampi((c->y - range) / CELL, 0, GH - 1), cy1 = clampi((c->y + range) / CELL, 0, GH - 1);
    for (int gy = cy0; gy <= cy1; gy++)
        for (int gx = cx0; gx <= cx1; gx++)
            for (int i = gHead[gy * GW + gx]; i >= 0; i = gNextC[i]) {
                const FwCreature *o = &w->cr[i];
                int d = iabs(o->x - c->x) + iabs(o->y - c->y);
                if (o != c && enemies(c->kind, o->kind) && d <= range &&
                    (d < bd || (d == bd && o->id < w->cr[best].id))) {
                    best = i;
                    bd = d;
                }
            }
    return best;
}

static void think(FwWorld *w, int i0, int i1, void *ctx)
{
    (void)ctx;
    for (int i = i0; i < i1; i++) {
        const FwCreature *c = &w->cr[i];
        Intent *in = &gIntent[i];
        uint32_t r = fw_rand(w, c->id, 0, 2);
        int e, tx = c->tx, ty = c->ty;
        memset(in, 0, sizeof *in);
        in->target = -1;
        in->task = c->task;
        in->tx = c->tx;
        in->ty = c->ty;
        if (!c->kind)
            continue;
        if (c->kind != K_SHEEP && (r & 1) == 0 &&
            (e = nearest_enemy(w, c, c->kind == K_WOLF ? 6 : 5)) >= 0) {
            const FwCreature *o = &w->cr[e];
            if (iabs(o->x - c->x) <= 1 && iabs(o->y - c->y) <= 1) {
                in->act = ACT_ATTACK;
                in->target = e;
                continue;
            }
            in->act = ACT_MOVE;
            in->dx = (int8_t)sgn(o->x - c->x);
            in->dy = (int8_t)sgn(o->y - c->y);
            continue;
        }
        if (FW_IS_PERSON(c->kind)) {
            if (c->task == TASK_FOUND) {
                if (iabs(c->x - c->tx) <= 1 && iabs(c->y - c->ty) <= 1) {
                    in->act = ACT_FOUND;
                    continue;
                }
            } else if (!c->village) {
                /* homeless: settle here if the land is good, else roam */
                int here = w->tiles[c->y * FW_W + c->x].terrain;
                if ((r >> 8) % 8 == 0 && (here == T_GRASS || here == T_FOREST || here == T_SAND ||
                    (here == T_HILLS && c->kind == K_STOUT)) &&
                    !w->tiles[c->y * FW_W + c->x].village) {
                    in->act = ACT_FOUND;
                    continue;
                }
                if ((r >> 4) % 16 == 0 || (tx == c->x && ty == c->y)) {
                    tx = c->x + (int)((r >> 12) % 21) - 10;
                    ty = c->y + (int)((r >> 20) % 21) - 10;
                }
            } else {
                const FwVillage *v = &w->vil[c->village - 1];
                int far = iabs(c->x - v->cx) + iabs(c->y - v->cy) > 8;
                if (far)
                    tx = v->cx, ty = v->cy;
                else if ((r >> 4) % 6 == 0)
                    tx = v->cx + (int)((r >> 12) % 13) - 6, ty = v->cy + (int)((r >> 20) % 13) - 6;
            }
        } else {
            /* animals graze and roam */
            if ((r >> 4) % 10 == 0 || (tx == c->x && ty == c->y)) {
                tx = c->x + (int)((r >> 12) % 11) - 5;
                ty = c->y + (int)((r >> 20) % 11) - 5;
            }
        }
        in->tx = (int16_t)clampi(tx, 0, FW_W - 1);
        in->ty = (int16_t)clampi(ty, 0, FW_H - 1);
        /* people walk most ticks, animals less */
        if ((r >> 28) < (FW_IS_PERSON(c->kind) ? 10u : c->kind == K_WOLF ? 9u : 5u)) {
            in->act = ACT_MOVE;
            in->dx = (int8_t)sgn(in->tx - c->x);
            in->dy = (int8_t)sgn(in->ty - c->y);
        }
    }
}

/* --- villages --- */

static int new_kingdom(FwWorld *w, int race)
{
    for (int k = 0; k < FW_MAX_KINGDOMS; k++)
        if (!w->kin[k].alive) {
            FwKingdom *K = &w->kin[k];
            uint32_t r = fw_rand(w, (uint32_t)k, (uint32_t)race, 3);
            memset(K, 0, sizeof *K);
            K->alive = 1;
            K->race = (uint8_t)race;
            kingdom_colour(K, race, r);
            make_name(r >> 3, K->name, sizeof K->name, 2 + (int)(r % 2));
            return k + 1;
        }
    return 0;
}

static int found_village(FwWorld *w, FwCreature *c)
{
    int kingdom = c->village ? w->vil[c->village - 1].kingdom : 0;
    const FwTile *t = &w->tiles[c->y * FW_W + c->x];
    if (t->village || t->terrain == T_ROCK || t->terrain == T_ASH)
        return 0;
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        const FwVillage *o = &w->vil[v];
        if (o->alive && iabs(o->cx - c->x) + iabs(o->cy - c->y) < 14)
            return 0;
    }
    if (!kingdom && !(kingdom = new_kingdom(w, c->kind)))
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
            V->food = 40;
            V->founded = w->tick;
            make_name(r, V->name, sizeof V->name, 2);
            w->kin[kingdom - 1].villages++;
            if (c->village && w->vil[c->village - 1].pop)
                w->vil[c->village - 1].pop--;
            c->village = (uint16_t)(v + 1);
            V->pop = 1;
            /* the founders' first house */
            w->tiles[c->y * FW_W + c->x].house = 1;
            /* homeless people of the same race nearby join */
            for (int i = 0; i < w->ncr; i++) {
                FwCreature *o = &w->cr[i];
                if (o->kind == c->kind && !o->village && iabs(o->x - c->x) + iabs(o->y - c->y) < 10) {
                    o->village = (uint16_t)(v + 1);
                    V->pop++;
                }
            }
            return v + 1;
        }
    return 0;
}

static void villages(FwWorld *w)
{
    static uint16_t houses[FW_MAX_VILLAGES], farms[FW_MAX_VILLAGES], fertile[FW_MAX_VILLAGES];
    memset(houses, 0, sizeof houses);
    memset(farms, 0, sizeof farms);
    memset(fertile, 0, sizeof fertile);
    for (int i = 0; i < FW_W * FW_H; i++) {
        FwTile *t = &w->tiles[i];
        if (t->village) {
            if (t->house) houses[t->village - 1]++;
            if (t->terrain == T_FARM) farms[t->village - 1]++;
            if (t->terrain == T_GRASS || t->terrain == T_FOREST || t->terrain == T_HILLS)
                fertile[t->village - 1]++;
        }
    }
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        FwVillage *V = &w->vil[v];
        uint32_t r;
        if (!V->alive)
            continue;
        r = fw_rand(w, (uint32_t)v, 0, 5);
        V->houses = houses[v];
        if (V->pop == 0) {
            /* abandoned */
            V->alive = 0;
            if (V->kingdom && w->kin[V->kingdom - 1].villages &&
                --w->kin[V->kingdom - 1].villages == 0)
                w->kin[V->kingdom - 1].alive = 0;
            continue;
        }
        /* food: gathered from the land around, grown on farms, eaten */
        V->food += 3 + fertile[v] / 10 + farms[v] * 3 - V->pop / 2;
        if (V->food > 400) V->food = 400;
        if (V->food < 0) {
            V->food = 0;
            /* hunger: the oldest leaves this world */
        }
        /* build: a house or a farm on open land in the territory */
        for (int k = 0; k < 4; k++) {
            uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k);
            int x = V->cx + (int)(q % 13) - 6, y = V->cy + (int)((q >> 8) % 13) - 6;
            if (x >= 0 && y >= 0 && x < FW_W && y < FW_H) {
                FwTile *t = &w->tiles[y * FW_W + x];
                if ((t->terrain == T_GRASS || t->terrain == T_SAND) && !t->house && !t->fire &&
                    t->village == v + 1) {
                    if (V->houses * 3 < V->pop + 6) {
                        t->house = 1;
                        V->houses++;
                        break;
                    } else if (farms[v] * 2 < V->pop + 2 && t->terrain == T_GRASS) {
                        t->terrain = T_FARM;
                        farms[v]++;
                        break;
                    }
                }
            }
        }
        /* a child is born */
        if (V->food > 30 && V->pop < V->houses * 3 + 2 && V->pop < 60 && (r >> 16) % 3 == 0) {
            FwCreature *c = spawn(w, V->race, V->cx, V->cy);
            if (!c) {
                for (int k = 0; k < 8 && !c; k++)
                    c = spawn(w, V->race, V->cx + (int)(k % 3) - 1, V->cy + (int)(k / 3) - 1);
            }
            if (c) {
                c->village = (uint16_t)(v + 1);
                V->pop++;
                V->food -= 25;
            }
        }
        /* settlers leave a crowded village */
        if (V->pop >= 14 && (r >> 20) % 12 == 0) {
            int tx = V->cx + (int)((r >> 4) % 41) - 20, ty = V->cy + (int)((r >> 12) % 41) - 20;
            tx = clampi(tx, 0, FW_W - 1);
            ty = clampi(ty, 0, FW_H - 1);
            if (fw_walkable(w, tx, ty, V->race) && !w->tiles[ty * FW_W + tx].village) {
                int sent = 0;
                for (int i = 0; i < w->ncr && sent < 3; i++) {
                    FwCreature *c = &w->cr[i];
                    if (c->village == v + 1 && c->task == TASK_WANDER) {
                        c->task = TASK_FOUND;
                        c->tx = (int16_t)tx;
                        c->ty = (int16_t)ty;
                        sent++;
                    }
                }
            }
        }
    }
    /* territory: around each village, by village order; land already
       claimed by another village stays its own */
    for (int i = 0; i < FW_W * FW_H; i++) {
        int v = w->tiles[i].village;
        if (v && !w->vil[v - 1].alive)
            w->tiles[i].village = 0;
    }
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        FwVillage *V = &w->vil[v];
        int rad;
        if (!V->alive)
            continue;
        rad = 4 + V->houses / 2;
        if (rad > 10) rad = 10;
        for (int dy = -rad; dy <= rad; dy++)
            for (int dx = -rad; dx <= rad; dx++) {
                int x = V->cx + dx, y = V->cy + dy;
                FwTile *t;
                if (x < 0 || y < 0 || x >= FW_W || y >= FW_H || dx * dx + dy * dy > rad * rad)
                    continue;
                t = &w->tiles[y * FW_W + x];
                if (!t->village && !is_water(t->terrain))
                    t->village = (uint16_t)(v + 1);
            }
    }
}

/* ----------------------------------------------------------------- tick */

void fw_tick(FwWorld *w, int threads)
{
    /* 1. commands for this tick, in order */
    int keep = 0;
    for (int i = 0; i < w->ncmd; i++) {
        if (w->cmd[i].tick <= w->tick)
            apply_command(w, &w->cmd[i]);
        else
            w->cmd[keep++] = w->cmd[i];
    }
    w->ncmd = keep;

    /* 2. the land */
    parallel(w, FW_H, threads, land_rows, NULL);
    memcpy(w->tiles, gNext, sizeof gNext);

    /* 3. where the creatures are, and what they will do */
    {
        int n = 0;
        for (int i = 0; i < w->ncr; i++)
            if (w->cr[i].kind)
                w->cr[n++] = w->cr[i];        /* the dead go; order kept */
        /* homes are indices: villages are not compacted, creatures are */
        w->ncr = n;
    }
    for (int i = 0; i < GW * GH; i++)
        gHead[i] = -1;
    for (int i = w->ncr - 1; i >= 0; i--) {
        int g = (w->cr[i].y / CELL) * GW + w->cr[i].x / CELL;
        gNextC[i] = gHead[g];
        gHead[g] = i;
    }
    parallel(w, w->ncr, threads, think, NULL);

    /* 4. carry it out, in creature order (those born now act next tick) */
    int nsheep = 0;
    for (int i = 0; i < w->ncr; i++)
        nsheep += w->cr[i].kind == K_SHEEP;
    for (int i = 0, n = w->ncr; i < n; i++) {
        FwCreature *c = &w->cr[i];
        Intent *in = &gIntent[i];
        FwTile *t;
        if (!c->kind)
            continue;
        c->task = in->task;
        c->tx = in->tx;
        c->ty = in->ty;
        switch (in->act) {
        case ACT_MOVE: {
            int nx = c->x + in->dx, ny = c->y + in->dy;
            if (fw_walkable(w, nx, ny, c->kind)) {
                c->x = (int16_t)nx;
                c->y = (int16_t)ny;
            } else if (fw_walkable(w, nx, c->y, c->kind)) {
                c->x = (int16_t)nx;
            } else if (fw_walkable(w, c->x, ny, c->kind)) {
                c->y = (int16_t)ny;
            } else {
                c->tx = c->x;          /* blocked: choose again */
                c->ty = c->y;
                if (c->task == TASK_FOUND)
                    c->task = TASK_WANDER;
            }
            break;
        }
        case ACT_ATTACK: {
            FwCreature *o = &w->cr[in->target];
            if (o->kind && iabs(o->x - c->x) <= 1 && iabs(o->y - c->y) <= 1) {
                int dmg = (c->kind == K_WOLF ? 12 : c->kind == K_STOUT ? 14 :
                           c->kind == K_GRIM ? 15 : 11) + (int)(fw_rand(w, c->id, 1, 6) % 8);
                if (o->hp <= dmg) {
                    kill(w, o);
                    if (c->food < 200)
                        c->food = (uint8_t)(c->food + 40 > 200 ? 200 : c->food + 40);
                } else {
                    o->hp = (uint8_t)(o->hp - dmg);
                }
            }
            break;
        }
        case ACT_FOUND:
            found_village(w, c);
            c->task = TASK_WANDER;     /* settled, or the place was taken */
            break;
        }
        /* the land hurts */
        t = &w->tiles[c->y * FW_W + c->x];
        if (t->fire || t->terrain == T_LAVA) {
            if (c->hp <= 35) kill(w, c); else c->hp = (uint8_t)(c->hp - 35);
        } else if (is_water(t->terrain)) {
            if (c->hp <= 10) kill(w, c); else c->hp = (uint8_t)(c->hp - 10);
        } else if (c->hp < (FW_IS_PERSON(c->kind) ? 100 : 60) && w->tick % 8 == 0) {
            c->hp++;
        }
        if (!c->kind)
            continue;
        /* days and old age */
        if ((w->tick + c->id) % 100 == 0) {
            int life = FW_IS_PERSON(c->kind) ? (c->kind == K_SYLVAN ? 160 : 90) : c->kind == K_WOLF ? 70 : 55;
            c->age++;
            if (c->age > life + (int)(fw_rand(w, c->id, 2, 7) % 30))
                kill(w, c);
            else if (c->kind == K_SHEEP && t->terrain == T_GRASS && fw_rand(w, c->id, 3, 8) % 6 == 0) {
                /* lambs, where the flock is not already crowded */
                int g = (c->y / CELL) * GW + c->x / CELL, near = 0;
                for (int j = gHead[g]; j >= 0 && near < 6; j = gNextC[j])
                    near += w->cr[j].kind == K_SHEEP;
                if (near < 6 && nsheep < 300 && spawn(w, K_SHEEP, c->x, c->y))
                    nsheep++;
            }
            else if (c->kind == K_WOLF && c->food > 120) {
                c->food = 40;
                spawn(w, K_WOLF, c->x, c->y);
            } else if (c->kind == K_WOLF && c->food > 0) {
                c->food = (uint8_t)(c->food > 8 ? c->food - 8 : 0);
            } else if (c->kind == K_WOLF && fw_rand(w, c->id, 4, 9) % 5 == 0) {
                kill(w, c);            /* starved */
            }
        }
    }

    /* 5. villages, every tenth tick */
    if (w->tick % 10 == 0)
        villages(w);
    w->tick++;
}

uint64_t fw_hash(const FwWorld *w)
{
    const uint64_t *p = (const uint64_t *)(const void *)w;
    uint64_t h = 0x9e3779b97f4a7c15ULL;
    for (size_t i = 0; i < FW_STATE_SIZE / 8; i++)
        h = fw_mix(h ^ p[i]);
    return h;
}

void fw_stats(const FwWorld *w, FwStats *s)
{
    memset(s, 0, sizeof *s);
    for (int i = 0; i < w->ncr; i++)
        if (w->cr[i].kind) {
            s->creatures++;
            if (FW_IS_PERSON(w->cr[i].kind))
                s->people++;
        }
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        s->villages += w->vil[v].alive;
    for (int k = 0; k < FW_MAX_KINGDOMS; k++)
        s->kingdoms += w->kin[k].alive;
    for (int i = 0; i < FW_W * FW_H; i++)
        s->burning += w->tiles[i].fire != 0;
}

void fw_describe(const FwWorld *w, int x, int y, char *out, int cap)
{
    static const char *const tn[T_COUNT] = {
        "deep sea", "shallow water", "beach", "grassland", "forest", "hills", "mountains",
        "snow", "lava", "rock", "ash", "farmland",
    };
    const FwTile *t;
    int n = 0;
    if (x < 0 || y < 0 || x >= FW_W || y >= FW_H) {
        snprintf(out, (size_t)cap, " ");
        return;
    }
    t = &w->tiles[y * FW_W + x];
    n = snprintf(out, (size_t)cap, "%s%s%s", tn[t->terrain], t->house ? ", a house" : "",
                 t->fire ? ", burning" : "");
    if (t->village && n < cap) {
        const FwVillage *v = &w->vil[t->village - 1];
        const FwKingdom *k = v->kingdom ? &w->kin[v->kingdom - 1] : NULL;
        n += snprintf(out + n, (size_t)(cap - n), ". %s, a %s village of %s: %u people, %u houses",
                      v->name, fw_kind_names[v->race], k ? k->name : "no kingdom", v->pop, v->houses);
    }
    for (int i = 0; i < w->ncr && n < cap; i++) {
        const FwCreature *c = &w->cr[i];
        if (c->kind && c->x == x && c->y == y) {
            snprintf(out + n, (size_t)(cap - n), ". Here: a %s, %u days old", fw_kind_names[c->kind], c->age);
            break;
        }
    }
}
