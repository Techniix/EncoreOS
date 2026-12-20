/*
 * Firmament: the world and its rules (docs/design/firmament.md).
 *
 * Everything here is deterministic: integer arithmetic only, random
 * numbers from a hash of (seed, tick, place or creature), and a fixed
 * order wherever one thing affects another. Two machines with the same
 * world and the same commands stay identical, whatever their number of
 * cores: lockstep network games rest on that (net.c).
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_SIM_H
#define FW_SIM_H

#include <stddef.h>
#include <stdint.h>

/* worlds come in four sizes; the largest is the arrays' size */
#define FW_MAX_W 1024
#define FW_MAX_H 640
#define FW_MAX_CREATURES 32768
#define FW_MAX_VILLAGES 512
#define FW_MAX_KINGDOMS 64
#define FW_MAX_VOLCANOES 16
#define FW_MAX_COMMANDS 512
#define FW_CHRONICLE 256
#define FW_MAX_CARRIED 64

enum { SZ_SMALL, SZ_MEDIUM, SZ_LARGE, SZ_HUGE, SZ_COUNT };
extern const int fw_sizes[SZ_COUNT][2];

enum {
    T_DEEP, T_SHALLOW, T_SAND, T_GRASS, T_FOREST, T_HILLS, T_MOUNTAIN, T_SNOW,
    T_LAVA, T_ROCK, T_ASH, T_FARM, T_ICE, T_SWAMP, T_COUNT
};

/* what kind of land a place is: colours, plants and who thrives there */
enum { B_TEMPERATE, B_DESERT, B_TUNDRA, B_JUNGLE, B_SAVANNA, B_CORRUPT, B_COUNT };

/* buildings, by how grand they are */
enum { BL_NONE, BL_HUT, BL_HOUSE, BL_HALL, BL_TOWER, BL_RUIN, BL_TUMOR, BL_SHRINE };

/* tile flags */
#define TF_ROAD   0x01
#define TF_ORE    0x02     /* metal in the rock */
#define TF_GOLD   0x04
#define TF_CRATER 0x10

/* creature kinds */
enum {
    K_NONE,
    K_FOLK, K_SYLVAN, K_STOUT, K_GRIM,               /* the four peoples */
    K_SHEEP, K_DEER, K_WOLF, K_BEAR,                  /* animals */
    K_SKELETON, K_ZOMBIE, K_DEMON, K_RIME,            /* monsters */
    K_DRAGON, K_VISITOR, K_TITAN,                     /* great ones */
    K_BOAT, K_TORNADO, K_METEOR, K_SUNFALL,           /* things that move */
    K_COUNT
};
#define FW_IS_PERSON(k) ((k) >= K_FOLK && (k) <= K_GRIM)
#define FW_IS_ANIMAL(k) ((k) >= K_SHEEP && (k) <= K_BEAR)
#define FW_IS_MONSTER(k) ((k) >= K_SKELETON && (k) <= K_TITAN)
#define FW_IS_THING(k) ((k) >= K_BOAT)
#define FW_FLIES(k) ((k) == K_DRAGON || (k) == K_VISITOR || ((k) >= K_TORNADO && (k) <= K_SUNFALL))

/* traits, inherited from parents with the odd new one */
enum {
    TR_STRONG = 1 << 0, TR_FAST = 1 << 1, TR_WISE = 1 << 2, TR_BRAVE = 1 << 3,
    TR_GREEDY = 1 << 4, TR_PEACEFUL = 1 << 5, TR_TOUGH = 1 << 6, TR_LUCKY = 1 << 7,
    TR_GIANT = 1 << 8, TR_BLESSED = 1 << 9, TR_CURSED = 1 << 10, TR_MAD = 1 << 11,
    TR_PLAGUE = 1 << 12, TR_IMMUNE = 1 << 13,
};
#define TR_INHERITED 0x01ff
#define TR_COUNT 14
extern const char *const fw_trait_names[TR_COUNT];

