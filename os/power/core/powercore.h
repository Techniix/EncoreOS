/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Power: the portable part of the battery Control Strip module
 * (words, numbers and warning thresholds), kept free of the Toolbox so it
 * is tested on Linux (tests/powercore_test.c).
 */
#ifndef ENCOREOS_POWERCORE_H
#define ENCOREOS_POWERCORE_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t ac, batteries, percent, minutes, health, cycles, limit, can_limit;
    char state[16];                 /* charging, discharging, full, not-charging, none */
    char profile[16];
} pc_status;

/* What the cell shows beside the battery: */
enum { PC_SHOW_PERCENT, PC_SHOW_TIME, PC_SHOW_NOTHING };

/* "2:35" (h:mm), or "" when the time is unknown. */
void pc_hmm(uint32_t minutes, char *out, size_t cap);

/* The cell's text for a mode: "60%", "2:35", or "" (and "" for a time
 * that is not known; the cell then shows the percentage instead). */
void pc_cell_text(const pc_status *s, int mode, char *out, size_t cap);

/* Menu lines, Mac OS Roman: "Battery: 60% (Charging)", "About 2 hours
 * 35 minutes left" / "About 40 minutes until full" ("" when unknown),
 * "Battery condition: Good" ("" when unknown). */
void pc_head(const pc_status *s, char *out, size_t cap);
void pc_time_line(const pc_status *s, char *out, size_t cap);
void pc_condition(const pc_status *s, char *out, size_t cap);

/* Low-battery warnings, like a PowerBook's: 1 at 10 %, 2 at 5 %, only
 * when discharging and only once per crossing (last = the level already
 * given, 0 after the PC has been charging). Returns the level to warn
 * about now, or 0. */
int pc_warning(const pc_status *s, int *last);

/* The battery drawing's fill: pixels of a gauge `width` wide (at least
 * one pixel from 1 %, full only at 100 %). */
int pc_fill(uint32_t percent, int width);

#endif
