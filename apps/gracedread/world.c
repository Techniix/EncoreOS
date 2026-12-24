/*
 * Grace & Dread: making worlds, naming things, telling what happened, and
 * worlds as bytes (sim.h). The rules themselves are in sim.c.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "simint.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------- terrain */

static int iabs256(int v) { return v < 0 ? -v : v; }

int fw_terrain_for(int h)
{
    if (h < 72) return T_DEEP;
    if (h < 90) return T_SHALLOW;
    if (h < 97) return T_SAND;
    if (h < 165) return T_GRASS;
    if (h < 188) return T_HILLS;
    if (h < 214) return T_MOUNTAIN;
    return T_SNOW;
}

/* value noise: a lattice of hashed heights, smooth between */
static int noise(uint64_t seed, int x, int y, int cell)
{
    int gx = x / cell, gy = y / cell, fx = (x % cell) * 256 / cell, fy = (y % cell) * 256 / cell;
    int v00 = (int)(fw_mix(seed ^ ((uint64_t)gx << 32 ^ (uint64_t)(uint32_t)gy)) & 255);
    int v10 = (int)(fw_mix(seed ^ ((uint64_t)(gx + 1) << 32 ^ (uint64_t)(uint32_t)gy)) & 255);
    int v01 = (int)(fw_mix(seed ^ ((uint64_t)gx << 32 ^ (uint64_t)(uint32_t)(gy + 1))) & 255);
    int v11 = (int)(fw_mix(seed ^ ((uint64_t)(gx + 1) << 32 ^ (uint64_t)(uint32_t)(gy + 1))) & 255);
    fx = fx * fx * (768 - 2 * fx) / 65536;
    fy = fy * fy * (768 - 2 * fy) / 65536;
    int a = v00 * (256 - fx) + v10 * fx, b = v01 * (256 - fx) + v11 * fx;
    return (a * (256 - fy) + b * fy) / 65536;
}

