/*
 * Firmament: drawing (render.c).
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_RENDER_H
#define FW_RENDER_H

#include "sim.h"

#define FW_TOOLBAR_W 80
#define FW_BUTTON 34
#define FW_BRUSH 22

typedef struct {
    int x, y, w, h;          /* the map's place in the pixels */
    int cam_x, cam_y;        /* the tile at its top left */
    int zoom;                /* pixels a tile */
    int kingdoms;            /* show kingdoms' lands */
} FwView;

void fw_render_map(const FwWorld *w, const FwView *v, uint32_t *px, int stride, uint32_t frame);
void fw_render_toolbar(uint32_t *px, int stride, int height, int power, int brush);
void fw_toolbar_button(int power, int *x, int *y);
void fw_brush_button(int brush, int *x, int *y);
/* 1: a power was hit, 2: a brush; 0: nothing */
int fw_toolbar_hit(int x, int y, int *power, int *brush);

#endif
