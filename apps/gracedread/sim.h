/*
 * Grace & Dread: the world and its rules (docs/design/grace-and-dread.md).
 *
 * Everything here is deterministic: integer arithmetic only, random
 * numbers from a hash of (seed, tick, place or creature), and a fixed
 * order wherever one thing affects another. Two machines with the same
 * world and the same commands stay identical, whatever their number of
 * cores: lockstep network games rest on that (net.c).
 *
 * The rules are spread over: sim.c (the tick, the land, creatures,
 * powers), society.c (towns, work, buildings, cultures, languages,
 * creeds, clans, kingdoms, faith), politics.c (alliances, plots, armies,
 * outlaws, the Forsaken, eras), pantheon.c (gods, wards, rifts, tasks,
 * matches), world.c (making worlds, names, texts,
 * saving). simint.h holds what they share.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_SIM_H
#define FW_SIM_H

#include <stddef.h>
#include <stdint.h>

#include "pantheon.h"

/* worlds come in four sizes; the largest is the arrays' size */
#define FW_MAX_W 1024
#define FW_MAX_H 640
#define FW_MAX_CREATURES 32768
#define FW_MAX_VILLAGES 512
#define FW_MAX_KINGDOMS 64
#define FW_MAX_VOLCANOES 16
#define FW_MAX_COMMANDS 512
#define FW_CHRONICLE 512
#define FW_MAX_CARRIED 64
#define FW_MAX_CULTURES 128
#define FW_MAX_LANGUAGES 128
#define FW_MAX_CREEDS 64
#define FW_MAX_CLANS 1024
#define FW_MAX_ALLIANCES 32
#define FW_MAX_PLOTS 64
#define FW_MAX_ARMIES 64
#define FW_MAX_ITEMS 256

enum { SZ_SMALL, SZ_MEDIUM, SZ_LARGE, SZ_HUGE, SZ_COUNT };
extern const int fw_sizes[SZ_COUNT][2];

enum {
    T_DEEP, T_SHALLOW, T_SAND, T_GRASS, T_FOREST, T_HILLS, T_MOUNTAIN, T_SNOW,
    T_LAVA, T_ROCK, T_ASH, T_FARM, T_ICE, T_SWAMP, T_COUNT
};

/* what kind of land a place is: colours, plants and who thrives there */
enum { B_TEMPERATE, B_DESERT, B_TUNDRA, B_JUNGLE, B_SAVANNA, B_CORRUPT,
       /* since version 4 */
       B_BOREAL,      /* pines and cold bogs, under the tundra */
       B_AUTUMN,      /* amber woods that never quite lose their leaves */
       B_BLOSSOM,     /* flowering vales */
       B_BADLANDS,    /* red rock in bands */
       B_FUNGAL,      /* mushrooms as high as trees */
       B_CRYSTAL,     /* heights where the stone glows */
       B_CORAL,       /* warm shores, palms and reefs */
       B_COUNT };
extern const char *const fw_biome_names[B_COUNT];

/* buildings: homes, then a town's works, then places of worship */
enum {
    BL_NONE, BL_HUT, BL_HOUSE, BL_HALL, BL_TOWER, BL_RUIN, BL_TUMOR,
    BL_SHRINE, BL_TEMPLE, BL_CATHEDRAL,
    BL_GRANARY, BL_MINE, BL_LUMBER, BL_SMITHY, BL_BARRACKS, BL_MARKET, BL_DOCK, BL_LIBRARY,
    BL_WALL,
    /* since version 4 */
    BL_MILL, BL_BARN, BL_WELL, BL_TAVERN, BL_FISHERY, BL_HEALER, BL_MONUMENT,
    BL_SCAFFOLD, BL_WONDER,       /* a great work, being built and finished (pantheon.c) */
    BL_MANOR, BL_KEEP,            /* a rich house; the hall of a capital */
    BL_FOUNTAIN, BL_ARENA,        /* (these four are the last with a bit in FwVillage.buildings) */
    BL_LIGHTHOUSE, BL_GARDEN, BL_GATE,
    BL_BURNT,                     /* what a fire leaves of a building */
    BL_COUNT
};
extern const char *const fw_building_names[BL_COUNT];
struct FwWorld;
#define FW_IS_RUBBLE(b) ((b) == BL_RUIN || (b) == BL_BURNT)