void fw_generate(FwWorld *w, uint64_t seed, int size)
{
    int W, H, s = 4 << (size > 0 ? size - 1 : 0);   /* feature size grows with the world */
    if (size < 0 || size >= SZ_COUNT)
        size = SZ_MEDIUM;
    W = fw_sizes[size][0];
    H = fw_sizes[size][1];
    memset(w, 0, FW_STATE_END);
    w->ncmd = 0;
    w->nfx = 0;
    w->magic = FW_MAGIC;
    w->version = FW_VERSION;
    w->laws = FW_ALL_LAWS;
    w->era = ERA_DAWN;
    w->seed = seed;
    w->next_id = 1;
    w->w = W;
    w->h = H;
    w->size = size;
    (void)s;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            FwTile *t = fw_tile(w, x, y);
            /* continents: two big octaves, then detail; the scale follows
               the world so a huge world has huge continents */
            int k = W / 5;
            int h = (noise(seed, x, y, k) * 10 + noise(seed + 1, x, y, k / 2) * 5 +
                     noise(seed + 2, x, y, k / 4) * 3 + noise(seed + 3, x, y, 8) * 2) / 20;
            int dx = (x - W / 2) * 256 / (W / 2), dy = (y - H / 2) * 256 / (H / 2);
            int d2 = (dx * dx + dy * dy) / 256;
            int temp, wetness, odd, jx, jy;
            h = h + 22 - d2 * 110 / 256;
            h = clampi(h, 0, 255);
            t->height = (uint8_t)h;
            t->terrain = (uint8_t)fw_terrain_for(h);
            /* biomes: cold at the poles, dry and wet bands */
            /* the borders wander, and neighbours reach into each other */
            jx = clampi(x + (noise(seed + 10, x, y, 9) - 128) / 16 + (noise(seed + 11, x, y, 4) - 128) / 48, 0, W - 1);
            jy = clampi(y + (noise(seed + 12, x, y, 9) - 128) / 16 + (noise(seed + 13, x, y, 4) - 128) / 48, 0, H - 1);
            temp = 256 - iabs256((jy - H / 2) * 512 / H) + noise(seed + 7, jx, jy, k / 2) / 2 - 64;
            wetness = noise(seed + 8, jx, jy, k / 2);
            odd = noise(seed + 14, jx, jy, k / 2);          /* where the rarer countries lie */
            if (temp < 62)
                t->biome = B_TUNDRA;
            else if (temp < 112)
                t->biome = B_BOREAL;
            else if (temp > 185 && wetness < 112)
                t->biome = odd > 142 ? B_BADLANDS : B_DESERT;
            else if (temp > 185 && wetness > 158)
                t->biome = B_JUNGLE;
            else if (wetness < 88)
                t->biome = B_SAVANNA;
            else if (wetness > 172 && odd > 132)
                t->biome = B_FUNGAL;
            else if (odd > 168)
                t->biome = B_AUTUMN;
            else if (odd < 84)
                t->biome = B_BLOSSOM;
            else
                t->biome = B_TEMPERATE;
            /* what the height makes of it: glowing stone above, reefs below */
            if (h >= 158 && odd > 118 && odd < 158 && temp > 62)
                t->biome = B_CRYSTAL;
            if (h >= 74 && h < 101 && temp > 165 && noise(seed + 15, jx, jy, k / 3) > 118)
                t->biome = B_CORAL;
            if (t->terrain == T_GRASS) {
                int f = noise(seed + 9, x, y, 24);
                if (t->biome == B_DESERT)
                    t->terrain = f > 200 ? T_GRASS : T_SAND;
                else if (t->biome == B_BADLANDS)
                    t->terrain = f > 214 ? T_FOREST : f < 70 ? T_SAND : T_GRASS;
                else if ((t->biome == B_JUNGLE && f > 110) || (t->biome == B_BOREAL && f > 118) || (t->biome == B_AUTUMN && f > 122) || (t->biome == B_FUNGAL && f > 128) || (t->biome != B_SAVANNA && f > 150) || f > 200)
                    t->terrain = T_FOREST;
                else if (((t->biome == B_JUNGLE || t->biome == B_FUNGAL) && wetness > 190 && h < 112) || (t->biome == B_BOREAL && wetness > 185 && h < 108))
                    t->terrain = T_SWAMP;
            }
            if (t->biome == B_TUNDRA && t->terrain == T_SHALLOW && temp < 40)
                t->terrain = T_ICE;
            if ((t->terrain == T_HILLS || t->terrain == T_MOUNTAIN)) {
                uint32_t r = (uint32_t)fw_mix(seed ^ ((uint64_t)x << 24) ^ (uint64_t)y ^ 0x0ae);
                if (r % 23 == 0 || (t->biome == B_BADLANDS && r % 11 == 0)) t->flags |= TF_ORE;
                if (r % 151 == 0) t->flags |= TF_GOLD;
            }
        }
    /* rivers: from high ground to the sea. Each step goes to a neighbour
       nearer the water, by a distance that counts height and wandering
       bands, so every river reaches water and none runs straight */
    {
        int *dist = malloc(sizeof *dist * (size_t)W * (size_t)H), *q = malloc(sizeof *q * (size_t)W * (size_t)H);
        int qh = 0, qt = 0;
        if (dist && q) {
            for (int k = 0; k < W * H; k++) {
                int tt = w->tiles[k].terrain;
                dist[k] = tt == T_DEEP || tt == T_SHALLOW ? 0 : -1;
                if (!dist[k]) q[qt++] = k;
            }
            /* how hard it is for water to come from each place: over high
               ground hard, and along bands that wander harder still, so that
               rivers wind. A first-in-first-out relaxation, so the outcome is
               the same on every machine */
            {
                uint8_t *in = calloc((size_t)W * (size_t)H, 1);
                int n = qt, cap = W * H;
                for (int k = 0; k < W * H; k++) if (dist[k] < 0) dist[k] = 1 << 28;
                while (in && n) {
                    int k = q[qh], x = k % W, y = k / W;
                    qh = (qh + 1) % cap, n--, in[k] = 0;
                    qt %= cap;
                    for (int d = 0; d < 4; d++) {
                        int nx = x + (d == 0) - (d == 1), ny = y + (d == 2) - (d == 3), j, c;
                        if (nx < 0 || ny < 0 || nx >= W || ny >= H)
                            continue;
                        j = ny * W + nx;
                        c = noise(seed + 40, nx, ny, 7) + noise(seed + 41, nx, ny, 15);
                        c = dist[k] + 7 + (c > 256 ? c - 256 : 256 - c) * 5 / 4 + (w->tiles[j].height > 97 ? (w->tiles[j].height - 97) / 2 : 0);
                        if (c >= dist[j]) continue;
                        dist[j] = c;
                        if (!in[j]) q[qt] = j, qt = (qt + 1) % cap, n++, in[j] = 1;
                    }
                }
                free(in);
            }
            for (int i = 0, made = 0; i < W * H / 40 && made < W * H / 5200; i++) {
                uint32_t r = (uint32_t)fw_mix(seed + 5000 + (uint64_t)i);
                int x = (int)(r % (uint32_t)W), y = (int)((r >> 16) % (uint32_t)H), near = 0, steps = 0;
                if (fw_tile(w, x, y)->height < 146 || dist[y * W + x] < 700 || dist[y * W + x] >= 1 << 28)
                    continue;
                for (int dy = -9; dy <= 9 && !near; dy++)
                    for (int dx = -9; dx <= 9 && !near; dx++)
                        near = x + dx >= 0 && y + dy >= 0 && x + dx < W && y + dy < H && (fw_tile(w, x + dx, y + dy)->flags & TF_RIVER);
                if (near) continue;
                made++;
                while (dist[y * W + x] > 0 && steps++ < W + H) {
                    int bx = -1, by = -1, best = dist[y * W + x];
                    fw_tile(w, x, y)->flags |= TF_RIVER;
                    for (int d = 0; d < 4; d++) {
                        int nx = x + (d == 0) - (d == 1), ny = y + (d == 2) - (d == 3);
                        if (nx >= 0 && ny >= 0 && nx < W && ny < H && dist[ny * W + nx] < best) best = dist[ny * W + nx], bx = nx, by = ny;
                    }
                    if (bx < 0 || (fw_tile(w, bx, by)->flags & TF_RIVER))      /* joining another: they flow on together */
                        break;
                    /* the land falls with the water: it never runs uphill */
                    if (fw_tile(w, bx, by)->height > fw_tile(w, x, y)->height && fw_tile(w, bx, by)->terrain != T_MOUNTAIN)
                        fw_tile(w, bx, by)->height = fw_tile(w, x, y)->height;
                    x = bx, y = by;
                }
            }
        }
        free(dist);
        free(q);
    }
    /* animals to start with, where each likes to live */
    for (int i = 0; i < W * H / 160; i++) {
        uint32_t r = (uint32_t)fw_mix(seed + 1000 + (uint64_t)i);
        int x = (int)(r % (uint32_t)W), y = (int)((r >> 16) % (uint32_t)H);
        const FwTile *t = fw_tile(w, x, y);
        uint32_t q = (r >> 8) % 12;
        int kind;
        /* each place its own creatures */
        if (t->terrain == T_DEEP || t->terrain == T_SHALLOW)
            kind = t->biome == B_CORAL && q > 9 && t->terrain == T_SHALLOW ? K_TURTLE : q < 10 ? K_FISH : 0;
        else if (t->terrain == T_SAND && t->biome != B_DESERT)
            kind = q < 5 ? K_CRAB : q < 7 ? K_TURTLE : 0;
        else if (t->biome == B_DESERT)
            kind = q < 5 ? K_CAMEL : q < 7 ? K_FOX : q < 8 ? K_LIZARD : 0;
        else if (t->biome == B_BADLANDS)
            kind = q < 4 ? K_LIZARD : q < 8 ? K_GOAT : q < 9 ? K_FOX : 0;
        else if (t->biome == B_BOREAL)
            kind = q < 5 ? K_ELK : q < 7 ? K_WOLF : q < 8 ? K_BEAR : t->terrain == T_FOREST ? K_SQUIRREL : 0;
        else if (t->biome == B_FUNGAL)
            kind = q < 5 ? K_SNAIL : q < 8 ? K_FROG : 0;
        else if (t->biome == B_CRYSTAL)
            kind = q < 5 ? K_GOAT : q < 7 ? K_EAGLE : 0;
        else if (t->biome == B_AUTUMN && t->terrain == T_FOREST)
            kind = q < 5 ? K_SQUIRREL : q < 7 ? K_FOX : q < 9 ? K_DEER : K_BOAR;
        else if (t->biome == B_TUNDRA)
            kind = q < 5 ? K_PENGUIN : q < 7 ? K_WOLF : q < 9 ? K_ELK : 0;
        else if (t->biome == B_JUNGLE)
            kind = q < 5 ? K_MONKEY : q < 7 ? K_FROG : q < 9 ? K_BOAR : 0;
        else if (t->terrain == T_SWAMP)
            kind = K_FROG;
        else if (t->terrain == T_FOREST)
            kind = q < 4 ? K_DEER : q < 6 ? K_BEAR : q < 8 ? K_BOAR : q < 10 ? K_FOX : K_EAGLE;
        else if (t->terrain == T_HILLS || t->terrain == T_MOUNTAIN)
            kind = q < 4 ? K_EAGLE : q < 6 ? K_BOAR : 0;
        else
            kind = q < 2 && t->biome != B_AUTUMN ? K_HORSE : q < 4 ? K_SHEEP : q < 7 ? K_RABBIT : q < 8 ? K_WOLF : q < 10 ? K_COW : K_CHICKEN;
        if (kind && fw_walkable(w, x, y, kind) && w->ncr < FW_MAX_CREATURES) {
            FwCreature *c = &w->cr[w->ncr++];
            memset(c, 0, sizeof *c);
            c->id = w->next_id++;
            c->kind = (uint8_t)kind;
            c->hp = (uint16_t)max_hp(c);
            c->food = 60;
            c->x = c->tx = (int16_t)x;
            c->y = c->ty = (int16_t)y;
        }
    }
}


