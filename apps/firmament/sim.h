/*
 * Firmament: the world and its rules (docs/design/firmament.md).
 *
 * Everything here is deterministic: integer arithmetic only, random
 * numbers from a hash of (seed, tick, place or creature), and a fixed
 * order wherever one thing affects another. Two machines with the same
 * world and the same commands stay identical, whatever their number of
 * cores: that is what lockstep multiplayer will rest on.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_SIM_H
#define FW_SIM_H

#include <stddef.h>
#include <stdint.h>

#define FW_W 320
#define FW_H 200
#define FW_MAX_CREATURES 8192
#define FW_MAX_VILLAGES 256
#define FW_MAX_KINGDOMS 64
#define FW_MAX_COMMANDS 256

enum {
    T_DEEP, T_SHALLOW, T_SAND, T_GRASS, T_FOREST, T_HILLS, T_MOUNTAIN, T_SNOW,
    T_LAVA, T_ROCK, T_ASH, T_FARM, T_COUNT
};

/* creature kinds: the four peoples, then animals */
enum { K_NONE, K_FOLK, K_SYLVAN, K_STOUT, K_GRIM, K_SHEEP, K_WOLF, K_COUNT };
#define FW_IS_PERSON(k) ((k) >= K_FOLK && (k) <= K_GRIM)

/* powers: what a god can do; each use is a command */
enum {
    P_INSPECT, P_RAISE, P_LOWER, P_FOREST, P_WATER, P_LAVA, P_RAIN, P_FIRE,
    P_LIGHTNING, P_METEOR, P_FOLK, P_SYLVAN, P_STOUT, P_GRIM, P_SHEEP, P_WOLF,
    P_COUNT
};

typedef struct {
    uint8_t terrain;
    uint8_t height;      /* 0..255; the terrain follows it unless lava, rock, ash or farm */
    uint8_t fire;        /* burning: ticks left */
    uint8_t house;       /* a house stands here */
    uint8_t wet;         /* rain: puts out fire, helps growth; dries */
    uint8_t pad;
    uint16_t village;    /* territory: village index + 1 */
} FwTile;

typedef struct {
    uint32_t id;         /* never reused: orders the updates */
    uint8_t kind;
    uint8_t hp;
    uint8_t task;        /* see sim.c */
    uint8_t food;
    int16_t x, y;
    int16_t tx, ty;      /* where it is going */
    uint16_t age;        /* in days (100 ticks) */
    uint16_t village;    /* home: index + 1 */
} FwCreature;

typedef struct {
    uint8_t alive, race;
    uint16_t kingdom;    /* index + 1 */
    int16_t cx, cy;
    uint16_t pop, houses;
    int32_t food;
    uint32_t founded;    /* tick */
    char name[16];
} FwVillage;

typedef struct {
    uint8_t alive, race;
    uint8_t r, g, b;
    uint16_t villages;
    char name[20];
} FwKingdom;

typedef struct {
    uint32_t tick;       /* applied at the start of this tick */
    uint8_t player, power, brush, pad;
    int16_t x, y;
} FwCommand;

typedef struct {
    uint32_t magic, version;
    uint64_t seed;
    uint32_t tick;
    uint32_t next_id;
    FwTile tiles[FW_W * FW_H];
    FwCreature cr[FW_MAX_CREATURES];
    int ncr;
    FwVillage vil[FW_MAX_VILLAGES];
    FwKingdom kin[FW_MAX_KINGDOMS];
    /* commands waiting for their tick (not saved: a saved world is between ticks) */
    FwCommand cmd[FW_MAX_COMMANDS];
    int ncmd;
} FwWorld;

/* the parts of FwWorld that are its state (saved, hashed) */
#define FW_STATE_SIZE (offsetof(FwWorld, cmd))

void fw_generate(FwWorld *w, uint64_t seed);
void fw_command(FwWorld *w, const FwCommand *c);        /* queue */
void fw_tick(FwWorld *w, int threads);                  /* one tick */
uint64_t fw_hash(const FwWorld *w);                     /* desync check */
int fw_walkable(const FwWorld *w, int x, int y, int kind);

/* statistics for the status line */
typedef struct {
    int creatures, people, villages, kingdoms, burning;
} FwStats;
void fw_stats(const FwWorld *w, FwStats *s);

/* a description of what is at (x, y), for Inspect */
void fw_describe(const FwWorld *w, int x, int y, char *out, int cap);

extern const char *const fw_power_names[P_COUNT];
extern const char *const fw_kind_names[K_COUNT];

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