/* tile flags */
#define TF_ROAD   0x01
#define TF_ORE    0x02     /* metal in the rock */
#define TF_GOLD   0x04
#define TF_STAR   0x08     /* star metal, from a meteor */
#define TF_CRATER 0x10
#define TF_HOLY   0x20     /* consecrated ground, round a temple */
#define TF_RIVER  0x40     /* a river runs through it, down to the sea */

/* creature kinds, by group (the FW_IS_ macros rely on the order) */
enum {
    K_NONE,
    K_FOLK, K_SYLVAN, K_STOUT, K_GRIM, K_ORC, K_OGRE, K_SKY, K_MER,      /* the eight peoples */
    K_SHEEP, K_DEER, K_WOLF, K_BEAR, K_RABBIT, K_FOX, K_BOAR, K_COW,     /* animals */
    K_CHICKEN, K_CAMEL, K_PENGUIN, K_MONKEY, K_CRAB, K_FISH, K_EAGLE, K_FROG,
    K_HORSE, K_GOAT, K_ELK, K_LIZARD, K_TURTLE, K_SNAIL, K_SQUIRREL,
    K_SKELETON, K_ZOMBIE, K_DEMON, K_RIME, K_TROLL, K_GOLEM, K_WRAITH,    /* monsters */
    K_SLIME, K_TREANT, K_HARPY, K_SANDWORM, K_SERPENT,
    K_DRAGON, K_VISITOR, K_TITAN, K_PHOENIX, K_FORSAKEN,                /* great ones */
    K_BOAT, K_TORNADO, K_METEOR, K_SUNFALL, K_CARAVAN, K_SKIFF,         /* things that move */
    K_COUNT
};
#define FW_IS_PERSON(k) ((k) >= K_FOLK && (k) <= K_MER)
#define FW_RACES 9            /* the kinds of people, and 0 */
#define FW_IS_ANIMAL(k) ((k) >= K_SHEEP && (k) <= K_SQUIRREL)
#define FW_IS_MONSTER(k) ((k) >= K_SKELETON && (k) <= K_FORSAKEN)
#define FW_MADE 0x80                  /* carry_kind: called by a god, no feat to have slain */
#define FW_TRUCE 58                   /* rel: from here down to 10 a truce runs out, then peace (0) */
#define FW_IS_GREAT(k) ((k) >= K_DRAGON && (k) <= K_FORSAKEN)
#define FW_IS_THING(k) ((k) >= K_BOAT)
#define FW_FLIES(k) ((k) == K_DRAGON || (k) == K_VISITOR || (k) == K_EAGLE || (k) == K_WRAITH || \
                     (k) == K_HARPY || (k) == K_PHOENIX || (k) == K_FORSAKEN || \
                     ((k) >= K_TORNADO && (k) <= K_SUNFALL))
#define FW_SWIMS(k) ((k) == K_FISH || (k) == K_SERPENT)

/* traits, inherited from parents with the odd new one */
enum {
    TR_STRONG = 1 << 0, TR_FAST = 1 << 1, TR_WISE = 1 << 2, TR_BRAVE = 1 << 3,
    TR_GREEDY = 1 << 4, TR_PEACEFUL = 1 << 5, TR_TOUGH = 1 << 6, TR_LUCKY = 1 << 7,
    TR_GIANT = 1 << 8, TR_BLESSED = 1 << 9, TR_CURSED = 1 << 10, TR_MAD = 1 << 11,
    TR_PLAGUE = 1 << 12, TR_IMMUNE = 1 << 13, TR_DEVOUT = 1 << 14, TR_AMBITIOUS = 1 << 15,
};
#define TR_INHERITED (0x01ff | TR_DEVOUT | TR_AMBITIOUS)
#define TR_COUNT 16
extern const char *const fw_trait_names[TR_COUNT];

