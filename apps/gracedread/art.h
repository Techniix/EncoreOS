/*
 * Grace & Dread: the pictures of things that stand on the land (art.c).
 *
 * Every creature, building, tree and peak is drawn into a Stamp: a small
 * picture with transparency, a foot point and marks for the pixels that
 * give off their own light (lit windows, forges, a god's flame). The map
 * (render.c) sorts stamps by depth, casts their shadows on the ground,
 * lights them by the time of day and the lamps around them, and scales
 * them to the zoom.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_ART_H
#define FW_ART_H

#include "sim.h"

#define ST_W 104
#define ST_H 104

typedef struct {
    uint32_t col[ST_H][ST_W];
    uint8_t a[ST_H][ST_W];       /* 0 clear, 255 solid */
    uint8_t emit[ST_H][ST_W];    /* gives off its own light */
    int fx, fy;                  /* the foot: where it touches the ground */
    int x0, y0, x1, y1;          /* bounds of what was drawn */
} Stamp;

/* what a person looks like comes from the world: colours of its people,
   kingdom, god and craft */
typedef struct {
    uint32_t cloth, cloth2;      /* kingdom banner colours (or the people's) */
    uint32_t god;                /* its creed's god colour, 0 none */
} ArtLook;

/* empties a stamp (only the part last drawn: stamps are reused) */
void art_clear(Stamp *s);
void art_outline(Stamp *s, uint32_t colour);

/* a person, detailed (detail 1) or small (detail 0) */
void art_person(Stamp *s, const FwCreature *c, const ArtLook *look, uint32_t frame, int detail);
/* animals, monsters, great ones and things */
void art_creature(Stamp *s, const FwCreature *c, uint32_t frame);
/* a building; roof and god are colours; flag is the kingdom's */
void art_building(Stamp *s, int building, uint32_t roof, uint32_t god, uint32_t flag, uint32_t frame, int night);
/* a tree for a biome; seed varies it; sway bends its top in the wind;
   burnt for ash */
void art_tree(Stamp *s, int biome, uint32_t seed, int sway, int burnt);
/* a mountain peak; snow on top */
void art_peak(Stamp *s, uint32_t seed, int snow);

/* a head-and-shoulders portrait, 32x32 pixels, for the Inspector */
void art_portrait(uint32_t *px, const FwCreature *c, const ArtLook *look, uint32_t frame);

/* a person's own skin and hair (varied within its people, grey with age) */
void art_person_colours(const FwCreature *c, uint32_t *skin, uint32_t *hair);

/* the people's colours */
extern const uint32_t art_race_cloth[FW_RACES];
uint32_t art_material(int mat);

#endif
