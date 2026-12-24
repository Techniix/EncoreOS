/*
 * Grace & Dread 1.0, "Pantheon": gods with character, wards, rifts,
 * tasks, world events, glory, matches, pacts between gods and gods played
 * by the computer (docs/design/grace-and-dread.md, "Version 1.0").
 *
 * Included by sim.h; the rules are in pantheon.c and, like all the others,
 * whole numbers and fw_rand only. All of it is one struct at the end of the
 * world's state, so worlds saved by 0.3 and 0.4 still open.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_PANTHEON_H
#define FW_PANTHEON_H

#include <stdint.h>

/* the gods to choose from */
enum { D_NONE, D_MAREN, D_VORR, D_BRANNOC, D_YSOLDE, D_KAZMAR, D_OMBRINE, D_SOLENNE, D_PIM, D_ALL, D_COUNT };
typedef struct {
    const char *name, *title;        /* "Maren", "the Tide" */
    const char *gift, *gift_text;    /* always on */
    const char *sign, *sign_text;    /* the signature power */
    const char *story;
    uint8_t family;                  /* FAM_*: what it is best at */
    uint8_t people;                  /* K_*: who takes to it */
    uint8_t r, g, b;
} FwDeity;
extern const FwDeity fw_deities[D_COUNT];

/* wards: three for each god, in the gods' order */
enum {
    WD_NONE,
    WD_TIDE_POOL, WD_MAELSTROM, WD_CORAL,
    WD_SPIRE, WD_WIND_GATE, WD_CONDUIT,
    WD_STONES, WD_BULWARK, WD_DRUM,
    WD_THORNS, WD_ELDER, WD_SPORES,
    WD_FORGE, WD_SENTINEL, WD_BELLOWS,
    WD_LANTERN, WD_VEIL, WD_WELL,
    WD_MIRROR, WD_FLAME, WD_HALO,
    WD_DICE, WD_POOL, WD_PIPER,
    WD_COUNT
};
/* what a ward is made of: neighbours combine by this */
enum { TG_WATER = 1, TG_STORM = 2, TG_EARTH = 4, TG_LIFE = 8, TG_FIRE = 16, TG_SHADE = 32, TG_LIGHT = 64, TG_CHANCE = 128 };
typedef struct {
    const char *name, *help;
    uint8_t tag, range, period, power;   /* it acts every period ticks */
    uint16_t hp, cost;                   /* Grace */
} FwWardKind;
extern const FwWardKind fw_wards[WD_COUNT];
#define FW_WARD_DEITY(k) (((k) - 1) / 3 + 1)

/* combinations of neighbouring wards */
enum { CB_LIVE_WATER, CB_FIRESTORM, CB_STEAM, CB_GARDEN, CB_MAGMA, CB_ECLIPSE, CB_OVERGROWTH, CB_HAUNTED, CB_FORTUNE, CB_COUNT };
extern const char *const fw_combo_names[CB_COUNT];
extern const char *const fw_combo_help[CB_COUNT];
#define FW_WARD_NEAR 4

#define FW_MAX_WARDS 128
typedef struct {
    uint8_t alive, kind, god, level;     /* level 1 to 3 */
    int16_t x, y;
    uint16_t hp, kills;
    uint16_t combos;                     /* bit CB_* */
    uint8_t wait, boost;                 /* ticks to its next act; helpers beside it */
    uint32_t built;
} FwWard;

/*
 * Rifts: scars in the ground that do not belong to it. A few are as old as
 * the world and sleep; at dusk an omen shows over the ones that will wake,
 * with what is coming and which way it will walk. From nightfall to dawn
 * an open rift sends it out, and one left open goes back to sleep stronger.
 * Peoples can hold a rift back by themselves, but only a god can close one,
 * and that is for good. What grew where it tore gives it its character.
 */
enum { RF_MEADOW, RF_WOODS, RF_ICE, RF_DESERT, RF_MARSH, RF_BURNT, RF_COUNT };
extern const char *const fw_rift_names[RF_COUNT];
enum { RS_OFF, RS_RARE, RS_NIGHTLY, RS_RELENTLESS, RS_COUNT };
extern const char *const fw_rift_settings[RS_COUNT];
#define FW_MAX_RIFTS 8
#define FW_RIFT_KINDS 4
enum { RA_ASLEEP, RA_OMEN, RA_OPEN };
typedef struct {
    uint8_t alive, state;                /* RA_* */
    uint8_t flavour, strength, wait;
    uint8_t nights;                      /* how often it has been left to itself */
    uint8_t taint, turn;                 /* how far it reaches into the land, in tiles; which way it runs */
    int16_t x, y;
    uint16_t left, out;                  /* still to come; come so far */
    uint16_t seal, need;
    uint16_t town;                       /* + 1: where they will walk */
    uint8_t kinds[FW_RIFT_KINDS], boss;  /* K_*: what is coming */
    uint8_t pad[3];
    uint32_t opened, until;
    uint16_t by[8];                      /* who has done how much to seal it */
    uint32_t last[8];                    /* the tick each god last pushed at it */
} FwRift;