/* what a person does for a living */
enum {
    JOB_NONE, JOB_FARMER, JOB_WOODCUTTER, JOB_MINER, JOB_BUILDER, JOB_SMITH, JOB_PRIEST,
    JOB_SOLDIER, JOB_TRADER, JOB_FISHER, JOB_HUNTER, JOB_SCHOLAR, JOB_COUNT
};
extern const char *const fw_job_names[JOB_COUNT];

/* a person's standing (FwCreature.flags) */
#define CF_PROPHET   0x01    /* a god's anointed */
#define CF_CAPTAIN   0x02    /* leads an army */
#define CF_RULER     0x04    /* rules a kingdom */
#define CF_OUTLAW    0x08    /* a barbarian or bandit: no town, no kingdom */
#define CF_HERO      0x10    /* a legend */
#define CF_MISSION   0x20    /* a missionary on the road */
#define CF_CHIEF     0x40    /* leads a band of outlaws */
#define CF_DEAD      0x80    /* one of the honoured dead, here for a night */

/* the tasks a creature can be on */
enum { TASK_WANDER, TASK_FOUND, TASK_HOME, TASK_WORK, TASK_MISSION, TASK_ARMY, TASK_RAID, TASK_GATHER,
       /* a townsperson's day (life.c) */
       TASK_GO, TASK_HAUL, TASK_SOCIAL, TASK_SLEEP, TASK_PLAY, TASK_REST };
/* free to be sent somewhere */
#define AT_LEISURE(t) ((t) == TASK_WANDER || (t) == TASK_WORK || (t) >= TASK_GO)


/* a town's stores */
enum { RES_FOOD, RES_WOOD, RES_STONE, RES_IRON, RES_GOLD, RES_WEAPONS, RES_ARMOR, RES_COUNT };
extern const char *const fw_resource_names[RES_COUNT];

/* weapons and armour (stage 3): a weapon is type << 4 | material */
enum { WP_NONE, WP_CLUB, WP_SPEAR, WP_AXE, WP_SWORD, WP_BOW, WP_STAFF, WP_HAMMER, WP_COUNT };
enum { MAT_WOOD, MAT_STONE, MAT_BRONZE, MAT_IRON, MAT_STEEL, MAT_STAR, MAT_COUNT };
extern const char *const fw_weapon_names[WP_COUNT];
extern const char *const fw_material_names[MAT_COUNT];
#define FW_WEAPON(type, mat) ((uint8_t)((type) << 4 | (mat)))
#define FW_WEAPON_TYPE(w) ((w) >> 4)
#define FW_WEAPON_MAT(w) ((w) & 15)

/* powers: what a god can do; each use is a command */
enum {
    P_INSPECT,
    /* land */
    P_RAISE, P_LOWER, P_FLATTEN, P_WATER, P_SAND, P_FOREST, P_LAVA, P_VOLCANO, P_EARTHQUAKE,
    /* biomes */
    P_SEED_TEMPERATE, P_SEED_DESERT, P_SEED_TUNDRA, P_SEED_JUNGLE, P_SEED_SAVANNA, P_SEED_CORRUPT,
    P_SEED_BOREAL, P_SEED_AUTUMN, P_SEED_BLOSSOM, P_SEED_BADLANDS, P_SEED_FUNGAL, P_SEED_CRYSTAL, P_SEED_CORAL,
    /* weather and wrath */
    P_RAIN, P_ACID_RAIN, P_FIRE, P_LIGHTNING, P_TORNADO, P_METEOR, P_SUNFALL, P_PLAGUE,
    /* fate */
    P_BLESS, P_CURSE, P_MADNESS, P_HEAL, P_BOUNTY, P_ANOINT, P_BEACON, P_INSPIRE, P_DISCORD,
    /* life */
    P_FOLK, P_SYLVAN, P_STOUT, P_GRIM, P_ORC, P_OGRE, P_SKY, P_MER, P_SHEEP, P_DEER, P_WOLF, P_BEAR,
    P_RABBIT, P_FOX, P_BOAR, P_COW, P_CHICKEN, P_CAMEL, P_PENGUIN, P_MONKEY, P_CRAB, P_FISH, P_EAGLE, P_FROG,
    P_HORSE, P_GOAT, P_ELK, P_LIZARD, P_TURTLE, P_SNAIL, P_SQUIRREL,
    P_SKELETON, P_ZOMBIE, P_DEMON, P_RIME, P_TROLL, P_GOLEM, P_WRAITH, P_SLIME, P_TREANT, P_HARPY,
    P_SANDWORM, P_SERPENT, P_DRAGON, P_VISITOR, P_TITAN, P_PHOENIX,
    /* hands */
    P_MAGNET, P_ERASE, P_ARMAGEDDON,
    P_COUNT
};
extern const char *const fw_power_names[P_COUNT];
extern const char *const fw_power_help[P_COUNT];

