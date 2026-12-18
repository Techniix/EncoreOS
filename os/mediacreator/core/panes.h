/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Media Creator: the pane sequence and every text the user
 * reads, shared by all front ends (SDL2 + Platinum renderer on Windows,
 * Mac OS X and Linux; Toolbox on Mac OS 9), so all four say the same.
 * Texts are Mac OS 9 wording (rule 8) and plain ASCII/Mac Roman.
 */
#ifndef MC_PANES_H
#define MC_PANES_H

#include "disc.h"

typedef enum {
    MC_WELCOME, MC_DISC, MC_DEST, MC_READY, MC_CREATING, MC_DONE, MC_PANE_COUNT
} mc_pane;

enum { MC_MAX_DESTS = 8 };

typedef struct {
    char name[64];        /* "SanDisk Ultra (32 GB)" or "Disk image file" */
    char path[512];       /* device or output path */
    int is_device;        /* erasing it destroys data: confirm first */
} mc_dest;

typedef struct {
    mc_pane pane;
    char disc_path[512];
    mc_disc_info disc;
    int disc_checked;
    mc_dest dests[MC_MAX_DESTS];
    int dest_count, dest_sel;
    int progress;          /* 0..1000 while creating */
    char status[128];      /* line under the progress bar */
    int failed;
    char error[256];
} mc_state;

const char *mc_title(mc_pane p);       /* pane heading */
const char *mc_title_for(const mc_state *s);   /* the same, "Not Created" after a failure */
/* body text for the pane in its current state, '\n' for paragraphs */
void mc_body(const mc_state *s, char *out, int size);
/* one line about the chosen disc (or an invitation to choose one) */
void mc_disc_line(const mc_state *s, char *out, int size);
const char *mc_disc_problem(const mc_state *s);   /* NULL when usable */

/* buttons: the default (right) button's label, and whether it is enabled */
const char *mc_continue_label(mc_pane p);
int mc_can_continue(const mc_state *s);
int mc_can_go_back(mc_pane p);

void mc_next(mc_state *s);
void mc_back(mc_state *s);

/* the erase warning for a device destination (alert text) */
void mc_erase_warning(const mc_state *s, char *out, int size);

#endif
