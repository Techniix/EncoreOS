/*
 * Grace & Dread: the rules (sim.h, docs/design/grace-and-dread.md).
 *
 * A tick:
 *   1. the commands for this tick, in the order they were given (each god's
 *      powers, shaped by the evolutions that god has chosen);
 *   2. the land: fire, growth, acid, corruption, lava, ice, every tile
 *      computed from the previous tick's land, in bands on every core;
 *   3. volcanoes erupt when their time comes;
 *   4. the creatures decide, in parallel, from the previous tick's world;
 *   5. their decisions are carried out in creature order (one core), with
 *      the things that move (boats, tornadoes, falling stars) and the
 *      plagues that spread and mutate;
 *   6. every 10 ticks the villages (food, wood, stone, gold, building,
 *      births with inherited traits, settlers, boats, roads, territory,
 *      prayers, shrines, conquest);
 *   7. every 50 ticks the kingdoms (kings, capitals, diplomacy, rebellion)
 *      and faith (shrines and prophets give Grace);
 *   8. every 100 ticks the plague strains are counted.
 * Integer arithmetic only and every random number from fw_rand, so the
 * result is the same on every machine and network games stay in step.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "simint.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { ACT_NONE, ACT_MOVE, ACT_ATTACK, ACT_FOUND, ACT_BREATH, ACT_BEAM, ACT_PREACH };

/* what each kind is like: health, blow, pace (moves in 16 ticks), sight,
   and its role: who it hunts, who hunts it */
enum { RO_PERSON, RO_GRAZER, RO_PREDATOR, RO_NEUTRAL, RO_MONSTER, RO_GUARDIAN, RO_THING };
static const struct { uint16_t hp; uint8_t dmg, pace, sight, role; } kKind[K_COUNT] = {
    [K_FOLK] = { 100, 11, 10, 6, RO_PERSON },    [K_SYLVAN] = { 90, 10, 11, 7, RO_PERSON },
    [K_STOUT] = { 130, 14, 8, 5, RO_PERSON },    [K_GRIM] = { 120, 15, 10, 6, RO_PERSON },
    [K_ORC] = { 150, 17, 10, 7, RO_PERSON },     [K_OGRE] = { 340, 30, 6, 5, RO_PERSON },
    [K_SKY] = { 70, 10, 13, 11, RO_PERSON },     [K_MER] = { 100, 11, 10, 7, RO_PERSON },
    [K_SHEEP] = { 40, 0, 5, 3, RO_GRAZER },      [K_DEER] = { 50, 0, 8, 4, RO_GRAZER },
    [K_WOLF] = { 70, 12, 10, 7, RO_PREDATOR },   [K_BEAR] = { 140, 20, 7, 5, RO_PREDATOR },
    [K_RABBIT] = { 15, 0, 12, 3, RO_GRAZER },    [K_FOX] = { 40, 8, 11, 6, RO_PREDATOR },
    [K_BOAR] = { 80, 12, 8, 4, RO_NEUTRAL },     [K_COW] = { 70, 0, 4, 3, RO_GRAZER },
    [K_CHICKEN] = { 10, 0, 6, 2, RO_GRAZER },    [K_CAMEL] = { 90, 4, 7, 4, RO_GRAZER },
    [K_PENGUIN] = { 30, 2, 5, 3, RO_GRAZER },    [K_MONKEY] = { 40, 5, 12, 5, RO_NEUTRAL },
    [K_CRAB] = { 30, 6, 5, 3, RO_NEUTRAL },      [K_FISH] = { 10, 0, 10, 3, RO_GRAZER },
    [K_EAGLE] = { 40, 10, 14, 10, RO_PREDATOR }, [K_FROG] = { 8, 0, 8, 2, RO_GRAZER },
    [K_HORSE] = { 90, 3, 14, 6, RO_GRAZER },     [K_GOAT] = { 45, 4, 8, 4, RO_GRAZER },
    [K_ELK] = { 90, 6, 7, 5, RO_GRAZER },        [K_LIZARD] = { 20, 2, 9, 3, RO_GRAZER },
    [K_TURTLE] = { 60, 0, 2, 2, RO_GRAZER },     [K_SNAIL] = { 40, 0, 1, 2, RO_GRAZER },
    [K_SQUIRREL] = { 8, 0, 13, 3, RO_GRAZER },
    [K_SKELETON] = { 80, 12, 8, 8, RO_MONSTER }, [K_ZOMBIE] = { 90, 10, 6, 8, RO_MONSTER },
    [K_DEMON] = { 160, 18, 9, 9, RO_MONSTER },   [K_RIME] = { 180, 16, 6, 7, RO_MONSTER },
    [K_TROLL] = { 260, 24, 6, 6, RO_MONSTER },   [K_GOLEM] = { 400, 30, 4, 5, RO_GUARDIAN },
    [K_WRAITH] = { 120, 16, 11, 9, RO_MONSTER }, [K_SLIME] = { 60, 6, 5, 5, RO_MONSTER },
    [K_TREANT] = { 350, 26, 4, 7, RO_GUARDIAN }, [K_HARPY] = { 90, 12, 13, 9, RO_MONSTER },
    [K_SANDWORM] = { 500, 40, 9, 6, RO_MONSTER },[K_SERPENT] = { 600, 40, 10, 9, RO_MONSTER },
    [K_DRAGON] = { 900, 45, 13, 14, RO_MONSTER },[K_VISITOR] = { 400, 30, 12, 12, RO_MONSTER },
    [K_TITAN] = { 2000, 70, 12, 8, RO_MONSTER }, [K_PHOENIX] = { 700, 35, 13, 12, RO_MONSTER },
    [K_FORSAKEN] = { 1500, 50, 10, 16, RO_MONSTER },
    [K_BOAT] = { 120, 0, 12, 0, RO_THING },      [K_TORNADO] = { 1, 0, 16, 0, RO_THING },
    [K_METEOR] = { 1, 0, 0, 0, RO_THING },       [K_SUNFALL] = { 1, 0, 0, 0, RO_THING },
    [K_CARAVAN] = { 60, 0, 8, 0, RO_THING },     [K_SKIFF] = { 60, 0, 8, 0, RO_THING },
};

/* where a kind likes to be (wandering leans that way; 0 anywhere) */
static int habitat_ok(int kind, const FwTile *t)
{
    switch (kind) {
    case K_CAMEL: case K_SANDWORM: return t->biome == B_DESERT || t->terrain == T_SAND;
    case K_PENGUIN: return t->biome == B_TUNDRA || t->terrain == T_ICE || t->terrain == T_SNOW;
    case K_MONKEY: return t->biome == B_JUNGLE || t->terrain == T_FOREST;
    case K_CRAB: return t->terrain == T_SAND || t->terrain == T_SHALLOW;
    case K_FROG: case K_SLIME: return t->terrain == T_SWAMP || t->wet || t->terrain == T_GRASS;
    case K_BEAR: return !t->village && (t->terrain == T_FOREST || t->terrain == T_HILLS);
    case K_BOAR: case K_DEER: case K_FOX: case K_TREANT: return t->terrain == T_FOREST;
    case K_SHEEP: case K_COW: case K_RABBIT: case K_CHICKEN: return t->terrain == T_GRASS || t->terrain == T_FARM;
    case K_TROLL: case K_GOLEM: case K_HARPY: case K_EAGLE: return t->terrain == T_HILLS || t->terrain == T_MOUNTAIN;
    case K_SERPENT: return t->terrain == T_DEEP;
    case K_WOLF: return !t->village && (t->terrain == T_FOREST || t->terrain == T_HILLS || t->biome == B_BOREAL || t->biome == B_TUNDRA);
    case K_HORSE: return t->terrain == T_GRASS && (t->biome == B_SAVANNA || t->biome == B_TEMPERATE || t->biome == B_BLOSSOM);
    case K_GOAT: return t->terrain == T_HILLS || t->biome == B_BADLANDS || t->biome == B_CRYSTAL;
    case K_ELK: return t->biome == B_BOREAL || t->biome == B_TUNDRA;
    case K_LIZARD: return t->biome == B_BADLANDS || t->biome == B_DESERT;
    case K_TURTLE: return t->terrain == T_SAND || t->terrain == T_SHALLOW;
    case K_SNAIL: return t->biome == B_FUNGAL || t->terrain == T_SWAMP;
    case K_SQUIRREL: return t->terrain == T_FOREST;
    }
    return 1;
}

/* what a predator will eat */
static int prey_of(int hunter, int prey)
{
    switch (hunter) {
    case K_WOLF: return prey == K_SHEEP || prey == K_DEER || prey == K_RABBIT || prey == K_CHICKEN || prey == K_COW || prey == K_ELK || prey == K_GOAT;
    case K_BEAR: return prey == K_DEER || prey == K_BOAR || prey == K_FISH || prey == K_SHEEP;
    case K_FOX: return prey == K_RABBIT || prey == K_CHICKEN || prey == K_FROG || prey == K_SQUIRREL || prey == K_LIZARD;
    case K_EAGLE: return prey == K_RABBIT || prey == K_FISH || prey == K_CHICKEN || prey == K_FROG;
    case K_SERPENT: return prey == K_FISH;
    }
    return 0;
}

/* how much a hunter has to eat: it only breeds while the wild can feed one more */
static int prey_count(int hunter, const int *nkind)
{
    int n = 0;
    for (int k = K_SHEEP; k <= K_SQUIRREL; k++)
        if (prey_of(hunter, k)) n += k == K_FISH ? nkind[k] / 4 : nkind[k];
    return n;
}

void fx(FwWorld *w, int type, int x, int y, int size, int x2, int y2)
{
    if (w->nfx < FW_MAX_FX)
        w->fx[w->nfx++] = (FwFx){ (uint8_t)type, (uint8_t)clampi(size, 0, 255), (int16_t)x, (int16_t)y,
                                  (int16_t)x2, (int16_t)y2 };
}

void chronicle(FwWorld *w, int type, int a8, int a, int b, int x, int y, uint32_t id)
{
    FwEvent *e = &w->chron[w->nchron % FW_CHRONICLE];
    e->tick = w->tick;
    e->type = (uint8_t)type;
    e->a8 = (uint8_t)a8;
    e->a = (uint16_t)a;
    e->b = (uint16_t)b;
    e->x = (int16_t)x;
    e->y = (int16_t)y;
    e->pad = 0;
    e->id = id;
    w->nchron++;
}

/* ------------------------------------------------- faith and evolution */

const int fw_mastery_needed[4] = { 0, 40, 160, 480 };
const int fw_evolution_cost[4] = { 0, 40, 150, 400 };

int fw_family_of(int p)
{
    switch (p) {
    case P_RAISE: case P_LOWER: case P_WATER: case P_SAND: case P_FOREST: case P_VOLCANO: case P_EARTHQUAKE:
    case P_SEED_TEMPERATE: case P_SEED_DESERT: case P_SEED_TUNDRA: case P_SEED_JUNGLE: case P_SEED_SAVANNA:
    case P_SEED_CORRUPT: case P_SEED_BOREAL: case P_SEED_AUTUMN: case P_SEED_BLOSSOM: case P_SEED_BADLANDS:
    case P_SEED_FUNGAL: case P_SEED_CRYSTAL: case P_SEED_CORAL:
        return FAM_EARTH;
    case P_RAIN: case P_ACID_RAIN: case P_LIGHTNING: case P_TORNADO:
        return FAM_STORM;
    case P_FIRE: case P_LAVA:
        return FAM_FIRE;
    case P_METEOR: case P_SUNFALL:
        return FAM_SKY;
    case P_PLAGUE:
        return FAM_PLAGUE;
    case P_BLESS: case P_CURSE: case P_MADNESS: case P_HEAL: case P_BOUNTY:
        return FAM_LIFE;
    default:
        return p >= P_FOLK && p <= P_TITAN ? FAM_HOST : FAM_NONE;
    }
}

/* Folk love life and rain; Sylvans the storm and the wild; Stoutkin the
   earth and the forge; Grimlings fire and the host, and they admire wrath;
   Orcs the storm and a fight; Ogres the hills they come from, and healing
   hardly touches them; Skyborn anything that comes from above; Merfolk
   rain, tide and life, and not the shaking of the ground */
const int8_t fw_affinity[FW_RACES][FAM_COUNT] = {
    /*            EARTH STORM FIRE SKY PLAGUE LIFE HOST */
    /* none   */ { 0, 0, 0, 0, 0, 0, 0 },
    /* Folk   */ { 1, 1, -1, 0, -1, 2, 1 },
    /* Sylvan */ { 1, 2, -1, -1, -1, 1, 1 },
    /* Stout  */ { 2, -1, 1, 1, -1, 0, 0 },
    /* Grim   */ { 0, 0, 2, 1, 1, -1, 2 },
    /* Orc    */ { 1, 2, 1, 0, -1, -1, 2 },
    /* Ogre   */ { 2, 0, 0, 1, 0, -1, 1 },
    /* Sky    */ { -1, 2, -1, 2, -1, 1, 0 },
    /* Mer    */ { -1, 2, -1, 0, -1, 2, 0 },
};

/* in halves: -1 -> 1/2, 0 -> 1, 1 -> 3/2, 2 -> 2 */
int leaning(int race, int fam)
{
    if (race < 1 || race >= FW_RACES || fam < 0 || fam >= FAM_COUNT)
        return 2;
    return fw_affinity[race][fam] + 2 < 1 ? 1 : fw_affinity[race][fam] + 2;
}

/* a god's aspect: the family it has used most */
int aspect(const FwWorld *w, int god)
{
    int best = FAM_LIFE;
    for (int f = 0; f < FAM_COUNT; f++)
        if (w->god[god].mastery[f] > w->god[god].mastery[best])
            best = f;
    return best;
}

const uint16_t fw_cooldown[P_COUNT] = {
    [P_VOLCANO] = 600, [P_EARTHQUAKE] = 300, [P_LAVA] = 60, [P_SEED_CORRUPT] = 300,
    [P_ACID_RAIN] = 150, [P_LIGHTNING] = 20, [P_TORNADO] = 300, [P_METEOR] = 200, [P_SUNFALL] = 3000,
    [P_PLAGUE] = 600, [P_CURSE] = 150, [P_MADNESS] = 300, [P_FIRE] = 40, [P_ERASE] = 200,
    [P_HEAL] = 60, [P_BOUNTY] = 300, [P_BLESS] = 60,
    [P_SKELETON] = 150, [P_ZOMBIE] = 300, [P_DEMON] = 300, [P_RIME] = 300, [P_WOLF] = 100, [P_BEAR] = 100,
    [P_DRAGON] = 2000, [P_VISITOR] = 2000, [P_TITAN] = 4000, [P_MAGNET] = 100,
    [P_TROLL] = 150, [P_GOLEM] = 200, [P_WRAITH] = 150, [P_SLIME] = 150, [P_TREANT] = 150, [P_HARPY] = 150,
    [P_SANDWORM] = 300, [P_SERPENT] = 300, [P_PHOENIX] = 2000, [P_DISCORD] = 300,
    [P_FOLK] = 200, [P_SYLVAN] = 200, [P_STOUT] = 200, [P_GRIM] = 200, [P_ORC] = 200, [P_OGRE] = 200, [P_SKY] = 200, [P_MER] = 200,
};

int fw_god_of_player(const FwWorld *w, int player)
{
    return w->mode == FW_COOP ? 0 : player % FW_MAX_GODS;
}

int fw_power_ready(const FwWorld *w, int god, int power)
{
    const FwGod *g;
    if (w->mode < FW_ASCENSION || power < 0 || power >= P_COUNT || god < 0 || god >= FW_MAX_GODS)
        return 0;
    g = &w->god[god];
    if (power == P_TITAN && w->titan && w->tick < g->ready[power]) return (int)(g->ready[power] - w->tick);
    if (w->tick < g->window[power] || w->tick >= g->ready[power])
        return 0;
    return (int)(g->ready[power] - w->tick);
}

/* powers used once, not painted: no open window after use */
static int one_shot(int p)
{
    return p == P_VOLCANO || p == P_EARTHQUAKE || p == P_TORNADO || p == P_METEOR || p == P_SUNFALL ||
           p == P_LIGHTNING || p == P_DRAGON || p == P_VISITOR || p == P_TITAN || p == P_PHOENIX || p == P_ERASE || p == P_DISCORD;
}

/* shaping the land is nobody's wrath, until it is a rival's town that sinks */
static int gHostile;
static int hostile_land(const FwWorld *w, int god, int power, int x, int y, int r)
{
    if (w->mode < FW_ASCENSION || (power != P_WATER && power != P_LOWER && power != P_RAISE && power != P_SAND && power != P_FLATTEN))
        return 0;
    for (int dy = -r - 1; dy <= r + 1; dy++)
        for (int dx = -r - 1; dx <= r + 1; dx++) {
            const FwTile *t;
            int p;
            if (!fw_in(w, x + dx, y + dy))
                continue;
            t = fw_ctile(w, x + dx, y + dy);
            if (t->building && t->village && (p = w->vil[t->village - 1].patron) && p != god + 1 && !fw_pact(w, p - 1, god))
                return 1;
        }
    return 0;
}