/* what a command does: a power, or one of these */
enum { C_POWER, C_TITAN_MOVE, C_TITAN_STOMP, C_MAGNET_DROP, C_WAR, C_PEACE,
       C_EVOLVE,     /* power = family, x = tier (1-3), y = branch (0 or 1) */
       C_LAW,        /* x = law, y = 1 on, 0 off (sandbox and the host only) */
       /* pantheon.c */
       C_GOD,        /* power = D_*: which god this player is (free once; any time in Free Play) */
       C_SIGN,       /* the signature power, at x, y; power = whose (D_*), for a god who is all of them */
       C_WARD,       /* power = WD_*, at x, y */
       C_WARD_UP, C_WARD_SELL,      /* the ward at x, y */
       C_RIFTS,      /* x = RS_* (Free Play) */
       C_CRACK,      /* a rift, now: at x, y or (x -1) near a town; power = its strength, 0 as it would be (Free Play) */
       C_REMEMBER,   /* power = RM_*, at x, y */
       C_PACT,       /* x = the god: offers a pact, or accepts the one offered */
       C_BREAK,      /* x = the god: ends the pact, or refuses the offer */
       C_GIFT,       /* x = the god, y = how much Grace */
       C_WONDER,     /* begins a great work in the town at x, y */
       C_AI,         /* x = the god, y = 0 a person, 1 to 3 the computer (the host only) */
       C_KEEP_ON,    /* it is over, and goes on as Free Play (the host only) */
};

/*
 * Faith and evolution (docs/design/grace-and-dread.md, "Faith").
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
extern const int8_t fw_affinity[FW_RACES][FAM_COUNT];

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
enum { FW_SANDBOX, FW_COOP, FW_ASCENSION,
       FW_NIGHT,     /* the Long Night: alone or together, hold out until the last dawn */
       FW_TRIAL,     /* a set challenge for one player */
       FW_MODES };
#define FW_ASCEND_SHARE 60
#define FW_ASCEND_SHARE_TWO 75        /* between two gods, for whom 60 is only a good start */
#define FW_ASCEND_MIN 6
#define FW_ASCEND_TICKS 2000
extern const uint16_t fw_cooldown[P_COUNT];   /* per power, ticks; Ascension only */
#define FW_BRUSH_WINDOW 30                    /* a painted power stays open this long once used */
#define FW_PROPHET_REACH 14                   /* powers cast this near a god's prophet are stronger */
int fw_god_of_player(const struct FwWorld *w, int player);
int fw_power_ready(const struct FwWorld *w, int god, int power);   /* ticks until usable, 0 now */