/* --------------------------------------------------------------- texts */

void fw_describe(const FwWorld *w, int x, int y, char *out, int cap)
{
    static const char *const tn[T_COUNT] = {
        "deep sea", "shallow water", "sand", "grassland", "forest", "hills", "mountains",
        "snow", "lava", "rock", "ash", "farmland", "ice", "swamp",
    };
    const FwTile *t;
    int n;
    if (!fw_in(w, x, y)) {
        snprintf(out, (size_t)cap, " ");
        return;
    }
    t = fw_ctile(w, x, y);
    n = snprintf(out, (size_t)cap, "%s%s%s%s%s%s%s%s%s", tn[t->terrain], t->biome ? " (" : "", t->biome ? fw_biome_names[t->biome % B_COUNT] : "", t->biome ? ")" : "", t->building ? ", " : "",
                 fw_building_names[t->building < BL_COUNT ? t->building : 0],
                 t->flags & TF_GOLD ? ", gold" : t->flags & TF_ORE ? ", ore" : "",
                 t->flags & TF_ROAD ? ", a road" : t->flags & TF_RIVER ? ", a river" : "", t->fire ? ", burning" : "");
    if (t->village && n < cap) {
        const FwVillage *v = &w->vil[t->village - 1];
        const FwKingdom *k = v->kingdom ? &w->kin[v->kingdom - 1] : NULL;
        n += snprintf(out + n, (size_t)(cap - n), ". %s%s (%s): %u people", v->name,
                      v->capital ? ", capital" : "", k ? k->name : "free", v->pop);
        if (v->patron && n < cap)
            n += snprintf(out + n, (size_t)(cap - n), ", worships %s (faith %u)", fw_deity_name(w, v->patron - 1), v->faith);
        if (v->prayer && n < cap)
            n += snprintf(out + n, (size_t)(cap - n), ", praying for %s", fw_prayer_names[v->prayer]);
        if (v->culture && n < cap)
            n += snprintf(out + n, (size_t)(cap - n), "; %s", w->cul[v->culture - 1].name);
        if (v->creed && n < cap)
            n += snprintf(out + n, (size_t)(cap - n), ", %s", w->creed[v->creed - 1].name);
    }
    for (int i = 0; i < w->ncr && n < cap; i++) {
        const FwCreature *c = &w->cr[i];
        if (c->kind && c->x == x && c->y == y && !FW_IS_THING(c->kind)) {
            char name[48], tr[80] = "";
            fw_creature_name(w, c, name, sizeof name);
            for (int b = 0; b < TR_COUNT; b++)
                if (c->traits & (1 << b)) {
                    strncat(tr, tr[0] ? ", " : " (", sizeof tr - strlen(tr) - 1);
                    strncat(tr, fw_trait_names[b], sizeof tr - strlen(tr) - 1);
                }
            if (tr[0])
                strncat(tr, ")", sizeof tr - strlen(tr) - 1);
            n += snprintf(out + n, (size_t)(cap - n), ". %s%s%s, %u years, level %u%s", name,
                          c->flags & CF_PROPHET ? ", prophet" : c->flags & CF_RULER ? ", ruler" :
                          c->flags & CF_OUTLAW ? ", outlaw" : c->job ? ", " : "",
                          c->flags & (CF_PROPHET | CF_RULER | CF_OUTLAW) ? "" : fw_job_names[c->job < JOB_COUNT ? c->job : 0],
                          c->age, c->level, tr);
            if (c->strain && n < cap)
                snprintf(out + n, (size_t)(cap - n), ", sick with the %s", w->strain[c->strain - 1].name);
            break;
        }
    }
}

static const char *cul(const FwWorld *w, int k)
{
    return k > 0 && k <= FW_MAX_CULTURES ? w->cul[k - 1].name : "?";
}

static const char *crd(const FwWorld *w, int k)
{
    return k > 0 && k <= FW_MAX_CREEDS ? w->creed[k - 1].name : "a creed";
}

static const char *town(const FwWorld *w, int x, int y)
{
    int v = fw_in(w, x, y) ? fw_ctile(w, x, y)->village : 0;
    return v ? w->vil[v - 1].name : "a town";
}