/* what those who came before left: seals that people can tend, and the
   remembrances they give up, one use each */
enum { RM_GIANT, RM_ROAD, RM_HOLD, RM_DEAD, RM_WARM, RM_COUNT };
extern const char *const fw_remember_names[RM_COUNT];
extern const char *const fw_remember_help[RM_COUNT];
#define FW_SEAL_LINES 12
extern const char *const fw_seal_lines[FW_SEAL_LINES];
#define FW_MAX_SEALS 10
#define FW_SEAL_TEND 240
typedef struct { uint8_t alive, spent, line, kind; int16_t x, y; uint16_t tended[8]; } FwSeal;

/* a town's patron saint: a prophet or hero of its own who has died */
enum { ST_NONE, ST_HEALING, ST_HARVEST, ST_COURAGE, ST_WATCH, ST_COUNT };
extern const char *const fw_saint_names[ST_COUNT];
typedef struct { uint8_t domain; char name[27]; } FwSaint;
#define FW_SAINTS 512                    /* one a town */

/* relics: what a sealed rift or a won event leaves */
enum { RL_LANTERN, RL_ANVIL, RL_CHALICE, RL_MASK, RL_CROWN, RL_BELL, RL_COMPASS, RL_FEATHER, RL_COUNT };
extern const char *const fw_relic_names[RL_COUNT];
extern const char *const fw_relic_help[RL_COUNT];

/* what is counted for each god: tasks and the closing page go by these */
enum {
    CN_ANSWERS, CN_KIND, CN_WRATH, CN_SEALS, CN_SLAIN, CN_CONVERTS, CN_WARDS, CN_EVENTS, CN_TASKS,
    CN_LIES, CN_GIFTS, CN_HEALED, CN_COMBOS, CN_COUNT
};

/* tasks: three at a time from a deck */
enum {
    TK_NONE, TK_ANSWER, TK_KIND, TK_CONVERT, TK_SEAL, TK_SLAY, TK_WARD, TK_COMBO, TK_FOLLOW, TK_TEMPLE,
    TK_CURE, TK_RESCUE, TK_COURT, TK_HERO, TK_EVOLVE, TK_FEAR, TK_COUNT
};
typedef struct {
    uint8_t kind, need;
    uint16_t town;                       /* + 1: the town it is about */
    uint32_t from;                       /* the count when it was given */
    uint32_t until;
    uint16_t glory, pad;
} FwTask;
#define FW_TASKS 3

/* events of the world that every god wants something from */
enum { WE_NONE, WE_STAR, WE_ORACLE, WE_FESTIVAL, WE_LEVIATHAN, WE_ECLIPSE, WE_COUNT };
extern const char *const fw_wevent_names[WE_COUNT];
extern const char *const fw_wevent_text[WE_COUNT];
typedef struct {
    uint8_t kind, pad;
    int16_t x, y;
    uint32_t starts, ends;
    uint32_t beast;                      /* the leviathan */
    uint16_t favour[8];                  /* each god's part in it */
} FwWorldEvent;

typedef struct {
    uint8_t deity, ai;                   /* D_*; 0 a person, 1 to 3 the computer */
    uint8_t relics, joined;              /* bit RL_*; it plays in this match */
    int32_t glory;
    uint32_t count[CN_COUNT];
    FwTask task[FW_TASKS];
    uint32_t next_task;
    uint32_t sign_ready;                 /* tick its signature can be used again */
    int16_t storm_x, storm_y;            /* Vorr's thunderhead */
    uint32_t storm_until;
    uint32_t mood;                       /* the computer's: whom it is after (+ 1), and since when */
    uint32_t next_think;
    uint8_t remember[8];                 /* RM_*: remembrances it may call on */
    int16_t sign_x, sign_y;              /* where and when it last used its signature (joint miracles) */
    uint32_t sign_at;
    uint8_t wonders, building;           /* great works finished; one is under way */
    int16_t wonder_x, wonder_y;          /* where */
    uint16_t pad3;
    uint32_t wonder_done;                /* when it will stand */
} FwPanGod;

struct FwWorld;
/* great works: Grace made into something that everyone can see, and that
   whoever holds the town holds */
#define FW_WONDER_TIME 900
int fw_wonder_cost(const struct FwWorld *w, int god);
/* 0, or why not: 1 Grace, 2 not a town of its own with 20 people, 3 one is under way or stands there, 4 no room */
int fw_may_wonder(const struct FwWorld *w, int god, int x, int y);
extern const char *const fw_wonder_why[5];
const char *fw_wonder_name(int deity);