/* powers: what a god can do; each use is a command */
enum {
    P_INSPECT,
    /* land */
    P_RAISE, P_LOWER, P_WATER, P_SAND, P_FOREST, P_LAVA, P_VOLCANO, P_EARTHQUAKE,
    /* biomes */
    P_SEED_TEMPERATE, P_SEED_DESERT, P_SEED_TUNDRA, P_SEED_JUNGLE, P_SEED_SAVANNA, P_SEED_CORRUPT,
    /* weather and wrath */
    P_RAIN, P_ACID_RAIN, P_FIRE, P_LIGHTNING, P_TORNADO, P_METEOR, P_SUNFALL, P_PLAGUE,
    /* blessings */
    P_BLESS, P_CURSE, P_MADNESS, P_HEAL, P_BOUNTY,
    /* life */
    P_FOLK, P_SYLVAN, P_STOUT, P_GRIM, P_SHEEP, P_DEER, P_WOLF, P_BEAR,
    P_SKELETON, P_ZOMBIE, P_DEMON, P_RIME, P_DRAGON, P_VISITOR, P_TITAN,
    /* hands */
    P_MAGNET, P_ERASE,
    P_COUNT
};
extern const char *const fw_power_names[P_COUNT];

/* what a command does: a power, or one of these */
enum { C_POWER, C_TITAN_MOVE, C_TITAN_STOMP, C_MAGNET_DROP, C_WAR, C_PEACE,
       C_EVOLVE };   /* C_EVOLVE: power = family, x = tier (1-3), y = branch (0 or 1) */

/*
 * Faith and evolution (docs/design/firmament.md, "Faith").
 *
 * Every god (every player) earns two kinds of faith from the peoples who
 * see their hand: Grace for kindness and answered prayers, Dread for wrath.
 * Using a family of powers builds mastery; with enough mastery a god spends
 * Grace or Dread to evolve the family, choosing one of two branches at each
 * of three tiers. The base powers never cost anything and are never locked:
 * evolution only adds. In an Almighty world every evolution is free and a
 * branch can be changed at any time.
 */
#define FW_MAX_GODS 8
struct FwWorld;
enum { FAM_EARTH, FAM_STORM, FAM_FIRE, FAM_SKY, FAM_PLAGUE, FAM_LIFE, FAM_HOST, FAM_COUNT, FAM_NONE = 255 };
extern const char *const fw_family_names[FAM_COUNT];
extern const char *const fw_evolution_names[FAM_COUNT][3][2];
extern const char *const fw_evolution_text[FAM_COUNT][3][2];
extern const char fw_evolution_cost_kind[FAM_COUNT][3][2];  /* 'g' Grace, 'd' Dread */
extern const int fw_mastery_needed[4];                      /* per tier (index 1-3) */
extern const int fw_evolution_cost[4];
int fw_family_of(int power);

/* the peoples' leanings: how each people takes to each family of powers,
   -1 (it frightens them) to 2 (they love it); [race][family] */
extern const int8_t fw_affinity[5][FAM_COUNT];

/*
 * How a game is played (chosen with the world, the same for every player):
 *   FW_SANDBOX  one god or many, no faith limits on anything; Almighty may be on;
 *   FW_COOP     the players are one pantheon: they share faith and evolutions;
 *   FW_ASCENSION the players are rival gods. The great powers rest between
 *               uses (fw_cooldown), and the first god to hold the faith of
 *               most of the world's villages (FW_ASCEND_SHARE percent, at
 *               least FW_ASCEND_MIN of them) for FW_ASCEND_TICKS ascends and
 *               wins.
 */
