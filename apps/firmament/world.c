/*
 * Firmament: making worlds, naming things, telling what happened, and
 * worlds as bytes (sim.h). The rules themselves are in sim.c.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "sim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const int fw_sizes[SZ_COUNT][2] = { { 256, 160 }, { 384, 240 }, { 576, 360 }, { 1024, 640 } };

const char *const fw_kind_names[K_COUNT] = {
    "nothing", "Folk", "Sylvan", "Stoutkin", "Grimling", "sheep", "deer", "wolf", "bear",
    "skeleton", "zombie", "demon", "Rimewalker", "dragon", "Star Visitor", "Titan",
    "boat", "tornado", "meteor", "Sunfall",
};
const char *const fw_race_plural[5] = { "", "Folk", "Sylvans", "Stoutkin", "Grimlings" };

const char *const fw_trait_names[TR_COUNT] = {
    "strong", "fast", "wise", "brave", "greedy", "peaceful", "tough", "lucky", "giant",
    "blessed", "cursed", "mad", "plague-stricken", "immune",
};

const char *const fw_power_names[P_COUNT] = {
    "Inspect",
    "Raise Land", "Lower Land", "Water", "Sand", "Forest", "Lava", "Volcano", "Earthquake",
    "Temperate Seeds", "Desert Seeds", "Tundra Seeds", "Jungle Seeds", "Savanna Seeds", "Corruption",
    "Rain", "Acid Rain", "Fire", "Lightning", "Tornado", "Meteor", "Sunfall", "Plague",
    "Blessing", "Curse", "Madness", "Healing Light", "Harvest Bounty",
    "Folk", "Sylvans", "Stoutkin", "Grimlings", "Sheep", "Deer", "Wolves", "Bears",
    "Skeletons", "Zombies", "Demons", "Rimewalkers", "Dragon", "Star Visitors", "Titan",
    "Divine Magnet", "Erase",
};

/* ------------------------------------------------------ faith and plagues */

const char *const fw_family_names[FAM_COUNT] = {
    "Earth", "Storm", "Fire", "Sky", "Plague", "Life", "Host",
};

const char *const fw_evolution_names[FAM_COUNT][3][2] = {
    { { "Fault Lines", "Gentle Hands" }, { "Living Peak", "Deep Veins" }, { "Rift", "Island Birth" } },
    { { "Chain Bolts", "Monsoon" }, { "Twin Funnels", "Calm Eye" }, { "Tempest", "Healing Rain" } },
    { { "Wildfire", "Purging Flame" }, { "Firestorm", "Ember Seeds" }, { "Hellmouth", "Forge Fire" } },
    { { "Meteor Shower", "Iron Star" }, { "Falling Sky", "Star Gift" }, { "Second Sun", "Clean Sun" } },
    { { "Airborne", "Waterborne" }, { "Virulent", "Lingering" }, { "Risen Dead", "Fever" } },
    { { "Birthright", "Miracle Cure" }, { "Prophets", "Creeping Curse" }, { "Golden Age", "Discord" } },
    { { "Champions", "Wild Hearts" }, { "Legions", "Apex" }, { "Chosen People", "Leviathan" } },
};

const char *const fw_evolution_text[FAM_COUNT][3][2] = {
    { { "Earthquakes tear a crack of lava across the land.",
        "Shaping powers reach one tile further." },
      { "Your volcanoes grow taller and hotter with every eruption.",
        "Raised hills and mountains reveal ore and gold." },
      { "Earthquakes are larger and split the land down to the sea.",
        "Raising land in the sea makes green islands." } },
    { { "Lightning leaps to three more creatures.",
        "Rain falls twice as wide and greens burnt ground." },
      { "Every tornado comes as a pair.",
        "Your tornadoes spare the villages that worship you." },
      { "Tornadoes throw lightning as they go.",
        "Rain heals the living and can cure the plague." } },
    { { "Fire burns longer and spreads from a wider brush.",
        "Fire purges corruption and burns out the plague." },
      { "Fire throws embers on the wind.",
        "Fire on ash plants a new forest." },
      { "Lava opens a gate for demons.",
        "Lava leaves ore when it cools." } },
    { { "A meteor brings two more with it.",
        "Meteor craters hold ore and gold." },
      { "Meteors strike with a wider blast.",
        "Towns near a meteor gather its gold and give thanks." },
      { "The Sunfall burns half again as wide.",
        "The Sunfall leaves no fallout." } },
    { { "Your plagues reach two tiles.",
        "Your plagues spread through a village's wells." },
      { "Your plagues are far deadlier.",
        "Your plagues last longer and spread more easily." },
      { "Those your plagues kill rise as zombies.",
        "Your plagues drive the sick mad." } },
    { { "Blessed parents have blessed children.",
        "Healing gives lasting immunity to the plague it cured." },
      { "The blessed preach, and their towns give you Grace.",
        "Curses spread from the cursed to those close by." },
      { "A blessing on a town fills its granary and its hearts.",
        "Madness on a town turns it against its king, and spreads." } },
    { { "The peoples you make start as brave, strong veterans.",
        "The animals you make breed quickly." },
      { "You make twice as many at once.",
        "The monsters you make are tougher and seasoned." },
      { "The peoples you make are blessed, and their towns worship you.",
        "Your dragons, visitors and Titans are titanic." } },
};

