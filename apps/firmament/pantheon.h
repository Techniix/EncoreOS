/*
 * Firmament Classic 1.0, "Pantheon": gods with character, wards, rifts,
 * tasks, world events, glory, matches, pacts between gods and gods played
 * by the computer (docs/design/firmament.md, "Version 1.0").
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

/* rifts: cracks in the firmament */
enum { RF_BONE, RF_EMBER, RF_FROST, RF_VOID, RF_COUNT };
extern const char *const fw_rift_names[RF_COUNT];
enum { RS_OFF, RS_RARE, RS_NIGHTLY, RS_RELENTLESS, RS_COUNT };
extern const char *const fw_rift_settings[RS_COUNT];
#define FW_MAX_RIFTS 8
typedef struct {
    uint8_t alive, flavour, strength, wait;
    int16_t x, y;
    uint16_t left, out;                  /* still to come; come so far */
    uint16_t seal, need;
    uint32_t opened, until;
    uint16_t by[8];                      /* who has done how much to seal it */
    uint32_t last[8];                    /* the tick each god last pushed at it */
} FwRift;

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
} FwPanGod;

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
    uint32_t spare[16];
} FwPantheon;

struct FwWorld;

int fw_pact(const struct FwWorld *w, int a, int b);        /* both agreed (or on one side by the mode) */
/* night: 700 to 1100 of the 1200 ticks of a day (render.c's sky) */
int fw_is_night(const struct FwWorld *w);
int fw_last_act(const struct FwWorld *w);                 /* the match's last tenth: glory counts double */
uint32_t fw_time_left(const struct FwWorld *w);           /* ticks; 0 when it has no end */
const char *fw_deity_name(const struct FwWorld *w, int god);   /* the god's name, or fw_god_name() */
int fw_may_ward(const struct FwWorld *w, int god, int kind, int x, int y);   /* 0, or why not */
enum { WW_OK, WW_GRACE, WW_PLACE, WW_FULL, WW_GOD, WW_LEVEL };
extern const char *const fw_ward_why[6];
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
int fw_trial_have(const struct FwWorld *w, int *need);    /* how far along */

/* a match (or a Long Night): call after fw_generate. deity[g] D_NONE: that
   god does not play (it may join later, with C_GOD); ai[g] 0 a person, 1 to
   3 the computer. The gods' first towns and those of no god are founded. */
void fw_match_begin(struct FwWorld *w, int mode, int rifts, uint32_t length, const uint8_t deity[8],
                    const uint8_t ai[8]);
#define FW_NIGHTS 10                     /* the Long Night, when no length is given */

#endif