typedef struct {
    uint8_t alive, last_strain;     /* last_strain: the plague it loosed last, reused for a while */
    uint8_t tier[FAM_COUNT];        /* tiers reached, 0-3 */
    uint8_t branch[FAM_COUNT];      /* bit t-1: the branch chosen at tier t */
    uint8_t betrayals;              /* how often its wrath fell on its own faithful (the Forsaken) */
    uint8_t pad2;
    int32_t grace, dread;
    uint32_t mastery[FAM_COUNT];
    uint32_t answered, followers;   /* prayers answered; villages that hold this god as patron */
    uint32_t strain_tick;
    uint32_t ascend;                /* ticks it has held the world (Ascension) */
    uint32_t prophet;               /* its anointed (creature id), 0 none */
    int16_t beacon_x, beacon_y;     /* where its followers gather ... */
    uint32_t beacon_until;          /* ... until this tick */
    uint32_t forsaken;              /* the Forsaken that hunts its faithful (id), 0 none */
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

/* --- societies --- */

/* a culture's ways: two of these each */
enum {
    CT_MARTIAL = 1 << 0,     /* fight harder, start wars sooner */
    CT_MERCANTILE = 1 << 1,  /* traders and markets, more gold */
    CT_PIOUS = 1 << 2,       /* priests, temples, faith */
    CT_BUILDERS = 1 << 3,    /* build faster, walls */
    CT_SEAFARING = 1 << 4,   /* boats, docks, fish */
    CT_SCHOLARLY = 1 << 5,   /* libraries, wise children */
    CT_XENOPHOBIC = 1 << 6,  /* hate other peoples */
    CT_NOMADIC = 1 << 7,     /* settle far and often */
};
#define FW_CULTURE_TENETS 8
extern const char *const fw_culture_tenet_names[FW_CULTURE_TENETS];

typedef struct {
    uint8_t alive, race, tenets, language;   /* language + 1 */
    uint8_t parent, pad;                     /* the culture it grew out of, + 1 */
    uint16_t origin;                         /* the town it began in, + 1 */
    uint32_t founded, pop;
    uint16_t towns, pad2;
    char name[20];
} FwCulture;

/* a language: its sounds make the names of its speakers' people and places */
#define FW_LANG_SYLLABLES 12
typedef struct {
    uint8_t alive, parent, race, pad;        /* parent + 1 */
    uint32_t founded, speakers;
    uint8_t syl[FW_LANG_SYLLABLES];          /* its sounds: picks from its people's pool of syllables */
    char name[16];
} FwLanguage;

/* a creed's doctrines */
enum {
    DO_PACIFIST = 1 << 0,    /* no holy wars; heals */
    DO_ZEALOUS = 1 << 1,     /* holy wars, missionaries by force */
    DO_ASCETIC = 1 << 2,     /* little food needed, strong faith */
    DO_CHARITY = 1 << 3,     /* feeds the hungry: towns share food */
    DO_APOCALYPTIC = 1 << 4, /* awaits the end: Dread is worship too */
    DO_ANCESTRAL = 1 << 5,   /* honours clans: rulers stay in a dynasty */
};
#define FW_DOCTRINES 6
extern const char *const fw_doctrine_names[FW_DOCTRINES];

typedef struct {
    uint8_t alive, god;                      /* god + 1 */
    uint8_t doctrines, parent;               /* parent: the creed it split from, + 1 */
    uint16_t holy, pad;                      /* its holy town, + 1 */
    uint32_t founder, founded;
    uint32_t followers;                      /* people */
    uint16_t towns, temples;
    char name[28];
} FwCreed;

/* a family line: a surname, its members, its glory */
typedef struct {
    uint8_t alive, race;
    uint16_t kingdom;                        /* the kingdom it rules, + 1 */
    uint32_t founder, founded, members;
    int32_t prestige;
    char name[16];
} FwClan;

/* --- politics (stage 2) --- */

typedef struct {
    uint8_t alive, leader, pad[2];           /* leader: kingdom + 1 */
    uint64_t members;                        /* bit k: kingdom k + 1 belongs */
    uint32_t founded;
    char name[24];
} FwAlliance;

/* plots: schemes that ripen, then succeed or fail */
enum { PL_NONE, PL_COUP, PL_ASSASSINATE, PL_SECEDE, PL_HOLY_WAR, PL_BETRAY, PL_SCHISM, PL_UNITE, PL_COUNT };
extern const char *const fw_plot_names[PL_COUNT];
typedef struct {
    uint8_t type, alive;
    uint16_t kingdom;                        /* where it is hatched, + 1 */
    uint32_t schemer, target;                /* creature ids (or a kingdom + 1 for PL_BETRAY, PL_HOLY_WAR) */
    uint16_t progress, need;                 /* it acts when progress reaches need */
    uint16_t backers, pad;
    uint32_t started;
} FwPlot;

/* armies: soldiers who march with a captain */
enum { AR_GATHER, AR_MARCH, AR_SIEGE, AR_RETURN };
typedef struct {
    uint8_t alive, state;
    uint16_t kingdom;                        /* + 1; 0: a band of outlaws */
    uint32_t captain;
    uint16_t target, home;                   /* towns + 1 */
    uint16_t size, pad;
    int16_t x, y;                            /* where it is (its captain), for drawing */
    uint32_t formed;
    char name[24];
} FwArmy;

/* legendary things, carried by heroes */
typedef struct {
    uint8_t alive, weapon;                   /* FW_WEAPON() */
    uint16_t kills;
    uint32_t owner, maker, made;             /* owner 0: it lies at (x, y) */
    int16_t x, y;
    uint16_t town, pad;                      /* where it was forged, + 1 */
    char name[28];
} FwItem;

/* eras: the world's mood for a while */
enum { ERA_DAWN, ERA_EMBERS, ERA_FROST, ERA_PLAGUES, ERA_WONDERS, ERA_TWILIGHT, ERA_FAITH, ERA_CHAOS, ERA_COUNT };
extern const char *const fw_era_names[ERA_COUNT];
extern const char *const fw_era_text[ERA_COUNT];

/* world laws: what the world may do on its own (bit set: allowed) */
enum {
    LAW_DISASTERS, LAW_PLAGUES, LAW_ERAS, LAW_OUTLAWS, LAW_FORSAKEN, LAW_PLOTS, LAW_WAR, LAW_GROWTH,
    LAW_MONSTERS, LAW_ANIMALS, LAW_COUNT
};
extern const char *const fw_law_names[LAW_COUNT];
extern const char *const fw_law_help[LAW_COUNT];
#define FW_ALL_LAWS ((1u << LAW_COUNT) - 1)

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
    uint16_t kingdom;    /* index + 1 (boats, settlers, outlaws' grudge) */
    uint8_t kills, immune;   /* immune: a strain this one has survived */
    uint8_t carry;       /* boats: passengers; meteors: height; tornadoes: life */
    /* things: kingdom holds the god who made it, + 1 */
    uint8_t carry_kind;  /* boats: the passengers' people; chosen people: their god + 1; monsters a god made: that with FW_MADE */
    uint16_t sick;       /* plague: ticks left */
    uint8_t dir, step;   /* facing and walk cycle, for drawing */
    uint8_t hurt;        /* ticks since last struck, for a flash */
    uint8_t strain;      /* the plague it carries, 0 none */
    uint8_t job, flags;  /* JOB_*, CF_* */
    uint8_t culture, creed;  /* + 1 each */
    uint16_t clan;       /* + 1 */
    uint8_t weapon, armor;   /* FW_WEAPON(), MAT_* + 1 (0 none) */
    uint16_t item;       /* a legendary thing it carries, + 1 */
    uint8_t army, mood;  /* army + 1; mood 0 (despair) to 100 */
    uint32_t parent;     /* a parent's id: the family tree */
} FwCreature;