/* 1: this use began the power's rest (it was not one more stroke of the same) */
static int use_power(FwWorld *w, int god, int power)
{
    FwGod *g = &w->god[god];
    int open = one_shot(power) || gHostile ? 0 : FW_BRUSH_WINDOW, base = gHostile ? 240 : fw_cooldown[power];
    if (w->mode < FW_ASCENSION || !base || w->tick < g->window[power])
        return 0;
    g->window[power] = w->tick + (uint32_t)open;
    {
        /* what a god is best at rests less, and so do all with the Wandering Compass */
        const FwPanGod *P = &w->pan.god[god];
        uint32_t rest = (uint32_t)base;
        if (P->deity && fw_deities[P->deity].family == fw_family_of(power)) rest = rest * 2 / 3;
        if ((P->relics >> RL_COMPASS) & 1) rest = rest * 3 / 4;
        g->ready[power] = w->tick + (uint32_t)open + rest;
    }
    return 1;
}

int fw_evolved(const FwWorld *w, int god, int fam, int tier, int branch)
{
    const FwGod *g;
    if (god < 0 || god >= FW_MAX_GODS || fam < 0 || fam >= FAM_COUNT || tier < 1 || tier > 3)
        return 0;
    g = &w->god[god];
    return g->tier[fam] >= tier && ((g->branch[fam] >> (tier - 1)) & 1) == branch;
}

int fw_can_evolve(const FwWorld *w, int god, int fam, int tier, int branch)
{
    const FwGod *g;
    int cost;
    if (god < 0 || god >= FW_MAX_GODS || fam < 0 || fam >= FAM_COUNT || tier < 1 || tier > 3 || branch < 0 ||
        branch > 1)
        return EVO_ORDER;
    g = &w->god[god];
    if (w->almighty && w->mode == FW_SANDBOX)
        return tier <= g->tier[fam] + 1 ? EVO_OK : EVO_ORDER;
    if (tier <= g->tier[fam])
        return EVO_TAKEN;
    if (tier != g->tier[fam] + 1)
        return EVO_ORDER;
    if (g->mastery[fam] < (uint32_t)fw_mastery_needed[tier])
        return EVO_MASTERY;
    cost = fw_evolution_cost[tier];
    if ((fw_evolution_cost_kind[fam][tier - 1][branch] == 'g' ? g->grace : g->dread) < cost)
        return EVO_FAITH;
    return EVO_OK;
}

static void evolve(FwWorld *w, int god, int fam, int tier, int branch, int x, int y)
{
    FwGod *g = &w->god[god];
    if (fw_can_evolve(w, god, fam, tier, branch) != EVO_OK)
        return;
    if (!(w->almighty && w->mode == FW_SANDBOX)) {
        if (fw_evolution_cost_kind[fam][tier - 1][branch] == 'g')
            g->grace -= fw_evolution_cost[tier];
        else
            g->dread -= fw_evolution_cost[tier];
    }
    if (tier > g->tier[fam])
        g->tier[fam] = (uint8_t)tier;
    if (branch)
        g->branch[fam] |= (uint8_t)(1u << (tier - 1));
    else
        g->branch[fam] &= (uint8_t)~(1u << (tier - 1));
    chronicle(w, EV_EVOLVE, god, fam, (tier - 1) * 2 + branch, x, y, 0);
    fx(w, FX_EVOLVE, x, y, 6, fam, god);
    pan_evolved(w, god, tier);
}

/* 0 neutral (shaping the land, making peoples), 1 kind, 2 wrath */
int power_mood(int p)
{
    switch (p) {
    case P_RAIN: case P_FOREST: case P_BLESS: case P_HEAL: case P_BOUNTY:
        return 1;
    case P_FIRE: case P_LAVA: case P_VOLCANO: case P_EARTHQUAKE: case P_ACID_RAIN: case P_LIGHTNING:
    case P_TORNADO: case P_METEOR: case P_SUNFALL: case P_PLAGUE: case P_CURSE: case P_MADNESS:
    case P_SEED_CORRUPT: case P_ERASE: case P_WOLF: case P_BEAR: case P_SKELETON: case P_ZOMBIE:
    case P_DEMON: case P_RIME: case P_DRAGON: case P_VISITOR: case P_TITAN: case P_DISCORD:
        return 2;
    }
    return 0;
}

int answers(int prayer, int p)
{
    switch (prayer) {
    case PR_RAIN: return p == P_RAIN || p == P_WATER || p == P_FOREST || p == P_BLESS || p == P_BOUNTY;
    case PR_HEAL: return p == P_HEAL || p == P_BLESS;
    case PR_SMITE: return p == P_LIGHTNING || p == P_FIRE || p == P_METEOR || p == P_ERASE || p == P_MAGNET;
    case PR_VICTORY: return p == P_BLESS || p == P_HEAL || p == P_BOUNTY;
    }
    return 0;
}

/* faith in a village moves towards god (amount > 0); a village loyal to
   another god is contested first, and converts when its faith runs out */
void sway(FwWorld *w, int v, int god, int amount)
{
    FwVillage *V = &w->vil[v];
    if (V->patron && V->patron != god + 1 && fw_pact(w, V->patron - 1, god))
        return;                            /* gods in a pact leave each other's towns alone */
    if (V->patron && V->patron != god + 1 && amount > 0) {
        /* some peoples are not easily turned, some are turned by a warm day */
        amount = amount * 100 / fw_races[V->race % FW_RACES].steadfast;
        if (amount < 1) amount = 1;
    }
    if (!V->patron && w->pan.god[god].joined)
        pan_convert(w, god, v);
    if (!V->patron || V->patron == god + 1) {
        V->patron = (uint8_t)(god + 1);
        V->faith = (uint8_t)clampi(V->faith + amount, 0, 100);
    } else if (V->faith > amount) {
        V->faith = (uint8_t)(V->faith - amount);
    } else {
        V->patron = (uint8_t)(god + 1);
        V->faith = (uint8_t)clampi(amount - V->faith, 5, 100);
        chronicle(w, EV_CONVERT, god, v + 1, 0, V->cx, V->cy, 0);
        pan_convert(w, god, v);
    }
}

/* villages near (x, y) see a god's hand. What they make of it depends on
   their people's leanings (fw_affinity): Folk warm to rain and healing,
   Grimlings are won over by fire */
void witness(FwWorld *w, int god, int power, int x, int y, int r)
{
    FwGod *g = &w->god[god];
    int mood = gHostile ? 2 : power_mood(power), fam = fw_family_of(power);
    for (int v = 0; v < FW_MAX_VILLAGES; v++) {
        FwVillage *V = &w->vil[v];
        int reach, lean;
        if (!V->alive)
            continue;
        reach = 6 + V->houses / 3 + r;
        if (iabs(V->cx - x) > reach || iabs(V->cy - y) > reach)
            continue;
        lean = fam == FAM_NONE ? 2 : leaning(V->race, fam);
        if (mood == 1 && w->pan.god[god].deity) {
            /* they see whose hand it is: a people that likes what this god stands for takes any kindness of his well */
            int own = fw_deities[w->pan.god[god].deity].family;
            if (own != FAM_NONE && own != FAM_STORM && own != FAM_LIFE && leaning(V->race, own) > lean) lean = leaning(V->race, own);
        }
        if (V->prayer && answers(V->prayer, power)) {
            /* a prayer answered: the strongest faith there is */
            g->grace += (w->mode >= FW_ASCENSION ? 8 + V->pop / 8 : 25 + V->pop) * lean / 2;
            g->answered++;
            sway(w, v, god, 40 * lean / 2 * pan_courts(w, god, v));
            V->prayer = PR_NONE;
            V->prayer_left = 0;
            V->graced_at = w->tick;
            chronicle(w, EV_ANSWER, god, v + 1, 0, V->cx, V->cy, 0);
            pan_answer(w, god, v);
            fx(w, FX_FAITH, V->cx, V->cy, 4, god, 0);
            continue;
        }
        if (mood == 2) {
            int struck = iabs(V->cx - x) <= r + 3 && iabs(V->cy - y) <= r + 3;
            if (w->tick - V->feared_at >= 20) {
                g->dread += 1 + V->pop / 8;
                V->feared_at = w->tick;
                fx(w, FX_DREAD, V->cx, V->cy, 2, god, 0);
                /* a people that loves this kind of power watches in awe, if it was spared */
                if (lean >= 4 && !struck) {
                    g->grace += 1;
                    sway(w, v, god, 3);
                }
            }
            /* their own god's wrath shakes them; another's sends them to their own */
            if (V->patron == god + 1) {
                V->faith = (uint8_t)clampi(V->faith - (lean >= 4 ? 0 : 2), 0, 100);
                /* struck by its own god: a betrayal remembered (politics.c: the Forsaken) */
                if (struck && power != P_LIGHTNING && power != P_ERASE) {
                    V->betrayed = (uint16_t)clampi(V->betrayed + 10, 0, 1000);
                    forsaken_check(w, god, v);
                    pan_betray(w, god);
                }
            }
            else if (V->patron)
                V->faith = (uint8_t)clampi(V->faith + 1, 0, 100);
        } else if (mood == 1 && w->tick - V->graced_at >= 100) {
            g->grace += (1 + V->pop / 16) * lean / 2;
            V->graced_at = w->tick;
            sway(w, v, god, 5 * lean / 2 * pan_courts(w, god, v));
            fx(w, FX_FAITH, V->cx, V->cy, 1, god, 0);
            pan_kind(w, god);
            if (w->pan.event.kind == WE_FESTIVAL) {      /* at the festival, twice the thanks */
                g->grace += 1 + V->pop / 16;
                w->pan.event.favour[god] = (uint16_t)clampi(w->pan.event.favour[god] + 2, 0, 60000);
            }
        }
    }
}

/* ---------------------------------------------------------------- land */

/* set a tile's height, and its terrain unless it keeps its own kind */
void set_height(FwTile *t, int h)
{
    int base;
    t->height = (uint8_t)clampi(h, 0, 255);
    base = fw_terrain_for(t->height);
    if (t->terrain == T_LAVA)
        return;
    if (is_water(base)) {
        t->terrain = (uint8_t)(t->terrain == T_ICE ? T_ICE : base);
        t->building = BL_NONE;
        t->fire = 0;
        t->flags &= (uint8_t)~TF_ROAD;
        return;
    }
    if ((t->terrain == T_FOREST || t->terrain == T_FARM || t->terrain == T_ASH || t->terrain == T_ROCK ||
         t->terrain == T_SWAMP || (t->terrain == T_SAND && t->biome == B_DESERT)) && base == T_GRASS)
        return;
    t->terrain = (uint8_t)base;
    if (base != T_GRASS && base != T_SAND && base != T_HILLS)
        t->building = BL_NONE;
}

int fw_walkable(const FwWorld *w, int x, int y, int kind)
{
    const FwTile *t;
    if (!fw_in(w, x, y))
        return 0;
    if (FW_FLIES(kind) || kind == K_TITAN || kind == K_SKY)
        return 1;
    t = fw_ctile(w, x, y);
    if (kind == K_BOAT || kind == K_SKIFF || FW_SWIMS(kind))
        return is_water(t->terrain);
    if (is_water(t->terrain))
        return kind == K_RIME || kind == K_MER || (kind == K_TURTLE && t->terrain == T_SHALLOW) || (kind == K_PENGUIN && t->terrain == T_SHALLOW) ||
               (kind == K_CRAB && t->terrain == T_SHALLOW);
    if (t->terrain == T_LAVA)
        return kind == K_DEMON || kind == K_GOLEM;
    if (kind == K_CARAVAN)
        return (t->flags & TF_ROAD) || t->village;
    if (kind == K_SANDWORM)
        return t->terrain == T_SAND || t->biome == B_DESERT;
    if (t->terrain == T_MOUNTAIN || t->terrain == T_SNOW)
        return kind == K_STOUT || kind == K_OGRE || kind == K_GOAT || kind == K_RIME || kind == K_SKELETON || kind == K_DEMON || kind == K_TROLL ||
               kind == K_GOLEM || kind == K_PENGUIN || kind == K_BOAR;
    return 1;
}

int flammable(const FwTile *t)
{
    return (t->building && !FW_IS_RUBBLE(t->building)) || t->terrain == T_GRASS || t->terrain == T_FOREST ||
           t->terrain == T_FARM;
}

/* ------------------------------------------------------------- creatures */

int max_hp(const FwCreature *c)
{
    int hp = kKind[c->kind].hp + c->level * 8;
    if (c->traits & TR_TOUGH) hp += 30;
    if (c->traits & TR_GIANT) hp += 60;
    return hp > 65535 ? 65535 : hp;
}

FwCreature *spawn(FwWorld *w, int kind, int x, int y)
{
    FwCreature *c;
    int found = 0;
    if (w->ncr >= FW_MAX_CREATURES)
        return NULL;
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
    c->food = 60;
    c->x = c->tx = (int16_t)x;
    c->y = c->ty = (int16_t)y;
    if (FW_IS_PERSON(kind)) {
        /* a new person: a trait or two, by chance */
        uint32_t r = fw_rand(w, c->id, 7, 70);
        if (r % 4 == 0) c->traits |= (uint16_t)(1u << ((r >> 4) % 9));
        if (r % 16 == 0) c->traits |= (uint16_t)(1u << ((r >> 8) % 9));
        if ((r >> 20) % 20 == 0) c->traits |= TR_DEVOUT;
        if ((r >> 24) % 24 == 0) c->traits |= TR_AMBITIOUS;
        c->mood = 60;
    }
    c->hp = (uint16_t)max_hp(c);
    w->stats_born++;
    return c;
}

FwCreature *live(FwWorld *w, uint32_t id)
{
    FwCreature *c = id ? (FwCreature *)fw_find(w, id) : NULL;
    return c && c->kind ? c : NULL;
}

void kill(FwWorld *w, FwCreature *c)
{
    int risen = 0, x = c->x, y = c->y;
    if (!c->kind)
        return;
    pan_fallen(w, c);
    if (c->village && w->vil[c->village - 1].pop)
        w->vil[c->village - 1].pop--;
    if (c->flags & CF_PROPHET)
        for (int g = 0; g < FW_MAX_GODS; g++)
            if (w->god[g].prophet == c->id) {
                w->god[g].prophet = 0;
                chronicle(w, EV_PROPHET_DIED, g, 0, 0, x, y, c->id);
            }
    if (c->kind == K_FORSAKEN && (c->carry_kind & 15)) {
        FwGod *G = &w->god[((c->carry_kind & 15) - 1) & 7];
        if (G->forsaken == c->id) {
            G->forsaken = 0;
            G->grace += 30;                /* the world breathes again */
            chronicle(w, EV_FORSAKEN_END, (c->carry_kind & 15) - 1, 0, 0, x, y, c->id);
        }
    }
    if (c->item && c->item <= FW_MAX_ITEMS) {
        FwItem *I = &w->item[c->item - 1];
        I->owner = 0;                    /* it lies where its bearer fell, until found (politics.c) */
        I->x = (int16_t)x;
        I->y = (int16_t)y;
        c->item = 0;
    }
    if (c->strain) {
        FwStrain *S = &w->strain[c->strain - 1];
        S->deaths++;
        if (S->active) S->active--;
        risen = (S->genes & G_RISEN) && FW_IS_PERSON(c->kind);
        c->strain = 0;
    }
    if (!FW_IS_THING(c->kind)) {
        fx(w, FX_BLOOD, x, y, FW_IS_MONSTER(c->kind) ? 3 : 1, 0, 0);
        if (x >= 0) fx(w, FX_FALL, x, y, c->kind, c->job, c->village);
        w->stats_dead++;
    }
    {
        int was = c->kind, lvl = c->level;
        c->kind = K_NONE;
        if (risen && x >= 0)
            spawn(w, K_ZOMBIE, x, y);
        /* a phoenix rises once from its ashes */
        if (was == K_PHOENIX && lvl == 0 && x >= 0) {
            FwCreature *p = spawn(w, K_PHOENIX, x, y);
            if (p) {
                p->level = 1;
                p->hp = (uint16_t)max_hp(p);
            }
            fx(w, FX_BOOM, x, y, 3, 0, 0);
        }
    }
}

void hurt(FwWorld *w, FwCreature *c, int dmg)
{
    if (!c->kind || FW_IS_THING(c->kind) || dmg <= 0)
        return;
    if (c->traits & TR_BLESSED)
        dmg = dmg * 2 / 3 + 1;
    c->hurt = 6;
    if (c->kind == K_SLIME && c->hp > dmg && c->hp >= 30 && fw_rand(w, c->id, c->hp, 0x57) % 3 == 0) {
        /* struck, a slime splits */
        FwCreature *s2 = spawn(w, K_SLIME, c->x, c->y);
        c->hp = (uint16_t)(c->hp / 2);
        if (s2) s2->hp = c->hp;
    }
    if (c->hp <= dmg)
        kill(w, c);
    else
        c->hp = (uint16_t)(c->hp - dmg);
}

void hurt_area(FwWorld *w, int x, int y, int r, int dmg)
{
    for (int i = 0; i < w->ncr; i++) {
        FwCreature *c = &w->cr[i];
        if (c->kind && c->x >= 0 && iabs(c->x - x) <= r && iabs(c->y - y) <= r)
            hurt(w, c, dmg);
    }
}