void fw_event_text(const FwWorld *w, const FwEvent *e, char *out, int cap)
{
    const FwKingdom *ka = e->a && e->a <= FW_MAX_KINGDOMS ? &w->kin[e->a - 1] : NULL;
    const FwKingdom *kb = e->b && e->b <= FW_MAX_KINGDOMS ? &w->kin[e->b - 1] : NULL;
    const FwVillage *va = e->a && e->a <= FW_MAX_VILLAGES ? &w->vil[e->a - 1] : NULL;
    char year[24], name[48] = "someone";
    const FwCreature *c = e->id ? fw_find(w, e->id) : NULL;
    if (c)
        fw_creature_name(w, c, name, sizeof name);
    snprintf(year, sizeof year, "Year %u: ", e->tick / 100);
    switch (e->type) {
    case EV_KINGDOM:
        snprintf(out, (size_t)cap, "%sThe kingdom of %s rises among the %s.", year, ka ? ka->name : "?",
                 fw_race_plural[e->a8 < FW_RACES ? e->a8 : 0]);
        break;
    case EV_VILLAGE:
        snprintf(out, (size_t)cap, "%s%s is founded.", year, va ? va->name : "A village");
        break;
    case EV_WAR:
        snprintf(out, (size_t)cap, "%s%s declares war on %s!", year, ka ? ka->name : "?", kb ? kb->name : "?");
        break;
    case EV_PEACE:
        snprintf(out, (size_t)cap, "%s%s and %s make peace.", year, ka ? ka->name : "?", kb ? kb->name : "?");
        break;
    case EV_ALLIANCE:
        snprintf(out, (size_t)cap, "%s%s and %s become allies.", year, ka ? ka->name : "?", kb ? kb->name : "?");
        break;
    case EV_FALL:
        snprintf(out, (size_t)cap, "%sThe kingdom of %s has fallen.", year, ka ? ka->name : "?");
        break;
    case EV_KING:
        if (!strcmp(name, "someone")) snprintf(out, (size_t)cap, "%sA new ruler is crowned in %s.", year, ka ? ka->name : "?");
        else snprintf(out, (size_t)cap, "%s%s is crowned ruler of %s.", year, name, ka ? ka->name : "?");
        break;
    case EV_REBEL:
        snprintf(out, (size_t)cap, "%s%s breaks away from %s and stands alone.", year,
                 kb ? kb->name : "A town", ka ? ka->name : "its king");
        break;
    case EV_BOAT:
        snprintf(out, (size_t)cap, "%sSettlers from %s sail for distant shores.", year, va ? va->name : "a town");
        break;
    case EV_PLAGUE:
        snprintf(out, (size_t)cap, "%sA plague breaks out.", year);
        break;
    case EV_DISASTER: {
        static const char *const d[] = { "A meteor strikes the world.", "The Sunfall burns the land.",
                                         "The earth quakes.", "A volcano rises.", "A tornado tears across the land.",
                                         "Acid rain falls." };
        snprintf(out, (size_t)cap, "%s%s", year, d[e->a8 < 6 ? e->a8 : 0]);
        break;
    }
    case EV_MONSTER:
        snprintf(out, (size_t)cap, "%s%s appears.", year, c ? name : "A monster");
        break;
    case EV_RUIN:
        snprintf(out, (size_t)cap, "%s%s lies in ruins.", year, va ? va->name : "A village");
        break;
    case EV_CONQUER:
        snprintf(out, (size_t)cap, "%s%s conquers %s.", year, kb ? kb->name : "?",
                 e->id && e->id <= FW_MAX_VILLAGES ? w->vil[e->id - 1].name : "a town");
        break;
    case EV_LEGEND:
        snprintf(out, (size_t)cap, e->b ? "%s%s becomes a legend: %u foe%s fallen." : "%s%s becomes a legend.", year, name, e->b, e->b == 1 ? "" : "s");
        break;
    case EV_PRAYER:
        snprintf(out, (size_t)cap, "%s%s prays for %s.", year, va ? va->name : "A town",
                 fw_prayer_names[e->a8 < PR_COUNT ? e->a8 : 0]);
        break;
    case EV_ANSWER:
        snprintf(out, (size_t)cap, "%s%s answers the prayers of %s.", year, fw_deity_name(w, e->a8), va ? va->name : "a town");
        break;
    case EV_CONVERT:
        snprintf(out, (size_t)cap, "%s%s turns to %s.", year, va ? va->name : "A town", fw_deity_name(w, e->a8));
        break;
    case EV_SHRINE:
        snprintf(out, (size_t)cap, "%s%s raises a shrine to %s.", year, va ? va->name : "A town", fw_deity_name(w, e->a8));
        break;
    case EV_EVOLVE:
        snprintf(out, (size_t)cap, "%s%s's %s powers evolve: %s.", year, fw_deity_name(w, e->a8),
                 fw_family_names[e->a < FAM_COUNT ? e->a : 0],
                 fw_evolution_names[e->a < FAM_COUNT ? e->a : 0][e->b / 2 % 3][e->b & 1]);
        break;
    case EV_STRAIN: {
        const char *sn = e->a && e->a <= FW_MAX_STRAINS ? w->strain[e->a - 1].name : "plague";
        if (e->a8)
            snprintf(out, (size_t)cap, "%s%s looses the %s.", year, fw_deity_name(w, e->a8 - 1), sn);
        else
            snprintf(out, (size_t)cap, "%sThe %s breaks out in %s.", year, sn,
                     e->b && e->b <= FW_MAX_VILLAGES ? w->vil[e->b - 1].name : "a crowded town");
        break;
    }
    case EV_MUTATE:
        snprintf(out, (size_t)cap, "%sThe %s mutates into the %s.", year,
                 e->b && e->b <= FW_MAX_STRAINS ? w->strain[e->b - 1].name : "plague",
                 e->a && e->a <= FW_MAX_STRAINS ? w->strain[e->a - 1].name : "plague");
        break;
    case EV_ENDEMIC:
        snprintf(out, (size_t)cap, "%sThe %s is everywhere: %u are sick.", year,
                 e->a && e->a <= FW_MAX_STRAINS ? w->strain[e->a - 1].name : "plague", e->id);
        break;
    case EV_GONE:
        snprintf(out, (size_t)cap, e->id ? "%sThe %s dies out, after %u death%s." : "%sThe %s dies out and takes no one.", year,
                 e->a && e->a <= FW_MAX_STRAINS ? w->strain[e->a - 1].name : "plague", e->id, e->id == 1 ? "" : "s");
        break;
    case EV_CULTURE:
        if (e->b)
            snprintf(out, (size_t)cap, "%sThe %s ways grow out of the %s.", year, cul(w, e->a), cul(w, e->b));
        else
            snprintf(out, (size_t)cap, "%sThe %s ways take shape among the %s.", year, cul(w, e->a),
                     fw_race_plural[e->a8 < FW_RACES ? e->a8 : 0]);
        break;
    case EV_LANGUAGE:
        snprintf(out, (size_t)cap, "%s%s, a new tongue, grows out of %s.", year,
                 e->a && e->a <= FW_MAX_LANGUAGES ? w->lang[e->a - 1].name : "?",
                 e->b && e->b <= FW_MAX_LANGUAGES ? w->lang[e->b - 1].name : "an old one");
        break;
    case EV_CREED:
        snprintf(out, (size_t)cap, "%s%s is founded in %s, in worship of %s.", year, crd(w, e->a),
                 town(w, e->x, e->y), fw_deity_name(w, e->a8));
        break;
    case EV_SCHISM:
        snprintf(out, (size_t)cap, "%sSchism! %s breaks away from %s.", year, crd(w, e->a), crd(w, e->b));
        break;
    case EV_MISSION:
        snprintf(out, (size_t)cap, "%s%s's missionary %s brings %s to %s.", year, fw_deity_name(w, e->a8), name, crd(w, e->b),
                 va ? va->name : "a town");
        break;
    case EV_TEMPLE:
        snprintf(out, (size_t)cap, "%s%s raises %s to %s.", year, va ? va->name : "A town",
                 fw_building_names[e->b < BL_COUNT ? e->b : 0], fw_deity_name(w, e->a8));
        break;
    case EV_DYNASTY:
        snprintf(out, (size_t)cap, "%s%s takes the throne of %s: the house of %s begins.", year, name,
                 ka ? ka->name : "?", e->b && e->b <= FW_MAX_CLANS ? w->clan[e->b - 1].name : "?");
        break;
    case EV_PROPHET:
        snprintf(out, (size_t)cap, "%s%s anoints %s as prophet.", year, fw_deity_name(w, e->a8), name);
        break;
    case EV_PROPHET_DIED:
        snprintf(out, (size_t)cap, "%sThe prophet of %s is dead.", year, fw_deity_name(w, e->a8));
        break;
    case EV_PACT:
        snprintf(out, (size_t)cap, "%s%s is sworn.", year, e->a && e->a <= FW_MAX_ALLIANCES ? w->pact[e->a - 1].name : "A pact");
        break;
    case EV_PACT_JOIN:
        snprintf(out, (size_t)cap, "%s%s joins %s.", year, kb ? kb->name : "?",
                 e->a && e->a <= FW_MAX_ALLIANCES ? w->pact[e->a - 1].name : "a pact");
        break;
    case EV_PACT_END:
        snprintf(out, (size_t)cap, "%s%s is no more.", year, e->a && e->a <= FW_MAX_ALLIANCES ? w->pact[e->a - 1].name : "A pact");
        break;
    case EV_PLOT:
        switch (e->a8) {
        case PL_COUP: snprintf(out, (size_t)cap, "%sCoup in %s! %s seizes the throne.", year, ka ? ka->name : "?", name); break;
        case PL_ASSASSINATE: snprintf(out, (size_t)cap, "%sThe ruler of %s is murdered; %s's plot succeeded.", year,
                                      ka ? ka->name : "?", name); break;
        case PL_BETRAY: snprintf(out, (size_t)cap, "%s%s betrays its ally %s!", year, ka ? ka->name : "?", kb ? kb->name : "?"); break;
        case PL_UNITE: snprintf(out, (size_t)cap, "%s%s and %s unite as one kingdom.", year, ka ? ka->name : "?",
                                kb ? kb->name : "?"); break;
        default: snprintf(out, (size_t)cap, "%sA plot in %s succeeds.", year, ka ? ka->name : "?");
        }
        break;
    case EV_PLOT_FAIL:
        snprintf(out, (size_t)cap, "%sA plot against the ruler of %s is uncovered; the plotter is put to death.", year,
                 ka ? ka->name : "?");
        break;
    case EV_HOLY_WAR:
        snprintf(out, (size_t)cap, "%sHoly war! %s marches on the unbelievers of %s.", year, ka ? ka->name : "?",
                 kb ? kb->name : "?");
        break;
    case EV_ARMY:
        snprintf(out, (size_t)cap, "%s%s musters an army under %s.", year, ka ? ka->name : "?", name);
        break;
    case EV_SIEGE:
        snprintf(out, (size_t)cap, "%sThe armies of %s besiege %s.", year, ka ? ka->name : "?",
                 e->b && e->b <= FW_MAX_VILLAGES ? w->vil[e->b - 1].name : "a town");
        break;
    case EV_BAND:
        snprintf(out, (size_t)cap, e->a ? "%sBarbarians come out of the wild, led by %s." :
                                          "%sOutlaws gather on the roads around %s.", year, e->a ? name : town(w, e->x, e->y));
        break;
    case EV_RAID:
        snprintf(out, (size_t)cap, "%s%s is raided and burned by %s.", year, va ? va->name : "A town",
                 e->b && e->b <= FW_MAX_ARMIES ? w->army[e->b - 1].name : "outlaws");
        break;
    case EV_FORSAKEN:
        snprintf(out, (size_t)cap, "%sBetrayed by %s once too often, %s raises the Forsaken!", year, fw_deity_name(w, e->a8),
                 va ? va->name : "a town");
        break;
    case EV_FORSAKEN_END:
        snprintf(out, (size_t)cap, "%sThe Forsaken that hunted %s's faithful is destroyed.", year, fw_deity_name(w, e->a8));
        break;
    case EV_ERA:
        if (e->a == 1)
            snprintf(out, (size_t)cap, "%sThe Reckoning! Every people marches to the last battle.", year);
        else
            snprintf(out, (size_t)cap, "%sT%s begins. %s", year, fw_era_names[e->a8 < ERA_COUNT ? e->a8 : 0] + 1,
                     fw_era_text[e->a8 < ERA_COUNT ? e->a8 : 0]);
        break;
    case EV_ITEM: {
        const FwItem *I = e->a && e->a <= FW_MAX_ITEMS ? &w->item[e->a - 1] : NULL;
        char what[64];
        snprintf(what, sizeof what, "%s (%s %s)", I ? I->name : "a weapon",
                 I ? fw_material_names[FW_WEAPON_MAT(I->weapon) % MAT_COUNT] : "", I ? fw_weapon_names[FW_WEAPON_TYPE(I->weapon) % WP_COUNT] : "");
        if (e->a8)
            snprintf(out, (size_t)cap, "%s%s finds %s where its bearer fell.", year, name, what);
        else
            snprintf(out, (size_t)cap, "%sThe smiths of %s forge %s for %s.", year,
                     e->b && e->b <= FW_MAX_VILLAGES ? w->vil[e->b - 1].name : "a town", what, name);
        break;
    }
    case EV_ASCEND:
        snprintf(out, (size_t)cap, "%s%s ascends, worshipped in %u of %u towns!", year, fw_deity_name(w, e->a8), e->a, e->b);
        break;
    case EV_GOD: {
        const FwDeity *d = &fw_deities[e->a < D_COUNT ? e->a : 0];
        snprintf(out, (size_t)cap, "%s%s, %s, turns to this world.", year, d->name, d->title);
        break;
    }
    case EV_SIGN: {
        const FwDeity *d = &fw_deities[e->a < D_COUNT ? e->a : 0];
        snprintf(out, (size_t)cap, "%s%s uses %s near %s.", year, fw_deity_name(w, e->a8), d->sign, town(w, e->x, e->y));
        break;
    }
    case EV_RIFT:
        snprintf(out, (size_t)cap, "%sThe ground tears: %s opens near %s!", year, fw_rift_names[e->a8 % RF_COUNT],
                 e->b && e->b <= FW_MAX_VILLAGES ? w->vil[e->b - 1].name : "the towns");
        break;
    case EV_RIFT_SEALED:
        if (e->a && e->a <= RL_COUNT)
            snprintf(out, (size_t)cap, "%s%s closes a rift for good and finds %s. %s", year, fw_deity_name(w, e->a8),
                     fw_relic_names[e->a - 1], fw_relic_help[e->a - 1]);
        else
            snprintf(out, (size_t)cap, "%s%s closes a rift for good.", year, fw_deity_name(w, e->a8));
        break;
    case EV_RIFT_SHUT:
        snprintf(out, (size_t)cap, "%sMorning. The rift by %s sleeps again, the stronger for it; %u came through.", year, e->b && e->b <= FW_MAX_VILLAGES ? w->vil[e->b - 1].name : "a town", e->a);
        break;
    case EV_OMEN:
        snprintf(out, (size_t)cap, "%sThe sky darkens over %s. It will wake tonight, near %s.", year, fw_rift_names[e->a8 % RF_COUNT],
                 e->b && e->b <= FW_MAX_VILLAGES ? w->vil[e->b - 1].name : "the towns");
        break;
    case EV_TAKEN:
        snprintf(out, (size_t)cap, "%sSomeone from %s got up in the night and walked to the rift.", year,
                 e->a && e->a <= FW_MAX_VILLAGES ? w->vil[e->a - 1].name : "the road");
        break;
    case EV_SEAL:
        snprintf(out, (size_t)cap, "%sAn old seal gives up its words: %s", year, fw_seal_lines[e->a % FW_SEAL_LINES]);
        break;
    case EV_REMEMBER: {
        static const char *const what[RM_COUNT] = { "A hill gets up and looks around.", "An old road comes up out of the ground.",
                                                    "The rifts are held shut.", "The honoured dead stand with their towns.",
                                                    "The stone is warm today, everywhere." };
        snprintf(out, (size_t)cap, "%s%s", year, what[e->a % RM_COUNT]);
        break;
    }
    case EV_GIANT_LIES:
        snprintf(out, (size_t)cap, "%sThe giant lies down, and is a hill again.", year);
        break;
    case EV_SAINT:
        snprintf(out, (size_t)cap, "%s%s keeps the name of %s, saint %s.", year, va ? va->name : "A town",
                 e->a && e->a <= FW_SAINTS ? w->pan.saint[e->a - 1].name : "one of its own", fw_saint_names[e->a8 % ST_COUNT]);
        break;
    case EV_WING:
        snprintf(out, (size_t)cap, "%sSkyborn of %s take wing from the siege, to begin again on other heights.", year, va ? va->name : "a town");
        break;
    case EV_HERALD:
        snprintf(out, (size_t)cap, "%sA herald leads them out of the rift near %s.", year, va ? va->name : "a town");
        break;
    case EV_BORDER:
        snprintf(out, (size_t)cap, "%s%s warns %s off its land.", year, ka ? ka->name : "A kingdom", kb ? kb->name : "another");
        break;
    case EV_WONDER: {
        const char *g = fw_deity_name(w, e->a8), *n = fw_wonder_name(w->pan.god[e->a8 % FW_MAX_GODS].deity), *t = va ? va->name : "a town";
        if (e->b == 0) snprintf(out, (size_t)cap, "%s%s begins a great work in %s: the %s.", year, g, t, n);
        else if (e->b == 1) snprintf(out, (size_t)cap, "%sThe %s stands finished in %s. Glory to %s!", year, n, t, g);
        else snprintf(out, (size_t)cap, "%sThe %s will not be finished: %s has lost it.", year, n, g);
        break;
    }
    case EV_JOINT:
        snprintf(out, (size_t)cap, "%s%s and %s, together: a joint miracle by %s.", year, fw_deity_name(w, e->a8), fw_deity_name(w, e->a),
                 town(w, e->x, e->y));
        break;
    case EV_WARD_LOST:
        snprintf(out, (size_t)cap, "%s%s's %s is destroyed%s%s.", year, fw_deity_name(w, e->a8), fw_wards[e->a < WD_COUNT ? e->a : 1].name,
                 e->b ? " by " : "", e->b ? fw_deity_name(w, e->b - 1) : "");
        break;
    case EV_TASK:
        snprintf(out, (size_t)cap, "%s%s completes a task (+%u Glory).", year, fw_deity_name(w, e->a8), e->b);
        break;
    case EV_WORLD:
        snprintf(out, (size_t)cap, "%s%s. %s", year, fw_wevent_names[e->a8 % WE_COUNT], fw_wevent_text[e->a8 % WE_COUNT]);
        break;
    case EV_WORLD_WON: {
        static const char *const how[WE_COUNT] = { "is remembered", "keeps the falling star", "is praised by the oracle",
                                                   "is toasted at the festival", "brought down the leviathan", "outlasted the eclipse" };
        snprintf(out, (size_t)cap, "%s%s %s.", year, fw_deity_name(w, e->a8), how[e->a % WE_COUNT]);
        break;
    }
    case EV_GODS_PACT:
        snprintf(out, (size_t)cap, e->b ? "%s%s and %s swear a pact." : "%s%s offers %s a pact.", year, fw_deity_name(w, e->a8),
                 fw_deity_name(w, e->a));
        break;
    case EV_GODS_BREAK:
        snprintf(out, (size_t)cap, "%s%s breaks faith with %s!", year, fw_deity_name(w, e->a8), fw_deity_name(w, e->a));
        break;
    case EV_GODS_GIFT:
        snprintf(out, (size_t)cap, "%s%s gives %s %u Grace.", year, fw_deity_name(w, e->a8), fw_deity_name(w, e->a), e->b);
        break;
    case EV_ASCENDING:
        snprintf(out, (size_t)cap, "%s%s holds %u of %u towns. Win one over within three minutes, or it is over.", year, fw_deity_name(w, e->a8), e->a, e->b);
        break;
    case EV_LAST_ACT:
        snprintf(out, (size_t)cap, "%sThe last act begins. Glory counts double.", year);
        break;
    case EV_MATCH_END:
        snprintf(out, (size_t)cap, "%sIt is finished. %s stands first, with %u Glory.", year, fw_deity_name(w, e->a8), e->a);
        break;
    case EV_NIGHTFALL:
        snprintf(out, (size_t)cap, "%sNight %u falls.", year, e->a);
        break;
    case EV_NIGHT_END:
        if (e->b) snprintf(out, (size_t)cap, "%sDawn, at last. %u town%s stood through it.", year, e->b, e->b == 1 ? "" : "s");
        else snprintf(out, (size_t)cap, "%sThe last faithful town falls on night %u.", year, e->a);
        break;
    case EV_TRIAL:
        snprintf(out, (size_t)cap, e->a == 1 ? "%sTrial passed: %s." : "%sTrial failed: %s.", year, fw_trials[e->b % FW_TRIALS].name);
        break;
    default:
        snprintf(out, (size_t)cap, "%s...", year);
    }
}