typedef struct {
    uint8_t alive, race, capital, loyalty;
    uint16_t kingdom;    /* index + 1 */
    int16_t cx, cy;
    uint16_t pop, houses;
    int32_t res[RES_COUNT];
    uint32_t founded;    /* tick */
    uint16_t boats_out;
    uint8_t patron, faith;   /* the god it worships (+ 1), and how much */
    uint8_t prayer, temple;  /* PR_* it is praying for; its place of worship (BL_SHRINE...) */
    uint16_t prayer_left;    /* ticks the prayer stays open */
    uint32_t graced_at, feared_at;   /* last tick it gave Grace / Dread (a limit on farming) */
    uint8_t culture, creed, language, unrest;   /* + 1 each; unrest 0-100 */
    uint32_t buildings;      /* bit b: it has a building of kind b */
    uint16_t raided;         /* ticks since it was last raided */
    uint16_t betrayed;       /* its god's wrath on it lately (the Forsaken) */
    char name[16];
} FwVillage;

typedef struct {
    uint8_t alive, race;
    uint8_t r, g, b, r2, g2, b2;   /* banner colours */
    uint8_t flag;                  /* banner pattern */
    uint8_t alliance;              /* + 1 */
    uint16_t villages, capital;    /* capital: village index + 1 */
    uint32_t king;                 /* creature id, 0 none */
    uint32_t founded;
    uint32_t pop;
    uint16_t clan;                 /* the ruling clan, + 1 */
    uint8_t culture, creed;        /* most of its people's, + 1 */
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
    /* societies */
    EV_CULTURE, EV_LANGUAGE, EV_CREED, EV_SCHISM, EV_MISSION, EV_TEMPLE, EV_DYNASTY,
    EV_PROPHET, EV_PROPHET_DIED, EV_BUILT,
    /* politics */
    EV_PACT, EV_PACT_JOIN, EV_PACT_END, EV_PLOT, EV_PLOT_FAIL, EV_ARMY, EV_SIEGE, EV_BAND,
    EV_RAID, EV_FORSAKEN, EV_FORSAKEN_END, EV_ERA, EV_ITEM, EV_HOLY_WAR,
    /* the pantheon: a8 is the god, unless said */
    EV_GOD, EV_SIGN, EV_RIFT, EV_RIFT_SEALED, EV_RIFT_SHUT, EV_WARD_LOST, EV_TASK, EV_WORLD, EV_WORLD_WON,
    EV_GODS_PACT, EV_GODS_BREAK, EV_LAST_ACT, EV_MATCH_END, EV_NIGHTFALL, EV_NIGHT_END, EV_TRIAL, EV_GODS_GIFT,
    EV_OMEN, EV_TAKEN, EV_SEAL, EV_REMEMBER, EV_SAINT, EV_JOINT, EV_GIANT_LIES,
    EV_WONDER,    /* a8 the god, a the town + 1, b 0 begun, 1 finished, 2 lost, 3 in other hands */
    EV_BORDER,    /* kingdom a warns kingdom b off its land (x, y) */
    EV_WING,        /* Skyborn leave the besieged town a for a new home (x, y) */
    EV_HERALD,      /* a herald leads what comes out of a rift */
    EV_ASCENDING,   /* a god holds enough of the world, and the count has begun */
    EV_COUNT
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
       FX_PRAYER, FX_FAITH, FX_DREAD, FX_EVOLVE, FX_CLASH, FX_BUILD, FX_PREACH, FX_ERA,
       FX_BLOW,      /* x2 who strikes, y2 who is struck: the low half of their ids */
       FX_FALL };    /* someone dies: size its kind, x2 its trade, y2 its town + 1 */