int kingdom_of(const FwWorld *w, const FwCreature *c)
{
    if (c->village)
        return w->vil[c->village - 1].kingdom;
    return c->kingdom;
}

/* this tick's count of each kind; what each cell of the grid holds that a
   townsperson could mind, and the kingdoms whose people are in it */
static int gKinds[K_COUNT];
enum { CM_BEAST = 1, CM_FREE = 2, CM_GAME = 4 };
static uint8_t gCellMind[GW * GH];
static uint64_t gCellKin[GW * GH], gAtWar[FW_MAX_KINGDOMS], gDisliked[FW_MAX_KINGDOMS];

int enemies(const FwWorld *w, const FwCreature *a, const FwCreature *b)
{
    int ka = a->kind, kb = b->kind, ra, rb;
    if (!ka || !kb || FW_IS_THING(kb) || FW_IS_THING(ka) || b->x < 0 || a == b)
        return 0;
    if (a->traits & TR_MAD)
        return 1;
    if (pan_spares(w, a, b))
        return 0;
    ra = kKind[ka].role;
    rb = kKind[kb].role;
    /* the Forsaken hunts the faithful of the god who betrayed it, and anyone in its way */
    if (ka == K_FORSAKEN)
        return rb != RO_MONSTER || kb == K_TITAN;
    /* guardians fight only when struck, or against those who harm what they guard */
    if (ra == RO_GUARDIAN)
        return (a->hurt > 0 && rb != RO_GUARDIAN && (FW_IS_PERSON(kb) || rb == RO_MONSTER)) ||
               (ka == K_TREANT && b->job == JOB_WOODCUTTER) || (ka == K_GOLEM && b->job == JOB_MINER);
    if (rb == RO_GUARDIAN)
        return b->hurt > 0 && FW_IS_PERSON(ka) && (a->traits & TR_BRAVE);
    if (ra == RO_MONSTER)
        return rb != RO_MONSTER || ka == K_TITAN || kb == K_TITAN || kb == K_FORSAKEN;
    if (rb == RO_MONSTER)
        return FW_IS_PERSON(ka) || ka == K_BEAR || ka == K_BOAR;
    if (ra == RO_PREDATOR)
        return (prey_of(ka, kb) && a->food < 70) || (FW_IS_PERSON(kb) && a->food < 30 && ka != K_FOX && ka != K_EAGLE);
    if (ra == RO_NEUTRAL)
        return a->hurt > 0 && (FW_IS_PERSON(kb) || rb == RO_PREDATOR);
    if (FW_IS_PERSON(ka)) {
        /* beasts are fought when they come into town, or when they are dangerous */
        if (ra == RO_PERSON && rb == RO_PREDATOR && (kb == K_WOLF || kb == K_BEAR) &&
            (b->food < 30 || fw_ctile(w, b->x, b->y)->village))
            return 1;
        /* hunters hunt, but leave the wild enough to breed */
        if (a->job == JOB_HUNTER && (rb == RO_GRAZER || kb == K_BOAR) && kb != K_COW && kb != K_CHICKEN &&
            kb != K_FISH && gGrazers > 150 + w->w * w->h / 260 && gKinds[kb] > 10 + w->w * w->h / 9000)
            return 1;
        if (FW_IS_PERSON(kb)) {
            int x, y;
            /* outlaws and towns are always at odds */
            if ((a->flags ^ b->flags) & CF_OUTLAW)
                return 1;
            if (a->flags & b->flags & CF_OUTLAW)
                return 0;
            x = kingdom_of(w, a);
            y = kingdom_of(w, b);
            if (x && y) {
                if (x == y || w->rel[x - 1][y - 1] == 1) return x != y;
                /* no war, but no love either: guards see those off who come onto their land */
                return ka != kb && fw_race_like[ka % FW_RACES][kb % FW_RACES] < 0 && !(w->kin[x - 1].alliance && w->kin[x - 1].alliance == w->kin[y - 1].alliance) &&
                       ((a->job == JOB_SOLDIER && fw_ctile(w, b->x, b->y)->village == a->village) ||
                        (b->job == JOB_SOLDIER && b->hurt && fw_ctile(w, a->x, a->y)->village == b->village));
            }
            return ka != kb;              /* strangers of other peoples */
        }
    }
    return 0;
}

/* --------------------------------------------------------------- plagues */

int immune_to(const FwWorld *w, const FwCreature *c, int s)
{
    const FwStrain *S = &w->strain[s - 1];
    if (!c->immune)
        return 0;
    return c->immune == s || (S->parent == c->immune && !S->shift);
}

void infect(FwWorld *w, FwCreature *c, int s)
{
    FwStrain *S = &w->strain[s - 1];
    if (!c->kind || c->strain || c->x < 0 || immune_to(w, c, s))
        return;
    if (!FW_IS_PERSON(c->kind) && !(FW_IS_ANIMAL(c->kind) && (S->genes & G_ANIMAL)))
        return;
    c->strain = (uint8_t)s;
    c->sick = (uint16_t)(S->length * 8 < 40 ? 40 : S->length * 8);
    c->traits |= TR_PLAGUE;
    S->cases++;
    S->active++;
}

/* a new strain, from nothing (parent 0) or as a child of another */
int new_strain(FwWorld *w, int parent, int god, uint32_t r)
{
    int s = 0;
    FwStrain *S;
    for (int i = 0; i < FW_MAX_STRAINS && !s; i++)
        if (!w->strain[i].alive && !w->strain[i].active)
            s = i + 1;
    if (!s)
        return 0;
    /* a slot used before: no one keeps an immunity to a strain that is gone */
    if (w->strain[s - 1].cases) {
        for (int i = 0; i < w->ncr; i++)
            if (w->cr[i].immune == s)
                w->cr[i].immune = 0;
        for (int i = 0; i < FW_MAX_STRAINS; i++)
            if (w->strain[i].parent == s)
                w->strain[i].parent = 0;
    }
    S = &w->strain[s - 1];
    if (parent) {
        const FwStrain *P = &w->strain[parent - 1];
        *S = *P;
        S->gen = (uint8_t)(P->gen < 255 ? P->gen + 1 : 255);
        S->parent = (uint8_t)parent;
        S->shift = r % 3 == 0;
        S->infect = (uint8_t)clampi(P->infect + (int)((r >> 4) % 33) - 16, 4, 255);
        S->lethal = (uint8_t)clampi(P->lethal + (int)((r >> 10) % 33) - 16, 4, 255);
        S->length = (uint8_t)clampi(P->length + (int)((r >> 16) % 13) - 6, 10, 255);
        /* what it meets shapes it: cured often, it learns to resist cures */
        if (P->cured * 3 > P->cases && (r >> 22) % 2 == 0)
            S->genes |= G_HARDY;
        else if ((r >> 24) % 4 == 0)
            S->genes |= (uint8_t)(1u << ((r >> 26) % FW_GENES));
        fw_strain_name((uint32_t)fw_mix(r ^ 0x5157), P->name, S->name, sizeof S->name);
    } else {
        memset(S, 0, sizeof *S);
        S->infect = 24;
        S->lethal = 40;
        S->length = 50;
        if (god >= 0) {
            S->god = (uint8_t)(god + 1);
            if (EVO(god, FAM_PLAGUE, 1, 0)) S->genes |= G_AIRBORNE;
            if (EVO(god, FAM_PLAGUE, 1, 1)) S->genes |= G_WATER;
            if (EVO(god, FAM_PLAGUE, 2, 0)) S->lethal = (uint8_t)(S->lethal + 80);
            if (EVO(god, FAM_PLAGUE, 2, 1)) S->length = (uint8_t)(S->length + 40), S->infect = (uint8_t)(S->infect + 16);
            if (EVO(god, FAM_PLAGUE, 3, 0)) S->genes |= G_RISEN;
            if (EVO(god, FAM_PLAGUE, 3, 1)) S->genes |= G_FEVER;
        }
        fw_strain_name((uint32_t)fw_mix(r ^ 0x5157), NULL, S->name, sizeof S->name);
    }
    S->alive = 1;
    S->born = w->tick;
    S->cases = S->deaths = S->cured = S->active = 0;
    S->pad[0] = 0;
    return s;
}

int cure(FwWorld *w, FwCreature *c, int miracle)
{
    FwStrain *S;
    if (!c->strain)
        return 0;
    S = &w->strain[c->strain - 1];
    if ((S->genes & G_HARDY) && fw_rand(w, c->id, 6, 41) & 1)
        return 0;
    S->cured++;
    if (S->active) S->active--;
    if (miracle)
        c->immune = c->strain;
    if (S->genes & G_FEVER)
        c->traits &= (uint16_t)~TR_MAD;
    c->strain = 0;
    c->sick = 0;
    c->traits &= (uint16_t)~TR_PLAGUE;
    return 1;
}

/* ------------------------------------------------------------- commands */

void fw_command(FwWorld *w, const FwCommand *c)
{
    if (w->ncmd < FW_MAX_COMMANDS)
        w->cmd[w->ncmd++] = *c;
}

static const int kRadius[4] = { 0, 1, 3, 6 };

typedef void (*TileFn)(FwWorld *w, FwTile *t, int d2, int r, int power, int god);

static void brush(FwWorld *w, int cx, int cy, int r, int power, int god, TileFn fn)
{
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++) {
            int x = cx + dx, y = cy + dy, d2 = dx * dx + dy * dy;
            if (fw_in(w, x, y) && d2 <= r * r + (r ? 1 : 0))
                fn(w, fw_tile(w, x, y), d2, r, power, god);
        }
}

static void tile_power(FwWorld *w, FwTile *t, int d2, int r, int power, int god)
{
    uint32_t q = (uint32_t)fw_mix((uint64_t)(uintptr_t)(t - w->tiles) ^ w->tick);
    switch (power) {
    case P_RAISE:
        if (is_water(t->terrain) && EVO(god, FAM_EARTH, 3, 1)) {
            /* Island Birth: land rises green from the sea */
            set_height(t, t->height + 16);
            if (!is_water(t->terrain) && q % 3 == 0) t->terrain = T_FOREST;
            break;
        }
        set_height(t, t->height + 6 - (r ? d2 * 4 / (r * r + 1) : 0));
        if (EVO(god, FAM_EARTH, 2, 1) && (t->terrain == T_HILLS || t->terrain == T_MOUNTAIN)) {
            if (q % 5 == 0) t->flags |= TF_ORE;        /* Deep Veins */
            if (q % 23 == 0) t->flags |= TF_GOLD;
        }
        break;
    case P_LOWER: set_height(t, t->height - 6 + (r ? d2 * 4 / (r * r + 1) : 0)); break;
    case P_WATER:
        if (t->terrain == T_LAVA) t->terrain = T_ROCK;
        if (t->terrain == T_ICE) t->terrain = T_SHALLOW;
        set_height(t, t->height > 84 ? 84 : t->height);
        t->fire = 0;
        break;
    case P_SAND:
        if (is_water(t->terrain)) set_height(t, 92);
        t->terrain = T_SAND;
        t->building = BL_NONE;
        break;
    case P_FOREST:
        if (t->terrain == T_GRASS || t->terrain == T_ASH || t->terrain == T_SAND || t->terrain == T_FARM ||
            t->terrain == T_SWAMP)
            t->terrain = T_FOREST, t->building = BL_NONE;
        break;
    case P_LAVA:
        if (!is_water(t->terrain)) {
            t->terrain = T_LAVA, t->building = BL_NONE, t->fire = 0;
            if (EVO(god, FAM_FIRE, 3, 1) && q % 3 == 0) t->flags |= TF_ORE;   /* Forge Fire */
        }
        break;
    case P_SEED_TEMPERATE: case P_SEED_DESERT: case P_SEED_TUNDRA: case P_SEED_JUNGLE:
    case P_SEED_SAVANNA: case P_SEED_CORRUPT: case P_SEED_BOREAL: case P_SEED_AUTUMN: case P_SEED_BLOSSOM:
    case P_SEED_BADLANDS: case P_SEED_FUNGAL: case P_SEED_CRYSTAL: case P_SEED_CORAL:
        t->biome = (uint8_t)(power - P_SEED_TEMPERATE);
        if (t->biome == B_DESERT && t->terrain == T_GRASS) t->terrain = T_SAND;
        if (t->biome != B_DESERT && t->terrain == T_SAND && t->height >= 97) t->terrain = T_GRASS;
        if (t->biome == B_JUNGLE && t->terrain == T_GRASS && d2 % 3 == 0) t->terrain = T_FOREST;
        if (t->biome == B_TUNDRA && t->terrain == T_SHALLOW) t->terrain = T_ICE;
        if (t->biome != B_TUNDRA && t->terrain == T_ICE) t->terrain = T_SHALLOW;
        if (t->biome == B_BADLANDS && !is_water(t->terrain) && fw_mix((uint64_t)(t - w->tiles) ^ w->seed) % 37 == 0) t->flags |= TF_ORE;
        if (t->biome == B_CORRUPT && d2 == 0 && !t->building && !is_water(t->terrain)) t->building = BL_TUMOR;
        break;
    case P_RAIN:
        t->wet = 200;
        t->fire = 0;
        t->acid = 0;
        if (t->terrain == T_LAVA) t->terrain = T_ROCK;
        if (EVO(god, FAM_STORM, 1, 1) && t->terrain == T_ASH) t->terrain = T_GRASS;   /* Monsoon */
        break;
    case P_ACID_RAIN:
        if (!is_water(t->terrain)) t->acid = 120;
        t->fire = 0;
        break;
    case P_FIRE:
        if (EVO(god, FAM_FIRE, 2, 1) && t->terrain == T_ASH && !t->fire) {
            t->terrain = T_FOREST;                       /* Ember Seeds: from the ashes */
            break;
        }
        if (EVO(god, FAM_FIRE, 1, 1) && t->biome == B_CORRUPT) {
            t->biome = B_TEMPERATE;                      /* Purging Flame */
            if (t->building == BL_TUMOR) t->building = BL_RUIN;
        }
        if (flammable(t)) t->fire = EVO(god, FAM_FIRE, 1, 0) ? 45 : 30;   /* Wildfire */
        break;
    case P_ERASE:
        if (t->building) t->building = BL_NONE;
        t->flags &= (uint8_t)~TF_ROAD;
        break;
    }
}

static void crater(FwWorld *w, int cx, int cy, int r, int depth, int fire_ring, int ore)
{
    for (int dy = -r - fire_ring; dy <= r + fire_ring; dy++)
        for (int dx = -r - fire_ring; dx <= r + fire_ring; dx++) {
            int x = cx + dx, y = cy + dy, d2 = dx * dx + dy * dy;
            FwTile *t;
            if (!fw_in(w, x, y))
                continue;
            t = fw_tile(w, x, y);
            if (d2 <= r * r) {
                set_height(t, t->height - depth + d2 * depth / (r * r + 1));
                if (!is_water(t->terrain))
                    t->terrain = d2 <= r * r / 6 ? T_LAVA : T_ROCK;
                t->building = t->building ? BL_RUIN : BL_NONE;
                t->flags |= TF_CRATER;
                t->flags &= (uint8_t)~TF_ROAD;
                if (ore && (d2 + x) % 3 == 0) t->flags |= TF_ORE;
                if (depth <= 40 && (d2 + x + y) % 5 == 0) t->flags |= TF_STAR;   /* metal from the sky */
                if (ore > 1 && (d2 + y) % 7 == 0) t->flags |= TF_GOLD;
            } else if (d2 <= (r + fire_ring) * (r + fire_ring) && flammable(t)) {
                t->fire = 25;
            }
        }
}

