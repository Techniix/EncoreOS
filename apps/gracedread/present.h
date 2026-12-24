/*
 * Grace & Dread: showing the map through a native surface (present.c).
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_PRESENT_H
#define FW_PRESENT_H

#include <Encore/Encore.h>
#include <stdint.h>

typedef struct Present Present;

/* a surface over area of window; NULL when EncoreOS cannot give one */
Present *present_new(WindowPtr window, const Rect *area);
/* its size in pixels (the screen's real resolution) */
void present_size(Present *p, int *w, int *h);
/* a buffer to draw the next frame into (w pixels a row), then show it */
uint32_t *present_begin(Present *p);
void present_end(Present *p);
/* once a frame; 1 when the size changed (and the buffers were remade) */
int present_poll(Present *p);
/* in the window's update event, between BeginUpdate and EndUpdate */
void present_key(Present *p);
/* after the window moved */
void present_moved(Present *p);
/* another part of the window; its size follows (present_poll) */
void present_area(Present *p, const Rect *area);

#endif
