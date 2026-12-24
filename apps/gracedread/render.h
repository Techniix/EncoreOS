/*
 * Grace & Dread: drawing (render.c). Everything is drawn by code into the
 * program's own 32-bit pixels (0x00RRGGBB); main.c puts them in windows
 * with EncoreDrawPixels.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_RENDER_H
#define FW_RENDER_H

#include "sim.h"

/* overlays on the map */
enum { OV_NONE, OV_KINGDOMS, OV_FAITH, OV_PLAGUE, OV_COUNT };

typedef struct {
    int x, y, w, h;          /* the map's place in the pixels */
    int cam_x, cam_y;        /* the tile at its top left */
    int zoom;                /* pixels a tile, 1-8 */
    int overlay;             /* OV_* */
    int god;                 /* whose eyes: the faith overlay and the HUD */
    int minimap;             /* draw the minimap in the corner */
    int threads;             /* cores to draw with */
    int no_night;            /* always day */
    int no_names;            /* hide town and people's names */
    uint32_t selected;       /* a creature to ring and name, 0 none */
    int ghost, gx, gy;       /* a ward about to be placed (WD_*), and where; PP_UP or PP_SELL over a ward */
    int no_hud;              /* hide the tasks and the standings */
    int backdrop;            /* only a picture behind the title: nothing over the map */
    int hud_god;             /* the god whose card is open under the standings, + 1 */
    int host;                /* this player decides about the computer's gods */
    const char *typing;      /* what is being typed to the other gods, NULL not typing */
    const char *notice;      /* one line that matters now, large, over the map (whom the game waits for); NULL */
    int brief;               /* the card at the start of a match, a night or a trial is up */
    int coach;               /* the guided first world: which step it is at, + 1; 0 none */
    int lit;                 /* a kingdom whose borders shine, + 1 */
    int mouse_x, mouse_y;    /* where the mouse is, in the picture; for what explains itself when pointed at */
    int dated;               /* the year is shown elsewhere: not on the map */
    int card, card_x, card_y;   /* the town under the mouse, + 1, and where its card opens */
} FwView;

/* a day and a night, in ticks */
#define FW_DAY 1200

/* the colour each god shows as (banners of faith, its name in texts) */
extern uint32_t fw_god_colour[FW_MAX_GODS];

/* the map: land, buildings, creatures, particles, overlay, minimap */
void fw_render_map(const FwWorld *w, const FwView *v, uint32_t *px, int stride, uint32_t frame);
/* the effects of the tick just run (w->fx) become particles; call after
   every tick, before w->nfx is cleared */
void fw_render_take_fx(const FwWorld *w);
/* the minimap's rectangle in the pixels, and the tile under a point on it */
void fw_minimap_rect(const FwView *v, int *x, int *y, int *w, int *h);
int fw_minimap_hit(const FwWorld *w, const FwView *v, int px, int py, int *tx, int *ty);

/* --- the powers palette (a column at the left of the window) --- */

#define FW_TOOLBAR_W 140
#define FW_BUTTON 32
#define FW_BRUSH 22
enum { TAB_LAND, TAB_WEATHER, TAB_LIFE, TAB_CREATURES, TAB_WILDS, TAB_MONSTERS, TAB_DIVINE, TAB_PANTHEON,
       TAB_COUNT };
/* what the Pantheon tab holds, beside the powers: the signature, wards, their tools, and (for all gods at once) whose */
enum { PP_FIRST = 200, PP_SIGN = PP_FIRST, PP_WARD = 220, PP_UP = 250, PP_SELL, PP_CRACK, PP_WONDER, PP_DEITY = 260, PP_REMEMBER = 280 };
const char *fw_pal_name(const FwWorld *w, int god, int power);
void fw_pal_help(const FwWorld *w, int god, int power, char *out, int cap);
extern const char *const fw_tab_names[TAB_COUNT];
int fw_tab_of(int power);
/* ticks (for a ward: Grace) until a button of the Pantheon tab can be used, and out of how much */
int pv_rest(const FwWorld *w, int god, int power, int *total);

typedef struct {
    int tab, power, brush;
    int hover;               /* the power under the mouse, -1 none */
    int deity;               /* playing all the gods: whose powers the Pantheon tab shows */
} FwPalette;

void fw_render_toolbar(const FwWorld *w, const FwView *v, const FwPalette *p, uint32_t *px, int stride,
                       int height, uint32_t frame);
/* 1 a power, 2 a brush, 3 a tab, 4 the faith panel (opens Evolution); 0 nothing */
int fw_toolbar_hit(const FwWorld *w, int god, const FwPalette *p, int height, int x, int y, int *power, int *brush, int *tab);

/* --- the tray along the bottom, instead of the palette (tray.c) --- */