static void people_power(FwWorld *w, const FwCommand *c, int r, int god)
{
    int strain = 0;
    if (c->power == P_PLAGUE) {
        /* one strain per outbreak: dragging the brush spreads the same one */
        FwGod *g = &w->god[god];
        if (g->last_strain && w->strain[g->last_strain - 1].alive && w->tick - g->strain_tick < 60)
            strain = g->last_strain;
        else if ((strain = new_strain(w, 0, god, fw_rand(w, (uint32_t)c->x, (uint32_t)c->y, 0x51)))) {
            g->last_strain = (uint8_t)strain;
            chronicle(w, EV_STRAIN, god + 1, strain, 0, c->x, c->y, 0);
        }
        g->strain_tick = w->tick;
    }
    for (int i = 0; i < w->ncr; i++) {
        FwCreature *k = &w->cr[i];
        if (!k->kind || k->x < 0 || FW_IS_THING(k->kind) || iabs(k->x - c->x) > r || iabs(k->y - c->y) > r)
            continue;
        switch (c->power) {
        case P_BLESS:
            k->traits = (uint16_t)((k->traits | TR_BLESSED) & ~TR_CURSED);
            k->hp = (uint16_t)max_hp(k);
            break;
        case P_CURSE: k->traits = (uint16_t)((k->traits | TR_CURSED) & ~TR_BLESSED); break;
        case P_MADNESS: k->traits |= TR_MAD; break;
        case P_HEAL:
            k->hp = (uint16_t)max_hp(k);
            w->pan.god[god].count[CN_HEALED] += (uint32_t)(cure(w, k, EVO(god, FAM_LIFE, 1, 1)) != 0);   /* Miracle Cure: and never again */
            k->traits &= (uint16_t)~(TR_MAD | TR_CURSED);
            break;
        case P_PLAGUE:
            if (strain)
                infect(w, k, strain);
            break;
        case P_ERASE:
            /* in a match the great ones are not rubbed out, only marked; and no one earns by it */
            if ((FW_IS_GREAT(k->kind) || k->id == w->pan.event.beast) && w->mode >= FW_ASCENSION) {
                hurt(w, k, 150);
                break;
            }
            if (FW_IS_MONSTER(k->kind)) k->carry_kind |= FW_MADE;
            kill(w, k);
            break;
        case P_MAGNET:
            if (w->ncarried < FW_MAX_CARRIED && k->kind != K_TITAN) {
                w->carried[w->ncarried++] = k->id;
                k->x = k->tx = -1;           /* held above the world */
                k->y = -1;
                k->ty = (int16_t)(-1 - god);     /* and by whom */
            }
            break;
        }
    }
    /* whole villages */
    if (c->power == P_BLESS && EVO(god, FAM_LIFE, 3, 0)) {
        for (int v = 0; v < FW_MAX_VILLAGES; v++) {
            FwVillage *V = &w->vil[v];
            if (V->alive && iabs(V->cx - c->x) <= r + 2 && iabs(V->cy - c->y) <= r + 2) {
                V->res[RES_FOOD] += 200;            /* Golden Age */
                V->loyalty = 100;
                V->faith = (uint8_t)clampi(V->faith + 10, 0, 100);
            }
        }
    }
    if (c->power == P_BOUNTY) {
        /* Harvest Bounty: full granaries, and the fields spread */
        for (int v = 0; v < FW_MAX_VILLAGES; v++) {
            FwVillage *V = &w->vil[v];
            if (V->alive && iabs(V->cx - c->x) <= r + 6 && iabs(V->cy - c->y) <= r + 6)
                V->res[RES_FOOD] += 120;
        }
        for (int dy = -r - 2; dy <= r + 2; dy++)
            for (int dx = -r - 2; dx <= r + 2; dx++)
                if (fw_in(w, c->x + dx, c->y + dy)) {
                    FwTile *t = fw_tile(w, c->x + dx, c->y + dy);
                    if (t->village && t->terrain == T_GRASS && !t->building && !(t->flags & TF_ROAD) &&
                        plan_strip(&w->vil[t->village - 1], c->x + dx, c->y + dy))
                        t->terrain = T_FARM;
                }
    }
    if (c->power == P_MADNESS && EVO(god, FAM_LIFE, 3, 1)) {
        for (int v = 0; v < FW_MAX_VILLAGES; v++) {
            FwVillage *V = &w->vil[v];
            if (V->alive && iabs(V->cx - c->x) <= r + 2 && iabs(V->cy - c->y) <= r + 2)
                V->loyalty = 0;                     /* Discord */
        }
    }
    fx(w, c->power == P_HEAL || c->power == P_BLESS ? FX_HEAL : FX_MAGIC, c->x, c->y, r + 1, c->power, 0);
}

void strike(FwWorld *w, int x, int y, int god, int chain)
{
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (fw_in(w, x + dx, y + dy) && flammable(fw_tile(w, x + dx, y + dy)))
                fw_tile(w, x + dx, y + dy)->fire = 20;
    hurt_area(w, x, y, 1, 90);
    fx(w, FX_BOLT, x, y, 2, 0, 0);
    fx(w, FX_FLASH, x, y, 1, 0, 0);
    if (chain && EVO(god, FAM_STORM, 1, 0)) {
        /* Chain Bolts: it leaps to the nearest three */
        int hops = 0;
        for (int i = 0; i < w->ncr && hops < 3; i++) {
            FwCreature *o = &w->cr[i];
            int d = iabs(o->x - x) + iabs(o->y - y);
            if (o->kind && !FW_IS_THING(o->kind) && o->x >= 0 && d >= 2 && d <= 6) {
                hurt(w, o, 60);
                fx(w, FX_BOLT, o->x, o->y, 1, x, y);
                hops++;
            }
        }
    }
}

void apply_command(FwWorld *w, const FwCommand *c)
{
    int god = fw_god_of_player(w, c->player), fam, r, began;
    FwGod *g = &w->god[god];
    g->alive = 1;
    if (c->op == C_KEEP_ON && god == 0 && (w->winner || w->pan.over)) {
        /* the match is decided; the world is still there, and theirs */
        w->winner = 0;
        w->pan.over = w->pan.trial = 0;
        w->pan.length = 0;
        w->mode = FW_SANDBOX;
        return;
    }
    if (w->winner)
        return;                            /* the game is over: a god has ascended */
    if (pan_command(w, c, god))
        return;
    if (c->op == C_EVOLVE) {
        evolve(w, god, c->power, c->x, c->y, c->x2, c->y2);
        return;
    }
    if (c->op == C_TITAN_MOVE || c->op == C_TITAN_STOMP) {
        FwCreature *t = live(w, w->titan);
        if (!t)
            return;
        /* it follows the god who called it, and that god's friends */
        if (w->mode >= FW_ASCENSION && (t->carry_kind & FW_MADE) && (t->carry_kind & 15) != god + 1 && !fw_pact(w, (t->carry_kind & 15) - 1, god))
            return;
        if (c->op == C_TITAN_MOVE) {
            t->tx = (int16_t)clampi(c->x, 0, w->w - 1);
            t->ty = (int16_t)clampi(c->y, 0, w->h - 1);
            t->task = TASK_HOME;           /* the player leads it */
        } else {
            int hp = t->hp;
            if (w->tick < g->window[P_TITAN])
                return;                    /* it has to lift its foot again */
            g->window[P_TITAN] = w->tick + 40;
            t->hp = 65000;                 /* not its own foot */
            hurt_area(w, t->x, t->y, 3, 80);
            t->hp = (uint16_t)hp;
            for (int dy = -3; dy <= 3; dy++)
                for (int dx = -3; dx <= 3; dx++)
                    if (fw_in(w, t->x + dx, t->y + dy) && fw_tile(w, t->x + dx, t->y + dy)->building)
                        fw_tile(w, t->x + dx, t->y + dy)->building = BL_RUIN;
            fx(w, FX_QUAKE, t->x, t->y, 4, 0, 0);
            witness(w, god, P_TITAN, t->x, t->y, 3);
        }
        return;
    }
    if (c->op == C_MAGNET_DROP) {
        int kept = 0;
        for (int i = 0; i < w->ncarried; i++) {
            FwCreature *k = live(w, w->carried[i]);
            if (!k)
                continue;
            if (k->x < 0 && -1 - k->ty != god && w->pan.god[(-1 - k->ty) & 7].joined) {
                w->carried[kept++] = w->carried[i];      /* in another's hand */
                continue;
            }
            k->x = k->tx = (int16_t)clampi(c->x + (int)(i % 5) - 2, 0, w->w - 1);
            k->y = k->ty = (int16_t)clampi(c->y + (int)(i / 5 % 5) - 2, 0, w->h - 1);
            hurt(w, k, 5);               /* a fall */
        }
        w->ncarried = kept;
        fx(w, FX_DUST, c->x, c->y, 3, 0, 0);
        return;
    }
    if (c->op == C_LAW) {
        /* world laws: not in Ascension, where they would decide the game */
        if (w->mode < FW_ASCENSION && c->x >= 0 && c->x < LAW_COUNT) {
            if (c->y) w->laws |= 1u << c->x;
            else w->laws &= ~(1u << c->x);
        }
        return;
    }
    if (c->op == C_WAR || c->op == C_PEACE) {
        int a = c->x, b = c->y;
        if (w->mode < FW_ASCENSION && a >= 1 && b >= 1 && a <= FW_MAX_KINGDOMS && b <= FW_MAX_KINGDOMS && a != b &&
            w->kin[a - 1].alive && w->kin[b - 1].alive) {
            w->rel[a - 1][b - 1] = w->rel[b - 1][a - 1] = c->op == C_WAR ? 1 : 0;
            chronicle(w, c->op == C_WAR ? EV_WAR : EV_PEACE, 0, a, b, 0, 0, 0);
            if (c->op == C_WAR) w->stats_wars++;
        }
        return;
    }
    if (c->power >= P_COUNT || c->power == P_INSPECT || !fw_in(w, c->x, c->y))
        return;
    if (fw_power_ready(w, god, c->power))
        return;                            /* Ascension: this power is resting */
    if (c->power == P_ARMAGEDDON && w->mode >= FW_ASCENSION && !fw_last_act(w))
        return;                            /* not before the last act */
    r = kRadius[c->brush & 3];
    gHostile = hostile_land(w, god, c->power, c->x, c->y, r);
    began = use_power(w, god, c->power);
    {
        /* near the god's prophet its powers reach further, and rest less */
        FwCreature *pr = live(w, g->prophet);
        if (pr && iabs(pr->x - c->x) <= FW_PROPHET_REACH && iabs(pr->y - c->y) <= FW_PROPHET_REACH) {
            r += r ? 1 : 0;
            if (began && w->mode >= FW_ASCENSION && g->ready[c->power] > w->tick)
                g->ready[c->power] -= (g->ready[c->power] - w->tick) / 2;
        }
    }
    pan_event_cast(w, god, c->power, c->x, c->y);       /* before the blow: it may be the last */
    fam = fw_family_of(c->power);
    if (fam != FAM_NONE && g->mastery[fam] < 1000000)
        g->mastery[fam] += w->pan.god[god].deity && fw_deities[w->pan.god[god].deity].family == fam ? 2 : 1;
    switch (c->power) {
    case P_RAISE: case P_LOWER: case P_WATER: case P_SAND: case P_FOREST:
        brush(w, c->x, c->y, r + EVO(god, FAM_EARTH, 1, 1), c->power, god, tile_power);   /* Gentle Hands */
        break;
    case P_FLATTEN: {
        /* level ground for towns to grow on */
        int h = fw_ctile(w, c->x, c->y)->height, rr = r + 1 + EVO(god, FAM_EARTH, 1, 1);
        if (h < 97) h = 100;
        for (int dy = -rr; dy <= rr; dy++)
            for (int dx = -rr; dx <= rr; dx++) {
                int x = c->x + dx, y = c->y + dy;
                FwTile *t;
                if (!fw_in(w, x, y) || dx * dx + dy * dy > rr * rr + 1)
                    continue;
                t = fw_tile(w, x, y);
                if (t->terrain == T_LAVA)
                    continue;
                set_height(t, t->height + (h - t->height + (h > t->height ? 2 : -2)) / 3);
                if (t->terrain == T_HILLS || t->terrain == T_ROCK) t->terrain = T_GRASS;
            }
        fx(w, FX_DUST, c->x, c->y, rr, 0, 0);
        break;
    }
    case P_ANOINT: {
        /* a person becomes the god's prophet: there is one at a time */
        FwCreature *best = NULL;
        int bd = 99;
        for (int i = 0; i < w->ncr; i++) {
            FwCreature *k = &w->cr[i];
            int d = iabs(k->x - c->x) + iabs(k->y - c->y);
            if (FW_IS_PERSON(k->kind) && !(k->flags & (CF_OUTLAW | CF_PROPHET)) && d < bd && d <= 3) {
                best = k;
                bd = d;
            }
        }
        if (best) {
            FwCreature *old = live(w, g->prophet);
            if (old) old->flags &= (uint8_t)~CF_PROPHET;
            best->flags |= CF_PROPHET;
            best->traits |= TR_DEVOUT | TR_BLESSED;
            best->hp = (uint16_t)max_hp(best);
            best->task = TASK_WANDER;
            g->prophet = best->id;
            chronicle(w, EV_PROPHET, god, best->village, 0, best->x, best->y, best->id);
            fx(w, FX_FAITH, best->x, best->y, 4, god, 0);
        }
        break;
    }
    case P_BEACON:
        g->beacon_x = (int16_t)c->x;
        g->beacon_y = (int16_t)c->y;
        g->beacon_until = w->tick + 400;
        fx(w, FX_FAITH, c->x, c->y, 3, god, 0);
        break;
    case P_INSPIRE: case P_DISCORD:
        /* hearts: a town's mood and loyalty, up or down */
        for (int v = 0; v < FW_MAX_VILLAGES; v++) {
            FwVillage *V = &w->vil[v];
            if (!V->alive || iabs(V->cx - c->x) > r + 6 || iabs(V->cy - c->y) > r + 6)
                continue;
            if (c->power == P_INSPIRE) {
                V->unrest = (uint8_t)clampi(V->unrest - 30, 0, 100);
                V->loyalty = (uint8_t)clampi(V->loyalty + 20, 0, 100);
            } else {
                V->unrest = (uint8_t)clampi(V->unrest + 40, 0, 100);
                V->loyalty = (uint8_t)clampi(V->loyalty - 25, 0, 100);
            }
        }
        for (int i = 0; i < w->ncr; i++) {
            FwCreature *k = &w->cr[i];
            if (FW_IS_PERSON(k->kind) && iabs(k->x - c->x) <= r + 6 && iabs(k->y - c->y) <= r + 6)
                k->mood = (uint8_t)clampi(k->mood + (c->power == P_INSPIRE ? 30 : -35), 0, 100);
        }
        fx(w, c->power == P_INSPIRE ? FX_HEAL : FX_DREAD, c->x, c->y, r + 3, god, 0);
        break;
    case P_ARMAGEDDON:
        /* the last battle: every people marches to the god's mark (politics.c) */
        w->armageddon = w->tick;
        g->beacon_x = (int16_t)c->x;
        g->beacon_y = (int16_t)c->y;
        g->beacon_until = w->tick + 3000;
        chronicle(w, EV_ERA, ERA_CHAOS, 1, 0, c->x, c->y, 0);
        fx(w, FX_ERA, c->x, c->y, 40, 0, 0);
        break;
    case P_FIRE:
        brush(w, c->x, c->y, r + EVO(god, FAM_FIRE, 1, 0), c->power, god, tile_power);
        if (EVO(god, FAM_FIRE, 1, 1))
            for (int i = 0; i < w->ncr; i++) {             /* Purging Flame burns out the plague */
                FwCreature *k = &w->cr[i];
                if (k->strain && iabs(k->x - c->x) <= r + 1 && iabs(k->y - c->y) <= r + 1)
                    cure(w, k, 0);
            }
        if (EVO(god, FAM_FIRE, 2, 0))
            for (int i = 0; i < 4; i++) {                  /* Firestorm: embers on the wind */
                uint32_t q = fw_rand(w, (uint32_t)c->x, (uint32_t)i, 0x61);
                int x = c->x + (int)(q % 17) - 8, y = c->y + (int)((q >> 8) % 17) - 8;
                if (fw_in(w, x, y) && flammable(fw_ctile(w, x, y))) {
                    fw_tile(w, x, y)->fire = 20;
                    fx(w, FX_SPARK, c->x, c->y, 1, x, y);
                }
            }
        break;
    case P_LAVA:
        brush(w, c->x, c->y, r, c->power, god, tile_power);
        if (EVO(god, FAM_FIRE, 3, 0) && fw_rand(w, (uint32_t)c->x, (uint32_t)c->y, 0x62) % 6 == 0)
            spawn(w, K_DEMON, c->x, c->y);                 /* Hellmouth */
        break;
    case P_SEED_TEMPERATE: case P_SEED_DESERT: case P_SEED_TUNDRA: case P_SEED_JUNGLE: case P_SEED_SAVANNA:
    case P_SEED_CORRUPT: case P_SEED_BOREAL: case P_SEED_AUTUMN: case P_SEED_BLOSSOM: case P_SEED_BADLANDS:
    case P_SEED_FUNGAL: case P_SEED_CRYSTAL: case P_SEED_CORAL:
        brush(w, c->x, c->y, r, c->power, god, tile_power);
        break;
    case P_RAIN: case P_ACID_RAIN: {
        int rr = (r * 2 + 1) * (c->power == P_RAIN && EVO(god, FAM_STORM, 1, 1) ? 2 : 1);
        brush(w, c->x, c->y, rr, c->power, god, tile_power);
        fx(w, c->power == P_RAIN ? FX_RAIN : FX_ACID, c->x, c->y, rr + 1, 0, 0);
        if (c->power == P_RAIN && EVO(god, FAM_STORM, 3, 1))
            for (int i = 0; i < w->ncr; i++) {             /* Healing Rain */
                FwCreature *k = &w->cr[i];
                if (k->kind && !FW_IS_THING(k->kind) && k->x >= 0 && iabs(k->x - c->x) <= rr &&
                    iabs(k->y - c->y) <= rr) {
                    if (k->hp < max_hp(k)) k->hp++;
                    if (k->strain && fw_rand(w, k->id, 8, 0x63) % 16 == 0) cure(w, k, 0);
                }
            }
        if (c->power == P_ACID_RAIN && w->tick % 20 == 0)
            chronicle(w, EV_DISASTER, 5, 0, 0, c->x, c->y, 0);
        break;
    }
    case P_ERASE:
        brush(w, c->x, c->y, r, c->power, god, tile_power);
        people_power(w, c, r, god);
        break;
    case P_VOLCANO:
        for (int dy = -8; dy <= 8; dy++)
            for (int dx = -8; dx <= 8; dx++) {
                int x = c->x + dx, y = c->y + dy, d = iabs(dx) + iabs(dy);
                if (fw_in(w, x, y) && d <= 10) {
                    FwTile *t = fw_tile(w, x, y);
                    if (t->terrain == T_LAVA) t->terrain = T_ROCK;
                    set_height(t, (t->height > 100 ? t->height : 100) + 110 - d * 11);
                    if (d <= 1) t->terrain = T_LAVA;
                    else if (d <= 5) t->terrain = T_ROCK;
                }
            }
        for (int i = 0; i < FW_MAX_VOLCANOES; i++)
            if (!w->volc[i].alive) {
                /* Living Peak: hotter, and it grows with each eruption */
                int living = EVO(god, FAM_EARTH, 2, 0);
                w->volc[i] = (FwVolcano){ (int16_t)c->x, (int16_t)c->y, (uint8_t)(1 + living), (uint8_t)(living ? 60 : 30),
                                          (uint16_t)(living ? 120 : 200) };
                break;
            }
        chronicle(w, EV_DISASTER, 3, 0, 0, c->x, c->y, 0);
        fx(w, FX_BOOM, c->x, c->y, 5, 0, 0);
        break;
    case P_EARTHQUAKE: {
        int rq = EVO(god, FAM_EARTH, 3, 0) ? 18 : 12;
        for (int dy = -rq; dy <= rq; dy++)
            for (int dx = -rq; dx <= rq; dx++) {
                int x = c->x + dx, y = c->y + dy;
                uint32_t q;
                FwTile *t;
                if (!fw_in(w, x, y) || dx * dx + dy * dy > rq * rq)
                    continue;
                t = fw_tile(w, x, y);
                q = fw_rand(w, (uint32_t)x, (uint32_t)y, 90);
                if (!is_water(t->terrain))
                    set_height(t, t->height + (int)(q % 13) - 6);
                if (t->building && q % (t->building == BL_WONDER || t->building == BL_SCAFFOLD ? 6 : 3) == 0)
                    t->building = BL_RUIN;
            }
        if (EVO(god, FAM_EARTH, 1, 0) || EVO(god, FAM_EARTH, 3, 0)) {
            /* Fault Lines: a crack of fire across the land; Rift: it opens to the sea */
            uint32_t q = fw_rand(w, (uint32_t)c->x, (uint32_t)c->y, 91);
            int ddx = (int)(q % 3) - 1, ddy = (int)((q >> 4) % 3) - 1;
            if (!ddx && !ddy) ddx = 1;
            for (int s = -rq; s <= rq; s++) {
                int x = c->x + ddx * s + (int)((q >> (s & 15)) & 1), y = c->y + ddy * s;
                if (!fw_in(w, x, y))
                    continue;
                if (EVO(god, FAM_EARTH, 3, 0))
                    set_height(fw_tile(w, x, y), 70);
                else if (!is_water(fw_ctile(w, x, y)->terrain))
                    fw_tile(w, x, y)->terrain = T_LAVA, fw_tile(w, x, y)->building = BL_NONE;
            }
        }
        hurt_area(w, c->x, c->y, rq, 15);
        chronicle(w, EV_DISASTER, 2, 0, 0, c->x, c->y, 0);
        fx(w, FX_QUAKE, c->x, c->y, rq, 0, 0);
        break;
    }
    case P_LIGHTNING:
        strike(w, c->x, c->y, god, 1);
        break;
    case P_TORNADO: {
        int twins = EVO(god, FAM_STORM, 2, 0) ? 2 : 1;      /* Twin Funnels */
        for (int k = 0; k < twins; k++) {
            FwCreature *t = spawn(w, K_TORNADO, c->x + k * 3, c->y + k * 2);
            if (t) {
                t->carry = (uint8_t)(120 + r * 20);
                t->kingdom = (uint16_t)(god + 1);
            }
        }
        if (w->tick % 5 == 0) chronicle(w, EV_DISASTER, 4, 0, 0, c->x, c->y, 0);
        break;
    }
    case P_METEOR: case P_SUNFALL: {
        int n = c->power == P_METEOR && EVO(god, FAM_SKY, 1, 0) ? 3 : 1;   /* Meteor Shower */
        for (int k = 0; k < n; k++) {
            uint32_t q = fw_rand(w, (uint32_t)c->x, (uint32_t)k, 0x64);
            int x = clampi(c->x + (k ? (int)(q % 15) - 7 : 0), 0, w->w - 1);
            int y = clampi(c->y + (k ? (int)((q >> 8) % 15) - 7 : 0), 0, w->h - 1);
            FwCreature *m = spawn(w, c->power == P_METEOR ? K_METEOR : K_SUNFALL, x, y);
            if (m) {
                m->x = (int16_t)x;            /* exactly where the god aimed */
                m->y = (int16_t)y;
                m->carry = (uint8_t)((c->power == P_METEOR ? 10 : 24) + k * 4);   /* ticks until it lands */
                m->level = (uint8_t)r;
                m->kingdom = (uint16_t)(god + 1);
            }
        }
        break;
    }
    case P_PLAGUE: case P_BLESS: case P_CURSE: case P_MADNESS: case P_HEAL: case P_MAGNET: case P_BOUNTY:
        people_power(w, c, r < 1 ? 1 : r, god);
        break;
    default: {
        /* the powers that make creatures follow the kinds' order */
        int k = c->power >= P_FOLK && c->power <= P_SQUIRREL ? K_FOLK + (c->power - P_FOLK) :
                c->power >= P_SKELETON && c->power <= P_PHOENIX ? K_SKELETON + (c->power - P_SKELETON) : 0;
        int n = k >= K_DRAGON ? 1 : (1 + (c->brush & 3) * 2) * (EVO(god, FAM_HOST, 2, 0) ? 2 : 1);   /* Legions */
        int clan = 0;
        if (!k)
            break;
        if (FW_IS_PERSON(k))
            clan = new_clan(w, k, 0);       /* the people a god makes at once are one family */
        if (k == K_TITAN && live(w, w->titan))
            break;                         /* one Titan */
        for (int i = 0; i < n; i++) {
            uint32_t q = fw_rand(w, (uint32_t)c->x, (uint32_t)c->y, 0x5000u + (uint32_t)i);
            int x = c->x + (r ? (int)(q % (uint32_t)(2 * r + 1)) - r : 0);
            int y = c->y + (r ? (int)((q >> 8) % (uint32_t)(2 * r + 1)) - r : 0);
            FwCreature *s = spawn(w, k, x, y);
            if (!s)
                continue;
            if (FW_IS_PERSON(k) && EVO(god, FAM_HOST, 1, 0)) {          /* Champions */
                s->level = 3;
                s->traits |= TR_BRAVE | TR_STRONG;
            }
            if (FW_IS_PERSON(k) && EVO(god, FAM_HOST, 3, 0)) {          /* Chosen People */
                s->traits |= TR_BLESSED | TR_LUCKY;
                s->carry_kind = (uint8_t)(god + 1);
            }
            if (FW_IS_ANIMAL(k) && EVO(god, FAM_HOST, 1, 1))            /* Wild Hearts */
                s->food = 200;
            if (FW_IS_MONSTER(k) && k < K_DRAGON && EVO(god, FAM_HOST, 2, 1)) {   /* Apex */
                s->level = 5;
                s->traits |= TR_TOUGH | TR_STRONG;
            }
            if (k >= K_DRAGON && EVO(god, FAM_HOST, 3, 1)) {            /* Leviathan */
                s->level = 10;
                s->traits |= TR_TOUGH | TR_GIANT | TR_STRONG;
            }
            if (FW_IS_MONSTER(k)) s->carry_kind = (uint8_t)(FW_MADE | (god + 1));
            if (FW_IS_PERSON(k))
                s->age = (uint16_t)(16 + fw_rand(w, s->id, 1, 0x36) % 12);   /* grown, ready to work */
            if (clan) {
                s->clan = (uint16_t)clan;
                w->clan[clan - 1].members++;
                if (!w->clan[clan - 1].founder) w->clan[clan - 1].founder = s->id;
            }
            s->hp = (uint16_t)max_hp(s);
            if (k == K_TITAN) {
                w->titan = s->id;
                s->task = TASK_HOME;
            }
            if (k >= K_DRAGON)
                chronicle(w, EV_MONSTER, 0, 0, 0, s->x, s->y, s->id);
        }
        fx(w, FX_MAGIC, c->x, c->y, r + 1, c->power, 0);
        break;
    }
    }
    witness(w, god, c->power, c->x, c->y, r);
    pan_cast(w, god, c->power, c->x, c->y, r, gHostile);
    gHostile = 0;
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
    int started[64];
    Job jobs[64];
    int k = threads < 1 ? 1 : threads > 64 ? 64 : threads;
    if (n < 64)
        k = 1;
    for (int i = 0; i < k; i++) {
        jobs[i] = (Job){ w, fn, ctx, (int)((long)n * i / k), (int)((long)n * (i + 1) / k) };
        started[i] = i < k - 1 && pthread_create(&th[i], NULL, job_main, &jobs[i]) == 0;
        if (!started[i])
            job_main(&jobs[i]);
    }
    for (int i = 0; i < k - 1; i++)
        if (started[i])
            pthread_join(th[i], NULL);
}

