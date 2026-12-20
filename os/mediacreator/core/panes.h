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

enum { MC_MAX_DESTS = 8, MC_MAX_SOURCES = 10 };

typedef struct {
    char name[64];        /* "SanDisk Ultra (32 GB)" or "Disk image file" */
    char path[512];       /* device or output path */
    int is_device;        /* erasing it destroys data: confirm first */
    uint64_t size;        /* a stick's size, or free space for a file; 0 = unknown */
    int holds_source;     /* the stick holds the disc image or the Media Creator */
} mc_dest;

/* where the Mac OS disc comes from: a CD in a drive, or a disc image */
enum { MC_SRC_DRIVE, MC_SRC_FILE };
typedef struct {
    char name[96];        /* the drive ("HL-DT-ST DVDRAM GH24NSD1 (D:)") or the file name */
    char path[1024];      /* device or file */
    int kind;             /* MC_SRC_ */
    int has_disc;         /* drives: a disc is in it */
    int checked;          /* the disc check has run: 1; 0 = to do */
    mc_disc_info disc;
    uint64_t stamp;       /* drives: what was in it when checked (to see a new disc) */
} mc_source;

typedef struct {
    mc_pane pane;
    /* the sources offered (the SDL front end; Mac OS 9 has none) and the
       chosen one; disc_path, disc and disc_checked describe the chosen one */
    mc_source sources[MC_MAX_SOURCES];
    int source_count, source_sel;
    char disc_path[1024];
    mc_disc_info disc;
    int disc_checked;
    uint64_t need_bytes;  /* size of the install media (the base); 0 = unknown */
    mc_dest dests[MC_MAX_DESTS];
    int dest_count, dest_sel;
    int progress;          /* 0..1000 while creating */
    char status[128];      /* line under the progress bar */
    int failed;
    char error[256];
    char note[200];        /* a remark for the finished pane (the live system's space) */
} mc_state;

const char *mc_title(mc_pane p);       /* pane heading */
const char *mc_title_for(const mc_state *s);   /* the same, "Not Created" after a failure */
/* body text for the pane in its current state, '\n' for paragraphs */
void mc_body(const mc_state *s, char *out, int size);
/* one line about the chosen disc (or an invitation to choose one) */
void mc_disc_line(const mc_state *s, char *out, int size);
const char *mc_disc_problem(const mc_state *s);   /* NULL when usable */
/* a source as a list row: what is in it, and where it is */
void mc_source_line(const mc_source *src, char *out, int size);
void mc_source_detail(const mc_source *src, char *out, int size);
/* make source i the chosen one (copies it to disc_path, disc, disc_checked) */
void mc_select_source(mc_state *s, int i);
/* why the chosen destination can't be used, or NULL */
const char *mc_dest_problem(const mc_state *s);
/* a byte count as the Finder shows it: "650.4 MB", "32 GB" */
void mc_size_text(uint64_t bytes, char *out, int size);

/* buttons: the default (right) button's label, and whether it is enabled */
const char *mc_continue_label(mc_pane p);
int mc_can_continue(const mc_state *s);
int mc_can_go_back(mc_pane p);

void mc_next(mc_state *s);
void mc_back(mc_state *s);

/* the erase warning for a device destination (alert text) */
void mc_erase_warning(const mc_state *s, char *out, int size);

#endif