typedef struct {
    uint8_t type, size;
    int16_t x, y, x2, y2;
} FwFx;
#define FW_MAX_FX 2048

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
    uint8_t rel[FW_MAX_KINGDOMS][FW_MAX_KINGDOMS];   /* 0 peace, 1 war, 2 friendship, 10 to FW_TRUCE a truce */
    uint16_t war_ticks[FW_MAX_KINGDOMS];             /* how long each has been at war */
    FwVolcano volc[FW_MAX_VOLCANOES];
    FwEvent chron[FW_CHRONICLE];
    uint32_t nchron;                  /* events ever; the ring holds the last FW_CHRONICLE */
    uint32_t carried[FW_MAX_CARRIED]; /* the magnet holds these creatures (ids) */
    int32_t ncarried;
    uint32_t titan;                   /* the player's Titan (id), 0 none */
    uint32_t stats_wars, stats_dead, stats_born;
    uint8_t almighty;                 /* every evolution free, branches changeable (sandbox) */
    uint8_t mode;                     /* FW_SANDBOX, FW_COOP, FW_ASCENSION */
    uint8_t winner;                   /* Ascension: the god who ascended, + 1 */
    uint8_t era;                      /* ERA_* */
    uint32_t era_since;               /* tick the era began */
    uint32_t laws;                    /* bit LAW_*: allowed */
    uint32_t armageddon;              /* the tick Armageddon was called, 0 none */
    FwGod god[FW_MAX_GODS];
    FwStrain strain[FW_MAX_STRAINS];  /* strain s is strain[s - 1] */
    FwCulture cul[FW_MAX_CULTURES];
    FwLanguage lang[FW_MAX_LANGUAGES];
    FwCreed creed[FW_MAX_CREEDS];
    FwClan clan[FW_MAX_CLANS];
    FwAlliance pact[FW_MAX_ALLIANCES];
    FwPlot plot[FW_MAX_PLOTS];
    FwArmy army[FW_MAX_ARMIES];
    FwItem item[FW_MAX_ITEMS];
    FwPantheon pan;                   /* since version 4; stays the last of the state */
    /* ---- not part of the state ---- */
    FwCommand cmd[FW_MAX_COMMANDS];
    int32_t ncmd;
    FwFx fx[FW_MAX_FX];
    int32_t nfx;
} FwWorld;