/* --- the land --- */

static FwTile gNext[FW_MAX_W * FW_MAX_H];

static void land_rows(FwWorld *w, int y0, int y1, void *ctx)
{
    (void)ctx;
    for (int y = y0; y < y1; y++)
        for (int x = 0; x < w->w; x++) {
            const FwTile *o = fw_ctile(w, x, y);
            FwTile n = *o;
            uint32_t r = fw_rand(w, (uint32_t)x, (uint32_t)y, 1);
            if (n.wet) n.wet--;
            if (n.acid) {
                n.acid--;
                if (r % 40 == 0 && (n.terrain == T_FOREST || n.terrain == T_FARM)) n.terrain = T_GRASS;
                else if (r % 60 == 0 && n.terrain == T_GRASS) n.terrain = T_ASH;
            }
            if (o->fire) {
                n.fire = o->wet ? 0 : (uint8_t)(o->fire - (w->tick & 1));
                if (!n.fire) {
                    /* stone and a whole town with buckets: a great work mostly outlives a fire */
                    /* a burned building leaves its frame; what is all of stone stands */
                    if (n.building && !FW_IS_RUBBLE(n.building) && n.building != BL_FOUNTAIN && n.building != BL_MONUMENT && n.building != BL_WELL &&
                        !((n.building == BL_SCAFFOLD || n.building == BL_WONDER || n.building == BL_KEEP || n.building == BL_GATE) && r % 4)) n.building = BL_BURNT;
                    if (n.terrain == T_GRASS || n.terrain == T_FOREST || n.terrain == T_FARM) n.terrain = T_ASH;
                }
            } else if (flammable(o) && !o->wet) {
                int heat = 0, strong = 0;       /* a fire passes on what it has left: it burns itself out in time */
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        int xx = x + dx, yy = y + dy;
                        if ((dx || dy) && fw_in(w, xx, yy)) {
                            const FwTile *t = fw_ctile(w, xx, yy);
                            heat += t->fire ? 2 : t->terrain == T_LAVA ? 3 : 0;
                            if (t->fire > strong) strong = t->fire;
                            else if (t->terrain == T_LAVA && strong < 24) strong = 24;
                        }
                    }
                strong -= o->biome == B_SAVANNA ? 1 : 2 + (int)((r >> 9) % 3);
                if (heat && strong > 2) {
                    /* dry lands burn faster, jungle and tundra slower */
                    int chance = o->terrain == T_FOREST ? 9 : o->building ? 7 : 4;
                    if (o->biome == B_SAVANNA || o->biome == B_DESERT) chance += 3;
                    if (o->biome == B_JUNGLE || o->biome == B_TUNDRA) chance -= 2;
                    if ((int)(r % 100) < heat * chance)
                        n.fire = (uint8_t)(o->terrain == T_FOREST ? strong : strong < 16 ? strong : 16);
                }
            }
            if (n.fire)
                goto done;
            switch (n.terrain) {
            case T_ASH:
                if (r % (o->wet ? 60u : 260u) == 0) n.terrain = n.biome == B_DESERT ? T_SAND : T_GRASS;
                break;
            case T_LAVA:
                if (r % 900 == 0) n.terrain = T_ROCK;
                break;
            case T_ROCK:
                if (r % 6000 == 0 && n.height >= 97 && n.height < 165) n.terrain = T_GRASS;
                break;
            case T_ICE:
                if (n.biome != B_TUNDRA && r % 400 == 0) n.terrain = T_SHALLOW;
                break;
            case T_GRASS:
                if (!n.building && !n.acid && r % 2000 < (o->wet ? 6u : n.biome == B_JUNGLE ? 4u : 1u) &&
                    n.biome != B_DESERT && n.biome != B_SAVANNA && n.biome != B_BADLANDS) {
                    int f = 0;
                    for (int dy = -1; dy <= 1; dy++)
                        for (int dx = -1; dx <= 1; dx++)
                            if (fw_in(w, x + dx, y + dy) && fw_ctile(w, x + dx, y + dy)->terrain == T_FOREST)
                                f++;
                    if (f && !o->village)
                        n.terrain = T_FOREST;
                }
                break;
            }
            /* burnt frames fall in, or are cleared away */
            if (n.building == BL_BURNT && r % 700 == 0) n.building = n.village && r % 3 ? BL_NONE : BL_RUIN;
            else if (n.building == BL_RUIN && r % 2500 == 0) n.building = BL_NONE;
            /* corruption creeps */
            if (n.biome != B_CORRUPT && !is_water(n.terrain) && r % 900 == 0) {
                int xx = x + (int)((r >> 12) % 3) - 1, yy = y + (int)((r >> 16) % 3) - 1;
                if (fw_in(w, xx, yy) && fw_ctile(w, xx, yy)->biome == B_CORRUPT)
                    n.biome = B_CORRUPT;
            }
        done:
            gNext[y * w->w + x] = n;
        }
}

/* --- creatures: where they are, then what they do --- */

int gHead[GW * GH];
int gGrazers;
int gNextC[FW_MAX_CREATURES];

typedef struct {
    uint8_t act, task;
    int8_t dx, dy;
    int target;
    int16_t tx, ty;
} Intent;

static Intent gIntent[FW_MAX_CREATURES];

int nearest_enemy(const FwWorld *w, const FwCreature *c, int range)
{
    int best = -1, bd = 1 << 30;
    int gw = (w->w + CELL - 1) / CELL, gh = (w->h + CELL - 1) / CELL;
    int cx0 = clampi((c->x - range) / CELL, 0, gw - 1), cx1 = clampi((c->x + range) / CELL, 0, gw - 1);
    int cy0 = clampi((c->y - range) / CELL, 0, gh - 1), cy1 = clampi((c->y + range) / CELL, 0, gh - 1);
    /* a townsperson at peace need not look at every neighbour */
    int k = FW_IS_PERSON(c->kind) && !(c->traits & TR_MAD) && !(c->flags & CF_OUTLAW) ? kingdom_of(w, c) : 0;
    uint64_t war = k ? gAtWar[k - 1] | (c->job == JOB_SOLDIER ? gDisliked[k - 1] : 0) : 0;
    int mind = CM_BEAST | CM_FREE | (c->job == JOB_HUNTER ? CM_GAME : 0);
    for (int gy = cy0; gy <= cy1; gy++)
        for (int gx = cx0; gx <= cx1; gx++) {
            if (k && !(gCellMind[gy * GW + gx] & mind) && !(gCellKin[gy * GW + gx] & war))
                continue;
            for (int i = gHead[gy * GW + gx]; i >= 0; i = gNextC[i]) {
                const FwCreature *o = &w->cr[i];
                int d = iabs(o->x - c->x) + iabs(o->y - c->y);
                if (o != c && d <= range && enemies(w, c, o) &&
                    (d < bd || (d == bd && o->id < w->cr[best].id))) {
                    best = i;
                    bd = d;
                }
            }
        }
    return best;
}

int good_home(const FwWorld *w, const FwCreature *c)
{
    const FwTile *t = fw_ctile(w, c->x, c->y);
    return !t->village && !t->building && home_land(w, c->x, c->y, c->kind);
}

/* land a people would settle */
int home_land(const FwWorld *w, int x, int y, int race)
{
    const FwTile *t;
    if (!fw_in(w, x, y))
        return 0;
    t = fw_ctile(w, x, y);
    if (t->terrain == T_ROCK || t->terrain == T_ASH || t->terrain == T_LAVA || is_water(t->terrain) || t->biome == B_CORRUPT)
        return 0;
    switch (race) {
    case K_ORC: return t->terrain == T_GRASS || t->terrain == T_SAND || t->terrain == T_HILLS;
    case K_OGRE: return t->terrain == T_HILLS || t->terrain == T_SNOW || (t->terrain == T_GRASS && (t->height > 130 || t->biome == B_TUNDRA || t->biome == B_BOREAL));
    case K_SKY: return t->terrain == T_HILLS || t->terrain == T_SNOW || (t->terrain == T_GRASS && t->height > 140);
    case K_MER:
        /* where the water comes up to the doorstep */
        for (int d = 1; d <= 3; d++)
            for (int k = 0; k < 4; k++) {
                int nx = x + (k == 0 ? d : k == 1 ? -d : 0), ny = y + (k == 2 ? d : k == 3 ? -d : 0);
                if (fw_in(w, nx, ny) && fw_ctile(w, nx, ny)->terrain == T_SHALLOW) return t->terrain == T_SAND || t->terrain == T_GRASS || t->terrain == T_SWAMP;
            }
        return 0;
    case K_STOUT: return t->terrain == T_HILLS || t->terrain == T_GRASS;
    case K_SYLVAN: return t->terrain == T_FOREST || t->terrain == T_GRASS;
    case K_GRIM: return t->terrain == T_GRASS || t->terrain == T_SAND || t->terrain == T_SWAMP;
    default: return t->terrain == T_GRASS || t->terrain == T_FOREST;
    }
}