const char fw_evolution_cost_kind[FAM_COUNT][3][2] = {
    { { 'd', 'g' }, { 'd', 'g' }, { 'd', 'g' } },
    { { 'd', 'g' }, { 'd', 'g' }, { 'd', 'g' } },
    { { 'd', 'g' }, { 'd', 'g' }, { 'd', 'g' } },
    { { 'd', 'g' }, { 'd', 'g' }, { 'd', 'g' } },
    { { 'd', 'd' }, { 'd', 'd' }, { 'd', 'd' } },
    { { 'g', 'g' }, { 'g', 'd' }, { 'g', 'd' } },
    { { 'g', 'g' }, { 'd', 'd' }, { 'g', 'd' } },
};

const char *const fw_prayer_names[PR_COUNT] = { "", "rain and harvest", "healing", "deliverance", "victory" };
const char *const fw_gene_names[FW_GENES] = { "airborne", "waterborne", "carried by beasts", "raises the dead",
                                               "brings madness", "resists cures" };

/* plague names: a word for how it looks, and one for what it is; a strain
   that mutates keeps what it is and changes how it looks */
void fw_strain_name(uint32_t r, const char *parent, char *out, int cap);
void fw_strain_name(uint32_t r, const char *parent, char *out, int cap)
{
    static const char *const look[16] = { "Grey", "Red", "Weeping", "Black", "Pale", "Sleeping", "Marsh",
                                          "Burning", "Silent", "Yellow", "Crawling", "Hollow", "Bitter",
                                          "Winter", "Shaking", "Ashen" };
    static const char *const what[12] = { "Cough", "Fever", "Pox", "Rot", "Sweat", "Blight", "Ague", "Shakes",
                                          "Flux", "Wasting", "Plague", "Murrain" };
    const char *noun = what[(r >> 8) % 12];
    if (parent) {
        const char *sp = strchr(parent, ' ');
        if (sp) noun = sp + 1;
    }
    snprintf(out, (size_t)cap, "%s %s", look[r % 16], noun);
}

static const char *god_name(int god)
{
    static const char *const n[FW_MAX_GODS] = { "the Gold god", "the Azure god", "the Crimson god",
                                                "the Verdant god", "the Violet god", "the Ivory god",
                                                "the Amber god", "the Slate god" };
    return god >= 0 && god < FW_MAX_GODS ? n[god] : "a god";
}

/* ---------------------------------------------------------------- names */

static const char *const kSyl[5][16] = {
    { "a", "e", "i", "o", "u", "an", "en", "or", "el", "ar", "is", "ul", "ed", "om", "ir", "us" },
    /* Folk: plain and homely */
    { "al", "bert", "cor", "dan", "ed", "fre", "gar", "hal", "ian", "jon", "mar", "ned", "os", "ric", "tom", "wyn" },
    /* Sylvans: long and soft */
    { "ae", "lith", "ien", "sar", "thal", "wen", "ys", "lor", "mir", "nae", "riel", "sil", "van", "ela", "fin", "or" },
    /* Stoutkin: hard and short */
    { "dur", "gim", "thor", "bal", "kaz", "brom", "dum", "grun", "hild", "mok", "rin", "dak", "orm", "zul", "bor", "tak" },
    /* Grimlings: harsh */
    { "gra", "zug", "mog", "kra", "ruk", "gor", "snag", "urk", "bash", "drok", "lug", "nar", "skra", "tuk", "vor", "zag" },
};

