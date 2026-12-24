/*
 * Grace & Dread: what the rule files share (sim.c, society.c, politics.c).
 * Not for drawing or the interface: they use sim.h only.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_SIMINT_H
#define FW_SIMINT_H

#include "sim.h"

static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int iabs(int v) { return v < 0 ? -v : v; }
static inline int sgn(int v) { return (v > 0) - (v < 0); }
static inline int is_water(int t) { return t == T_DEEP || t == T_SHALLOW; }
static inline int is_green(int t) { return t == T_GRASS || t == T_FOREST || t == T_FARM || t == T_SWAMP; }
static inline int has_building(const FwVillage *v, int b) { return b < 32 && ((v->buildings >> b) & 1); }

/* life.c: town planning, and what people do all day */
int home_land(const FwWorld *w, int x, int y, int race);                 /* sim.c */
int ground_for(const FwWorld *w, int x, int y, int race);
int site_free(const FwWorld *w, int x, int y, int building);             /* nothing overlaps it */
int make_room(FwWorld *w, int v, uint32_t r, int building, int *ox, int *oy);
int under_building(const FwWorld *w, int x, int y);                      /* a roof or a wall covers the tile */
int room_clash(int ax, int ay, int a, int bx, int by, int b);            /* two buildings' rooms meet */

/* plan.c: squares, streets, lots and fields */
void plan_path(FwWorld *w, int v, int x, int y);
FwTile *plan_wall(FwWorld *w, int v, int *what);                         /* what: a wall, a gate or a tower */
int plan_moat(FwWorld *w, int v);
int plan_square(FwWorld *w, int v);
int plan_strip(const FwVillage *V, int x, int y);
FwTile *site(FwWorld *w, int v, uint32_t r, int building, int (*ok)(const FwWorld *, int, int), int *ox, int *oy);
void raise_building(FwWorld *w, int x, int y, int building);
FwTile *field_site(FwWorld *w, int v, uint32_t r);
int day_of_life(const FwWorld *w, const FwCreature *c, uint32_t r, uint8_t *task, int *tx, int *ty);   /* 0: stands */
void skiff_step(FwWorld *w, FwCreature *c, uint32_t r);
void town_life(FwWorld *w, int v, uint32_t r, int skiffs, const uint8_t *has);

/* world.c */
int fw_terrain_for(int h);
void fw_place_name(const FwWorld *w, uint32_t r, int race, int language, char *out, int cap);
void fw_realm_name(const FwWorld *w, uint32_t r, int race, int language, char *out, int cap);
void fw_family_name(uint32_t r, int race, char *out, int cap);
/* a word in a language (+ 1; 0: the people's old tongue) */
void fw_word(const FwWorld *w, int language, int race, uint32_t r, int syllables, char *out, int cap);
#define FW_SYLLABLE_POOL 48
void person_year(FwWorld *w, FwCreature *c);
void fw_strain_name(uint32_t r, const char *parent, char *out, int cap);
void fw_creed_name(const FwWorld *w, uint32_t r, int god, int language, char *out, int cap);

/* sim.c: effects, the chronicle, creatures */
void fx(FwWorld *w, int type, int x, int y, int size, int x2, int y2);
void chronicle(FwWorld *w, int type, int a8, int a, int b, int x, int y, uint32_t id);
FwCreature *spawn(FwWorld *w, int kind, int x, int y);
FwCreature *live(FwWorld *w, uint32_t id);
void kill(FwWorld *w, FwCreature *c);
void hurt(FwWorld *w, FwCreature *c, int dmg);
void hurt_area(FwWorld *w, int x, int y, int r, int dmg);
int kingdom_of(const FwWorld *w, const FwCreature *c);
int enemies(const FwWorld *w, const FwCreature *a, const FwCreature *b);
int max_hp(const FwCreature *c);
int flammable(const FwTile *t);
void set_height(FwTile *t, int h);
int nearest_enemy(const FwWorld *w, const FwCreature *c, int range);
int fw_evolved(const FwWorld *w, int god, int fam, int tier, int branch);
#define EVO(god, fam, tier, branch) fw_evolved(w, (god), (fam), (tier), (branch))
void sway(FwWorld *w, int v, int god, int amount);
void witness(FwWorld *w, int god, int power, int x, int y, int r);
int leaning(int race, int fam);
int aspect(const FwWorld *w, int god);
void infect(FwWorld *w, FwCreature *c, int s);
int new_strain(FwWorld *w, int parent, int god, uint32_t r);