void fw_stats(const FwWorld *w, FwStats *s)
{
    memset(s, 0, sizeof *s);
    for (int i = 0; i < w->ncr; i++) {
        int k = w->cr[i].kind;
        if (!k || FW_IS_THING(k))
            continue;
        s->creatures++;
        if (FW_IS_PERSON(k)) s->people++;
        else if (FW_IS_ANIMAL(k)) s->animals++;
        else s->monsters++;
    }
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        s->villages += w->vil[v].alive;
    for (int k = 0; k < FW_MAX_KINGDOMS; k++) {
        s->kingdoms += w->kin[k].alive;
        for (int j = k + 1; j < FW_MAX_KINGDOMS; j++)
            s->wars += w->rel[k][j] == 1 && w->kin[k].alive && w->kin[j].alive;
    }
    for (int i = 0; i < w->w * w->h; i++) {
        s->burning += w->tiles[i].fire != 0;
        s->shrines += w->tiles[i].building >= BL_SHRINE && w->tiles[i].building <= BL_CATHEDRAL;
    }
    for (int i = 0; i < w->ncr; i++)
        s->sick += w->cr[i].kind && w->cr[i].strain;
    for (int i = 0; i < FW_MAX_STRAINS; i++)
        s->strains += w->strain[i].alive;
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        s->prayers += w->vil[v].alive && w->vil[v].prayer;
    for (int k = 0; k < FW_MAX_CULTURES; k++) s->cultures += w->cul[k].alive;
    for (int k = 0; k < FW_MAX_LANGUAGES; k++) s->languages += w->lang[k].alive;
    for (int k = 0; k < FW_MAX_CREEDS; k++) s->creeds += w->creed[k].alive;
    for (int k = 0; k < FW_MAX_CLANS; k++) s->clans += w->clan[k].alive;
    for (int k = 0; k < FW_MAX_ALLIANCES; k++) s->alliances += w->pact[k].alive;
    for (int k = 0; k < FW_MAX_PLOTS; k++) s->plots += w->plot[k].alive;
    for (int k = 0; k < FW_MAX_ARMIES; k++) s->armies += w->army[k].alive;
    for (int i = 0; i < w->ncr; i++) s->outlaws += w->cr[i].kind && (w->cr[i].flags & CF_OUTLAW);
}