enum { PT_NONE, PT_OFFERED, PT_PACT };   /* pact[a][b]: a towards b */

typedef struct {
    uint32_t version;
    uint8_t rifts;                       /* RS_* */
    uint8_t over;                        /* 0 playing, 1 ended or won, 2 lost */
    uint8_t trial;                       /* + 1 */
    uint8_t night;                       /* the Long Night: which night it is */
    uint32_t start, length;              /* ticks; length 0: no end */
    uint32_t wrath;                      /* how much the sky has been struck lately */
    uint32_t next_event;
    FwPanGod god[8];
    uint8_t pact[8][8];
    FwWard ward[FW_MAX_WARDS];
    FwRift rift[FW_MAX_RIFTS];
    FwWorldEvent event;
    uint32_t last_night;                 /* the day whose night has been dealt with, + 1 */
    uint32_t sealed, let_through;        /* rifts, ever */
    uint32_t done_at;                    /* the tick it was over */
    FwSeal seal[FW_MAX_SEALS];
    FwSaint saint[FW_SAINTS];
    uint8_t kept[FW_SAINTS], kept_by[FW_SAINTS];     /* old faith: half days a town has held to the same god (+ 1) */
    uint32_t laid;                       /* the scars and seals of this world are in place */
    uint32_t held_until, warm_until;     /* remembrances at work */
    uint32_t giant, giant_until;         /* the giant that has got up */
    uint8_t giant_god, dead_out, pad2[2];
    uint32_t handled[8];                 /* when each god's hand last counted in the event of the day */
    uint32_t spare[8];
} FwPantheon;

struct FwWorld;

int fw_pact(const struct FwWorld *w, int a, int b);        /* both agreed (or on one side by the mode) */
/* night: 700 to 1100 of the 1200 ticks of a day (render.c's sky) */
int fw_is_night(const struct FwWorld *w);
int fw_last_act(const struct FwWorld *w);                 /* the match's last tenth: glory counts double */
uint32_t fw_time_left(const struct FwWorld *w);           /* ticks; 0 when it has no end */
const char *fw_deity_name(const struct FwWorld *w, int god);   /* the god's name, or fw_god_name() */
int fw_may_ward(const struct FwWorld *w, int god, int kind, int x, int y);   /* 0, or why not */
enum { WW_OK, WW_GRACE, WW_PLACE, WW_FULL, WW_GOD, WW_LEVEL, WW_FAR, WW_TIGHT };
extern const char *const fw_ward_why[8];
int fw_ward_at(const struct FwWorld *w, int x, int y);    /* index + 1 */
int fw_ward_range(const struct FwWorld *w, int ward);
void fw_task_text(const struct FwWorld *w, const FwTask *t, char *out, int cap);
int fw_task_have(const struct FwWorld *w, int god, const FwTask *t);
/* how the match stands: gods by glory, best first; how many play */
int fw_standings(const struct FwWorld *w, int order[8]);

typedef struct { const char *title, *text; int god; uint32_t value; } FwAward;
int fw_awards(const struct FwWorld *w, FwAward out[10]);

/* deeds: what this world shows a god has done, as bits; the program keeps
   them from world to world */
enum { DE_KIND, DE_SEAL, DE_COMBO, DE_PROPHET, DE_RELICS4, DE_RELICS8, DE_PRAYERS, DE_SOULS, DE_DAWN, DE_ALONE, DE_CROWN,
       DE_HARD, DE_OATH, DE_LIAR, DE_WHALE, DE_TRIALS, DE_GODS, DE_WARDS, FW_DEEDS };
extern const char *const fw_deed_names[FW_DEEDS];
extern const char *const fw_deed_help[FW_DEEDS];
uint32_t fw_deeds(const struct FwWorld *w, int god);      /* DE_TRIALS and DE_GODS are the program's to count */

/* set challenges for one player */
#define FW_TRIALS 12
typedef struct { const char *name, *text, *teaches; } FwTrial;
extern const FwTrial fw_trials[FW_TRIALS];
void fw_trial_begin(struct FwWorld *w, int trial, int threads);
void fw_trial_terms(int trial, int *deity, int *minutes);  /* whom one plays, and how long (0: no limit) */
int fw_trial_have(const struct FwWorld *w, int *need);    /* how far along */

/* a match (or a Long Night): call after fw_generate. deity[g] D_NONE: that
   god does not play (it may join later, with C_GOD); ai[g] 0 a person, 1 to
   3 the computer. The gods' first towns and those of no god are founded. */
void fw_match_begin(struct FwWorld *w, int mode, int rifts, uint32_t length, const uint8_t deity[8],
                    const uint8_t ai[8]);
#define FW_NIGHTS 10                     /* the Long Night, when no length is given */

#endif