#define FW_TRAY_H 128
enum { TR_NONE, TR_POWER, TR_BRUSH, TR_TAB, TR_EVOLUTION, TR_PAUSE, TR_SPEED, TR_ZOOM, TR_OVERLAY, TR_WINDOW, TR_CLOSE, TR_TOWN };
typedef struct {
    int town;                /* the town whose page is open, -1 none */
    int speed, paused;
    int hover_what, hover_arg;   /* TR_*: what is under the mouse */
} FwTray;
/* W pixels wide, FW_TRAY_H high, from the start of px */
void fw_render_tray(const FwWorld *w, const FwView *v, const FwPalette *p, const FwTray *t, uint32_t *px, int stride, int W,
                    uint32_t frame);
/* TR_* and which (a power, a brush, a tab, a speed, -1 or 1 to zoom, an
   overlay; windows: 0 chronicle, 1 kingdoms, 2 history, 3 laws; a town's
   buttons: 0 go there, 1 its kingdom, 2 more) */
int fw_tray_hit(const FwWorld *w, int god, const FwPalette *p, const FwTray *t, int W, int x, int y, int *arg);
const char *fw_tray_tip(int what, int arg);
/* the town whose name plate is at a point of the map's pixels, + 1; 0 none */
int fw_plate_hit(int px, int py);

/* a power's icon, 24x24, at (x, y) */
void fw_draw_icon(uint32_t *px, int stride, int x, int y, int power);

/* --- the Evolution window: seven families, three tiers, two branches --- */

#define FW_EVO_W 660              /* a page like the others (pages.c) */
#define FW_EVO_H 460
void fw_render_evolution(const FwWorld *w, int god, int hover_fam, int hover_tier, int hover_branch,
                         uint32_t *px, int stride, uint32_t frame);
/* the card under a point: 1 and family, tier (1-3), branch (0-1); 0 none */
int fw_evolution_hit(int x, int y, int *fam, int *tier, int *branch);

/* --- the Inspector: a person, a creature, a town or a kingdom --- */

enum { SEL_NONE, SEL_CREATURE, SEL_TOWN, SEL_KINGDOM };
typedef struct {
    int kind;                /* SEL_* */
    uint32_t id;             /* a creature's id */
    int index;               /* a town's or kingdom's index */
} FwSelection;
#define FW_INSPECT_W 300
#define FW_INSPECT_H 384
enum { INS_NONE, INS_FOLLOW, INS_HOME, INS_KINGDOM, INS_GO, INS_CAPITAL };
/* what is at a tile: a creature first, then a town; 0 nothing */
int fw_select_at(const FwWorld *w, int tx, int ty, FwSelection *s);
void fw_render_inspect(const FwWorld *w, const FwSelection *s, int following, uint32_t *px, int stride, uint32_t frame);
/* the Inspector's button under a point: INS_* */
int fw_inspect_hit(const FwWorld *w, const FwSelection *s, int x, int y);

/* news: the chronicle's great events, as alerts over the map (fed by
   fw_render_take_fx); a click on one gives the place it happened */
void fw_render_events(const FwWorld *w);
/* words from another god (or the game), and a mark on the map */
/* how long, in thousandths of a second, a frame may take over land that has not
   been painted yet; what is left is shown roughly and painted in the next ones */
extern int fw_render_patience;
void fw_render_say(const char *who, const char *text, uint32_t colour, int x, int y);
int fw_toast_hit(const FwView *v, int px, int py, int *tx, int *ty);

/* --- History: the world in graphs --- */
#define FW_HIST_W 460
#define FW_HIST_H 350
void fw_render_history(const FwWorld *w, int god, uint32_t *px, int stride);

/* --- World Laws, and the age the world is in --- */
#define FW_LAWS_W 360
#define FW_LAWS_H (38 + (LAW_COUNT + 1) * 27 + 72)
void fw_render_laws(const FwWorld *w, int hover, uint32_t *px, int stride, uint32_t frame);
int fw_laws_hit(int x, int y);   /* a law + 1, LAW_COUNT + 1 the rifts, 0 none */

/* over the map (panview.c): tasks, standings, time, and marks at the edge
   for rifts and events out of sight. 1 and a tile: go there; 2 the panel
   (open or shut it); 3 the guide's button; 4 and a god (in *tx): its line in
   the standings; HB_* + the card's button about the god chosen; 0 nothing */
enum { HB_PACT = 10, HB_BREAK, HB_GIFT, HB_HOME, HB_LEVEL };
int fw_hud_hit(const FwWorld *w, const FwView *v, int px, int py, int *tx, int *ty);
/* the guided first world: 1 when the step the view is at has been done */
int fw_coach_done(const FwWorld *w, int god, int step);
#define FW_COACH_STEPS 8

/* a small text renderer (a 5x7 pixel font) for drawing into pixels */
void fw_text(uint32_t *px, int stride, int x, int y, const char *s, uint32_t colour);
int fw_text_width(const char *s);

#endif
