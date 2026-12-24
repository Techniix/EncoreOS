/*
 * Grace & Dread: sprite sheets (sheets.c).
 *
 * The high-definition art lives in PNG sheets under art/, built into the
 * program (assets.c) and described by art/sheets.txt: one line a sprite,
 *
 *     name sheet x y w h foot_x foot_y
 *
 * (pixels within the sheet; the foot is where it stands on the ground).
 * A sprite the sheets do not have is simply absent, and the code-drawn
 * art (art.c) is used instead, so a sheet can be repainted or extended
 * by hand at any time.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_SHEETS_H
#define FW_SHEETS_H

#include <stdint.h>

typedef struct {
    const uint32_t *px;          /* 0xAARRGGBB */
    int stride;
    int w, h, fx, fy;
} FwSprite;

/* decodes the sheets once; 0 if none could be read */
int fw_sheets_init(void);
/* a sprite by name, NULL if the sheets have none */
const FwSprite *fw_sprite(const char *name);
/* the same, with a number appended ("tree_temperate" 3 -> "tree_temperate3") */
const FwSprite *fw_spritef(const char *name, int n);
/* how tall the tallest of those is whose names begin so */
int fw_sprite_tallest(const char *prefix);

#endif