static void think(FwWorld *w, int i0, int i1, void *ctx)
{
    (void)ctx;
    for (int i = i0; i < i1; i++) {
        const FwCreature *c = &w->cr[i];
        Intent *in = &gIntent[i];
        uint32_t r = fw_rand(w, c->id, 0, 2);
        int e, tx = c->tx, ty = c->ty, pace;
        memset(in, 0, sizeof *in);
        in->target = -1;
        in->task = c->task;
        in->tx = c->tx;
        in->ty = c->ty;
        if (!c->kind || c->x < 0 || FW_IS_THING(c->kind))
            continue;
        if (FW_IS_MONSTER(c->kind) && c->parent > w->tick)
            continue;                        /* held, winded or shaken by a ward (pantheon.c) */
        if (kKind[c->kind].role == RO_GRAZER)
            goto wander;
        /* the Titan goes where it is led */
        if (c->kind == K_TITAN && c->task == TASK_HOME && (c->tx != c->x || c->ty != c->y)) {
            in->act = ACT_MOVE;
            in->dx = (int8_t)sgn(c->tx - c->x);
            in->dy = (int8_t)sgn(c->ty - c->y);
            continue;
        }
        if ((e = nearest_enemy(w, c, kKind[c->kind].sight)) >= 0 &&
            !((c->traits & TR_PEACEFUL) && c->hurt == 0)) {
            const FwCreature *o = &w->cr[e];
            int d = iabs(o->x - c->x) + iabs(o->y - c->y);
            if (c->kind == K_DRAGON && d <= 5 && (r & 3) == 0) {
                in->act = ACT_BREATH;
                in->target = e;
                continue;
            }
            if (c->kind == K_VISITOR && d <= 6 && (r & 3) == 0) {
                in->act = ACT_BEAM;
                in->target = e;
                continue;
            }
            /* a guard of the Skyborn strikes first, from above */
            int arm = c->kind == K_SKY && c->job == JOB_SOLDIER ? 2 : 1;
            if (iabs(o->x - c->x) <= arm && iabs(o->y - c->y) <= arm) {
                in->act = ACT_ATTACK;
                in->target = e;
                continue;
            }
            /* the hurt run; the rest close in */
            if (FW_IS_PERSON(c->kind) && c->hp < max_hp(c) / 4 && !(c->traits & TR_BRAVE)) {
                tx = c->x - sgn(o->x - c->x) * 4;
                ty = c->y - sgn(o->y - c->y) * 4;
            } else {
                tx = o->x;
                ty = o->y;
            }
            goto walk;
        }
        if (w->armageddon && w->tick - w->armageddon < 3000 && c->kind != K_TITAN && !FW_IS_THING(c->kind) &&
            c->age >= 6 && c->kind != K_FISH) {
            /* the Reckoning: everyone marches to the god's mark */
            for (int g = 0; g < FW_MAX_GODS; g++)
                if (w->god[g].beacon_until == w->armageddon + 3000) {
                    tx = w->god[g].beacon_x + (int)((r >> 12) % 13) - 6;
                    ty = w->god[g].beacon_y + (int)((r >> 20) % 13) - 6;
                }
            goto walk;
        }
        if (c->kind == K_FORSAKEN && ((r >> 4) % 32 == 0 || (tx == c->x && ty == c->y))) {
            /* it hunts the towns of the god that betrayed it */
            int best = -1, bd = 1 << 30;
            for (int v = 0; v < FW_MAX_VILLAGES; v++) {
                const FwVillage *V = &w->vil[v];
                int d = iabs(V->cx - c->x) + iabs(V->cy - c->y);
                if (V->alive && V->patron == c->carry_kind && d < bd) {
                    bd = d;
                    best = v;
                }
            }
            if (best >= 0) {
                tx = w->vil[best].cx;
                ty = w->vil[best].cy;
            } else {
                tx = (int)((r >> 8) % (uint32_t)w->w);
                ty = (int)((r >> 20) % (uint32_t)w->h);
            }
            goto walk;
        }
        /* what came out of a rift goes for a town (pantheon.c) */
        if (c->task == TASK_RAID && FW_IS_MONSTER(c->kind) && (tx != c->x || ty != c->y))
            goto walk;
        if (FW_IS_PERSON(c->kind)) {
            int patron = c->village ? w->vil[c->village - 1].patron : 0;
            /* a god's beacon calls its faithful to it */
            if (patron && w->god[patron - 1].beacon_until > w->tick && c->task != TASK_FOUND) {
                const FwGod *g = &w->god[patron - 1];
                if (iabs(g->beacon_x - c->x) + iabs(g->beacon_y - c->y) < 70 &&
                    (c->job == JOB_SOLDIER || c->job == JOB_PRIEST || (c->flags & CF_PROPHET) || (r >> 6) % 3 == 0)) {
                    tx = g->beacon_x + (int)((r >> 12) % 9) - 4;
                    ty = g->beacon_y + (int)((r >> 20) % 9) - 4;
                    goto walk;
                }
            }
            /* and an open rift near a town, its priests and soldiers */
            if (c->task != TASK_FOUND && pan_stands_at(w, c, &tx, &ty))
                goto walk;
            if (c->task == TASK_FOUND) {
                if (iabs(c->x - c->tx) <= 1 && iabs(c->y - c->ty) <= 1) {
                    in->act = ACT_FOUND;
                    continue;
                }
            } else if (c->task == TASK_MISSION) {
                /* a missionary on the road preaches when it arrives */
                if (iabs(c->x - c->tx) <= 2 && iabs(c->y - c->ty) <= 2) {
                    in->act = ACT_PREACH;
                    continue;
                }
            } else if (c->task == TASK_ARMY && c->army && w->army[c->army - 1].alive) {
                const FwArmy *A = &w->army[c->army - 1];
                if (c->flags & CF_CAPTAIN) {
                    /* the captain marches on the target; the rest follow the captain */
                    if (A->state == AR_MARCH || A->state == AR_SIEGE) {
                        const FwVillage *T = A->target ? &w->vil[A->target - 1] : NULL;
                        if (T && T->alive) tx = T->cx, ty = T->cy;
                    } else if (A->home && w->vil[A->home - 1].alive) {
                        tx = w->vil[A->home - 1].cx;
                        ty = w->vil[A->home - 1].cy;
                    }
                } else {
                    tx = A->x + (int)((r >> 12) % 5) - 2;
                    ty = A->y + (int)((r >> 20) % 5) - 2;
                }
            } else if (c->flags & CF_PROPHET) {
                /* a prophet walks the land, preaching */
                if ((r >> 4) % 24 == 0 || (tx == c->x && ty == c->y)) {
                    tx = c->x + (int)((r >> 12) % 41) - 20;
                    ty = c->y + (int)((r >> 20) % 41) - 20;
                }
            } else if (!c->village) {
                if (!(c->flags & CF_OUTLAW) && (r >> 8) % 8 == 0 && good_home(w, c)) {
                    in->act = ACT_FOUND;
                    continue;
                }
                if (!(c->flags & CF_CHIEF) && ((r >> 4) % 16 == 0 || (tx == c->x && ty == c->y))) {
                    tx = c->x + (int)((r >> 12) % 21) - 10;
                    ty = c->y + (int)((r >> 20) % 21) - 10;
                }
                /* outlaws stay near their chief */
                if ((c->flags & CF_OUTLAW) && c->army && w->army[c->army - 1].alive && !(c->flags & CF_CHIEF)) {
                    tx = w->army[c->army - 1].x + (int)((r >> 12) % 7) - 3;
                    ty = w->army[c->army - 1].y + (int)((r >> 20) % 7) - 3;
                }
            } else {
                const FwVillage *v = &w->vil[c->village - 1];
                (void)v;
                if (!day_of_life(w, c, r, &in->task, &tx, &ty)) {
                    in->tx = (int16_t)tx;
                    in->ty = (int16_t)ty;
                    continue;            /* it stays where it is and does what it does */
                }
            }
            goto walk;
        }
        if (c->kind == K_DRAGON || c->kind == K_VISITOR) {
            /* great flyers cross the world towards villages */
            if ((r >> 4) % 64 == 0 || (tx == c->x && ty == c->y)) {
                int v = (int)((r >> 10) % FW_MAX_VILLAGES);
                if (w->vil[v].alive)
                    tx = w->vil[v].cx, ty = w->vil[v].cy;
                else
                    tx = (int)((r >> 8) % (uint32_t)w->w), ty = (int)((r >> 20) % (uint32_t)w->h);
            }
            goto walk;
        }
    wander:
        if ((r >> 4) % 10 == 0 || (tx == c->x && ty == c->y)) {
            /* a few places to go; the first it likes, or the last */
            for (int k = 0; k < 3; k++) {
                uint32_t q = k ? (uint32_t)fw_mix(r + (uint32_t)k) : r;
                tx = c->x + (int)((q >> 12) % 11) - 5;
                ty = c->y + (int)((q >> 20) % 11) - 5;
                if (fw_in(w, tx, ty) && habitat_ok(c->kind, fw_ctile(w, tx, ty)))
                    break;
            }
        }
    walk:
        in->tx = (int16_t)clampi(tx, 0, w->w - 1);
        in->ty = (int16_t)clampi(ty, 0, w->h - 1);
        pace = kKind[c->kind].pace + ((c->traits & TR_FAST) ? 3 : 0);
        if (FW_IS_PERSON(c->kind)) {
            const FwRace *R = &fw_races[c->kind];
            pace = pace * R->vigour / 100;
            if (c->kind == K_MER && is_water(fw_ctile(w, c->x, c->y)->terrain)) pace = 13;
            /* Grimlings scurry: a dash, a stop, a look about */
            if (c->kind == K_GRIM) pace = ((w->tick >> 3) + c->id) % 3 ? 15 : 1;
            if (c->task == TASK_PLAY) pace = 13;
            if (c->task == TASK_SOCIAL || c->task == TASK_WANDER) pace = pace * 3 / 4;    /* no hurry */
        } else if (kKind[c->kind].role == RO_GRAZER && !c->hurt) {
            /* herds graze a while, then all walk on together */
            uint32_t bout = (uint32_t)fw_mix(((uint64_t)(w->tick / 60) << 20) ^ ((uint64_t)c->kind << 12) ^ (uint64_t)((c->x / 12) * 97 + c->y / 12));
            if (c->kind != K_FISH && bout % 5 < 3) pace = 0;
        }
        if (fw_ctile(w, c->x, c->y)->flags & TF_ROAD)
            pace += 3;
        if ((in->tx != c->x || in->ty != c->y) && (int)(r >> 28) < pace) {
            in->act = ACT_MOVE;
            in->dx = (int8_t)sgn(in->tx - c->x);
            in->dy = (int8_t)sgn(in->ty - c->y);
        }
    }
}

/* volcanoes: an eruption now and then; a living one grows */
static void volcanoes(FwWorld *w)
{
    for (int i = 0; i < FW_MAX_VOLCANOES; i++) {
        FwVolcano *v = &w->volc[i];
        uint32_t r;
        int reach;
        if (!v->alive)
            continue;
        if (v->next) {
            v->next--;
            continue;
        }
        r = fw_rand(w, (uint32_t)i, 0, 13);
        reach = 4 + v->heat / 20;
        for (int k = 0; k < 6 + v->heat / 10; k++) {
            uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k);
            int x = v->x + (int)(q % (uint32_t)(2 * reach + 1)) - reach;
            int y = v->y + (int)((q >> 8) % (uint32_t)(2 * reach + 1)) - reach;
            if (fw_in(w, x, y) && !is_water(fw_ctile(w, x, y)->terrain))
                fw_tile(w, x, y)->terrain = T_LAVA;
        }
        fx(w, FX_BOOM, v->x, v->y, 3 + v->heat / 30, 0, 0);
        fx(w, FX_SMOKE, v->x, v->y, 4 + v->heat / 20, 0, 0);
        v->next = (uint16_t)(150 + r % 400);
        if (v->alive == 2) {
            /* a living mountain: each eruption raises it and makes it hotter */
            if (v->heat < 120) v->heat++;
            for (int dy = -2; dy <= 2; dy++)
                for (int dx = -2; dx <= 2; dx++)
                    if (fw_in(w, v->x + dx, v->y + dy))
                        set_height(fw_tile(w, v->x + dx, v->y + dy), fw_ctile(w, v->x + dx, v->y + dy)->height + 2);
            v->next = (uint16_t)(v->next * 2 / 3);
        } else if (v->heat && !--v->heat) {
            v->alive = 0;
        }
    }
}

static int faithful_ground(const FwWorld *w, int x, int y, int god)
{
    int v = fw_ctile(w, x, y)->village;
    return v && w->vil[v - 1].patron == god + 1;
}