static void make_name(uint32_t r, int race, char *out, int cap, int parts)
{
    char buf[40] = "";
    if (race < 0 || race > 4)
        race = 0;
    for (int i = 0; i < parts; i++) {
        strncat(buf, kSyl[race][r % 16], sizeof buf - strlen(buf) - 1);
        r = (uint32_t)fw_mix(r + 77);
    }
    if (buf[0] >= 'a' && buf[0] <= 'z')
        buf[0] = (char)(buf[0] - 32);
    snprintf(out, (size_t)cap, "%s", buf);
}

void fw_creature_name(const FwCreature *c, char *out, int cap)
{
    if (FW_IS_PERSON(c->kind)) {
        char first[24], last[24];
        make_name((uint32_t)fw_mix(c->id * 2654435761u), c->kind, first, sizeof first, 2);
        make_name((uint32_t)fw_mix(c->id ^ 0x9e3779b9u), c->kind, last, sizeof last, 2 + (int)(c->id % 2));
        snprintf(out, (size_t)cap, "%s %s", first, last);
    } else if (FW_IS_MONSTER(c->kind) && c->kind >= K_DRAGON) {
        char n[24];
        make_name((uint32_t)fw_mix(c->id), 0, n, sizeof n, 3);
        snprintf(out, (size_t)cap, "%s the %s", n, fw_kind_names[c->kind]);
    } else {
        snprintf(out, (size_t)cap, "a %s", fw_kind_names[c->kind]);
    }
}

/* names for villages and kingdoms (sim.c) */
void fw_place_name(uint32_t r, int race, char *out, int cap);
void fw_place_name(uint32_t r, int race, char *out, int cap)
{
    static const char *const end[5][4] = {
        { "", "", "", "" }, { "ton", "ford", "by", "wick" }, { "dell", "wood", "glade", "mere" },
        { "hold", "deep", "forge", "helm" }, { "gash", "pit", "mok", "skull" },
    };
    char base[24];
    make_name(r, race, base, sizeof base, 1 + (int)(r % 2));
    snprintf(out, (size_t)cap, "%s%s", base, end[race > 0 && race < 5 ? race : 1][(r >> 8) % 4]);
}

/* --------------------------------------------------------------- terrain */

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int iabs256(int v) { return v < 0 ? -v : v; }