const FwCreature *fw_find(const FwWorld *w, uint32_t id)
{
    /* creatures stay in id order (sim.c only appends and compacts) */
    int lo = 0, hi = w->ncr - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (w->cr[m].id == id)
            return w->cr[m].kind ? &w->cr[m] : NULL;
        if (w->cr[m].id < id) lo = m + 1; else hi = m - 1;
    }
    return NULL;
}

/* ------------------------------------------------------------- as bytes */

/* After the header: the tiles in runs (count, tile), then the creatures,
   then everything else as it is. Little-endian, x86-64 layout: every
   player and every saved world is EncoreOS's. */

#define TAIL_START offsetof(FwWorld, vil)

size_t fw_save_bound(void)
{
    return 64 + (size_t)FW_MAX_W * FW_MAX_H * (sizeof(FwTile) + 2) + sizeof(FwCreature) * FW_MAX_CREATURES +
           (FW_STATE_END - TAIL_START) + 32;
}

/* bytes in one number, to know them again */
static uint64_t sum_of(const uint8_t *p, size_t n)
{
    uint64_t h = 0x9e3779b97f4a7c15ULL ^ n;
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        uint64_t v;
        memcpy(&v, p + i, 8);
        h = fw_mix(h ^ v);
    }
    for (; i < n; i++) h = fw_mix(h ^ p[i]);
    return h;
}