/* the things that move on their own: boats, tornadoes, falling stars */
static void things(FwWorld *w, FwCreature *c)
{
    uint32_t r = fw_rand(w, c->id, 9, 19);
    int god = c->kingdom ? (c->kingdom - 1) % FW_MAX_GODS : -1;
    switch (c->kind) {
    case K_BOAT: {
        int nx = c->x + sgn(c->tx - c->x), ny = c->y + sgn(c->ty - c->y);
        int landed = 0;
        {
            /* a sea serpent drags boats under */
            int g = (c->y / CELL) * GW + c->x / CELL;
            for (int j = gHead[g]; j >= 0; j = gNextC[j])
                if (w->cr[j].kind == K_SERPENT && iabs(w->cr[j].x - c->x) <= 1 && iabs(w->cr[j].y - c->y) <= 1 &&
                    (r >> 24) % 8 == 0) {
                    fx(w, FX_SPLASH, c->x, c->y, 3, 0, 0);
                    c->kind = K_NONE;
                    return;
                }
        }
        if ((r & 3) == 0) {
            nx = c->x + (int)((r >> 4) % 3) - 1;
            ny = c->y + (int)((r >> 8) % 3) - 1;
        }
        if (fw_walkable(w, nx, ny, K_BOAT)) {
            c->dir = nx < c->x ? 0 : nx > c->x ? 1 : c->dir;
            c->x = (int16_t)nx;
            c->y = (int16_t)ny;
            c->step++;
        } else {
            c->tx = (int16_t)((r >> 12) % (uint32_t)w->w);
            c->ty = (int16_t)((r >> 20) % (uint32_t)w->h);
        }
        /* unload on a free shore away from home */
        if (++c->age > 30)
            for (int d = 0; d < 9 && !landed; d++) {
                int x = c->x + (d % 3) - 1, y = c->y + (d / 3) - 1;
                if (fw_in(w, x, y) && !is_water(fw_ctile(w, x, y)->terrain) && !fw_ctile(w, x, y)->village &&
                    fw_walkable(w, x, y, c->carry_kind)) {
                    for (int p = 0; p < c->carry; p++) {
                        FwCreature *s = spawn(w, c->carry_kind, x, y);
                        if (s) {
                            s->kingdom = c->kingdom;
                            s->culture = c->level;     /* the boat carried its settlers' culture */
                            s->age = 18;
                            s->task = TASK_FOUND;
                            s->tx = (int16_t)clampi(x + (x - c->x) * 6, 0, w->w - 1);
                            s->ty = (int16_t)clampi(y + (y - c->y) * 6, 0, w->h - 1);
                        }
                    }
                    landed = 1;
                }
            }
        if (landed || c->age > 1500)
            c->kind = K_NONE;
        break;
    }
    case K_SKIFF:
        skiff_step(w, c, r);
        break;
    case K_CARAVAN: {
        /* a trader's cart on the road to another town; outlaws rob it */
        int nx = c->x + sgn(c->tx - c->x), ny = c->y + sgn(c->ty - c->y);
        int g = (c->y / CELL) * GW + c->x / CELL;
        for (int j = gHead[g]; j >= 0; j = gNextC[j])
            if ((w->cr[j].flags & CF_OUTLAW) && iabs(w->cr[j].x - c->x) <= 1 && iabs(w->cr[j].y - c->y) <= 1) {
                fx(w, FX_DUST, c->x, c->y, 2, 0, 0);
                c->kind = K_NONE;
                return;
            }
        if (fw_walkable(w, nx, ny, K_CARAVAN)) {
            c->dir = nx < c->x ? 0 : nx > c->x ? 1 : c->dir;
            c->x = (int16_t)nx;
            c->y = (int16_t)ny;
            c->step++;
        } else if (fw_walkable(w, nx, c->y, K_CARAVAN)) {
            c->x = (int16_t)nx;
            c->step++;
        } else if (fw_walkable(w, c->x, ny, K_CARAVAN)) {
            c->y = (int16_t)ny;
            c->step++;
        } else if (++c->age > 40) {
            c->kind = K_NONE;               /* no road on: it turns back for good */
            return;
        }
        if (iabs(c->x - c->tx) <= 1 && iabs(c->y - c->ty) <= 1) {
            /* trade: both towns gain */
            int t2 = fw_ctile(w, c->x, c->y)->village;
            if (t2) w->vil[t2 - 1].res[RES_GOLD] += c->carry;
            if (c->parent && c->parent <= FW_MAX_VILLAGES && w->vil[c->parent - 1].alive)
                w->vil[c->parent - 1].res[RES_GOLD] += c->carry;
            c->kind = K_NONE;
        }
        break;
    }
    case K_TORNADO: {
        int nx = c->x + (int)(r % 3) - 1, ny = c->y + (int)((r >> 4) % 3) - 1;
        int rad = 1 + c->level / 2;
        int calm = god >= 0 && EVO(god, FAM_STORM, 2, 1);        /* Calm Eye */
        if (fw_in(w, nx, ny)) {
            c->x = (int16_t)nx;
            c->y = (int16_t)ny;
        }
        c->step++;
        /* it feeds on open water and grows */
        if (is_water(fw_ctile(w, c->x, c->y)->terrain)) {
            if (c->carry < 250) c->carry++;
            if (c->carry > 200 && c->level < 4 && (r >> 12) % 8 == 0) c->level++;
        }
        for (int dy = -rad; dy <= rad; dy++)
            for (int dx = -rad; dx <= rad; dx++)
                if (fw_in(w, c->x + dx, c->y + dy) && !(calm && faithful_ground(w, c->x + dx, c->y + dy, god))) {
                    FwTile *t = fw_tile(w, c->x + dx, c->y + dy);
                    if (t->building && !FW_IS_RUBBLE(t->building) && (r >> 8) % 3 == 0) t->building = BL_RUIN;
                    if (t->terrain == T_FOREST && (r >> 10) % 4 == 0) t->terrain = T_GRASS;
                    if (t->terrain == T_FARM) t->terrain = T_GRASS;
                }
        /* it lifts what it meets and throws it */
        for (int i = 0; i < w->ncr; i++) {
            FwCreature *o = &w->cr[i];
            if (o->kind && o != c && !FW_IS_THING(o->kind) && o->kind != K_TITAN && o->x >= 0 &&
                iabs(o->x - c->x) <= rad && iabs(o->y - c->y) <= rad &&
                !(calm && faithful_ground(w, o->x, o->y, god))) {
                uint32_t q = fw_rand(w, o->id, 3, 21);
                o->x = o->tx = (int16_t)clampi(o->x + (int)(q % 13) - 6, 0, w->w - 1);
                o->y = o->ty = (int16_t)clampi(o->y + (int)((q >> 8) % 13) - 6, 0, w->h - 1);
                hurt(w, o, 12);
            }
        }
        if (god >= 0 && EVO(god, FAM_STORM, 3, 0) && (r >> 16) % 10 == 0)    /* Tempest */
            strike(w, clampi(c->x + (int)((r >> 20) % 9) - 4, 0, w->w - 1),
                   clampi(c->y + (int)((r >> 24) % 9) - 4, 0, w->h - 1), god, 0);
        if ((r >> 20) % 4 == 0)
            fx(w, FX_DUST, c->x, c->y, 2 + c->level, 0, 0);
        if (!c->carry || --c->carry == 0)
            c->kind = K_NONE;
        break;
    }
    case K_METEOR:
    case K_SUNFALL:
        if (c->carry) {
            c->carry--;
            break;
        }
        if (c->kind == K_METEOR) {
            int rad = 3 + c->level + (god >= 0 && EVO(god, FAM_SKY, 2, 0) ? 2 : 0);   /* Falling Sky */
            int ore = god >= 0 && EVO(god, FAM_SKY, 1, 1) ? 2 : 0;                  /* Iron Star */
            crater(w, c->x, c->y, rad, 40, 2, ore);
            hurt_area(w, c->x, c->y, rad, 255);
            fx(w, FX_BOOM, c->x, c->y, rad + 1, 0, 0);
            if (god >= 0 && EVO(god, FAM_SKY, 2, 1)) {
                /* Star Gift: the towns nearby gather its metal and give thanks */
                for (int v = 0; v < FW_MAX_VILLAGES; v++) {
                    FwVillage *V = &w->vil[v];
                    if (V->alive && iabs(V->cx - c->x) <= 24 && iabs(V->cy - c->y) <= 24 &&
                        (iabs(V->cx - c->x) > rad + 2 || iabs(V->cy - c->y) > rad + 2)) {
                        V->res[RES_GOLD] += 40;
                        V->faith = (uint8_t)clampi(V->faith + 5, 0, 100);
                        w->god[god].grace += 2;
                    }
                }
            }
            chronicle(w, EV_DISASTER, 0, 0, 0, c->x, c->y, 0);
        } else {
            int big = god >= 0 && EVO(god, FAM_SKY, 3, 0);      /* Second Sun */
            int clean = god >= 0 && EVO(god, FAM_SKY, 3, 1);    /* Clean Sun */
            int rad = big ? 21 : 14, blast = big ? 33 : 22, fall = big ? 39 : 26;
            crater(w, c->x, c->y, rad, 70, 12, 0);
            hurt_area(w, c->x, c->y, blast, 2000);
            if (!clean)
                for (int dy = -fall; dy <= fall; dy++)
                    for (int dx = -fall; dx <= fall; dx++)
                        if (fw_in(w, c->x + dx, c->y + dy) && dx * dx + dy * dy <= fall * fall)
                            fw_tile(w, c->x + dx, c->y + dy)->acid = 250;     /* fallout */
            fx(w, FX_SUNFALL, c->x, c->y, fall, 0, 0);
            fx(w, FX_FLASH, c->x, c->y, 4, 0, 0);
            chronicle(w, EV_DISASTER, 1, 0, 0, c->x, c->y, 0);
        }
        c->kind = K_NONE;
        break;
    }
}

static int strains_alive(const FwWorld *w)
{
    int n = 0;
    for (int s = 0; s < FW_MAX_STRAINS; s++)
        n += w->strain[s].alive;
    return n;
}

/* the plague in one creature this tick: harm, spreading, mutation, recovery */
static void sickness(FwWorld *w, FwCreature *c, int i)
{
    FwStrain *S = &w->strain[c->strain - 1];
    int s = c->strain, reach = (S->genes & G_AIRBORNE) ? 2 : 1;
    uint32_t r = fw_rand(w, c->id, (uint32_t)s, 17);
    /* a fever nobody sent runs its course: it weakens as the seasons pass */
    int bite = S->god ? S->infect : S->infect * clampi(256 - (int)((w->tick - S->born) / 16), 24, 256) / 256;
    (void)i;
    if (S->genes & G_FEVER)
        c->traits |= TR_MAD;
    if (w->tick % 4 == 0) {
        hurt(w, c, (int)(S->lethal * (r % 4)) / 96);
        if (!c->kind)
            return;
    }
    /* the wise know remedies, and recover sooner */
    c->sick = (uint16_t)(c->sick > ((c->traits & TR_WISE) ? 2 : 1) ? c->sick - ((c->traits & TR_WISE) ? 2 : 1) : 0);
    if (!c->sick) {
        c->immune = (uint8_t)s;
        c->strain = 0;
        c->traits = (uint16_t)((c->traits & ~TR_PLAGUE) | TR_IMMUNE);
        if (S->genes & G_FEVER)
            c->traits &= (uint16_t)~TR_MAD;
        if (S->active) S->active--;
        return;
    }
    /* those close by */
    for (int gy = (c->y - reach) / CELL; gy <= (c->y + reach) / CELL; gy++)
        for (int gx = (c->x - reach) / CELL; gx <= (c->x + reach) / CELL; gx++) {
            if (gx < 0 || gy < 0 || gx >= GW || gy >= GH)
                continue;
            for (int j = gHead[gy * GW + gx]; j >= 0; j = gNextC[j]) {
                FwCreature *o = &w->cr[j];
                uint32_t q;
                if (o == c || !o->kind || o->strain || iabs(o->x - c->x) > reach || iabs(o->y - c->y) > reach)
                    continue;
                q = fw_rand(w, o->id, c->id, 18);
                if ((int)(q % 1024) >= bite)
                    continue;
                /* whoever has been through one is harder for the next to take */
                if ((o->traits & TR_IMMUNE) && !S->god && (q >> 25) % 4)
                    continue;
                /* people live close together now: a chat or a night under one roof is not a fever each time */
                if (FW_IS_PERSON(o->kind) && (q >> 22) % ((o->task == TASK_SLEEP || o->task == TASK_SOCIAL) ? 5 : 2))
                    continue;
                if (immune_to(w, o, s)) {
                    /* immunity presses it to change */
                    if ((q >> 10) % 2048 == 0 && w->strain[s - 1].alive && strains_alive(w) < 12) {
                        int child = new_strain(w, s, -1, (uint32_t)fw_mix(q));
                        if (child) {
                            w->strain[child - 1].shift = 1;
                            chronicle(w, EV_MUTATE, 0, child, s, c->x, c->y, 0);
                            infect(w, o, child);
                        }
                    }
                    continue;
                }
                /* now and then a copy goes wrong: a new strain */
                if ((q >> 10) % 2400 == 0 && strains_alive(w) < 12) {
                    int child = new_strain(w, s, -1, (uint32_t)fw_mix(q));
                    if (child) {
                        /* the chronicle keeps the changes that matter */
                        if (w->strain[child - 1].genes != S->genes || w->strain[child - 1].shift)
                            chronicle(w, EV_MUTATE, 0, child, s, c->x, c->y, 0);
                        infect(w, o, child);
                        continue;
                    }
                }
                infect(w, o, s);
            }
        }
    /* the wells */
    if ((S->genes & G_WATER) && c->village) {
        const FwTile *t = fw_ctile(w, c->x, c->y);
        if (t->wet || t->terrain == T_SWAMP || (r >> 8) % 8 == 0)
            gWell[c->village - 1] = (uint8_t)s;
    }
}

static void strains(FwWorld *w)
{
    for (int s = 1; s <= FW_MAX_STRAINS; s++) {
        FwStrain *S = &w->strain[s - 1];
        if (!S->alive)
            continue;
        if (!S->active) {
            S->alive = 0;
            if (S->cases >= 5)
                chronicle(w, EV_GONE, 0, s, 0, 0, 0, S->deaths);
        } else if (S->active >= 150 && !S->pad[0]) {
            S->pad[0] = 1;
            chronicle(w, EV_ENDEMIC, 0, s, 0, 0, 0, S->active);
        }
    }
}

/* ----------------------------------------------------------------- tick */

static void compact(FwWorld *w)
{
    int n = 0;
    for (int i = 0; i < w->ncr; i++)
        if (w->cr[i].kind)
            w->cr[n++] = w->cr[i];    /* order kept: ids stay sorted */
    w->ncr = n;
}

/* who stands where: chains of creatures by cell, for whoever looks for them */
static void who_is_where(FwWorld *w)
{
    compact(w);
    for (int i = 0; i < GW * GH; i++)
        gHead[i] = -1;
    for (int i = w->ncr - 1; i >= 0; i--) {
        const FwCreature *c = &w->cr[i];
        int g;
        if (c->x < 0 || FW_IS_THING(c->kind))
            continue;
        g = (c->y / CELL) * GW + c->x / CELL;
        gNextC[i] = gHead[g];
        gHead[g] = i;
    }
}