int fw_terrain_for(int h);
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
    w->magic = 0x46774c32;            /* 'FwL2' */
    w->version = 2;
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
            int temp, wetness;
            h = h + 22 - d2 * 110 / 256;
            h = clampi(h, 0, 255);
            t->height = (uint8_t)h;
            t->terrain = (uint8_t)fw_terrain_for(h);
            /* biomes: cold at the poles, dry and wet bands */
            temp = 256 - iabs256((y - H / 2) * 512 / H) + noise(seed + 7, x, y, k / 2) / 2 - 64;
            wetness = noise(seed + 8, x, y, k / 2);
            if (temp < 70)
                t->biome = B_TUNDRA;
            else if (temp > 200 && wetness < 110)
                t->biome = B_DESERT;
            else if (temp > 190 && wetness > 160)
                t->biome = B_JUNGLE;
            else if (wetness < 90)
                t->biome = B_SAVANNA;
            else
                t->biome = B_TEMPERATE;
            if (t->terrain == T_GRASS) {
                int f = noise(seed + 9, x, y, 24);
                if (t->biome == B_DESERT)
                    t->terrain = f > 200 ? T_GRASS : T_SAND;
                else if ((t->biome == B_JUNGLE && f > 110) || (t->biome != B_SAVANNA && f > 150) || f > 200)
                    t->terrain = T_FOREST;
                else if (t->biome == B_JUNGLE && wetness > 200 && h < 110)
                    t->terrain = T_SWAMP;
            }
            if (t->biome == B_TUNDRA && t->terrain == T_SHALLOW && temp < 40)
                t->terrain = T_ICE;
            if ((t->terrain == T_HILLS || t->terrain == T_MOUNTAIN)) {
                uint32_t r = (uint32_t)fw_mix(seed ^ ((uint64_t)x << 24) ^ (uint64_t)y ^ 0x0ae);
                if (r % 23 == 0) t->flags |= TF_ORE;
                if (r % 151 == 0) t->flags |= TF_GOLD;
            }
        }
    /* animals to start with, where each likes to live */
    for (int i = 0; i < W * H / 800; i++) {
        uint32_t r = (uint32_t)fw_mix(seed + 1000 + (uint64_t)i);
        int x = (int)(r % (uint32_t)W), y = (int)((r >> 16) % (uint32_t)H);
        const FwTile *t = fw_tile(w, x, y);
        int kind = t->terrain == T_FOREST ? ((r >> 8) % 4 == 0 ? K_BEAR : K_DEER) :
                   (r >> 8) % 7 == 0 ? K_WOLF : K_SHEEP;
        if (fw_walkable(w, x, y, kind) && w->ncr < FW_MAX_CREATURES) {
            FwCreature *c = &w->cr[w->ncr++];
            memset(c, 0, sizeof *c);
            c->id = w->next_id++;
            c->kind = (uint8_t)kind;
            c->hp = kind == K_BEAR ? 120 : kind == K_WOLF ? 70 : 40;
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
    static const char *const bn[B_COUNT] = { "", " (desert)", " (tundra)", " (jungle)", " (savanna)", " (corrupted)" };
    static const char *const bl[] = { "", ", a hut", ", a house", ", a great hall", ", a tower", ", ruins", ", a tumour", ", a shrine" };
    const FwTile *t;
    int n;
    if (!fw_in(w, x, y)) {
        snprintf(out, (size_t)cap, " ");
        return;
    }
    t = fw_ctile(w, x, y);
    n = snprintf(out, (size_t)cap, "%s%s%s%s%s%s", tn[t->terrain], bn[t->biome], bl[t->building],
                 t->flags & TF_GOLD ? ", gold" : t->flags & TF_ORE ? ", ore" : "",
                 t->flags & TF_ROAD ? ", a road" : "", t->fire ? ", burning" : "");
    if (t->village && n < cap) {
        const FwVillage *v = &w->vil[t->village - 1];
        const FwKingdom *k = v->kingdom ? &w->kin[v->kingdom - 1] : NULL;
        n += snprintf(out + n, (size_t)(cap - n), ". %s%s (%s): %u people", v->name,
                      v->capital ? ", capital" : "", k ? k->name : "free", v->pop);
        if (v->patron && n < cap)
            n += snprintf(out + n, (size_t)(cap - n), ", worships %s (faith %u)", god_name(v->patron - 1), v->faith);
        if (v->prayer && n < cap)
            n += snprintf(out + n, (size_t)(cap - n), ", praying for %s", fw_prayer_names[v->prayer]);
    }
    for (int i = 0; i < w->ncr && n < cap; i++) {
        const FwCreature *c = &w->cr[i];
        if (c->kind && c->x == x && c->y == y && !FW_IS_THING(c->kind)) {
            char name[48], tr[80] = "";
            fw_creature_name(c, name, sizeof name);
            for (int b = 0; b < TR_COUNT; b++)
                if (c->traits & (1 << b)) {
                    strncat(tr, tr[0] ? ", " : " (", sizeof tr - strlen(tr) - 1);
                    strncat(tr, fw_trait_names[b], sizeof tr - strlen(tr) - 1);
                }
            if (tr[0])
                strncat(tr, ")", sizeof tr - strlen(tr) - 1);
            n += snprintf(out + n, (size_t)(cap - n), ". %s, %u years, level %u%s", name, c->age, c->level + 1, tr);
            if (c->strain && n < cap)
                snprintf(out + n, (size_t)(cap - n), ", sick with the %s", w->strain[c->strain - 1].name);
            break;
        }
    }
}

void fw_event_text(const FwWorld *w, const FwEvent *e, char *out, int cap)
{
    const FwKingdom *ka = e->a && e->a <= FW_MAX_KINGDOMS ? &w->kin[e->a - 1] : NULL;
    const FwKingdom *kb = e->b && e->b <= FW_MAX_KINGDOMS ? &w->kin[e->b - 1] : NULL;
    const FwVillage *va = e->a && e->a <= FW_MAX_VILLAGES ? &w->vil[e->a - 1] : NULL;
    char year[24], name[48] = "someone";
    const FwCreature *c = e->id ? fw_find(w, e->id) : NULL;
    if (c)
        fw_creature_name(c, name, sizeof name);
    snprintf(year, sizeof year, "Year %u: ", e->tick / 100);
    switch (e->type) {
    case EV_KINGDOM:
        snprintf(out, (size_t)cap, "%sThe kingdom of %s rises among the %s.", year, ka ? ka->name : "?",
                 fw_race_plural[e->a8 < 5 ? e->a8 : 0]);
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
        snprintf(out, (size_t)cap, "%s%s is crowned ruler of %s.", year, name, ka ? ka->name : "?");
        break;
    case EV_REBEL:
        snprintf(out, (size_t)cap, "%s%s rebels against %s and stands alone.", year,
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
        snprintf(out, (size_t)cap, "%s%s becomes a legend: %u foes fallen.", year, name, e->b);
        break;
    case EV_PRAYER:
        snprintf(out, (size_t)cap, "%s%s prays for %s.", year, va ? va->name : "A town",
                 fw_prayer_names[e->a8 < PR_COUNT ? e->a8 : 0]);
        break;
    case EV_ANSWER:
        snprintf(out, (size_t)cap, "%s%s answers the prayers of %s.", year, god_name(e->a8), va ? va->name : "a town");
        break;
    case EV_CONVERT:
        snprintf(out, (size_t)cap, "%s%s turns to %s.", year, va ? va->name : "A town", god_name(e->a8));
        break;
    case EV_SHRINE:
        snprintf(out, (size_t)cap, "%s%s raises a shrine to %s.", year, va ? va->name : "A town", god_name(e->a8));
        break;
    case EV_EVOLVE:
        snprintf(out, (size_t)cap, "%s%s's %s powers evolve: %s.", year, god_name(e->a8),
                 fw_family_names[e->a < FAM_COUNT ? e->a : 0],
                 fw_evolution_names[e->a < FAM_COUNT ? e->a : 0][e->b / 2 % 3][e->b & 1]);
        break;
    case EV_STRAIN: {
        const char *sn = e->a && e->a <= FW_MAX_STRAINS ? w->strain[e->a - 1].name : "plague";
        if (e->a8)
            snprintf(out, (size_t)cap, "%s%s looses the %s.", year, god_name(e->a8 - 1), sn);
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
        snprintf(out, (size_t)cap, "%sThe %s dies out, after %u deaths.", year,
                 e->a && e->a <= FW_MAX_STRAINS ? w->strain[e->a - 1].name : "plague", e->id);
        break;
    case EV_ASCEND:
        snprintf(out, (size_t)cap, "%s%s ascends, worshipped in %u of %u towns!", year, god_name(e->a8), e->a, e->b);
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
        s->shrines += w->tiles[i].building == BL_SHRINE;
    }
    for (int i = 0; i < w->ncr; i++)
        s->sick += w->cr[i].kind && w->cr[i].strain;
    for (int i = 0; i < FW_MAX_STRAINS; i++)
        s->strains += w->strain[i].alive;
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        s->prayers += w->vil[v].alive && w->vil[v].prayer;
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
           (FW_STATE_END - TAIL_START) + 16;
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
#undef PUT
    return n;
}

int fw_load(FwWorld *w, const uint8_t *in, size_t len)
{
    static FwWorld t;                 /* checked whole before it replaces w */
    size_t n = 0;
    int total;
#define GET(p, l) do { if (n + (l) > len) return 0; memcpy((p), in + n, (l)); n += (l); } while (0)
    memset(&t, 0, FW_STATE_END);
    GET(&t, offsetof(FwWorld, tiles));
    if (t.magic != 0x46774c32 || t.version != 2 || t.w < 16 || t.h < 16 || t.w > FW_MAX_W || t.h > FW_MAX_H)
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
    GET((uint8_t *)&t + TAIL_START, FW_STATE_END - TAIL_START);
#undef GET
    memcpy(w, &t, FW_STATE_END);
    w->ncmd = 0;
    w->nfx = 0;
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