enum { FW_SANDBOX, FW_COOP, FW_ASCENSION };
#define FW_ASCEND_SHARE 60
#define FW_ASCEND_MIN 6
#define FW_ASCEND_TICKS 2000
extern const uint16_t fw_cooldown[];      /* per power, ticks; Ascension only */
#define FW_BRUSH_WINDOW 30                /* a painted power stays open this long once used */
int fw_god_of_player(const struct FwWorld *w, int player);
int fw_power_ready(const struct FwWorld *w, int god, int power);   /* ticks until usable, 0 now */

typedef struct {
    uint8_t alive, last_strain;     /* last_strain: the plague it loosed last, reused for a while */
    uint8_t tier[FAM_COUNT];        /* tiers reached, 0-3 */
    uint8_t branch[FAM_COUNT];      /* bit t-1: the branch chosen at tier t */
    uint8_t pad2[2];
    int32_t grace, dread;
    uint32_t mastery[FAM_COUNT];
    uint32_t answered, followers;   /* prayers answered; villages that hold this god as patron */
    uint32_t strain_tick;
    uint32_t ascend;                /* ticks it has held the world (Ascension) */
    uint32_t ready[P_COUNT];        /* Ascension: tick a power can be used again */
    uint32_t window[P_COUNT];       /* ... and the tick its open window closes */
} FwGod;

/* can this god evolve family f to tier t, branch b now? 0 yes, or why not */
enum { EVO_OK, EVO_MASTERY, EVO_FAITH, EVO_ORDER, EVO_TAKEN };
int fw_can_evolve(const struct FwWorld *w, int god, int fam, int tier, int branch);
int fw_evolved(const struct FwWorld *w, int god, int fam, int tier, int branch);

/* prayers: what a village in trouble asks for */
enum { PR_NONE, PR_RAIN, PR_HEAL, PR_SMITE, PR_VICTORY, PR_COUNT };
extern const char *const fw_prayer_names[PR_COUNT];

/*
 * Plague strains. Every plague is a strain with a genome; strains mutate as
 * they spread, and immunity holds against a strain (and its children,
 * unless the child shifted). Strain 0 is "none".
 */
#define FW_MAX_STRAINS 255
enum {
    G_AIRBORNE = 1 << 0,   /* reaches two tiles */
    G_WATER    = 1 << 1,   /* through a village's wells: any resident */
    G_ANIMAL   = 1 << 2,   /* animals carry it */
    G_RISEN    = 1 << 3,   /* its dead rise */
    G_FEVER    = 1 << 4,   /* the sick go mad */
    G_HARDY    = 1 << 5,   /* half of all cures fail */
};
#define FW_GENES 6
extern const char *const fw_gene_names[FW_GENES];
typedef struct {
    uint8_t alive, gen;
    uint8_t parent;        /* strain it came from, 0 none */
    uint8_t shift;         /* escapes the parent's immunity */
    uint8_t infect;        /* chance per contact per tick, out of 1024 */
    uint8_t lethal;        /* chance of a point of harm every 4 ticks, out of 256 */
    uint8_t length;        /* sickness lasts length * 8 ticks */
    uint8_t genes;
    uint8_t god;           /* who loosed it, god + 1 (0: it arose) */
    uint8_t pad[3];
    uint32_t born, cases, deaths, cured, active;
    char name[20];
} FwStrain;

typedef struct {
    uint8_t terrain, height, fire, building;
    uint8_t wet, biome, flags, acid;
    uint16_t village;    /* territory: village index + 1 */
    uint16_t pad;
} FwTile;

typedef struct {
    uint32_t id;         /* never reused: orders the updates; also seeds the name */
    uint8_t kind, task, food, level;
    uint16_t hp;
    uint16_t traits;
    int16_t x, y;
    int16_t tx, ty;      /* where it is going */
    uint16_t age;        /* in years (100 ticks) */
    uint16_t village;    /* home: index + 1 */
    uint16_t kingdom;    /* index + 1 (boats, settlers) */
    uint8_t kills, immune;   /* immune: a strain this one has survived */
    uint8_t carry;       /* boats: passengers; meteors: height; tornadoes: life */
    /* things: kingdom holds the god who made it, + 1 */
    uint8_t carry_kind;  /* boats: the passengers' people */
    uint16_t sick;       /* plague: ticks left */
    uint8_t dir, step;   /* facing and walk cycle, for drawing */
    uint8_t hurt;        /* ticks since last struck, for a flash */
    uint8_t strain;      /* the plague it carries, 0 none */
} FwCreature;