void fw_tick(FwWorld *w, int threads)
{
    int keep = 0, nsheep = 0, nfish = 0, nmon = 0, n;
    int nkind[K_COUNT];

    /* 1. commands for this tick, in order. Some powers look for who is near:
       what is known of that must be this world's, not what another left behind */
    if (w->ncmd) who_is_where(w);
    for (int i = 0; i < w->ncmd; i++) {
        if (w->cmd[i].tick <= w->tick)
            apply_command(w, &w->cmd[i]);
        else
            w->cmd[keep++] = w->cmd[i];
    }
    w->ncmd = keep;

    /* 2. the land */
    parallel(w, w->h, threads, land_rows, NULL);
    memcpy(w->tiles, gNext, sizeof(FwTile) * (size_t)(w->w * w->h));

    /* 3. volcanoes */
    volcanoes(w);

    /* 4. where the creatures are, and what they will do */
    compact(w);
    for (int i = 0; i < GW * GH; i++)
        gHead[i] = -1;
    memset(gCellMind, 0, sizeof gCellMind);
    memset(gCellKin, 0, sizeof gCellKin);
    for (int k = 0; k < FW_MAX_KINGDOMS; k++) {
        gAtWar[k] = gDisliked[k] = 0;
        for (int j = 0; j < FW_MAX_KINGDOMS; j++) {
            if (w->rel[k][j] == 1) gAtWar[k] |= 1ull << j;
            if (w->kin[k].alive && w->kin[j].alive && fw_race_like[w->kin[k].race % FW_RACES][w->kin[j].race % FW_RACES] < 0) gDisliked[k] |= 1ull << j;
        }
    }
    memset(nkind, 0, sizeof nkind);
    for (int i = w->ncr - 1; i >= 0; i--) {
        const FwCreature *c = &w->cr[i];
        int g;
        if (c->x < 0 || FW_IS_THING(c->kind))
            continue;
        g = (c->y / CELL) * GW + c->x / CELL;
        gNextC[i] = gHead[g];
        gHead[g] = i;
        nkind[c->kind]++;
        if (FW_IS_PERSON(c->kind)) {
            int k = kingdom_of(w, c);
            if (!k || (c->flags & CF_OUTLAW)) gCellMind[g] |= CM_FREE;
            else gCellKin[g] |= 1ull << (k - 1);
        } else {
            gCellMind[g] |= kKind[c->kind].role == RO_GRAZER || kKind[c->kind].role == RO_NEUTRAL ? CM_GAME : CM_BEAST;
        }
        nsheep += kKind[c->kind].role == RO_GRAZER && c->kind != K_FISH;
        nfish += c->kind == K_FISH;
        nmon += FW_IS_MONSTER(c->kind) && !FW_IS_GREAT(c->kind);
    }
    gGrazers = nsheep;
    memcpy(gKinds, nkind, sizeof gKinds);
    parallel(w, w->ncr, threads, think, NULL);

    /* 5. carry it out, in creature order (those born now act next tick) */
    society_reset_seen();
    n = w->ncr;
    for (int i = 0; i < n; i++) {
        FwCreature *c = &w->cr[i];
        Intent *in = &gIntent[i];
        FwTile *t;
        if (!c->kind)
            continue;
        if (c->hurt)
            c->hurt--;
        if (FW_IS_THING(c->kind)) {
            things(w, c);
            continue;
        }
        if (c->x < 0)
            continue;                 /* held by the magnet */
        c->task = in->task;
        c->tx = in->tx;
        c->ty = in->ty;
        switch (in->act) {
        case ACT_MOVE: {
            int nx = c->x + in->dx, ny = c->y + in->dy, moved = 1;
            /* walls keep out all but their own town's kingdom (and the great ones) */
            if (fw_in(w, nx, ny) && (fw_ctile(w, nx, ny)->building == BL_WALL || fw_ctile(w, nx, ny)->building == BL_GATE) && !FW_FLIES(c->kind) &&
                !FW_IS_GREAT(c->kind) && c->kind != K_TROLL && c->kind != K_GOLEM) {
                int tv = fw_ctile(w, nx, ny)->village;
                if (!tv || kingdom_of(w, c) != w->vil[tv - 1].kingdom || (c->flags & CF_OUTLAW)) {
                    if (FW_IS_MONSTER(c->kind) && fw_rand(w, c->id, 11, 0x51) % 40 == 0)
                        fw_tile(w, nx, ny)->building = BL_RUIN;      /* battered down */
                    nx = c->x;
                    ny = c->y;
                }
            }
            /* blocked straight ahead and to both sides: slip round, keeping to one hand */
            if ((nx != c->x || ny != c->y) && !fw_walkable(w, nx, ny, c->kind) &&
                !fw_walkable(w, nx, c->y, c->kind) && !fw_walkable(w, c->x, ny, c->kind)) {
                int hand = (c->id & 1) ? 1 : -1, ddx = in->dx, ddy = in->dy;
                for (int turn = 0; turn < 3; turn++) {
                    int t2 = ddx;
                    ddx = -ddy * hand;
                    ddy = t2 * hand;
                    if (fw_walkable(w, c->x + ddx, c->y + ddy, c->kind)) {
                        nx = c->x + ddx;
                        ny = c->y + ddy;
                        break;
                    }
                }
            }
            if ((nx != c->x || ny != c->y) && fw_walkable(w, nx, ny, c->kind)) {
                c->x = (int16_t)nx;
                c->y = (int16_t)ny;
            } else if (fw_walkable(w, nx, c->y, c->kind)) {
                c->x = (int16_t)nx;
            } else if (fw_walkable(w, c->x, ny, c->kind)) {
                c->y = (int16_t)ny;
            } else {
                c->tx = c->x;
                c->ty = c->y;
                moved = 0;
                if (c->task == TASK_FOUND)
                    c->task = TASK_WANDER;
            }
            if (moved) {
                if (in->dx) c->dir = in->dx > 0;
                c->step++;
            }
            break;
        }
        case ACT_ATTACK:
        case ACT_BREATH:
        case ACT_BEAM: {
            FwCreature *o = &w->cr[in->target];
            int dmg;
            if (!o->kind || o->x < 0)
                break;
            dmg = kKind[c->kind].dmg + c->level * 2 + (int)(fw_rand(w, c->id, 1, 6) % 8);
            if (c->traits & TR_STRONG) dmg += 5;
            if (c->traits & TR_GIANT) dmg += 8;
            if (c->traits & TR_BLESSED) dmg += 4;
            if (c->traits & TR_CURSED) dmg -= 3;
            if (c->weapon) dmg += 2 + FW_WEAPON_MAT(c->weapon) * 3 + (FW_WEAPON_TYPE(c->weapon) == WP_AXE ? 2 : 0);
            if (c->item && c->item <= FW_MAX_ITEMS) dmg += 8;
            if (o->armor) dmg -= 2 + (o->armor - 1) * 2;
            if (dmg < 1) dmg = 1;
            if (o->x != c->x) c->dir = o->x > c->x;
            fx(w, FX_BLOW, c->x, c->y, 0, (int16_t)(uint16_t)(c->id & 0xffff), (int16_t)(uint16_t)(o->id & 0xffff));
            if (in->act == ACT_BREATH) {
                /* fire along the line to the target */
                for (int s = 0; s <= 5; s++) {
                    int x = c->x + (o->x - c->x) * s / 5, y = c->y + (o->y - c->y) * s / 5;
                    if (fw_in(w, x, y) && flammable(fw_ctile(w, x, y)))
                        fw_tile(w, x, y)->fire = 18;
                }
                fx(w, FX_BREATH, c->x, c->y, 2, o->x, o->y);
                hurt_area(w, o->x, o->y, 1, dmg);
            } else if (in->act == ACT_BEAM) {
                fx(w, FX_BEAM, c->x, c->y, 1, o->x, o->y);
                hurt(w, o, dmg);
            } else {
                int was = o->kind;
                hurt(w, o, dmg);
                if (!o->kind) {
                    /* a won fight is an Orc's prayer */
                    if (c->kind == K_ORC && c->village && w->vil[c->village - 1].patron && (FW_IS_PERSON(was) || FW_IS_MONSTER(was))) {
                        FwVillage *O = &w->vil[c->village - 1];
                        if (O->faith < 100) O->faith++;
                        w->god[O->patron - 1].grace += 1;
                    }
                    if (c->kind == K_FORSAKEN && c->carry_kind && FW_IS_PERSON(was)) {
                        FwGod *G = &w->god[((c->carry_kind & 15) - 1) & 7];
                        G->grace = G->grace > 4 ? G->grace - 4 : 0;   /* each of its faithful slain costs it */
                        c->level = (uint8_t)(c->level < 20 ? c->level + (c->kills % 8 == 0) : 20);
                    }
                    if (c->job == JOB_HUNTER && FW_IS_ANIMAL(was) && c->village)
                        w->vil[c->village - 1].res[RES_FOOD] += 15;
                    if (c->clan && FW_IS_PERSON(was))
                        w->clan[c->clan - 1].prestige++;
                    c->kills = (uint8_t)(c->kills < 255 ? c->kills + 1 : 255);
                    c->food = (uint8_t)(c->food + 40 > 200 ? 200 : c->food + 40);
                    if (c->item && c->item <= FW_MAX_ITEMS && w->item[c->item - 1].kills < 65535)
                        w->item[c->item - 1].kills++;
                    if (FW_IS_PERSON(c->kind) && c->level < 10 && c->kills >= (c->level + 1) * 3) {
                        c->level++;
                        if (c->level == 6) {
                            c->flags |= CF_HERO;
                            chronicle(w, EV_LEGEND, 0, 0, c->kills, c->x, c->y, c->id);
                        }
                    }
                    /* a zombie's victim rises; a skeleton's dead may too */
                    if ((c->kind == K_ZOMBIE && FW_IS_PERSON(was)) ||
                        (c->kind == K_SKELETON && FW_IS_PERSON(was) && fw_rand(w, c->id, 2, 7) % 4 == 0))
                        spawn(w, c->kind == K_ZOMBIE ? K_ZOMBIE : K_SKELETON, o->x, o->y);
                }
            }
            break;
        }
        case ACT_FOUND:
            found_village(w, c);
            c->task = TASK_WANDER;
            break;
        case ACT_PREACH:
            missionary_arrive(w, c);
            break;
        }
        if (!c->kind)
            continue;
        t = fw_tile(w, c->x, c->y);
        /* what some leave behind */
        if (c->kind == K_DEMON && flammable(t) && fw_rand(w, c->id, 4, 8) % 6 == 0)
            t->fire = 15;
        if (c->kind == K_RIME) {
            if (is_water(t->terrain)) t->terrain = T_ICE;
            if (t->terrain == T_GRASS || t->terrain == T_FARM) t->terrain = T_SNOW, t->biome = B_TUNDRA;
            t->fire = 0;
        }
        if (c->kind == K_TITAN && t->building && !FW_IS_RUBBLE(t->building))
            t->building = BL_RUIN;
        switch (c->kind) {
        case K_TROLL:                     /* trolls mend */
            if (c->hp < max_hp(c)) c->hp = (uint16_t)(c->hp + 2 > max_hp(c) ? max_hp(c) : c->hp + 2);
            break;
        case K_TREANT:                    /* the forest follows the treant */
            if ((t->terrain == T_GRASS || t->terrain == T_ASH) && !t->building && !(t->flags & TF_ROAD) && fw_rand(w, c->id, 12, 0x53) % 8 == 0)
                t->terrain = T_FOREST;
            t->fire = 0;
            break;
        case K_PHOENIX:                   /* the phoenix burns where it flies */
            if (flammable(t) && fw_rand(w, c->id, 12, 0x54) % 5 == 0) t->fire = 12;
            break;
        case K_WRAITH:                    /* wraiths fade outside the twilight */
            if (w->era != ERA_TWILIGHT && w->tick % 10 == 0) hurt(w, c, 2);
            break;
        case K_HARPY:                     /* harpies snatch food from towns */
            if (t->village && w->vil[t->village - 1].res[RES_FOOD] > 0 && fw_rand(w, c->id, 12, 0x55) % 20 == 0)
                w->vil[t->village - 1].res[RES_FOOD] -= 5;
            break;
        case K_COW: case K_CHICKEN:       /* livestock near a town feeds it */
            if (t->village && fw_rand(w, c->id, 12, 0x56) % 50 == 0)
                w->vil[t->village - 1].res[RES_FOOD] += c->kind == K_COW ? 3 : 1;
            break;
        }
        if (!c->kind)
            continue;
        /* the land hurts */
        if ((t->fire || t->terrain == T_LAVA) && c->kind != K_DEMON && !FW_FLIES(c->kind) && c->kind != K_TITAN) {
            hurt(w, c, 30);
        } else if (is_water(t->terrain) && !fw_walkable(w, c->x, c->y, c->kind)) {
            hurt(w, c, 10);
        } else if (FW_SWIMS(c->kind) && !is_water(t->terrain)) {
            hurt(w, c, 10);
        } else if (t->acid && c->kind != K_DEMON && !FW_FLIES(c->kind)) {
            hurt(w, c, 2);
        } else if (!c->strain && c->hp < max_hp(c) && w->tick % ((c->traits & TR_BLESSED) ? 2 : 8) == 0) {
            c->hp++;
        }
        if (!c->kind)
            continue;
        if ((c->traits & TR_CURSED) && w->tick % 20 == 0) {
            hurt(w, c, 1);
            if (!c->kind)
                continue;
        }
        /* plague: it spreads, mutates, kills some, leaves the rest immune */
        if (c->strain) {
            sickness(w, c, i);
            if (!c->kind)
                continue;
        } else if (c->village && gWell[c->village - 1] &&
                   fw_rand(w, c->id, 5, 43) % 1024 < (uint32_t)w->strain[gWell[c->village - 1] - 1].infect / 4) {
            infect(w, c, gWell[c->village - 1]);
        }
        /* curses and madness that spread (Creeping Curse, Discord) */
        if ((c->traits & (TR_CURSED | TR_MAD)) && c->village && (fw_rand(w, c->id, 7, 44) & 127) == 0) {
            int patron = w->vil[c->village - 1].patron;
            int g = (c->y / CELL) * GW + c->x / CELL;
            (void)patron;
            for (int j = gHead[g]; j >= 0; j = gNextC[j]) {
                FwCreature *o = &w->cr[j];
                if (o == c || !FW_IS_PERSON(o->kind) || iabs(o->x - c->x) > 1 || iabs(o->y - c->y) > 1)
                    continue;
                for (int gd = 0; gd < FW_MAX_GODS; gd++) {
                    if (!w->god[gd].alive)
                        continue;
                    if ((c->traits & TR_CURSED) && EVO(gd, FAM_LIFE, 2, 1) && !(o->traits & TR_BLESSED))
                        o->traits |= TR_CURSED;
                    if ((c->traits & TR_MAD) && EVO(gd, FAM_LIFE, 3, 1))
                        o->traits |= TR_MAD;
                }
                break;
            }
        }
        /* what the villages see this tick */
        if (t->village) {
            int tv = t->village - 1;
            if (FW_IS_MONSTER(c->kind) || ((c->kind == K_WOLF || c->kind == K_BEAR) && c->food < 30))
                gThreat[tv]++;
            if (FW_IS_PERSON(c->kind) && c->village && c->village != t->village) {
                int ka = kingdom_of(w, c), kb = w->vil[tv].kingdom;
                if (ka && kb && ka != kb && w->rel[ka - 1][kb - 1] == 1)
                    gOccupier[tv] = (uint16_t)ka, gSoldiers[tv]++;
            }
        }
        if (c->village && FW_IS_PERSON(c->kind)) {
            int v = c->village - 1;
            if (gNSeen[v] < SEEN && (fw_rand(w, c->id, 5, 23) & 1))
                gSeen[v][gNSeen[v]++] = i;
            if (c->strain) gSick[v]++;
            if (c->traits & TR_BLESSED) gBlessed[v]++;
            gJobs[v][c->job < JOB_COUNT ? c->job : 0]++;
            /* work leaves its marks: felled trees */
            if (c->job == JOB_WOODCUTTER && t->terrain == T_FOREST && fw_rand(w, c->id, 6, 29) % 500 == 0) {
                t->terrain = T_GRASS;
                w->vil[v].res[RES_WOOD] += 10;
                fx(w, FX_DUST, c->x, c->y, 0, 0, 0);
                /* the forest remembers: now and then a treant wakes */
                if (fw_law(w, LAW_MONSTERS) && fw_rand(w, c->id, 7, 0x59) % 80 == 0) {
                    FwCreature *tr = spawn(w, K_TREANT, c->x + 3, c->y + 3);
                    if (tr) chronicle(w, EV_MONSTER, 0, 0, 0, tr->x, tr->y, tr->id);
                }
            }
        }
        if ((c->flags & CF_PROPHET) && (w->tick + c->id) % 20 == 0)
            prophet_preach(w, c);
        /* years and old age */
        if ((w->tick + c->id) % 100 == 0) {
            int life = FW_IS_PERSON(c->kind) ? (c->kind == K_SYLVAN ? 160 : c->kind == K_STOUT || c->kind == K_OGRE ? 120 : 90) :
                       FW_IS_ANIMAL(c->kind) ? (c->kind == K_BEAR || c->kind == K_CAMEL ? 80 : c->kind == K_TURTLE ? 150 :
                                                c->kind == K_RABBIT || c->kind == K_CHICKEN || c->kind == K_FROG || c->kind == K_SQUIRREL || c->kind == K_LIZARD ||
                                                c->kind == K_FISH ? 25 : 55) : 400;
            if (c->traits & (TR_LUCKY | TR_BLESSED)) life += 20;
            c->age++;
            if (FW_IS_PERSON(c->kind))
                person_year(w, c);
            if (c->age > life + (int)(fw_rand(w, c->id, 2, 7) % 30) && c->kind != K_TITAN) {
                kill(w, c);
                continue;
            }
            if (!fw_law(w, LAW_ANIMALS) && FW_IS_ANIMAL(c->kind)) {
                /* animals do not breed */
            } else if (c->kind == K_FISH) {
                if (nfish < w->w * w->h / 600 && fw_rand(w, c->id, 3, 8) % 3 == 0 && spawn(w, K_FISH, c->x, c->y))
                    nfish++;
            } else if ((kKind[c->kind].role == RO_GRAZER || kKind[c->kind].role == RO_NEUTRAL) &&
                       (is_green(t->terrain) || habitat_ok(c->kind, t)) && nsheep < 250 + w->w * w->h / 70 &&
                       nkind[c->kind] < 20 + w->w * w->h / 3000 &&
                       fw_rand(w, c->id, 3, 8) % ((c->kind == K_RABBIT ? 3 : kKind[c->kind].role == RO_NEUTRAL ? 10 : 6) / (c->food > 150 ? 3 : 1)) == 0) {
                if (spawn(w, c->kind, c->x, c->y))
                    nsheep++, nkind[c->kind]++;
            } else if (kKind[c->kind].role == RO_PREDATOR && c->food > 90 && prey_count(c->kind, nkind) >= 6 * nkind[c->kind]) {
                nkind[c->kind]++;
                c->food = 40;
                spawn(w, c->kind, c->x, c->y);
            } else if (kKind[c->kind].role == RO_PREDATOR) {
                if (c->food > 8) c->food = (uint8_t)(c->food - 8);
                else if (fw_rand(w, c->id, 4, 9) % 3) c->food = (uint8_t)(c->food + 24);     /* small game, never seen */
                else if (fw_rand(w, c->id, 5, 9) % 3 == 0) kill(w, c);
            }
        }
    }

    /* 6. villages, every tenth tick; the corrupted land breeds demons */
    if (w->tick % 10 == 0) {
        villages(w);
        towers(w);
        for (int k = 0; k < 4; k++) {
            uint32_t r = fw_rand(w, (uint32_t)k, 1, 31);
            int x = (int)(r % (uint32_t)w->w), y = (int)((r >> 16) % (uint32_t)w->h);
            const FwTile *t = fw_ctile(w, x, y);
            if (fw_law(w, LAW_MONSTERS) && t->biome == B_CORRUPT && (t->building == BL_TUMOR || r % 50 == 0) &&
                !is_water(t->terrain))
                spawn(w, (r >> 8) % 3 ? K_DEMON : K_SKELETON, x, y);
        }
        /* an animal grown rare wanders in from beyond, where it likes to live */
        if (fw_law(w, LAW_ANIMALS)) {
            uint32_t r = fw_rand(w, 1, 3, 0x59);
            int kind = K_SHEEP + (int)(r % (K_SQUIRREL - K_SHEEP + 1));
            if (nkind[kind] < 5 + w->w * w->h / (kKind[kind].role == RO_PREDATOR ? 16000 : 5000))
                for (int k = 0; k < 40; k++) {
                    uint32_t q = (uint32_t)fw_mix(r + (uint32_t)k * 101);
                    int x = (int)(q % (uint32_t)w->w), y = (int)((q >> 14) % (uint32_t)w->h);
                    const FwTile *t = fw_ctile(w, x, y);
                    if (t->village || !habitat_ok(kind, t) || !fw_walkable(w, x, y, kind))
                        continue;
                    for (int n = 0; n < (kind == K_BEAR || kind == K_EAGLE || kind == K_TURTLE ? 1 : 3); n++) spawn(w, kind, x, y);
                    break;
                }
        }
        /* the wild breeds its own monsters, rarely, each in its place */
        if (fw_law(w, LAW_MONSTERS) && nmon < w->w * w->h / 3000) {
            uint32_t r = fw_rand(w, 0, 2, 0x58);
            int x = (int)(r % (uint32_t)w->w), y = (int)((r >> 16) % (uint32_t)w->h), kind = 0;
            const FwTile *t = fw_ctile(w, x, y);
            if (!t->village && (r >> 8) % 40 == 0) {
                if (t->terrain == T_MOUNTAIN) kind = (r >> 14) % 2 ? K_TROLL : K_HARPY;
                else if (t->terrain == T_SWAMP) kind = K_SLIME;
                else if (t->biome == B_DESERT && t->terrain == T_SAND) kind = (r >> 14) % 6 ? 0 : K_SANDWORM;
                else if (t->terrain == T_DEEP) kind = (r >> 14) % 8 ? 0 : K_SERPENT;
                else if (t->terrain == T_HILLS) kind = (r >> 14) % 3 ? 0 : K_TROLL;
            }
            if (kind)
                spawn(w, kind, x, y);
        }
        armies_step(w);
    }
    /* 7. kingdoms, faith, politics, the era */
    if (w->tick % 50 == 0) {
        kingdoms(w);
        politics(w);
        eras_step(w);
    }
    /* 8. the plagues, counted */
    if (w->tick % 100 == 0)
        strains(w);
    /* 9. the pantheon: wards, rifts, tasks, the gods the computer plays */
    pan_tick(w);
    w->tick++;
}