size_t fw_save(const FwWorld *w, uint8_t *out, size_t cap)
{
    size_t n = 0;
    int total = w->w * w->h;
#define PUT(p, len) do { if (n + (len) > cap) return 0; memcpy(out + n, (p), (len)); n += (len); } while (0)
    PUT(w, offsetof(FwWorld, tiles));
    for (int i = 0; i < total;) {
        uint16_t run = 1;
        while (i + run < total && run < 65535 && !memcmp(&w->tiles[i], &w->tiles[i + run], sizeof(FwTile)))
            run++;
        PUT(&run, 2);
        PUT(&w->tiles[i], sizeof(FwTile));
        i += run;
    }
    PUT(&w->ncr, 4);
    PUT(w->cr, sizeof(FwCreature) * (size_t)w->ncr);
    PUT((const uint8_t *)w + TAIL_START, FW_STATE_END - TAIL_START);
    {
        /* last, how large the state is and a sum over all of the above */
        uint32_t size = (uint32_t)FW_STATE_END;
        uint64_t sum = sum_of(out, n);
        PUT("FWS1", 4);
        PUT(&size, 4);
        PUT(&sum, 8);
    }
#undef PUT
    return n;
}

/* a world of version 3 had four peoples, thirteen kinds of animal fewer to
   tell apart, and 72 powers: its creatures are renumbered, its gods read in
   the size they had */
#define V3_POWERS 72
static uint8_t kind_from3(uint8_t k)
{
    return k < 5 ? k : (uint8_t)(k < 21 ? k + 4 : k + 11);
}

/* a world may come from a disk that has aged or from someone who means harm:
   every number in it that finds a place in a table is within the table, every
   name ends. 0: it is not one of ours */
static int sane(FwWorld *t)
{
    int total = t->w * t->h;
#define NAME(s) ((s)[sizeof(s) - 1] = 0)
#define SPOT(X, Y) ((X) >= 0 && (Y) >= 0 && (X) < t->w && (Y) < t->h)
    if (t->mode >= FW_MODES || t->era >= ERA_COUNT || t->winner > FW_MAX_GODS || t->size < 0 || t->size >= SZ_COUNT || t->ncarried < 0 || t->ncarried > FW_MAX_CARRIED)
        return 0;
    for (int i = 0; i < total; i++) {
        const FwTile *q = &t->tiles[i];
        if (q->terrain >= T_COUNT || q->biome >= B_COUNT || q->building >= BL_COUNT || q->village > FW_MAX_VILLAGES) return 0;
    }
    for (int i = 0; i < t->ncr; i++) {
        const FwCreature *c = &t->cr[i];
        int held = c->x < 0 && c->y < 0;                    /* in a god's hand */
        if (c->kind >= K_COUNT || (!held && !SPOT(c->x, c->y)) || c->village > FW_MAX_VILLAGES || c->kingdom > FW_MAX_KINGDOMS || c->job >= JOB_COUNT ||
            c->culture > FW_MAX_CULTURES || c->creed > FW_MAX_CREEDS || c->clan > FW_MAX_CLANS || c->item > FW_MAX_ITEMS || c->army > FW_MAX_ARMIES)
            return 0;
        if ((i && c->id <= t->cr[i - 1].id) || c->id >= t->next_id) return 0;     /* fw_find halves the list */
    }
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        FwVillage *V = &t->vil[v];
        NAME(V->name);
        if (V->alive && (!SPOT(V->cx, V->cy) || V->race >= FW_RACES || V->kingdom > FW_MAX_KINGDOMS || V->patron > FW_MAX_GODS || V->prayer >= PR_COUNT ||
                         V->temple >= BL_COUNT || V->culture > FW_MAX_CULTURES || V->creed > FW_MAX_CREEDS || V->language > FW_MAX_LANGUAGES)) return 0;
    }
    for (int k = 0; k < FW_MAX_KINGDOMS; k++) {
        FwKingdom *K = &t->kin[k];
        NAME(K->name);
        if (K->race >= FW_RACES || K->alliance > FW_MAX_ALLIANCES || K->capital > FW_MAX_VILLAGES || K->clan > FW_MAX_CLANS || K->culture > FW_MAX_CULTURES || K->creed > FW_MAX_CREEDS) return 0;
    }
    for (int i = 0; i < FW_MAX_VOLCANOES; i++)
        if (t->volc[i].alive && !SPOT(t->volc[i].x, t->volc[i].y)) return 0;
    for (int i = 0; i < FW_MAX_CULTURES; i++) {
        NAME(t->cul[i].name);
        if (t->cul[i].race >= FW_RACES || t->cul[i].language > FW_MAX_LANGUAGES || t->cul[i].parent > FW_MAX_CULTURES || t->cul[i].origin > FW_MAX_VILLAGES) return 0;
    }
    for (int i = 0; i < FW_MAX_LANGUAGES; i++) {
        NAME(t->lang[i].name);
        if (t->lang[i].race >= FW_RACES || t->lang[i].parent > FW_MAX_LANGUAGES) return 0;
    }
    for (int i = 0; i < FW_MAX_CREEDS; i++) {
        NAME(t->creed[i].name);
        if (t->creed[i].god > FW_MAX_GODS || t->creed[i].parent > FW_MAX_CREEDS || t->creed[i].holy > FW_MAX_VILLAGES) return 0;
    }
    for (int i = 0; i < FW_MAX_CLANS; i++) {
        NAME(t->clan[i].name);
        if (t->clan[i].race >= FW_RACES || t->clan[i].kingdom > FW_MAX_KINGDOMS) return 0;
    }
    for (int i = 0; i < FW_MAX_ALLIANCES; i++) {
        NAME(t->pact[i].name);
        if (t->pact[i].leader > FW_MAX_KINGDOMS) return 0;
    }
    for (int i = 0; i < FW_MAX_PLOTS; i++)
        if (t->plot[i].alive && (t->plot[i].type >= PL_COUNT || !t->plot[i].kingdom || t->plot[i].kingdom > FW_MAX_KINGDOMS)) return 0;
    for (int i = 0; i < FW_MAX_ARMIES; i++) {
        NAME(t->army[i].name);
        if (t->army[i].alive && (t->army[i].kingdom > FW_MAX_KINGDOMS || t->army[i].target > FW_MAX_VILLAGES || t->army[i].home > FW_MAX_VILLAGES)) return 0;
    }
    for (int i = 0; i < FW_MAX_ITEMS; i++) {
        NAME(t->item[i].name);
        if (t->item[i].town > FW_MAX_VILLAGES) return 0;
    }
    for (int i = 0; i < FW_MAX_STRAINS; i++) NAME(t->strain[i].name);
    if (t->pan.trial > FW_TRIALS || t->pan.rifts >= RS_COUNT || t->pan.event.kind >= WE_COUNT || (t->pan.event.kind && !SPOT(t->pan.event.x, t->pan.event.y)))
        return 0;
    for (int g = 0; g < FW_MAX_GODS; g++) {
        const FwPanGod *P = &t->pan.god[g];
        if (P->deity >= D_COUNT || P->ai > 3 || (P->building && !SPOT(P->wonder_x, P->wonder_y))) return 0;
        for (int k = 0; k < FW_TASKS; k++)
            if (P->task[k].kind >= TK_COUNT || P->task[k].town > FW_MAX_VILLAGES) return 0;
        for (int f = 0; f < FAM_COUNT; f++)
            if (t->god[g].tier[f] > 3) return 0;
    }
    for (int i = 0; i < FW_MAX_WARDS; i++) {
        const FwWard *W = &t->pan.ward[i];
        if (W->alive && (!W->kind || W->kind >= WD_COUNT || W->god >= FW_MAX_GODS || !W->level || W->level > 3 || !SPOT(W->x, W->y))) return 0;
    }
    for (int i = 0; i < FW_MAX_RIFTS; i++) {
        const FwRift *R = &t->pan.rift[i];
        if (!R->alive) continue;
        if (R->state > RA_OPEN || R->flavour >= RF_COUNT || R->town > FW_MAX_VILLAGES || R->boss >= K_COUNT || !SPOT(R->x, R->y)) return 0;
        for (int k = 0; k < FW_RIFT_KINDS; k++)
            if (R->kinds[k] >= K_COUNT) return 0;
    }
    for (int i = 0; i < FW_MAX_SEALS; i++)
        if (t->pan.seal[i].alive && (!SPOT(t->pan.seal[i].x, t->pan.seal[i].y) || t->pan.seal[i].kind >= RM_COUNT || t->pan.seal[i].line >= FW_SEAL_LINES)) return 0;