typedef struct {
    uint8_t alive, race, capital, loyalty;
    uint16_t kingdom;    /* index + 1 */
    int16_t cx, cy;
    uint16_t pop, houses;
    int32_t food, wood, stone, gold;
    uint32_t founded;    /* tick */
    uint16_t boats_out;
    uint8_t patron, faith;   /* the god it worships (+ 1), and how much */
    uint8_t prayer, pad;     /* PR_* it is praying for */
    uint16_t prayer_left;    /* ticks the prayer stays open */
    uint32_t graced_at, feared_at;   /* last tick it gave Grace / Dread (a limit on farming) */
    char name[16];
} FwVillage;

typedef struct {
    uint8_t alive, race;
    uint8_t r, g, b, r2, g2, b2;   /* banner colours */
    uint8_t flag;                  /* banner pattern */
    uint8_t pad;
    uint16_t villages, capital;    /* capital: village index + 1 */
    uint32_t king;                 /* creature id, 0 none */
    uint32_t founded;
    uint32_t pop;
    char name[20];
} FwKingdom;

typedef struct {
    int16_t x, y;
    uint8_t alive, heat;
    uint16_t next;       /* ticks to the next eruption */
} FwVolcano;

/* the world's chronicle: what happened, for the Chronicle window */
enum {
    EV_NONE, EV_KINGDOM, EV_VILLAGE, EV_WAR, EV_PEACE, EV_FALL, EV_KING, EV_REBEL,
    EV_BOAT, EV_PLAGUE, EV_DISASTER, EV_MONSTER, EV_RUIN, EV_LEGEND, EV_ALLIANCE, EV_CONQUER,
    EV_PRAYER, EV_ANSWER, EV_STRAIN, EV_MUTATE, EV_EVOLVE, EV_SHRINE, EV_ENDEMIC, EV_GONE,
    EV_CONVERT, EV_ASCEND,
};
typedef struct {
    uint32_t tick;
    uint8_t type, a8;
    uint16_t a, b;
    int16_t x, y;
    uint16_t pad;
    uint32_t id;         /* a creature, for legends and kings */
} FwEvent;

typedef struct {
    uint32_t tick;       /* applied at the start of this tick */
    uint8_t player, power, brush, op;
    int16_t x, y, x2, y2;
} FwCommand;

/* a moment worth showing (an explosion, a flash): not part of the state,
   only for drawing (render.c's particles) */
enum { FX_BOOM, FX_FLASH, FX_SPLASH, FX_SMOKE, FX_SPARK, FX_BLOOD, FX_DUST, FX_BOLT, FX_HEAL,
       FX_SUNFALL, FX_QUAKE, FX_ACID, FX_BREATH, FX_BEAM, FX_RAIN, FX_MAGIC,
       FX_PRAYER, FX_FAITH, FX_DREAD, FX_EVOLVE };
typedef struct {
    uint8_t type, size;
    int16_t x, y, x2, y2;
} FwFx;
#define FW_MAX_FX 1024