#define FW_STATE_END offsetof(FwWorld, cmd)
#define FW_MAGIC 0x46774c33u          /* 'FwL3' */
/* the rules, for games on a network: raise it whenever the same world and the
   same commands could come out differently (tests/steptest.sum tells) */
#define FW_RULES 6
#define FW_BUILD 100                  /* 1.0.0 */
#define FW_VERSION 4                  /* fw_load also opens 3, which had no pantheon. Raise it whenever the
                                         size or meaning of the state changes, and teach fw_load the old one */

static inline FwTile *fw_tile(FwWorld *w, int x, int y) { return &w->tiles[y * w->w + x]; }
static inline const FwTile *fw_ctile(const FwWorld *w, int x, int y) { return &w->tiles[y * w->w + x]; }
static inline int fw_in(const FwWorld *w, int x, int y) { return x >= 0 && y >= 0 && x < w->w && y < w->h; }
static inline int fw_law(const FwWorld *w, int law) { return (w->laws >> law) & 1; }

void fw_generate(FwWorld *w, uint64_t seed, int size);
void fw_command(FwWorld *w, const FwCommand *c);        /* queue */
void fw_tick(FwWorld *w, int threads);                  /* one tick */
uint64_t fw_hash(const FwWorld *w);                     /* desync check */
const FwCreature *fw_neighbour(const FwWorld *w, const FwCreature *k);    /* someone at leisure within talking distance, or NULL */
int fw_walkable(const FwWorld *w, int x, int y, int kind);
const FwCreature *fw_find(const FwWorld *w, uint32_t id);

/* the world as bytes, compact (a saved file, or a joining player's copy) */
size_t fw_save(const FwWorld *w, uint8_t *out, size_t cap);   /* 0 if it did not fit */
int fw_load(FwWorld *w, const uint8_t *in, size_t len);       /* 0 if not a world */
size_t fw_save_bound(void);
/* why fw_load refused */
enum { FWL_FINE, FWL_NOT, FWL_OLDER, FWL_NEWER, FWL_DAMAGED };
extern int fw_load_why;

typedef struct {
    int creatures, people, animals, monsters, villages, kingdoms, burning, wars;
    int sick, strains, prayers, shrines;
    int cultures, languages, creeds, clans, alliances, plots, armies, outlaws;
} FwStats;
void fw_stats(const FwWorld *w, FwStats *s);

/* text for people and places */
void fw_describe(const FwWorld *w, int x, int y, char *out, int cap);
void fw_creature_name(const FwWorld *w, const FwCreature *c, char *out, int cap);
void fw_event_text(const FwWorld *w, const FwEvent *e, char *out, int cap);
const char *fw_god_name(int god);

extern const char *const fw_kind_names[K_COUNT];
extern const char *const fw_race_plural[FW_RACES];
/* what a people is like: percentages of what is usual, and its day */
typedef struct {
    uint8_t eat, farm, wood, mine, fish;
    uint8_t births;                  /* one chance in this many a turn */
    uint8_t most;                    /* people in a town at the most */
    uint8_t vigour;                  /* pace on land, in percent of its kind's */
    uint8_t diligence, company, play;    /* how long it works, how much it likes company, how restless it is (0-9) */
    uint8_t steadfast;               /* how firmly it keeps its god: percent of what it takes to turn it */
    int16_t sleep, wake;             /* ticks of the day; the Grimlings' night is noon */
    const char *ways;                /* for the Inspector */
} FwRace;
extern const FwRace fw_races[FW_RACES];
/* how two peoples get on: -2 old rivals to 2 old friends */
extern const int8_t fw_race_like[FW_RACES][FW_RACES];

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