/* the grid of where creatures are (filled each tick in sim.c) */
#define CELL 8
#define GW (FW_MAX_W / CELL)
#define GH (FW_MAX_H / CELL)
extern int gHead[GW * GH];
extern int gNextC[FW_MAX_CREATURES];
extern int gGrazers;               /* this tick's count of grazing animals */

/* what each town saw this tick (society.c fills and reads them; sim.c's
   creature step adds to them) */
#define SEEN 24
extern int gSeen[FW_MAX_VILLAGES][SEEN];
extern uint8_t gNSeen[FW_MAX_VILLAGES];
extern uint16_t gSick[FW_MAX_VILLAGES], gBlessed[FW_MAX_VILLAGES], gThreat[FW_MAX_VILLAGES];
extern uint16_t gOccupier[FW_MAX_VILLAGES], gSoldiers[FW_MAX_VILLAGES];
extern uint8_t gWell[FW_MAX_VILLAGES];
extern uint16_t gJobs[FW_MAX_VILLAGES][JOB_COUNT];
void society_reset_seen(void);

/* society.c */
int new_kingdom(FwWorld *w, int race, uint32_t king);
int found_village(FwWorld *w, FwCreature *c);
int settle_gap(int race, const FwVillage *o);
int found_village_here(FwWorld *w, FwCreature *c);
void villages(FwWorld *w);
void kingdoms(FwWorld *w);
void towers(FwWorld *w);
int new_clan(FwWorld *w, int race, uint32_t founder);
int new_culture(FwWorld *w, int race, int parent, int origin);
void person_born(FwWorld *w, FwCreature *c, const FwCreature *parent, int village);
void work_target(const FwWorld *w, const FwCreature *c, uint32_t r, int *tx, int *ty);
void prophet_preach(FwWorld *w, FwCreature *c);
void missionary_arrive(FwWorld *w, FwCreature *c);
void equip(FwWorld *w, FwCreature *c);

/* politics.c */
void politics(FwWorld *w);
void armies_step(FwWorld *w);
void eras_step(FwWorld *w);
void forsaken_check(FwWorld *w, int god, int v);

/* pantheon.c */
int pan_command(FwWorld *w, const FwCommand *c, int god);    /* 1: it was one of its own */
void pan_cast(FwWorld *w, int god, int power, int x, int y, int r, int hostile);  /* a power was used */
void pan_event_cast(FwWorld *w, int god, int power, int x, int y);     /* the same, before it acts */
void kingdom_falls(FwWorld *w, int k, int x, int y);
int truce_or_war(const FwWorld *w, int a, int b);
void pan_convert(FwWorld *w, int god, int v);                /* a town turned to a god */
void pan_answer(FwWorld *w, int god, int v);
void pan_kind(FwWorld *w, int god);
void pan_betray(FwWorld *w, int god);
void pan_fallen(FwWorld *w, const FwCreature *c);            /* a creature died */
void pan_evolved(FwWorld *w, int god, int tier);
int pan_courts(const FwWorld *w, int god, int v);     /* 2 while a task asks it to win town v, else 1 */
int pan_patient(const FwWorld *w, int patron);         /* prayers to this god (+ 1) stay open longer */
int settle_here(const FwWorld *w, int x, int y, int race);
int pan_stands_at(const FwWorld *w, const FwCreature *c, int *tx, int *ty);   /* the rift it goes to hold */
int pan_spares(const FwWorld *w, const FwCreature *a, const FwCreature *b);  /* a god's gift holds a back from b */
void pan_tick(FwWorld *w);

/* sim.c, for the gods played by the computer */
void apply_command(FwWorld *w, const FwCommand *c);
int power_mood(int power);
int cure(FwWorld *w, FwCreature *c, int miracle);

#endif