#undef NAME
#undef SPOT
    return 1;
}

int fw_load_why;

int fw_load(FwWorld *w, const uint8_t *in, size_t len)
{
    static FwWorld t;                 /* checked whole before it replaces w */
    size_t n = 0;
    int total;
#define GET(p, l) do { if (n + (l) > len) return 0; memcpy((p), in + n, (l)); n += (l); } while (0)
    fw_load_why = FWL_NOT;
    memset(&t, 0, FW_STATE_END);
    if (len < offsetof(FwWorld, tiles)) return 0;
    GET(&t, offsetof(FwWorld, tiles));
    if (t.magic == FW_MAGIC) fw_load_why = t.version > FW_VERSION ? FWL_NEWER : t.version < 3 ? FWL_OLDER : FWL_DAMAGED;
    if (fw_load_why == FWL_DAMAGED && len > 16 && !memcmp(in + len - 16, "FWS1", 4)) {
        uint32_t size;
        uint64_t sum;
        memcpy(&size, in + len - 12, 4);
        memcpy(&sum, in + len - 8, 8);
        len -= 16;
        if (sum != sum_of(in, len)) return 0;
        if (t.version == FW_VERSION && size != (uint32_t)FW_STATE_END) {
            fw_load_why = FWL_OLDER;                       /* between two versions */
            return 0;
        }
    }
    if (t.magic != FW_MAGIC || (t.version != FW_VERSION && t.version != 3) || t.w < 16 || t.h < 16 || t.w > FW_MAX_W || t.h > FW_MAX_H)
        return 0;
    total = t.w * t.h;
    for (int i = 0; i < total;) {
        uint16_t run;
        FwTile tile;
        GET(&run, 2);
        GET(&tile, sizeof tile);
        if (!run || i + run > total)
            return 0;
        for (int k = 0; k < run; k++)
            t.tiles[i + k] = tile;
        i += run;
    }
    GET(&t.ncr, 4);
    if (t.ncr < 0 || t.ncr > FW_MAX_CREATURES)
        return 0;
    GET(t.cr, sizeof(FwCreature) * (size_t)t.ncr);
    if (t.version == 3) {
        /* a world from before the pantheon: it gets an empty one */
        size_t god3 = offsetof(FwGod, ready) + 2 * V3_POWERS * sizeof(uint32_t);
        GET((uint8_t *)&t + TAIL_START, offsetof(FwWorld, god) - TAIL_START);
        for (int g = 0; g < FW_MAX_GODS; g++) {
            uint8_t raw[offsetof(FwGod, ready) + 2 * V3_POWERS * sizeof(uint32_t)];
            GET(raw, god3);
            memcpy(&t.god[g], raw, offsetof(FwGod, ready));
        }
        GET((uint8_t *)&t + offsetof(FwWorld, strain), offsetof(FwWorld, pan) - offsetof(FwWorld, strain));
        for (int i = 0; i < t.ncr; i++)
            t.cr[i].kind = kind_from3(t.cr[i].kind);
        t.version = FW_VERSION;
        t.pan.start = t.tick;
    } else {
        GET((uint8_t *)&t + TAIL_START, FW_STATE_END - TAIL_START);
    }
#undef GET
    if (n != len) return 0;                                /* and nothing after it */
    if (!sane(&t))
        return 0;
    memcpy(w, &t, FW_STATE_END);
    w->ncmd = 0;
    w->nfx = 0;
    fw_load_why = FWL_FINE;
    return 1;
}

uint64_t fw_hash(const FwWorld *w)
{
    uint64_t h = 0x9e3779b97f4a7c15ULL;
    const uint8_t *parts[3] = { (const uint8_t *)w->tiles, (const uint8_t *)w->cr, (const uint8_t *)w + TAIL_START };
    size_t lens[3] = { sizeof(FwTile) * (size_t)(w->w * w->h), sizeof(FwCreature) * (size_t)w->ncr,
                       FW_STATE_END - TAIL_START };
    h = fw_mix(h ^ w->tick) ^ fw_mix(w->seed) ^ fw_mix(w->next_id);
    for (int p = 0; p < 3; p++) {
        const uint8_t *q = parts[p];
        size_t i = 0;
        for (; i + 8 <= lens[p]; i += 8) {
            uint64_t v;
            memcpy(&v, q + i, 8);
            h = fw_mix(h ^ v);
        }
        for (; i < lens[p]; i++)
            h = fw_mix(h ^ q[i]);
    }
    return h;
}