typedef struct FwWorld {
    uint32_t magic, version;
    uint64_t seed;
    uint32_t tick;
    uint32_t next_id;
    int32_t w, h;                     /* this world's size in tiles */
    int32_t size;                     /* SZ_* */
    FwTile tiles[FW_MAX_W * FW_MAX_H];
    FwCreature cr[FW_MAX_CREATURES];
    int32_t ncr;
    FwVillage vil[FW_MAX_VILLAGES];
    FwKingdom kin[FW_MAX_KINGDOMS];
    uint8_t rel[FW_MAX_KINGDOMS][FW_MAX_KINGDOMS];   /* 0 peace, 1 war, 2 alliance */
    uint16_t war_ticks[FW_MAX_KINGDOMS];             /* how long each has been at war */
    FwVolcano volc[FW_MAX_VOLCANOES];
    FwEvent chron[FW_CHRONICLE];
    uint32_t nchron;                  /* events ever; the ring holds the last 256 */
    uint32_t carried[FW_MAX_CARRIED]; /* the magnet holds these creatures (ids) */
    int32_t ncarried;
    uint32_t titan;                   /* the player's Titan (id), 0 none */
    uint32_t stats_wars, stats_dead, stats_born;
    uint8_t almighty;                 /* every evolution free, branches changeable (sandbox) */
    uint8_t mode;                     /* FW_SANDBOX, FW_COOP, FW_ASCENSION */
    uint8_t winner;                   /* Ascension: the god who ascended, + 1 */
    uint8_t pad_w;
    FwGod god[FW_MAX_GODS];
    FwStrain strain[FW_MAX_STRAINS];  /* strain s is strain[s - 1] */
    /* ---- not part of the state ---- */
    FwCommand cmd[FW_MAX_COMMANDS];
    int32_t ncmd;
    FwFx fx[FW_MAX_FX];
    int32_t nfx;
} FwWorld;

#define FW_STATE_END offsetof(FwWorld, cmd)

static inline FwTile *fw_tile(FwWorld *w, int x, int y) { return &w->tiles[y * w->w + x]; }
static inline const FwTile *fw_ctile(const FwWorld *w, int x, int y) { return &w->tiles[y * w->w + x]; }
static inline int fw_in(const FwWorld *w, int x, int y) { return x >= 0 && y >= 0 && x < w->w && y < w->h; }

void fw_generate(FwWorld *w, uint64_t seed, int size);
void fw_command(FwWorld *w, const FwCommand *c);        /* queue */
void fw_tick(FwWorld *w, int threads);                  /* one tick */
uint64_t fw_hash(const FwWorld *w);                     /* desync check */
int fw_walkable(const FwWorld *w, int x, int y, int kind);
const FwCreature *fw_find(const FwWorld *w, uint32_t id);

/* the world as bytes, compact (a saved file, or a joining player's copy) */
size_t fw_save(const FwWorld *w, uint8_t *out, size_t cap);   /* 0 if it did not fit */
int fw_load(FwWorld *w, const uint8_t *in, size_t len);       /* 0 if not a world */
size_t fw_save_bound(void);

typedef struct {
    int creatures, people, animals, monsters, villages, kingdoms, burning, wars;
    int sick, strains, prayers, shrines;
} FwStats;
void fw_stats(const FwWorld *w, FwStats *s);

/* text for people and places */
void fw_describe(const FwWorld *w, int x, int y, char *out, int cap);
void fw_creature_name(const FwCreature *c, char *out, int cap);
void fw_event_text(const FwWorld *w, const FwEvent *e, char *out, int cap);

extern const char *const fw_kind_names[K_COUNT];
extern const char *const fw_race_plural[5];

static inline uint64_t fw_mix(uint64_t a)
{
    a ^= a >> 33;
    a *= 0xff51afd7ed558ccdULL;
    a ^= a >> 33;
    a *= 0xc4ceb9fe1a85ec53ULL;
    a ^= a >> 33;
    return a;
}

/* the random number for (world, tick, a, b, salt): deterministic */
static inline uint32_t fw_rand(const FwWorld *w, uint32_t a, uint32_t b, uint32_t salt)
{
    return (uint32_t)fw_mix(w->seed ^ fw_mix(((uint64_t)w->tick << 32) ^ ((uint64_t)a << 20) ^
                                             ((uint64_t)b << 4) ^ salt));
}

#endif
