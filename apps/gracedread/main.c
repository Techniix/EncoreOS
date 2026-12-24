/*
 * Grace & Dread: a god game for EncoreOS (docs/design/grace-and-dread.md). The Mac
 * OS 9 side: windows, menus, the powers palette, dialogs, Standard File
 * and the event loop. The world runs in sim.c on every core; render.c
 * draws it on every core.
 *
 * Every change a player makes is a command for the next tick
 * (fw_command), never a direct edit, so the same path carries the other
 * players' commands in a network game.
 *
 * Windows: the world (palette, map, status line); the pages (title, the
 * table a game is made at, trials, the closing page: pages.c); Evolution (the god's
 * powers and their branches); the Chronicle; Kingdoms (where war and
 * peace can be decided); the Inspector (a person, creature, town or
 * kingdom, with a portrait; the camera can follow); History (graphs);
 * World Laws (what the world may do on its own, and its age).
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include <Encore/Encore.h>

#include "net.h"
#include "rooms.h"
#include "pages.h"
#include "hearing.h"
#include "pack.h"
#include "title.h"
#include "sounds.h"
#include "present.h"
#include "render.h"
#include "sim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { mApple = 128, mFile, mWorld, mGods, mBrush };
enum { iAbout = 1, iHowTo };
enum { iNew = 1, iOpen, iClose, iSep1, iSave, iSaveAs, iSep2, iOthers, iJoin, iLeave, iSep6, iQuit };
enum { iPause = 1, iSep3, iSlow, iNormal, iFast, iFastest, iSep4, iZoomIn, iZoomOut, iSep5,
       iOvNone, iOvKingdoms, iOvFaith, iOvPlague, iSep7, iMinimap, iNight, iNames, iSep11, iSounds, iBeds, iListen, iSep13, iMusicOff, iMusicSoft, iMusicFull, iSep12, iSide };
enum { iEvolution = 1, iChronicle, iKingdoms, iInspector, iHistory, iLaws, iSep8, iWar, iPeace, iSep9,
       iTasks, iTalk, iStandings, iSep10, iAddGod, iGodsGo, iSep14, iGuide };
enum { mEdit = 133 };
enum { iUndo = 1, iSepE, iCut, iCopy, iPaste };

#define STATUS_H 20
#define FILE_TYPE 0x46774c64u     /* 'FwLd' */
#define CREATOR 0x456e466du       /* 'EnFm' */
#define CHRON_W 460
#define CHRON_H 300
#define KING_W 460
#define KING_H 320
#define KING_ROW 18

static FwWorld *gW;
static WindowPtr gWin, gEvoWin, gChronWin, gKingWin, gInsWin, gHistWin, gLawWin;
static uint32_t *gInsPx, *gHistPx, *gLawPx;
static FwSelection gSel;          /* what the Inspector shows */
static uint32_t gFollow;          /* a creature the camera follows, 0 none */
static int gLawHover;
static uint32_t *gPx, *gEvoPx;
static int gCW, gCH;              /* the world window's content size */
static FwView gView;
static FwPalette gPal = { TAB_CREATURES, P_FOLK, 1, -1, D_MAREN };
static int gSpeed = 1, gPaused, gThreads;
static MenuHandle gMenus[6];
static FSSpec gFile;
static int gHaveFile, gDirty;
static uint32_t gSavedAt;                   /* the world's tick when it was last saved, opened or begun */
static int gStep = 1;                       /* where the guide was left, + 1 */
static double gCoachAt;                     /* when its step last changed */
static double gBriefUntil;                  /* the card at the start goes away by itself */
static struct { uint64_t token; char name[24]; } gSat[FW_MAX_GODS];      /* who sat where, kept with the world */
static char gInfo[240];
static double gTickMs, gDrawMs, gDrawMost;            /* a picture takes so long; the slowest lately */
static FwNet *gNet;               /* a network game, hosted or joined */
static int gEvoHover[3] = { -1, 0, 0 };
static int gKingSel[2] = { 0, 0 };          /* kingdoms chosen in the Kingdoms window (+ 1) */
static uint32_t gChronSeen;                 /* events shown so far */
static int gWinnerShown;
static uint8_t *gSaveBuf;
static Present *gPres;            /* the map through a native surface, if EncoreOS gives one */
static int gMacMapW, gMacMapH;    /* the map's size in the Mac window */
static int gToolbarDirty = 1;
static FwTray gTray = { -1, 1, 0, 0, 0 };
static int gSide = 1;              /* the palette is at the side; or else the tray along the bottom */

/* the pages: the title, the table, trials, the closing page */
static WindowPtr gPageWin;
static uint32_t *gPagePx;
static FwPages gPg;
static int gTitle;                          /* the title's scene covers the window */
static double gTitleAt;                    /* since when */
static FwWorld *gStage;                     /* the world that lies there */
static int gPageShown, gPlaying;            /* playing: the world is a game, not the title's backdrop */
static double gCloseAt;                     /* when the closing page opens by itself */
static int gChatSeen;

/* what is being typed, and what for */
enum { TY_NONE, TY_SAY, TY_NAME, TY_ADDRESS, TY_SEED };
static int gTyping, gTypeLen;
static char gType[120];

/* kept from day to day (the Preferences folder) */
static struct {
    char name[24], address[64], file[96];                 /* file: volume, folder and name of the kept world's own */
    uint64_t token;
    uint32_t deeds;
    uint16_t trials, gods;
    uint8_t guided, quiet, nobeds, side, music;           /* music: 0 none, 1 soft, 2 full */
} gKept;
static int gMusicAnew;                      /* music was switched on: from the beginning */
static int gListen;                         /* to what beats beneath the stone */

static const uint8_t kMusic[3] = { 0, 90, 190 };
static const int kTicksPerSecond[4] = { 5, 10, 20, 40 };

/* the palette's width at the left, and how far down the map goes */
static int side_w(void) { return gSide ? FW_TOOLBAR_W : 0; }
static int map_h(void) { return gCH - STATUS_H - (gSide ? 0 : FW_TRAY_H); }

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}

static void pstr(unsigned char *p, const char *s)
{
    EncoreCToPStr(p, s);
}

/* which seat is this machine's when the network game it was in is over: the
   god one was, one stays */
static int gSeat;

/* a world from a file: the god in it no computer plays is one's own */
static int own_seat(void)
{
    if (gW->mode >= FW_ASCENSION)
        for (int g = 0; g < FW_MAX_GODS; g++) if (gW->pan.god[g].joined && !gW->pan.god[g].ai) return g;
    return 0;
}

static int my_player(void)
{
    return gNet ? fwn_player(gNet) : gSeat;
}

static int my_god(void)
{
    return fw_god_of_player(gW, my_player());
}

static void colour(uint32_t c)
{
    RGBColor rc = { (uint16_t)(((c >> 16) & 255) * 257), (uint16_t)(((c >> 8) & 255) * 257), (uint16_t)((c & 255) * 257) };
    RGBForeColor(&rc);
}

static void set_title(void)
{
    unsigned char t[96];
    char name[64];
    static const char *const modes[FW_MODES] = { "", " (Co-op)", " (Pantheon)", " (The Long Night)", " (Trial)" };
    if (gHaveFile)
        EncorePToCStr(name, sizeof name, gFile.name);
    else
        snprintf(name, sizeof name, "Untitled World");
    EncorePStrPrintf(t, "Grace & Dread - %s%s", name, modes[gW->mode < FW_MODES ? gW->mode : 0]);
    SetWTitle(gWin, t);
}

/* ------------------------------------------------------------ the view */

static void clamp_camera(void)
{
    int vw = gView.w / gView.zoom, vh = gView.h / gView.zoom;
    if (gView.cam_x > gW->w - vw) gView.cam_x = gW->w - vw;
    if (gView.cam_y > gW->h - vh) gView.cam_y = gW->h - vh;
    if (gView.cam_x < 0) gView.cam_x = 0;
    if (gView.cam_y < 0) gView.cam_y = 0;
    if (vw >= gW->w) gView.cam_x = -(vw - gW->w) / 2;
    if (vh >= gW->h) gView.cam_y = -(vh - gW->h) / 2;
}

static void centre_on(int tx, int ty)
{
    gView.cam_x = tx - gView.w / gView.zoom / 2;
    gView.cam_y = ty - gView.h / gView.zoom / 2;
    clamp_camera();
}

/* zoom in steps that grow with the zoom: the close views (12 pixels a
   tile and up) show people's crafts and gear, and from 16 the land and
   buildings are drawn from the art sheets */
static void to_view(Point p, int *vx, int *vy);
static void zoom(int dz)
{
    /* from 16 up, whole multiples of 16, so each art pixel is a square */
    static const int steps[] = { 1, 2, 3, 4, 5, 6, 8, 10, 12, 16, 32, 48, 64 };
    const int n = (int)(sizeof steps / sizeof steps[0]);
    int i = 0, z;
    int cx = gView.cam_x + gView.w / gView.zoom / 2, cy = gView.cam_y + gView.h / gView.zoom / 2;
    while (i < n - 1 && steps[i] < gView.zoom)
        i++;
    if (dz > 0 && steps[i] > gView.zoom) i--;    /* between steps: the next one up is steps[i] */
    i += dz;
    if (i < 0 || i >= n)
        return;
    z = steps[i];
    if (z > (gPres ? 64 : 32))
        return;
    {
        /* what is under the mouse stays there; from a menu or the tray, the middle does */
        Point p;
        int vx = -1, vy = -1;
        EncoreGetMouseInWindow(gWin, &p);
        if (!gFollow && p.h >= side_w() && p.h < gCW && p.v >= 0 && p.v < map_h()) to_view(p, &vx, &vy);
        vx -= gView.x, vy -= gView.y;
        if (vx >= 0 && vy >= 0 && vx < gView.w && vy < gView.h) {
            int tx = gView.cam_x + vx / gView.zoom, ty = gView.cam_y + vy / gView.zoom;
            gView.zoom = z;
            gView.cam_x = tx - vx / z, gView.cam_y = ty - vy / z;
            clamp_camera();
            return;
        }
    }
    gView.zoom = z;
    centre_on(cx, cy);
}

static void draw_status(void)
{
    Rect r;
    unsigned char s[256];
    FwStats st;
    char line[240];
    static const char *const speeds[4] = { "Slow", "Normal", "Fast", "Very fast" };
    if (gTitle) return;
    fw_stats(gW, &st);
    if (gInfo[0])
        snprintf(line, sizeof line, "%s", gInfo);
    else if (gNet)
        snprintf(line, sizeof line, "%s - year %u - people %d, towns %d, kingdoms %d, sick %d - %.1f ms a tick, %.0f a picture (most %.0f)",
                 fwn_status(gNet), gW->tick / 100, st.people, st.villages, st.kingdoms, st.sick, gTickMs, gDrawMs, gDrawMost);
    else
        snprintf(line, sizeof line, "%s%s - year %u - people %d, towns %d, kingdoms %d, wars %d, sick %d, "
                 "praying %d - %d cores, %.1f ms a tick, %.0f a picture (most %.0f)", gPaused ? "Paused" : speeds[gSpeed], gPaused ? "" : " speed",
                 gW->tick / 100, st.people, st.villages, st.kingdoms, st.wars, st.sick, st.prayers, gThreads, gTickMs, gDrawMs, gDrawMost);
    pstr(s, line);
    SetPortWindowPort(gWin);
    SetRect(&r, 0, (short)(gCH - STATUS_H), (short)gCW, (short)gCH);
    EraseRect(&r);
    MoveTo(0, (short)(gCH - STATUS_H));
    LineTo((short)gCW, (short)(gCH - STATUS_H));
    TextFont(1);                 /* the application font, Geneva */
    TextSize(10);
    MoveTo(6, (short)(gCH - 6));
    DrawString(s);
    TextFont(0);
    TextSize(0);
}

/* the ward that would be placed (or is under the mouse), while its tab is open */
static int map_point(Point p, int *tx, int *ty);
static void aim(void)
{
    Point p;
    int tx, ty;
    gView.ghost = 0;
    if (gPal.power < PP_WARD || gPal.power > PP_SELL || FrontWindow() != gWin)
        return;
    EncoreGetMouseInWindow(gWin, &p);
    {
        /* not under the standings, the guide or the small map */
        int vx, vy, a = 0, b = 0;
        to_view(p, &vx, &vy);
        if (fw_hud_hit(gW, &gView, vx, vy, &a, &b) || fw_minimap_hit(gW, &gView, vx, vy, &a, &b)) return;
    }
    if (!gView.card && map_point(p, &tx, &ty)) {
        gView.ghost = gPal.power >= PP_UP ? gPal.power : gPal.power - PP_WARD;
        gView.gx = tx;
        gView.gy = ty;
    }
}

static void draw_tray(uint32_t frame)
{
    gTray.speed = gSpeed, gTray.paused = gPaused;
    if (gTray.town >= 0 && !gW->vil[gTray.town].alive) gTray.town = -1, gView.lit = 0;
    fw_render_tray(gW, &gView, &gPal, &gTray, gPx + (size_t)map_h() * (size_t)gCW, gCW, gCW, frame);
}

/* a town's page in the tray, its kingdom's borders lit; -1 closes it */
static void open_town(int town)
{
    gTray.town = town;
    gView.lit = town >= 0 ? gW->vil[town].kingdom : 0;
    gToolbarDirty = 1;
}

/* the title: its world goes at an ordinary pace, ten ticks a second */
static void draw_title(uint32_t frame)
{
    static double last;
    double t = now();
    int choose = gPg.page == PG_TITLE;
    uint32_t *px = gPx;
    int w = gCW, h = gCH;
    if (t - last > 1) last = t;
    for (; gStage && t - last >= 0.1; last += 0.1) {
        fw_tick(gStage, gThreads);
        fw_render_take_fx(gStage);
        gStage->nfx = 0;
    }
    if (gPres) present_size(gPres, &w, &h), px = present_begin(gPres);
    if (!px) return;
    fw_title_draw(gStage ? gStage : gW, &gPg, choose, px, w, w, h, gThreads, t - gTitleAt, frame);
    if (gPres) present_end(gPres);
    else EncoreDrawPixels(gWin, 0, 0, (short)gCW, (short)gCH, gPx, gCW);
}

/* the scene comes up over the whole window, or goes and leaves the map */
static void scene(int on)
{
    Rect area;
    if (on == gTitle) return;
    gTitle = on;
    if (on) gTitleAt = now();
    if (on) SetRect(&area, 0, 0, (short)gCW, (short)gCH);
    else SetRect(&area, (short)side_w(), 0, (short)gCW, (short)map_h());
    if (gPres) present_area(gPres, &area);
    gToolbarDirty = 1;
}

static void begin_card(void);
static void draw_world(uint32_t frame)
{
    if (gTitle) {
        draw_title(frame);
        return;
    }
    gView.god = my_god();
    gView.host = !gNet || fwn_is_host(gNet);
    gView.backdrop = !gPlaying;
    gView.dated = !gSide;
    {
        Point p;
        EncoreGetMouseInWindow(gWin, &p);
        to_view(p, &gView.mouse_x, &gView.mouse_y);
    }
    gView.typing = gTyping == TY_SAY && !gPageShown ? gType : NULL;
    {
        static char wait[100];
        const char *who = gNet ? fwn_waiting(gNet) : NULL;
        int slow = gNet ? fwn_hold(gNet, gW) : 0;
        gView.notice = NULL;
        if (who) snprintf(wait, sizeof wait, "Waiting for %s...", who), gView.notice = wait;
        else if (slow) snprintf(wait, sizeof wait, "Waiting for %s's computer to catch up...", fwn_table(gNet)->seat[slow].name), gView.notice = wait;
        else if (gNet && !fwn_is_host(gNet) && fwn_paused(gNet)) gView.notice = "Paused by the host";
        else if (gPaused && gPlaying) gView.notice = "Paused";
    }
    aim();
    if (gPres) {
        /* the map straight to the screen; the palette through Mac OS, when it changed */
        uint32_t *buf = present_begin(gPres);
        if (buf) {
            double a = now(), ms;
            fw_render_map(gW, &gView, buf, gView.w, frame);
            present_end(gPres);
            ms = (now() - a) * 1000;
            gDrawMs = gDrawMs * 0.95 + ms * 0.05;
            gDrawMost = ms > gDrawMost ? ms : gDrawMost * 0.99;
        }
        if (gToolbarDirty || frame % (gView.coach ? 3 : 10) == 0) {
            if (gSide) {
                fw_render_toolbar(gW, &gView, &gPal, gPx, gCW, gCH - STATUS_H, frame);
                EncoreDrawPixels(gWin, 0, 0, FW_TOOLBAR_W, (short)(gCH - STATUS_H), gPx, gCW);
            } else {
                draw_tray(frame);
                EncoreDrawPixels(gWin, 0, (short)map_h(), (short)gCW, FW_TRAY_H, gPx + (size_t)map_h() * (size_t)gCW, gCW);
            }
            gToolbarDirty = 0;
        }
        return;
    }
    if (gSide) fw_render_toolbar(gW, &gView, &gPal, gPx, gCW, gCH - STATUS_H, frame);
    else draw_tray(frame);
    {
        double a = now(), ms;
        fw_render_map(gW, &gView, gPx, gCW, frame);
        EncoreDrawPixels(gWin, 0, 0, (short)gCW, (short)(gCH - STATUS_H), gPx, gCW);
        ms = (now() - a) * 1000;
        if (ms > 400) ms = gDrawMs;                /* a menu was held down: that is not drawing */
        gDrawMs = gDrawMs * 0.95 + ms * 0.05;
        gDrawMost = ms > gDrawMost ? ms : gDrawMost * 0.99;          /* half forgotten in three seconds */
    }
}

/* --------------------------------------------------- the other windows */

static void draw_evolution(uint32_t frame)
{
    if (!gEvoWin)
        return;
    fw_render_evolution(gW, my_god(), gEvoHover[0], gEvoHover[1], gEvoHover[2], gEvoPx, FW_EVO_W, frame);
    EncoreDrawPixels(gEvoWin, 0, 0, FW_EVO_W, FW_EVO_H, gEvoPx, FW_EVO_W);
}

static uint32_t event_colour(int type)
{
    switch (type) {
    case EV_WAR: case EV_REBEL: case EV_CONQUER: case EV_FALL: return 0xa01010;
    case EV_PEACE: case EV_ALLIANCE: return 0x106010;
    case EV_PRAYER: case EV_ANSWER: case EV_SHRINE: case EV_CONVERT: case EV_EVOLVE: case EV_ASCEND: return 0x806000;
    case EV_PLAGUE: case EV_STRAIN: case EV_MUTATE: case EV_ENDEMIC: case EV_GONE: return 0x407010;
    case EV_DISASTER: case EV_MONSTER: case EV_WARD_LOST: case EV_GODS_BREAK: return 0x802040;
    case EV_RIFT: case EV_RIFT_SEALED: case EV_RIFT_SHUT: case EV_NIGHTFALL: case EV_OMEN: case EV_TAKEN: return 0x602080;
    case EV_TASK: case EV_WORLD: case EV_WORLD_WON: case EV_GOD: case EV_SIGN: case EV_LAST_ACT: case EV_ASCENDING: case EV_MATCH_END:
    case EV_SEAL: case EV_REMEMBER: case EV_SAINT: case EV_JOINT: case EV_GIANT_LIES: case EV_WONDER: return 0x806000;
    }
    return 0x000000;
}

static void draw_chronicle(void)
{
    Rect r;
    unsigned n = gW->nchron < FW_CHRONICLE ? gW->nchron : FW_CHRONICLE, rows = (CHRON_H - 8) / 13;
    if (!gChronWin)
        return;
    SetPortWindowPort(gChronWin);
    SetRect(&r, 0, 0, CHRON_W, CHRON_H);
    EraseRect(&r);
    TextFont(1);
    TextSize(10);
    for (unsigned i = 0; i < n && i < rows; i++) {
        const FwEvent *e = &gW->chron[(gW->nchron - 1 - i) % FW_CHRONICLE];
        char line[200];
        unsigned char s[256];
        fw_event_text(gW, e, line, sizeof line);
        pstr(s, line);
        colour(event_colour(e->type));
        MoveTo(8, (short)(16 + i * 13));
        DrawString(s);
    }
    colour(0);
    if (!n) {
        MoveTo(8, 16);
        DrawString("\pNothing has happened yet.");
    }
    TextFont(0);
    TextSize(0);
    gChronSeen = gW->nchron;
}

static void draw_kingdoms(void)
{
    Rect r;
    int row = 0;
    if (!gKingWin)
        return;
    SetPortWindowPort(gKingWin);
    SetRect(&r, 0, 0, KING_W, KING_H);
    EraseRect(&r);
    TextFont(1);
    TextSize(10);
    MoveTo(8, 14);
    DrawString("\pClick a kingdom, then Shift-click another, to make war or peace (Gods menu).");
    for (int k = 0; k < FW_MAX_KINGDOMS && 24 + (row + 1) * KING_ROW < KING_H; k++) {
        const FwKingdom *K = &gW->kin[k];
        char line[200], wars[100] = "";
        unsigned char s[256];
        int y = 24 + row * KING_ROW, n = 0;
        if (!K->alive)
            continue;
        if (gKingSel[0] == k + 1 || gKingSel[1] == k + 1) {
            colour(0xc8d8f8);
            SetRect(&r, 2, (short)y, KING_W - 2, (short)(y + KING_ROW));
            PaintRect(&r);
        }
        colour((uint32_t)(K->r << 16 | K->g << 8 | K->b));
        SetRect(&r, 8, (short)(y + 3), 26, (short)(y + 15));
        PaintRect(&r);
        colour((uint32_t)(K->r2 << 16 | K->g2 << 8 | K->b2));
        SetRect(&r, 17, (short)(y + 3), 26, (short)(y + 9));
        PaintRect(&r);
        colour(0);
        SetRect(&r, 8, (short)(y + 3), 26, (short)(y + 15));
        FrameRect(&r);
        for (int j = 0; j < FW_MAX_KINGDOMS; j++)
            if (gW->kin[j].alive && gW->rel[k][j] == 1 && n < 2) {
                strncat(wars, n ? ", " : "  at war with ", sizeof wars - strlen(wars) - 1);
                strncat(wars, gW->kin[j].name, sizeof wars - strlen(wars) - 1);
                n++;
            }
        snprintf(line, sizeof line, "%s (%s): population %u, towns %u%s", K->name, fw_race_plural[K->race < FW_RACES ? K->race : 0],
                 K->pop, K->villages, wars);
        pstr(s, line);
        MoveTo(34, (short)(y + 13));
        DrawString(s);
        row++;
    }
    if (!row) {
        MoveTo(8, 40);
        DrawString("\pNo kingdoms yet: put a people on the land and let them settle.");
    }
    TextFont(0);
    TextSize(0);
}

/* on a small screen what is at the bottom of a window counts for more than its
   title: that slides under the menu bar */
static int in_view(int y, int h)
{
    Rect screen;
    EncoreGetScreenBounds(&screen);
    return y + h > screen.bottom - screen.top - 4 ? screen.bottom - screen.top - 4 - h : y;
}

static WindowPtr open_window(WindowPtr *wp, int w, int h, int x, int y, const char *title)
{
    Rect r;
    unsigned char t[64];
    if (*wp) {
        ShowWindow(*wp);
        SelectWindow(*wp);
        return *wp;
    }
    pstr(t, title);
    SetRect(&r, 0, 0, (short)w, (short)h);
    OffsetRect(&r, (short)x, (short)in_view(y, h));
    *wp = NewCWindow(NULL, &r, t, true, noGrowDocProc, (WindowPtr)-1, true, 0);
    return *wp;
}

static void show_evolution(void)
{
    Rect screen;
    EncoreGetScreenBounds(&screen);
    if (!gEvoPx)
        gEvoPx = calloc((size_t)FW_EVO_W * FW_EVO_H, sizeof *gEvoPx);
    open_window(&gEvoWin, FW_EVO_W, FW_EVO_H, (screen.right - screen.left - FW_EVO_W) / 2, 42, "Evolution");
    draw_evolution(0);
}

static void draw_inspector(uint32_t frame)
{
    if (!gInsWin)
        return;
    fw_render_inspect(gW, &gSel, gFollow != 0 && gSel.kind == SEL_CREATURE && gFollow == gSel.id, gInsPx, FW_INSPECT_W, frame);
    EncoreDrawPixels(gInsWin, 0, 0, FW_INSPECT_W, FW_INSPECT_H, gInsPx, FW_INSPECT_W);
}

static void show_inspector(void)
{
    Rect screen;
    EncoreGetScreenBounds(&screen);
    if (!gInsPx)
        gInsPx = calloc((size_t)FW_INSPECT_W * FW_INSPECT_H, sizeof *gInsPx);
    open_window(&gInsWin, FW_INSPECT_W, FW_INSPECT_H, screen.right - screen.left - FW_INSPECT_W - 12, 60, "Inspector");
    draw_inspector(0);
}

static void draw_history(void)
{
    if (!gHistWin)
        return;
    fw_render_history(gW, my_god(), gHistPx, FW_HIST_W);
    EncoreDrawPixels(gHistWin, 0, 0, FW_HIST_W, FW_HIST_H, gHistPx, FW_HIST_W);
}

static void show_history(void)
{
    if (!gHistPx)
        gHistPx = calloc((size_t)FW_HIST_W * FW_HIST_H, sizeof *gHistPx);
    open_window(&gHistWin, FW_HIST_W, FW_HIST_H, 50, 80, "History");
    draw_history();
}

static void draw_laws(uint32_t frame)
{
    if (!gLawWin)
        return;
    fw_render_laws(gW, gLawHover, gLawPx, FW_LAWS_W, frame);
    EncoreDrawPixels(gLawWin, 0, 0, FW_LAWS_W, FW_LAWS_H, gLawPx, FW_LAWS_W);
}

static void show_laws(void)
{
    if (!gLawPx)
        gLawPx = calloc((size_t)FW_LAWS_W * FW_LAWS_H, sizeof *gLawPx);
    open_window(&gLawWin, FW_LAWS_W, FW_LAWS_H, 80, 70, "World Laws");
    draw_laws(0);
}

/* what the Inspector shows, and the ring on the map */
static void select_thing(const FwSelection *s)
{
    gView.selected = s->kind == SEL_CREATURE ? s->id : 0;
    if (!gSide && s->kind == SEL_TOWN) {
        open_town(s->index);                /* its page in the tray; its More... button opens the Inspector */
        return;
    }
    gSel = *s;
    show_inspector();
}

/* -------------------------------------------------------------- menus */

static void update_menus(void)
{
    int guest = gNet && !fwn_is_host(gNet), playing = gPlaying && !gTitle;
    WindowPtr front = FrontWindow();
    for (int i = iSlow; i <= iFastest; i++)
        CheckItem(gMenus[2], (short)i, i - iSlow == gSpeed);
    CheckItem(gMenus[2], iPause, gPaused);
    for (int i = iOvNone; i <= iOvPlague; i++)
        CheckItem(gMenus[2], (short)i, i - iOvNone == gView.overlay);
    CheckItem(gMenus[2], iMinimap, gView.minimap);
    CheckItem(gMenus[2], iNight, !gView.no_night);
    CheckItem(gMenus[2], iNames, !gView.no_names);
    CheckItem(gMenus[2], iSounds, !gKept.quiet);
    CheckItem(gMenus[2], iBeds, !gKept.quiet && !gKept.nobeds);
    if (gKept.quiet) DisableItem(gMenus[2], iBeds); else EnableItem(gMenus[2], iBeds);
    CheckItem(gMenus[2], iSide, gKept.side);
    for (int k = 0; k < 3; k++) CheckItem(gMenus[2], (short)(iMusicOff + k), (gKept.music > 2 ? 1 : gKept.music) == k);
    CheckItem(gMenus[2], iListen, gListen);
    if (gKept.quiet) DisableItem(gMenus[2], iListen); else EnableItem(gMenus[2], iListen);
    /* in a network game the world is everyone's: the host sets the pace,
       nobody replaces the world */
    if (gNet) {
        DisableItem(gMenus[1], iNew);
        DisableItem(gMenus[1], iOpen);
        DisableItem(gMenus[1], iOthers);
        DisableItem(gMenus[1], iJoin);
        EnableItem(gMenus[1], iLeave);
    } else {
        EnableItem(gMenus[1], iNew);
        EnableItem(gMenus[1], iOpen);
        if (gPlaying && gW->mode != FW_TRIAL) EnableItem(gMenus[1], iOthers); else DisableItem(gMenus[1], iOthers);
        EnableItem(gMenus[1], iJoin);
        DisableItem(gMenus[1], iLeave);
    }
    if (playing) EnableItem(gMenus[1], iSave), EnableItem(gMenus[1], iSaveAs); else DisableItem(gMenus[1], iSave), DisableItem(gMenus[1], iSaveAs);
    if (front && front != gWin && !(front == gPageWin && !gPlaying)) EnableItem(gMenus[1], iClose); else DisableItem(gMenus[1], iClose);
    for (int i = iPause; i <= iFastest; i++)
        if (guest || !playing) DisableItem(gMenus[2], (short)i); else EnableItem(gMenus[2], (short)i);
    /* only a sandbox god meddles in kings' wars; rival gods win hearts instead */
    if (gKingSel[0] && gKingSel[1] && gW->mode < FW_ASCENSION) {
        EnableItem(gMenus[3], iWar);
        EnableItem(gMenus[3], iPeace);
    } else {
        DisableItem(gMenus[3], iWar);
        DisableItem(gMenus[3], iPeace);
    }
    CheckItem(gMenus[3], iTasks, !gView.no_hud);
    if (gNet) EnableItem(gMenus[3], iTalk); else DisableItem(gMenus[3], iTalk);
    if (guest || gW->mode >= FW_ASCENSION) {
        DisableItem(gMenus[3], iAddGod);
        DisableItem(gMenus[3], iGodsGo);
    } else {
        EnableItem(gMenus[3], iAddGod);
        EnableItem(gMenus[3], iGodsGo);
    }
    /* on the title there is no world to do anything to */
    for (int i = iZoomIn; i <= iNames; i++)
        if (playing) EnableItem(gMenus[2], (short)i); else DisableItem(gMenus[2], (short)i);
    for (int i = iEvolution; i <= iLaws; i++)
        if (playing) EnableItem(gMenus[3], (short)i); else DisableItem(gMenus[3], (short)i);
    if (playing) EnableItem(gMenus[3], iTasks), EnableItem(gMenus[3], iStandings);
    else DisableItem(gMenus[3], iTasks), DisableItem(gMenus[3], iStandings), DisableItem(gMenus[3], iAddGod), DisableItem(gMenus[3], iGodsGo);
    if (playing && !gView.coach && gKept.guided && gW->mode == FW_SANDBOX) EnableItem(gMenus[3], iGuide); else DisableItem(gMenus[3], iGuide);
    for (int b = 1; b <= 4; b++)
        if (playing) EnableItem(gMenus[4], (short)b); else DisableItem(gMenus[4], (short)b);
    for (int i = iUndo; i <= iPaste; i++)
        if (i == iPaste && gTyping) EnableItem(gMenus[5], iPaste); else DisableItem(gMenus[5], (short)i);
    for (int b = 0; b < 4; b++)
        CheckItem(gMenus[4], (short)(b + 1), b == gPal.brush);
}

static void make_menus(void)
{
    gMenus[0] = NewMenu(mApple, "\p\024");
    AppendMenu(gMenus[0], "\pAbout Grace & Dread...;How to Play...;(-");
    AppendResMenu(gMenus[0], 0x44525652u);      /* 'DRVR': desk accessories */
    gMenus[1] = NewMenu(mFile, "\pFile");
    AppendMenu(gMenus[1], "\pNew Game.../N;Open World.../O;Close Window/W;(-;Save/S;Save As...;(-;"
               "Open to Others;Join a Game...;Leave the Network Game;(-;Quit/Q");
    gMenus[2] = NewMenu(mWorld, "\pWorld");
    AppendMenu(gMenus[2], "\pPause/P;(-;Slow;Normal;Fast;Very Fast;(-;Zoom In/=;Zoom Out/-;(-;"
               "Plain Map;Show Kingdoms/K;Show Faith/F;Show Plagues/L");
    AppendMenu(gMenus[2], "\p(-;Minimap/M;Day and Night;Names;(-;Sounds;Nature and Towns;Listen Beneath the Stone/B;(-;No Music;Soft Music;Full Music;(-;Palette at the Side");
    gMenus[3] = NewMenu(mGods, "\pGods");
    AppendMenu(gMenus[3], "\pEvolution.../E;Chronicle/R;Kingdoms/J;Inspector/I;History/Y;World Laws...;(-;"
               "Declare War;Make Peace;(-;Tasks on the Map/H;Talk to the Gods/T;Standings.../G;(-;"
               "Add a Computer God;Send the Computer Gods Away;(-;Show the Guide");
    gMenus[4] = NewMenu(mBrush, "\pBrush");
    AppendMenu(gMenus[4], "\pSmall/1;Medium/2;Large/3;Huge/4");
    gMenus[5] = NewMenu(mEdit, "\pEdit");
    AppendMenu(gMenus[5], "\pUndo/Z;(-;Cut/X;Copy/C;Paste/V");
    InsertMenu(gMenus[0], 0);
    InsertMenu(gMenus[1], 0);
    InsertMenu(gMenus[5], 0);
    for (int i = 2; i < 5; i++)
        InsertMenu(gMenus[i], 0);
    DrawMenuBar();
    update_menus();
}

/* -------------------------------------------------------------- files */

/* the world as bytes in gSaveBuf, and after it who sat where */
static size_t world_bytes(void)
{
    size_t len;
    if (!gSaveBuf)
        gSaveBuf = malloc(fw_save_bound() + 8 + sizeof gSat);
    len = gSaveBuf ? fw_save(gW, gSaveBuf, fw_save_bound()) : 0;
    if (!len)
        return 0;
    if (gNet && fwn_is_host(gNet))
        for (int g = 1; g < FW_MAX_GODS; g++) {
            const FwSeat *s = &fwn_table(gNet)->seat[g];
            gSat[g].token = s->kind == SEAT_PERSON || s->kind == SEAT_AWAY ? fwn_token(gNet, g) : 0;
            snprintf(gSat[g].name, sizeof gSat[g].name, "%s", s->name);
        }
    memcpy(gSaveBuf + len, "FWSEATS1", 8);
    memcpy(gSaveBuf + len + 8, gSat, sizeof gSat);
    return len + 8 + sizeof gSat;
}

static int world_from(const uint8_t *buf, size_t n)
{
    size_t tail = 8 + sizeof gSat;
    int seats = n > tail && !memcmp(buf + n - tail, "FWSEATS1", 8);
    if (!fw_load(gW, buf, seats ? n - tail : n))
        return 0;
    memset(gSat, 0, sizeof gSat);
    if (seats) memcpy(gSat, buf + n - sizeof gSat, sizeof gSat);
    for (int g = 0; g < FW_MAX_GODS; g++) gSat[g].name[sizeof gSat[g].name - 1] = 0;
    gSeat = own_seat();
    gSavedAt = gW->tick;
    return 1;
}

/* a file written beside the old one first, then put in its place: a full disk
   or a crash must not cost both */
static OSErr put_file(const FSSpec *spec, OSType type, const void *data, long len)
{
    FSSpec part = *spec;
    FInfo info;
    short ref;
    LONGINT n = (LONGINT)len;
    OSErr e;
    memcpy(part.name, "\pGrace & Dread (saving)", 23);
    FSpDelete(&part);
    e = FSpCreate(&part, CREATOR, type, smSystemScript);
    if (e == noErr)
        e = FSpOpenDF(&part, fsRdWrPerm, &ref);
    if (e == noErr) {
        e = FSWrite(ref, &n, (Ptr)data);
        if (e == noErr) e = SetEOF(ref, n);
        FSClose(ref);
    }
    if (e == noErr) {
        if (FSpGetFInfo((FSSpecPtr)spec, &info) == noErr) {
            e = FSpExchangeFiles(&part, (FSSpecPtr)spec);
            if (e != noErr) e = FSpDelete((FSSpecPtr)spec), e = e == noErr ? FSpRename(&part, (StringPtr)spec->name) : e;   /* a disk that cannot exchange */
            else FSpDelete(&part);
        } else {
            e = FSpRename(&part, (StringPtr)spec->name);
        }
    }
    if (e != noErr) FSpDelete(&part);
    return e;
}

static int save_to(const FSSpec *spec)
{
    size_t len = world_bytes();
    OSErr e = len ? put_file(spec, FILE_TYPE, gSaveBuf, (long)len) : memFullErr;
    if (e != noErr) {
        EncoreAlert(0, "\pThe world could not be saved.", "\pCheck that the disk has room and is not locked.");
        return 0;
    }
    gDirty = 0;
    gSavedAt = gW->tick;
    return 1;
}

static int save_as(void)
{
    StandardFileReply reply;
    unsigned char name[64];
    if (gHaveFile)
        memcpy(name, gFile.name, gFile.name[0] + 1u);
    else
        pstr(name, "Untitled World");
    fwn_busy(gNet, 1);
    StandardPutFile("\pSave this world as:", name, &reply);
    fwn_busy(gNet, 0);
    if (!reply.sfGood)
        return 0;
    if (!save_to(&reply.sfFile))
        return 0;
    gFile = reply.sfFile;
    gHaveFile = 1;
    set_title();
    return 1;
}

static void reset_view(void)
{
    gView.zoom = gPres ? 6 * gView.w / gMacMapW : 6;
    if (gView.zoom < 1) gView.zoom = 1;
    centre_on(gW->w / 2, gW->h / 2);
    gWinnerShown = gW->winner != 0 || gW->pan.over;
    gView.hud_god = 0;
    gKingSel[0] = gKingSel[1] = 0;
    memset(&gSel, 0, sizeof gSel);
    gFollow = 0;
    open_town(-1);
    gView.card = 0;
    gView.selected = 0;
    gChronSeen = 0;
}

/* before a world is replaced: 0, and it is not */
static int may_replace(void)
{
    unsigned char q[96];
    char name[64] = "this world";
    int hit;
    if (!gPlaying || (gNet && !fwn_is_host(gNet)) || gW->tick < gSavedAt + 300)
        return 1;                          /* half a minute is not worth a question */
    if (gHaveFile) {
        char n[64];
        EncorePToCStr(n, sizeof n, gFile.name);
        snprintf(name, sizeof name, "\"%.60s\"", n);
    }
    EncorePStrPrintf(q, "Save %s before going on?", name);
    fwn_busy(gNet, 1);
    hit = EncoreAsk(q, "\pIt is replaced by the next one. What you do not save is lost.", "\pSave", "\pDon't Save", "\pCancel");
    fwn_busy(gNet, 0);
    if (hit == 3) return 1;
    return hit == 1 && (gHaveFile ? save_to(&gFile) : save_as());
}

static void hide_page(void);
static void leave_game(void);
static void open_spec(const FSSpec *spec)
{
    short ref;
    LONGINT n = 0;
    uint8_t *buf = NULL;
    OSErr e;
    int ok = 0;
    if (!may_replace())
        return;
    leave_game();
    e = FSpOpenDF((FSSpecPtr)spec, fsRdPerm, &ref);
    if (e == noErr) {
        e = GetEOF(ref, &n);
        if (e == noErr && n > 0 && (size_t)n <= fw_save_bound() + 1024 && (buf = malloc((size_t)n)))
            e = FSRead(ref, &n, buf);
        FSClose(ref);
        ok = e == noErr && buf && world_from(buf, (size_t)n);
    }
    free(buf);
    if (!ok) {
        switch (fw_load_why) {
        case FWL_NEWER: EncoreAlert(0, "\pThis world was saved by a newer version.", "\pIt opens in the version that saved it, or a later one."); break;
        case FWL_OLDER: EncoreAlert(0, "\pThis world was saved by a version that is too old.", "\pGrace & Dread 1.0 opens worlds saved by version 0.3 and later."); break;
        case FWL_DAMAGED: EncoreAlert(0, "\pThis world is damaged and could not be opened.", "\pIf there is a copy of it, try that."); break;
        default: EncoreAlert(0, "\pThis is not a world of Grace & Dread.", "\p"); break;
        }
        return;
    }
    gFile = *spec;
    gHaveFile = 1;
    gDirty = 0;
    gView.coach = gView.brief = 0;
    gPlaying = 1;
    hide_page();
    reset_view();
    set_title();
}

static void open_dialog(void)
{
    StandardFileReply reply;
    OSType types[1] = { FILE_TYPE };
    StandardGetFile(NULL, 1, types, &reply);
    if (reply.sfGood)
        open_spec(&reply.sfFile);
}

static void about(void)
{
    EncoreAlert(1, "\pGrace & Dread 1.0",
                "\pBy Techniix. Code: open source (MIT). Music by Techniix, made with Suno; not under the MIT licence. "
                "Sounds: \"Oculus Audio Pack 01\" by "
                "Oculus VR, LLC (CC BY 4.0, changed); Kenney. TLS: Mbed TLS (Apache 2.0).");
}

/* --- network games --- */

/* an alert, while the others in a network game wait for this machine */
static void tell(int kind, const unsigned char *what, const unsigned char *more)
{
    fwn_busy(gNet, 1);
    EncoreAlert((short)kind, what, more);
    fwn_busy(gNet, 0);
}

static void net_failed(const char *why)
{
    unsigned char m[200];
    pstr(m, why);
    tell(2, "\pThe network game could not start.", m);
}

static void send(FwCommand *c)
{
    c->tick = gW->tick;            /* applied at the start of the next tick */
    c->player = (uint8_t)(c->op == C_AI && !gNet ? 0 : my_player());      /* alone, one decides about the computer's gods */
    if (gNet)
        fwn_command(gNet, gW, c);
    else
        fw_command(gW, c);
    if (!gKept.quiet) hear_act(gW, &gView, c, now());
    gDirty = 1;
}

/* --------------------------------------------------- what is kept */

/* a file of ours in the Preferences folder */
static OSErr kept_file(const char *name, FSSpec *spec)
{
    SysEnvRec env;
    unsigned char path[80];
    OSErr e = SysEnvirons(curSysEnvVers, &env);
    if (e != noErr)
        return e;
    EncorePStrPrintf(path, ":Preferences:%s", name);
    return FSMakeFSSpec(env.sysVRefNum, 0, path, spec);
}

static void keep_write(const char *name, OSType type, const void *data, long len)
{
    FSSpec spec;
    OSErr e = kept_file(name, &spec);
    if (e == noErr || e == fnfErr)
        put_file(&spec, type, data, len);
}

static void *keep_read(const char *name, long *len)
{
    FSSpec spec;
    short ref;
    LONGINT n = 0;
    uint8_t *buf = NULL;
    if (kept_file(name, &spec) != noErr || FSpOpenDF(&spec, fsRdPerm, &ref) != noErr)
        return NULL;
    if (GetEOF(ref, &n) == noErr && n > 0 && (size_t)n <= fw_save_bound() + 1024 && (buf = malloc((size_t)n + 1)) != NULL) {
        if (FSRead(ref, &n, (Ptr)buf) != noErr) {
            free(buf);
            buf = NULL;
        } else {
            buf[n] = 0;
        }
    }
    FSClose(ref);
    *len = n;
    return buf;
}

static void keep(void)
{
    char t[560];
    int n = snprintf(t, sizeof t, "name=%s\raddress=%s\rtoken=%llu\rdeeds=%u\rtrials=%u\rgods=%u\rguided=%u\rquiet=%u\rside=%u\rmusic=%u\rnobeds=%u\rfile=%s\r", gKept.name, gKept.address,
                     (unsigned long long)gKept.token, gKept.deeds, gKept.trials, gKept.gods, gKept.guided, gKept.quiet, gKept.side, gKept.music, gKept.nobeds, gKept.file);
    keep_write("Grace & Dread Preferences", 0x70726566u /* 'pref' */, t, n);
}

/* what was kept while the game was called Firmament goes on under its name of today */
static void renamed(const char *was, ConstStr255Param is, const char *isc)
{
    FSSpec old, new;
    if (kept_file(isc, &new) == fnfErr && kept_file(was, &old) == noErr) FSpRename(&old, is);
}

static void recall(void)
{
    long len = 0;
    char *t;
    renamed("Firmament Preferences", "\pGrace & Dread Preferences", "Grace & Dread Preferences");
    renamed("Firmament World", "\pGrace & Dread World", "Grace & Dread World");
    t = keep_read("Grace & Dread Preferences", &len);
    for (long i = 0; t && i < len; i++)
        if (!t[i]) t[i] = '\r';                             /* damage costs a line, not all that follow */
    for (char *p = t; p && *p;) {
        char *e = strchr(p, '\r'), *v;
        if (e) *e = 0;
        if ((v = strchr(p, '=')) != NULL) {
            *v++ = 0;
            if (!strcmp(p, "name")) snprintf(gKept.name, sizeof gKept.name, "%s", v);
            else if (!strcmp(p, "address")) snprintf(gKept.address, sizeof gKept.address, "%s", v);
            else if (!strcmp(p, "file")) snprintf(gKept.file, sizeof gKept.file, "%s", v);
            else if (!strcmp(p, "token")) gKept.token = strtoull(v, NULL, 10);
            else if (!strcmp(p, "deeds")) gKept.deeds = (uint32_t)strtoul(v, NULL, 10);
            else if (!strcmp(p, "trials")) gKept.trials = (uint16_t)atoi(v);
            else if (!strcmp(p, "gods")) gKept.gods = (uint16_t)atoi(v);
            else if (!strcmp(p, "guided")) gKept.guided = (uint8_t)atoi(v);
            else if (!strcmp(p, "quiet")) gKept.quiet = (uint8_t)atoi(v);
            else if (!strcmp(p, "nobeds")) gKept.nobeds = (uint8_t)atoi(v);
            else if (!strcmp(p, "side")) gKept.side = (uint8_t)atoi(v);
            else if (!strcmp(p, "music")) gKept.music = (uint8_t)atoi(v);
        }
        p = e ? e + 1 : NULL;
    }
    free(t);
    gKept.deeds &= (1u << FW_DEEDS) - 1, gKept.trials &= (1u << FW_TRIALS) - 1, gKept.gods &= (1u << D_COUNT) - 1;
    if (!gKept.name[0]) snprintf(gKept.name, sizeof gKept.name, "A god");
    if (!gKept.token) gKept.token = fw_mix((uint64_t)time(NULL) ^ ((uint64_t)getpid() << 32) ^ (uint64_t)(now() * 1e9)) | 1;
}

/* the world as it stands, for the next time ("Back to the world") */
static void keep_world(void)
{
    size_t len;
    if (!gPlaying || (gNet && !fwn_is_host(gNet)))
        return;
    gKept.file[0] = 0;
    if (gHaveFile) {
        char n[64];
        EncorePToCStr(n, sizeof n, gFile.name);
        snprintf(gKept.file, sizeof gKept.file, "%d,%ld,%s", gFile.vRefNum, (long)gFile.parID, n);
    }
    len = world_bytes();
    if (len) keep_write("Grace & Dread World", FILE_TYPE, gSaveBuf, (long)len);
    keep();                                /* and which file it belongs to */
}

/* deeds done in this world are kept */
static void count_deeds(void)
{
    uint32_t had = gKept.deeds, d;
    if (!gPlaying)
        return;
    d = fw_deeds(gW, my_god());
    if (gW->mode == FW_TRIAL && gW->pan.over == 1 && gW->pan.trial) gKept.trials |= (uint16_t)(1u << (gW->pan.trial - 1));
    if (gW->pan.god[my_god()].deity && gW->pan.god[my_god()].count[CN_KIND] + gW->pan.god[my_god()].count[CN_ANSWERS] > 0)
        gKept.gods |= (uint16_t)(1u << gW->pan.god[my_god()].deity);
    if (gKept.trials == (1u << FW_TRIALS) - 1) d |= 1u << DE_TRIALS;
    if ((gKept.gods & 0x1fe) == 0x1fe) d |= 1u << DE_GODS;
    gKept.deeds |= d;
    if (gKept.deeds != had) {
        for (int k = 0; k < FW_DEEDS; k++)
            if ((gKept.deeds & ~had) >> k & 1) fw_render_say("Deed done", fw_deed_names[k], 0xffd040, -1, -1);
        keep();
    }
}

/* ------------------------------------------------------- the pages */

static double gCopiedAt = -9;                 /* when the code was put on the clipboard */

static void draw_page(uint32_t frame)
{
    if (!gPageWin || !gPageShown || gPg.page == PG_TITLE)
        return;
    gPg.trials = gKept.trials;
    gPg.deeds = gKept.deeds;
    gPg.gods = gKept.gods;
    snprintf(gPg.name, sizeof gPg.name, "%s", gKept.name);
    gPg.online = gNet != NULL;
    gPg.host = !gNet || fwn_is_host(gNet);
    gPg.me = my_player();
    gPg.typing = gTyping ? gType : NULL;
    gPg.typing_for = gTyping == TY_SAY ? "Say:" : gTyping == TY_NAME ? "Your name:" : gTyping == TY_ADDRESS ? (gPg.rooms ? "Code (or address):" : "Address:") : "Seed:";
    gPg.rooms = rm_address() != NULL;
    gPg.code[0] = gPg.code_note[0] = 0;
    if (gNet && fwn_is_host(gNet) && gPg.rooms) {
        const char *why = fwn_room_trouble(gNet);
        snprintf(gPg.code, sizeof gPg.code, "%s", fwn_code(gNet));
        if (why && gPg.code[0]) snprintf(gPg.code_note, sizeof gPg.code_note, "line broken, trying again");
        else if (why) snprintf(gPg.code_note, sizeof gPg.code_note, "%s", why);
        else if (!gPg.code[0]) snprintf(gPg.code_note, sizeof gPg.code_note, "Asking for a code for friends elsewhere...");
        else if (now() - gCopiedAt < 2) snprintf(gPg.code_note, sizeof gPg.code_note, "copied: paste it anywhere");
    }
    if (gNet) {
        const char *st = fwn_status(gNet);
        gPg.table = *fwn_table(gNet);
        gPg.chat = fwn_chat(gNet, &gPg.nchat);
        snprintf(gPg.net, sizeof gPg.net, "%s", st);
    }
    fw_render_page(gW, &gPg, gPagePx, FW_PAGE_W, frame);
    EncoreDrawPixels(gPageWin, 0, 0, FW_PAGE_W, FW_PAGE_H, gPagePx, FW_PAGE_W);
}

static void show_page(int page)
{
    Rect screen;
    static const char *const names[] = { "Grace & Dread", "The Table", "Join a Game", "Trials", "Standings", "Deeds", "How to Play" };
    unsigned char t[64];
    if (!gPagePx) gPagePx = calloc((size_t)FW_PAGE_W * FW_PAGE_H, sizeof *gPagePx);
    EncoreGetScreenBounds(&screen);
    gPg.page = page;
    gPg.hover = gPg.down = 0;
    if (page != PG_JOIN) gPg.net[0] = 0;
    if (page == PG_TITLE || !gPlaying) scene(1);
    if (page == PG_TITLE) {
        /* the scene itself is the page */
        if (gPageWin) HideWindow(gPageWin);
        SelectWindow(gWin);
        gPageShown = 1;
        gTyping = 0;
        fwn_look_end();
        return;
    }
    sound_play(SN_PAGE, 220, 0, now());
    if (!gPageWin && screen.bottom - screen.top < 540) {
        /* a small screen: no frame, right under the menu bar (Return and Escape press the buttons at its foot) */
        Rect r;
        SetRect(&r, 0, 0, FW_PAGE_W, FW_PAGE_H);
        OffsetRect(&r, (short)((screen.right - screen.left - FW_PAGE_W) / 2), 20);
        gPageWin = NewCWindow(NULL, &r, "\p", true, plainDBox, (WindowPtr)-1, false, 0);
    }
    open_window(&gPageWin, FW_PAGE_W, FW_PAGE_H, (screen.right - screen.left - FW_PAGE_W) / 2,
                (screen.bottom - screen.top - FW_PAGE_H) / 2 + 10 < 44 ? 44 : (screen.bottom - screen.top - FW_PAGE_H) / 2 + 10, names[page]);
    pstr(t, names[page]);
    SetWTitle(gPageWin, t);
    gPageShown = 1;
    gTyping = 0;
    if (page != PG_JOIN) fwn_look_end();
    draw_page(0);
}

static void hide_page(void)
{
    if (gPageWin) HideWindow(gPageWin);
    if (gTitle && gPlaying) {
        /* what the page covered is drawn at once: the first picture of a world takes a second */
        gPg.page = PG_TABLE;
        if (gPres) present_key(gPres);
        draw_title(0);
    }
    gPageShown = 0;
    scene(0);
    gTyping = 0;
    fwn_look_end();
    SelectWindow(gWin);
    gToolbarDirty = 1;
}

static uint32_t new_seed(void) { return (uint32_t)(fw_mix((uint64_t)time(NULL) ^ (uint64_t)(now() * 1e6)) % 9000000 + 1000000); }

/* the table as it is first laid for a way of playing */
static void lay_table(int mode)
{
    FwTable *T = &gPg.table;
    int god = T->seat[0].deity;
    memset(T, 0, sizeof *T);
    T->mode = (uint8_t)mode;
    T->seed = new_seed();
    T->size = mode == FW_SANDBOX ? SZ_MEDIUM : SZ_SMALL;
    T->rifts = mode == FW_SANDBOX ? RS_RARE : RS_NIGHTLY;
    T->minutes = mode == FW_ASCENSION ? 30 : 0;
    T->almighty = mode == FW_SANDBOX;
    T->seat[0].kind = SEAT_PERSON;
    T->seat[0].deity = (uint8_t)(mode == FW_SANDBOX ? D_ALL : god && god != D_ALL ? god : D_MAREN);
    snprintf(T->seat[0].name, sizeof T->seat[0].name, "%s", gKept.name);
    snprintf(T->game, sizeof T->game, "%s's game", gKept.name);
    for (int g = 1; g < FW_MAX_GODS; g++) T->seat[g].kind = SEAT_OPEN;
    if (mode == FW_ASCENSION)
        for (int g = 1; g < 4; g++) {
            T->seat[g].kind = SEAT_COMPUTER;
            T->seat[g].level = 1;
        }
}

/* the computer's gods: each one nobody else is */
static void deal_gods(FwTable *T)
{
    for (int g = 0; g < FW_MAX_GODS; g++) {
        FwSeat *s = &T->seat[g];
        int clash = !s->deity;
        if (s->kind != SEAT_COMPUTER)
            continue;
        for (int o = 0; o < FW_MAX_GODS; o++)
            clash |= o != g && T->seat[o].deity == s->deity && (T->seat[o].kind == SEAT_PERSON || (T->seat[o].kind == SEAT_COMPUTER && o < g));
        for (int k = 0; clash && k < 8; k++) {
            int d = 1 + (int)((T->seed + (uint32_t)(g * 3 + k)) % 8), used = 0;
            for (int o = 0; o < FW_MAX_GODS; o++)
                used |= o != g && T->seat[o].deity == d && (T->seat[o].kind == SEAT_PERSON || T->seat[o].kind == SEAT_COMPUTER);
            if (!used) {
                s->deity = (uint8_t)d;
                clash = 0;
            }
        }
        snprintf(s->name, sizeof s->name, "Computer");
    }
}

static void table_changed(void)
{
    /* eight gods on a small world leave the last without a town */
    if (gPg.table.mode == FW_ASCENSION && !gPg.table.started) {
        static int was;
        int n = 0;
        for (int g = 0; g < FW_MAX_GODS; g++) n += gPg.table.seat[g].kind == SEAT_PERSON || gPg.table.seat[g].kind == SEAT_COMPUTER;
        if (n > 4 && was <= 4 && gPg.table.size == SZ_SMALL) gPg.table.size = SZ_MEDIUM;
        was = n;
    }
    deal_gods(&gPg.table);
    if (gNet && fwn_is_host(gNet)) {
        *fwn_table(gNet) = gPg.table;
        fwn_table_changed(gNet);
    }
}

/* the palette and the view for the game that begins */
static void play(void)
{
    int d;
    gSavedAt = gW->tick;
    gSpeed = 1;
    gPlaying = 1;
    gCloseAt = 0;
    gPaused = 0;
    gHaveFile = 0;
    gDirty = 0;
    hide_page();
    reset_view();
    set_title();
    d = gW->pan.god[my_god()].deity;
    if (d && d != D_ALL) {
        gPal.deity = d;
        gPal.tab = TAB_PANTHEON;
        gPal.power = PP_WARD + (d - 1) * 3 + 1;
    } else {
        gPal.tab = TAB_CREATURES;
        gPal.power = P_FOLK;
    }
    /* begin close up, over one's own people */
    if (gW->mode >= FW_ASCENSION) gView.zoom = gPres ? 16 : 12;
    /* begin over one's own people */
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        if (gW->vil[v].alive && gW->vil[v].patron == my_god() + 1) {
            centre_on(gW->vil[v].cx, gW->vil[v].cy);
            break;
        }
    update_menus();
}

/* a word at the start: what this is about, and what to do first */
static void begin_card(void)
{
    gView.brief = 1;
    gBriefUntil = now() + 40;
    gCoachAt = now();
}

static void begin_table(void)
{
    const FwTable *T;
    uint8_t deity[8] = { 0 }, ai[8] = { 0 };
    FwTable *mine = &gPg.table;
    if (mine->mode != FW_SANDBOX && gNet)          /* those who did not come */
        for (int g = 1; g < FW_MAX_GODS; g++)
            if (mine->seat[g].kind == SEAT_OPEN) {
                if (mine->mode == FW_ASCENSION) mine->seat[g].kind = SEAT_COMPUTER, mine->seat[g].level = 1;
            }
    table_changed();
    T = mine;
    EncoreSetCursorID(4);
    memset(gSat, 0, sizeof gSat);
    fw_generate(gW, T->seed, T->size);
    for (int g = 0; g < FW_MAX_GODS; g++) {
        const FwSeat *S = &T->seat[g];
        if (S->kind != SEAT_PERSON && S->kind != SEAT_COMPUTER)
            continue;
        deity[g] = S->deity ? S->deity : (uint8_t)(D_MAREN + g);
        ai[g] = S->kind == SEAT_COMPUTER ? (S->level ? S->level : 1) : 0;
    }
    gW->almighty = T->mode == FW_SANDBOX && T->almighty;
    gSeat = 0;
    fw_match_begin(gW, T->mode, T->rifts, (uint32_t)T->minutes * 600, deity, ai);
    if (gNet) fwn_start(gNet, gW);
    gView.coach = 0;
    play();
    begin_card();
    EncoreSetCursorID(0);
}

static void begin_trial(int t)
{
    leave_game();
    memset(gSat, 0, sizeof gSat);
    gSeat = 0;
    fw_trial_begin(gW, t, gThreads);
    gView.coach = 0;
    play();
    begin_card();
}

/* the first world: small, kind, with Vorr, whose wards combine at once */
static void begin_guide(void)
{
    uint8_t deity[8] = { D_VORR }, ai[8] = { 0 };
    leave_game();
    memset(gSat, 0, sizeof gSat);
    fw_generate(gW, 20261, SZ_SMALL);
    gW->laws &= ~(1u << LAW_DISASTERS | 1u << LAW_PLAGUES | 1u << LAW_OUTLAWS | 1u << LAW_FORSAKEN | 1u << LAW_WAR);
    gSeat = 0;
    fw_match_begin(gW, FW_SANDBOX, RS_OFF, 0, deity, ai);
    play();
    gPal.tab = TAB_CREATURES;
    gPal.power = P_FOLK;
    gView.coach = gStep = 1;
    gView.brief = 0;
    gKept.guided = 1;
    keep();
}

static void leave_game(void)
{
    int seat, host;
    if (!gNet)
        return;
    seat = fwn_player(gNet), host = fwn_is_host(gNet);
    for (int g = 1; host && g < FW_MAX_GODS; g++) {
        /* so that they find their seats again if this world is opened to them another day */
        const FwSeat *s = &fwn_table(gNet)->seat[g];
        gSat[g].token = s->kind == SEAT_PERSON || s->kind == SEAT_AWAY ? fwn_token(gNet, g) : 0;
        snprintf(gSat[g].name, sizeof gSat[g].name, "%s", s->name);
    }
    fwn_close(gNet);
    gNet = NULL;
    gChatSeen = 0;
    gSeat = seat;                          /* the god one was, one stays */
    if (gPlaying && !gW->pan.over && !gW->winner)
        for (int g = 0; g < FW_MAX_GODS; g++) {
            /* and the computer takes the others over */
            FwCommand c;
            if (g == seat || !gW->pan.god[g].joined || gW->pan.god[g].ai) continue;
            memset(&c, 0, sizeof c);
            c.tick = gW->tick, c.op = C_AI, c.x = (int16_t)g, c.y = 2;
            fw_command(gW, &c);
        }
}

static void open_table(void)
{
    char err[160];
    snprintf(gPg.table.game, sizeof gPg.table.game, "%s's game", gKept.name);
    gNet = fwn_host(FW_PORT, &gPg.table, err, sizeof err);
    if (!gNet) net_failed(err);
    else fwn_open_room(gNet);
    gChatSeen = 0;
}

/* a world already begun is opened to others as it is */
static void open_to_others(void)
{
    FwTable *T = &gPg.table;
    memset(T, 0, sizeof *T);
    T->mode = gW->mode;
    T->size = (uint8_t)gW->size;
    T->rifts = gW->pan.rifts;
    T->started = 1;
    for (int g = 0; g < FW_MAX_GODS; g++) {
        const FwPanGod *P = &gW->pan.god[g];
        T->seat[g].kind = g == 0 ? SEAT_PERSON : P->joined ? (P->ai && !gSat[g].token ? SEAT_COMPUTER : SEAT_AWAY) : SEAT_OPEN;
        T->seat[g].deity = P->deity;
        T->seat[g].level = P->ai;
        snprintf(T->seat[g].name, sizeof T->seat[g].name, "%s", g == 0 ? gKept.name : gSat[g].token ? gSat[g].name : P->joined && P->ai ? "Computer" : "");
    }
    open_table();
    for (int g = 1; gNet && g < FW_MAX_GODS; g++) {
        fwn_know(gNet, g, gSat[g].token);
        if (T->seat[g].kind == SEAT_AWAY && gW->mode >= FW_ASCENSION && !gW->pan.god[g].ai) {
            FwCommand c;                   /* until they come, the computer minds their god */
            memset(&c, 0, sizeof c);
            c.op = C_AI, c.x = (int16_t)g, c.y = 2;
            fwn_command(gNet, gW, &c);
        }
    }
    update_menus();
}

static void join_at(const char *address)
{
    char err[160];
    snprintf(gKept.address, sizeof gKept.address, "%s", address);
    keep();
    leave_game();
    EncoreSetCursorID(4);
    gNet = fwn_join(address, FW_PORT, gKept.name, gKept.token, err, sizeof err);
    EncoreSetCursorID(0);
    if (!gNet) {
        show_page(PG_JOIN);
        snprintf(gPg.net, sizeof gPg.net, "%s", err);
        return;
    }
    gChatSeen = 0;
    show_page(PG_TABLE);
}

static void start_typing(int what, const char *from)
{
    gTyping = what;
    snprintf(gType, sizeof gType, "%s", from);
    gTypeLen = (int)strlen(gType);
}

static void typed(void)
{
    int what = gTyping;
    gTyping = 0;
    switch (what) {
    case TY_SAY:
        if (gTypeLen && gNet) fwn_say(gNet, gType, -1, -1);
        break;
    case TY_NAME:
        if (gTypeLen) {
            snprintf(gKept.name, sizeof gKept.name, "%s", gType);
            keep();
            if (!gNet) {
                snprintf(gPg.table.seat[0].name, sizeof gPg.table.seat[0].name, "%s", gKept.name);
            } else if (fwn_is_host(gNet)) {
                snprintf(gPg.table.seat[0].name, sizeof gPg.table.seat[0].name, "%s", gKept.name);
                table_changed();
            }
        }
        break;
    case TY_ADDRESS:
        if (gTypeLen) join_at(gType);
        break;
    case TY_SEED:
        if (gTypeLen) {
            uint64_t v = strtoull(gType, NULL, 10);
            if (!v)
                for (const char *p = gType; *p; p++) v = fw_mix(v ^ (unsigned char)*p);   /* words make a seed too */
            gPg.table.seed = (uint32_t)v;
            table_changed();
        }
        break;
    }
}

/* a key while typing */
static void type_key(char c)
{
    if (c == '\r' || c == 3) typed();
    else if (c == 0x1b) gTyping = 0;
    else if (c == 8) { if (gTypeLen) gType[--gTypeLen] = 0; }
    else if (c >= 32 && c < 127 && gTypeLen < (gTyping == TY_NAME ? 20 : gTyping == TY_ADDRESS ? 60 : 100)) {
        gType[gTypeLen++] = c;
        gType[gTypeLen] = 0;
    }
    if (gPageShown) draw_page(0);
}

static void quit_now(void)
{
    keep_world();
    if (gNet) leave_game();
    sound_close();
    exit(0);
}

/* the file the kept world was saved in, if it is still there */
static int file_again(FSSpec *spec)
{
    char *dir = strchr(gKept.file, ','), *name = dir ? strchr(dir + 1, ',') : NULL;
    unsigned char nm[64];
    FInfo info;
    if (!name || !name[1]) return 0;
    pstr(nm, name + 1);
    return FSMakeFSSpec((short)atoi(gKept.file), (LONGINT)atol(dir + 1), nm, spec) == noErr &&
           FSpGetFInfo(spec, &info) == noErr && info.fdType == FILE_TYPE;
}

static void page_button(int b)
{
    FwTable *T = &gPg.table;
    int host = !gNet || fwn_is_host(gNet), me = my_player();
    static const uint8_t length[5] = { 30, 60, 120, 0, 15 };
    if (gNet) *T = *fwn_table(gNet);
    if (b >= PB_TRIAL && b < PB_TRIAL + FW_TRIALS) {
        gPg.trial = b - PB_TRIAL;
        return;
    }
    if (b >= PB_FOUND && b < PB_FOUND + FW_MAX_FOUND) {
        if (b - PB_FOUND < gPg.nfound) join_at(gPg.found[b - PB_FOUND].address);
        return;
    }
    if (b > PB_GOD && b <= PB_GOD + D_ALL) {
        if (!host) {
            fwn_want(gNet, b - PB_GOD, T->seat[me].ready);
        } else {
            T->seat[0].deity = (uint8_t)(b - PB_GOD);
            table_changed();
        }
        return;
    }
    if (b >= PB_SEAT_GOD && b < PB_SEAT_GOD + FW_MAX_GODS && host) {
        FwSeat *s = &T->seat[b - PB_SEAT_GOD];
        for (int k = 0; k < 8; k++) {
            int used = 0;
            s->deity = (uint8_t)(s->deity % 8 + 1);
            for (int o = 0; o < FW_MAX_GODS; o++)
                used |= &T->seat[o] != s && T->seat[o].deity == s->deity && (T->seat[o].kind == SEAT_PERSON || T->seat[o].kind == SEAT_COMPUTER);
            if (!used) break;
        }
        table_changed();
        return;
    }
    if (b >= PB_LEVEL && b < PB_LEVEL + FW_MAX_GODS && host) {
        FwSeat *s = &T->seat[b - PB_LEVEL];
        if (++s->level > 3) {                        /* past the strongest: an empty seat */
            memset(s, 0, sizeof *s);
            s->kind = SEAT_OPEN;
        }
        table_changed();
        return;
    }
    if (b >= PB_SEAT && b < PB_SEAT + FW_MAX_GODS && host) {
        FwSeat *s = &T->seat[b - PB_SEAT];
        int kind = s->kind == SEAT_OPEN ? SEAT_COMPUTER : s->kind == SEAT_COMPUTER && gNet ? SEAT_CLOSED : SEAT_OPEN;
        memset(s, 0, sizeof *s);
        s->kind = (uint8_t)kind;
        s->level = kind == SEAT_COMPUTER;
        table_changed();
        return;
    }
    switch (b) {
    case PB_GUIDE: if (may_replace()) begin_guide(); break;
    case PB_FREE: lay_table(FW_SANDBOX); show_page(PG_TABLE); break;
    case PB_NIGHT: lay_table(FW_NIGHT); show_page(PG_TABLE); break;
    case PB_MATCH: lay_table(FW_ASCENSION); table_changed(); show_page(PG_TABLE); break;
    case PB_TRIALS: show_page(PG_TRIALS); break;
    case PB_JOIN: gPg.net[0] = 0; show_page(PG_JOIN); break;
    case PB_OPEN: open_dialog(); break;
    case PB_DEEDS: show_page(PG_DEEDS); break;
    case PB_HELP: gPg.help = 0; show_page(PG_HELP); break;
    case PB_HELP_NEXT: gPg.help++; break;
    case PB_BACK:
        if (gNet && gPg.page == PG_CLOSING && fwn_is_host(gNet)) {
            int others = 0;
            for (int g = 1; g < FW_MAX_GODS; g++) others += fwn_table(gNet)->seat[g].kind == SEAT_PERSON;
            if (others && EncoreAsk("\pLeave the network game?", "\pIt ends for the others as well. For another round with the same people there is Once More.", "\pLeave", "\p", "\pStay") != 1) break;
        }
        leave_game();
        show_page(PG_TITLE);
        break;
    case PB_CONTINUE:
        if (!gPlaying) {
            long n = 0;
            uint8_t *buf = keep_read("Grace & Dread World", &n);
            if (buf && world_from(buf, (size_t)n)) {
                gView.coach = gView.brief = 0;
                play();
                if (file_again(&gFile)) gHaveFile = 1, set_title();
            } else {
                /* it is put aside, not written over by the next */
                FSSpec bad;
                gPg.can_continue = 0;
                if (kept_file("Grace & Dread World (damaged)", &bad) == noErr) FSpDelete(&bad);
                if (kept_file("Grace & Dread World", &bad) == noErr) FSpRename(&bad, "\pGrace & Dread World (damaged)");
                EncoreAlert(0, "\pThe world that was kept could not be opened.", "\pIt was put aside in the Preferences folder. A world you saved yourself is not affected.");
            }
            free(buf);
        } else {
            hide_page();
        }
        break;
    case PB_BEGIN:
        if (gPg.page == PG_TRIALS) { if (may_replace()) begin_trial(gPg.trial); }
        else if (host && T->seat[0].deity && may_replace()) begin_table();
        break;
    case PB_READY: if (gNet) fwn_want(gNet, T->seat[me].deity, !T->seat[me].ready); break;
    case PB_SIZE: T->size = (uint8_t)((T->size + 1) % SZ_COUNT); table_changed(); break;
    case PB_RIFTS: T->rifts = (uint8_t)((T->rifts + 1) % RS_COUNT); table_changed(); break;
    case PB_ALMIGHTY: T->almighty = !T->almighty; table_changed(); break;
    case PB_MINUTES:
        if (T->mode == FW_NIGHT) {
            T->minutes = (uint8_t)(T->minutes == 0 ? 40 : T->minutes == 40 ? 10 : 0);   /* ten nights, twenty, five */
        } else {
            int k = 0;
            while (k < 5 && length[k] != T->minutes) k++;
            T->minutes = length[(k + 1) % 5];
        }
        table_changed();
        break;
    case PB_SEED: start_typing(TY_SEED, ""); break;
    case PB_HOST: open_table(); update_menus(); break;
    case PB_CHAT: start_typing(TY_SAY, ""); break;
    case PB_NAME: start_typing(TY_NAME, gKept.name); break;
    case PB_CODE:
        if (gPg.code[0]) {
            /* an invitation, for any chat: the link opens the game with the code */
            char bare[8], link[120], t[240];
            if (rm_code(gPg.code, bare) && rm_link(bare, link, sizeof link))
                snprintf(t, sizeof t, "Join my game of Grace & Dread: %s (code %s)", link, gPg.code);
            else
                snprintf(t, sizeof t, "%s", gPg.code);
            if (ZeroScrap() == noErr && PutScrap((LONGINT)strlen(t), 'TEXT', (Ptr)(void *)t) == noErr) gCopiedAt = now();
        }
        break;
    case PB_ADDRESS: start_typing(TY_ADDRESS, gKept.address); break;
    case PB_KEEP_PLAYING:
        if (!gPlaying) break;
        if (host && (gW->winner || gW->pan.over)) {
            FwCommand c;                       /* it goes on as Free Play, and listens again */
            memset(&c, 0, sizeof c);
            c.op = C_KEEP_ON;
            send(&c);
            gWinnerShown = 0;
        }
        hide_page();
        break;
    case PB_AGAIN:
        if (gW->mode == FW_TRIAL) {
            begin_trial(gW->pan.trial - 1);
        } else if (host) {
            /* the same table, another world */
            T->seed = new_seed();
            T->started = 0;
            for (int g = 0; g < FW_MAX_GODS; g++) {
                if (T->seat[g].kind == SEAT_AWAY) memset(&T->seat[g], 0, sizeof T->seat[g]);
                T->seat[g].ready = 0;
            }
            if (!T->seat[0].kind) lay_table(gW->mode);
            table_changed();
            show_page(PG_TABLE);
        }
        break;
    }
}

/* a pop-up menu under the mouse; the item chosen, from 0, or -1 */
static int pop_up(const char *const *what, int n, int now_at)
{
    MenuHandle m = NewMenu(200, "\p");
    Point p;
    long got;
    unsigned char t[64];
    for (int i = 0; i < n; i++) {
        AppendMenu(m, "\px");
        pstr(t, what[i]);
        SetMenuItemText(m, (short)(i + 1), t);
    }
    if (now_at >= 0) CheckItem(m, (short)(now_at + 1), true);
    InsertMenu(m, -1);
    EncoreGetMouseInWindow(gPageWin, &p);
    SetPortWindowPort(gPageWin);
    LocalToGlobal(&p);
    fwn_busy(gNet, 1);
    got = PopUpMenuSelect(m, (short)(p.v - 8), (short)(p.h - 30), (short)(now_at + 1));
    fwn_busy(gNet, 0);
    DeleteMenu(200);
    DisposeMenu(m);
    return got >> 16 ? (int)(got & 0xffff) - 1 : -1;
}

/* the world's terms at the table are chosen from menus; 1 if this was one */
static int table_menu(int b)
{
    static const char *const sizes[] = { "Small", "Medium", "Large", "Huge" }, *const rifts[] = { "Off", "Rare", "Nightly", "Relentless" };
    static const char *const nights[] = { "Five nights", "Ten nights", "Twenty nights" }, *const evo[] = { "Earned by use", "All free" };
    static const char *const lengths[] = { "15 minutes", "30 minutes", "60 minutes", "120 minutes", "No end" };
    static const uint8_t len[] = { 15, 30, 60, 120, 0 }, nlen[] = { 10, 0, 40 };
    FwTable *T = &gPg.table;
    int k, at = 0;
    if ((gNet && !fwn_is_host(gNet)) || (b != PB_SIZE && b != PB_RIFTS && b != PB_MINUTES && b != PB_ALMIGHTY)) return 0;
    if (gNet) *T = *fwn_table(gNet);
    if (b == PB_SIZE) { if ((k = pop_up(sizes, 4, T->size)) >= 0) T->size = (uint8_t)k; }
    else if (b == PB_RIFTS) { if ((k = pop_up(rifts, 4, T->rifts)) >= 0) T->rifts = (uint8_t)k; }
    else if (b == PB_ALMIGHTY) { if ((k = pop_up(evo, 2, T->almighty != 0)) >= 0) T->almighty = (uint8_t)k; }
    else if (T->mode == FW_NIGHT) {
        while (at < 3 && nlen[at] != T->minutes) at++;
        if ((k = pop_up(nights, 3, at < 3 ? at : -1)) >= 0) T->minutes = nlen[k];
    } else {
        while (at < 5 && len[at] != T->minutes) at++;
        if ((k = pop_up(lengths, 5, at < 5 ? at : -1)) >= 0) T->minutes = len[k];
    }
    table_changed();
    draw_page(0);
    return 1;
}

static void click_page(void)
{
    Point p;
    int b;
    EncoreGetMouseInWindow(gPageWin, &p);
    b = fw_page_hit(p.h, p.v);
    if (!b || table_menu(b))
        return;
    /* pressed while the mouse is on it; it acts when the button comes up there */
    gPg.down = gPg.hover = b;
    while (Button()) {
        EncoreGetMouseInWindow(gPageWin, &p);
        gPg.hover = fw_page_hit(p.h, p.v);
        draw_page(0);
        if (gNet) fwn_poll(gNet, gW);
        usleep(15000);
    }
    b = gPg.hover == gPg.down ? gPg.down : 0;
    gPg.down = 0;
    if (b) page_button(b);
    draw_page(0);
}

/* ----------------------------------------------------------- commands */

static void kingdom_command(int op)
{
    FwCommand c;
    memset(&c, 0, sizeof c);
    c.op = (uint8_t)op;
    c.x = (int16_t)gKingSel[0];
    c.y = (int16_t)gKingSel[1];
    send(&c);
}

static void type_key(char c);
/* text from the Clipboard into what is being typed */
static void paste(void)
{
    char t[300], code[8];
    LONGINT off = 0, n;
    Handle h = NewHandle(0);
    if (!h) return;
    n = GetScrap(h, 0x54455854u /* 'TEXT' */, &off);
    if (n > 0) {
        n = EncoreGetHandleData(h, 0, t, n < (LONGINT)sizeof t ? n : (LONGINT)sizeof t - 1);
        t[n > 0 ? n : 0] = 0;
        if (gTyping == TY_ADDRESS && rm_code(t, code)) {        /* a whole invitation: its code is enough */
            n = snprintf(t, sizeof t, "%.3s-%.3s", code, code + 3);
            gTypeLen = gType[0] = 0;
        }
        for (long i = 0; i < n && gTyping; i++)
            if (t[i] >= 32) type_key(t[i]);
    }
    DisposeHandle(h);
}

#ifdef FW_DESK
/* a friend's link was opened: to that table, or, in the middle of a world,
   to the page where Return does it */
static void invited(void)
{
    char link[200], code[8];
    while (EncoreNextInvitation(link, sizeof link)) {
        if (!rm_code(link, code)) continue;
        snprintf(gType, sizeof gType, "%.3s-%.3s", code, code + 3);
        if (!gPlaying && !gNet) {
            join_at(gType);
        } else {
            char at[12];
            snprintf(at, sizeof at, "%s", gType);
            show_page(PG_JOIN);
            start_typing(TY_ADDRESS, at);
        }
        if (gPageShown) draw_page(0);
    }
}
#endif

static void do_menu(long choice)
{
    short menu = (short)(choice >> 16), item = (short)choice;
    switch (menu) {
    case mApple:
        if (item == iAbout)
            about();
        else if (item == iHowTo)
            gPg.help = 0, gPg.can_continue = gPlaying, show_page(PG_HELP);
        else {
            Str255 da;
            GetMenuItemText(gMenus[0], item, da);
            OpenDeskAcc(da);
        }
        break;
    case mFile:
        switch (item) {
        case iNew: gPg.can_continue = gPlaying; show_page(PG_TITLE); break;
        case iOpen: open_dialog(); break;
        case iClose: {
            WindowPtr f = FrontWindow();           /* the world itself stays: Quit is for that */
            if (f == gPageWin && gPlaying) hide_page();
            else if (f && f != gWin && f != gPageWin) HideWindow(f);
            break;
        }
        case iSave: if (gHaveFile) save_to(&gFile); else save_as(); break;
        case iSaveAs: save_as(); break;
        case iOthers: open_to_others(); break;
        case iJoin: gPg.can_continue = gPlaying; show_page(PG_JOIN); break;
        case iLeave: leave_game(); break;
        case iQuit:
            quit_now();
        }
        break;
    case mWorld:
        if (gNet && !fwn_is_host(gNet) && item <= iFastest)
            break;                       /* the host sets the pace */
        if (item == iPause) gPaused = !gPaused;
        else if (item >= iSlow && item <= iFastest) gSpeed = item - iSlow, gPaused = 0;
        else if (item == iZoomIn) zoom(1);
        else if (item == iZoomOut) zoom(-1);
        else if (item >= iOvNone && item <= iOvPlague) gView.overlay = item - iOvNone;
        else if (item == iMinimap) gView.minimap = !gView.minimap;
        else if (item == iNight) gView.no_night = !gView.no_night;
        else if (item == iNames) gView.no_names = !gView.no_names;
        else if (item == iSounds) {
            gKept.quiet = !gKept.quiet;
            sound_off(gKept.quiet);
            if (gKept.quiet) gListen = 0;
            else sound_play(SN_TALK, 200, 0, now());
            keep();
        } else if (item == iBeds) {
            gKept.nobeds = !gKept.nobeds;
            keep();
        } else if (item >= iMusicOff && item <= iMusicFull) {
            gKept.music = (uint8_t)(item - iMusicOff);
            music_volume(kMusic[gKept.music]);
            gMusicAnew = 1;
            keep();
        } else if (item == iSide) {
            gKept.side = !gKept.side;
            keep();
            snprintf(gInfo, sizeof gInfo, "%s", gKept.side == gSide ? "" : gKept.side ? "The palette will be at the side when the game is opened again."
                                                                                     : "The tray will be along the bottom when the game is opened again.");
        } else if (item == iListen) {
            gListen = !gListen;
            snprintf(gInfo, sizeof gInfo, "%s", gListen ? "Something beats, a long way down." : "");
        }
        break;
    case mGods:
        if (item == iEvolution) show_evolution();
        else if (item == iChronicle) {
            open_window(&gChronWin, CHRON_W, CHRON_H, 30, 60, "Chronicle");
            draw_chronicle();
        } else if (item == iKingdoms) {
            open_window(&gKingWin, KING_W, KING_H, 60, 90, "Kingdoms");
            draw_kingdoms();
        } else if (item == iInspector) show_inspector();
        else if (item == iHistory) show_history();
        else if (item == iLaws) show_laws();
        else if (item == iWar) kingdom_command(C_WAR);
        else if (item == iPeace) kingdom_command(C_PEACE);
        else if (item == iTasks) gView.no_hud = !gView.no_hud;
        else if (item == iTalk) start_typing(TY_SAY, "");
        else if (item == iStandings) show_page(PG_CLOSING);
        else if (item == iGuide) gView.coach = gStep, gCoachAt = now();
        else if (item == iAddGod || item == iGodsGo) {
            /* one more of the eight that is not here yet; or all of them away */
            for (int g = 1, done = 0; g < FW_MAX_GODS && !done; g++) {
                FwCommand c;
                memset(&c, 0, sizeof c);
                c.op = C_AI;
                c.x = (int16_t)g;
                if (item == iGodsGo) {
                    if (gW->pan.god[g].ai) send(&c);
                } else if (!gW->pan.god[g].joined || (!gW->pan.god[g].ai && !gNet)) {
                    int d = 0;
                    for (int k = D_MAREN; k < D_ALL && !d; k++) {
                        d = k;
                        for (int o = 0; o < FW_MAX_GODS; o++) if (gW->pan.god[o].joined && gW->pan.god[o].deity == k) d = 0;
                    }
                    c.power = (uint8_t)(d ? d : D_PIM);
                    c.y = 2;
                    send(&c);
                    done = 1;
                }
            }
        }
        break;
    case mBrush:
        gPal.brush = item - 1;
        break;
    case mEdit:
        if (item == iPaste) paste();
        break;
    }
    gToolbarDirty = 1;
    HiliteMenu(0);
    update_menus();
}

/* -------------------------------------------------------------- input */

/* a point of the world window in the map view's pixels (the surface's,
   at the screen's resolution, when there is one) */
static void to_view(Point p, int *vx, int *vy)
{
    if (gPres) {
        *vx = (p.h - side_w()) * gView.w / gMacMapW;
        *vy = p.v * gView.h / gMacMapH;
    } else {
        *vx = p.h;
        *vy = p.v;
    }
}

/* the tile under a point in the world window */
static int map_point(Point p, int *tx, int *ty)
{
    int vx, vy, x, y;
    if (p.h < side_w() || p.v >= map_h())
        return 0;
    to_view(p, &vx, &vy);
    x = vx - gView.x;
    y = vy - gView.y;
    if (x < 0 || y < 0 || x >= gView.w || y >= gView.h)
        return 0;
    *tx = gView.cam_x + x / gView.zoom;
    *ty = gView.cam_y + y / gView.zoom;
    return fw_in(gW, *tx, *ty);
}

static void use_power(int tx, int ty, int option)
{
    FwCommand c;
    if (gPal.power == P_INSPECT) {
        FwSelection s;
        fw_describe(gW, tx, ty, gInfo, sizeof gInfo);
        if (fw_select_at(gW, tx, ty, &s))
            select_thing(&s);
        return;
    }
    if (gW->winner)
        return;
    if (gPal.power >= PP_FIRST) {
        int p = gPal.power, god = my_god(), total, rest = pv_rest(gW, god, p, &total);
        memset(&c, 0, sizeof c);
        c.x = (int16_t)tx;
        c.y = (int16_t)ty;
        if (p > PP_WARD && p < PP_WARD + WD_COUNT) {
            int why = fw_may_ward(gW, god, p - PP_WARD, tx, ty);
            c.op = C_WARD;
            c.power = (uint8_t)(p - PP_WARD);
            if (why) {
                snprintf(gInfo, sizeof gInfo, "%s.", fw_ward_why[why]);
                hear_no(now());
                return;
            }
        } else if (p > PP_SIGN && p < PP_SIGN + D_ALL) {
            c.op = C_SIGN;
            c.power = (uint8_t)(p - PP_SIGN);
            if (rest) {
                snprintf(gInfo, sizeof gInfo, "%s is resting: %d seconds more.", fw_deities[p - PP_SIGN].sign, rest / kTicksPerSecond[gSpeed] + 1);
                hear_no(now());
                return;
            }
        } else if (p == PP_UP || p == PP_SELL) {
            c.op = p == PP_UP ? C_WARD_UP : C_WARD_SELL;
        } else if (p >= PP_REMEMBER && p < PP_REMEMBER + RM_COUNT) {
            c.op = C_REMEMBER;
            c.power = (uint8_t)(p - PP_REMEMBER);
        } else if (p == PP_WONDER) {
            int why = fw_may_wonder(gW, god, tx, ty);
            c.op = C_WONDER;
            if (why) {
                snprintf(gInfo, sizeof gInfo, "%s.", fw_wonder_why[why]);
                hear_no(now());
                return;
            }
        } else if (p == PP_CRACK) {
            c.op = C_CRACK;
        } else {
            return;
        }
        send(&c);
        return;
    }
    if (gPal.power == P_ARMAGEDDON && gW->mode >= FW_ASCENSION && !fw_last_act(gW)) {
        snprintf(gInfo, sizeof gInfo, "Not before the last act of a match.");
        hear_no(now());
        return;
    }
    if (gPal.power >= P_FOLK && gPal.power <= P_SQUIRREL && !fw_walkable(gW, tx, ty, K_FOLK + (gPal.power - P_FOLK))) {
        static double said;
        char t[80];
        int kind = K_FOLK + (gPal.power - P_FOLK), wet = kind == K_MER || kind == K_FISH;
        snprintf(t, sizeof t, "%s cannot live there: %s.", FW_IS_PERSON(kind) ? "They" : "It", wet ? "they need water" : "find dry, open ground");
        snprintf(gInfo, sizeof gInfo, "%s", t);
        if (now() - said > 3) fw_render_say("", t, 0xffb060, -1, -1), said = now(), hear_no(said);
        return;
    }
    memset(&c, 0, sizeof c);
    c.op = C_POWER;
    c.power = (uint8_t)gPal.power;
    c.brush = (uint8_t)gPal.brush;
    c.x = (int16_t)tx;
    c.y = (int16_t)ty;
    /* the Titan, once there is one, is led rather than made again;
       Option-click and it stomps */
    if (gPal.power == P_TITAN && gW->titan && fw_find(gW, gW->titan))
        c.op = option ? C_TITAN_STOMP : C_TITAN_MOVE;
    /* the magnet: pick up, then put down */
    if (gPal.power == P_MAGNET && gW->ncarried)
        c.op = C_MAGNET_DROP;
    {
        int rest = fw_power_ready(gW, my_god(), gPal.power);
        if (rest && c.op == C_POWER) {
            snprintf(gInfo, sizeof gInfo, "%s is resting: %d seconds more.", fw_power_names[gPal.power],
                     rest / kTicksPerSecond[gSpeed] + 1);
            return;
        }
    }
    send(&c);
}

/* powers that act once a click, not while the button is held */
static int one_click(int p)
{
    return p >= PP_FIRST || p == P_METEOR || p == P_SUNFALL || p == P_LIGHTNING || p == P_VOLCANO || p == P_EARTHQUAKE ||
           p == P_TORNADO || p == P_MAGNET || p == P_ANOINT || p == P_BEACON || p == P_ARMAGEDDON ||
           (p >= P_FOLK && p <= P_PHOENIX);
}

static void key(char c, int cmd)
{
    if (cmd) {
        long m = MenuKey(c);
        if (m >> 16)
            do_menu(m);
        return;
    }
    if (gTyping) {
        type_key(c);
        return;
    }
    if (gTitle && gPg.page == PG_TITLE) {
        /* up and down through the menu, and Return */
        static const int order[] = { PB_CONTINUE, PB_GUIDE, PB_MATCH, PB_NIGHT, PB_FREE, PB_TRIALS, PB_JOIN, PB_OPEN, PB_DEEDS, PB_HELP };
        const int n = (int)(sizeof order / sizeof order[0]), first = gPg.can_continue ? 0 : 1;
        int k = first - 1;
        for (int i = first; i < n; i++) if (order[i] == gPg.hover) k = i;
        if (c == 0x1f || c == 0x1d || c == '\t') k = k + 1 >= n ? first : k + 1;
        else if (c == 0x1e || c == 0x1c) k = k <= first ? n - 1 : k - 1;
        else if ((c == '\r' || c == 3) && gPg.hover) { sound_play(SN_WARD, 90, 0, now()); page_button(gPg.hover); return; }
        else if (c == 0x1b && gPlaying) { hide_page(); return; }
        else return;
        gPg.hover = order[k];
        sound_play(SN_TICK, 160, 0, now());
        return;
    }
    if (gTitle) {
        SelectWindow(gPageWin);
        if (FrontWindow() != gPageWin) return;
    }
    if (gPageShown && FrontWindow() == gPageWin) {
        if ((c == '\r' || c == 3) && gPg.page == PG_TABLE) page_button(gNet && !fwn_is_host(gNet) ? PB_READY : PB_BEGIN);
        else if ((c == '\r' || c == 3) && gPg.page == PG_TRIALS) page_button(PB_BEGIN);
        else if ((c == '\r' || c == 3) && gPg.page == PG_CLOSING) page_button(PB_KEEP_PLAYING);
        else if ((c == '\r' || c == 3) && gPg.page == PG_HELP) page_button(PB_HELP_NEXT);
        else if (c == 0x1b && gPlaying && !gNet) hide_page();
        else if (c == 0x1b) page_button(PB_BACK);
        else if (gPg.page == PG_HELP && c == ' ') page_button(PB_HELP_NEXT);
        return;
    }
    switch (c) {
    case 0x1b: if (gTray.town >= 0) open_town(-1); else gView.brief = 0; break;
    case 't': case 'T': if (gNet) start_typing(TY_SAY, ""); break;
    case 'h': case 'H': gView.no_hud = !gView.no_hud; break;
    case ' ': if (!(gNet && !fwn_is_host(gNet))) gPaused = !gPaused; break;
    case 0x1c: gView.cam_x -= 64 / gView.zoom + 2; gFollow = 0; break;   /* arrows */
    case 0x1d: gView.cam_x += 64 / gView.zoom + 2; gFollow = 0; break;
    case 0x1e: gView.cam_y -= 64 / gView.zoom + 2; gFollow = 0; break;
    case 0x1f: gView.cam_y += 64 / gView.zoom + 2; gFollow = 0; break;
    case 'i': case 'I': gPal.power = P_INSPECT; gPal.tab = TAB_DIVINE; break;
    case '=': case '+': zoom(1); break;
    case '-': zoom(-1); break;
    case '1': case '2': case '3': case '4': gPal.brush = c - '1'; break;
    case '\t': gPal.tab = (gPal.tab + 1) % TAB_COUNT; break;
    case 'k': case 'K': gView.overlay = gView.overlay == OV_KINGDOMS ? OV_NONE : OV_KINGDOMS; break;
    case 'f': case 'F': gView.overlay = gView.overlay == OV_FAITH ? OV_NONE : OV_FAITH; break;
    case 'l': case 'L': gView.overlay = gView.overlay == OV_PLAGUE ? OV_NONE : OV_PLAGUE; break;
    case 'm': case 'M': gView.minimap = !gView.minimap; break;
    }
    clamp_camera();
    gToolbarDirty = 1;
    update_menus();
}

static int title_point(void)
{
    Point p;
    int w = gCW, h = gCH;
    EncoreGetMouseInWindow(gWin, &p);
    if (gPres) present_size(gPres, &w, &h);
    return p.h < 0 || p.v < 0 || p.h >= gCW || p.v >= gCH ? 0 : fw_title_hit(p.h * w / gCW, p.v * h / gCH);
}

static void hover(void)
{
    Point p;
    int pw = -1, br, tab, hit;
    if (gTitle && gPg.page == PG_TITLE) {
        static Point was;
        int over = title_point();
        EncoreGetMouseInWindow(gWin, &p);
        if (p.h != was.h || p.v != was.v) {
            /* the mouse decides again when it moves */
            if (over && over != gPg.hover) sound_play(SN_TICK, 120, 0, now());
            gPg.hover = over, was = p;
        }
        return;
    }
    if (gPageShown && FrontWindow() == gPageWin) {
        EncoreGetMouseInWindow(gPageWin, &p);
        gPg.hover = fw_page_hit(p.h, p.v);
        return;
    }
    if (FrontWindow() == gEvoWin && gEvoWin) {
        int f, t, b;
        EncoreGetMouseInWindow(gEvoWin, &p);
        if (fw_evolution_hit(p.h, p.v, &f, &t, &b)) {
            gEvoHover[0] = f;
            gEvoHover[1] = t;
            gEvoHover[2] = b;
        } else {
            gEvoHover[0] = -1;
        }
        return;
    }
    if (FrontWindow() == gLawWin && gLawWin) {
        int l;
        EncoreGetMouseInWindow(gLawWin, &p);
        l = p.h >= 0 && p.h < FW_LAWS_W ? fw_laws_hit(p.h, p.v) : 0;
        if (l != gLawHover) {
            gLawHover = l;
            draw_laws(0);
        }
        return;
    }
    EncoreGetMouseInWindow(gWin, &p);
    if (!gSide) {
        /* over the tray: what a button is for; over the map: a town's card */
        int arg = 0, what = p.v >= map_h() && p.v < gCH - STATUS_H ? fw_tray_hit(gW, my_god(), &gPal, &gTray, gCW, p.h, p.v - map_h(), &arg) : 0;
        int card = 0, vx, vy;
        if (what != gTray.hover_what || arg != gTray.hover_arg) {
            const char *tip = what == TR_TAB ? fw_tab_names[arg] : fw_tray_tip(what, arg);
            gTray.hover_what = what, gTray.hover_arg = arg;
            if (what != TR_POWER) snprintf(gInfo, sizeof gInfo, "%s", tip);
            gToolbarDirty = 1;
        }
        if (what == TR_POWER) pw = arg;
        hit = what == TR_POWER;
        if (p.v >= 0 && p.v < map_h() && p.h >= 0 && p.h < gCW && gPlaying && !Button()) {
            to_view(p, &vx, &vy);
            card = fw_plate_hit(vx, vy);
            gView.card_x = vx, gView.card_y = vy;
        }
        gView.card = card;
    } else {
        hit = p.h >= 0 && p.h < FW_TOOLBAR_W && p.v >= 0 && p.v < gCH - STATUS_H &&
              fw_toolbar_hit(gW, my_god(), &gPal, gCH - STATUS_H, p.h, p.v, &pw, &br, &tab) == 1;
    }
    if (hit) {
        if (pw != gPal.hover && pw >= PP_FIRST) {
            snprintf(gInfo, sizeof gInfo, "%s", fw_pal_name(gW, my_god(), pw));
        } else if (pw != gPal.hover) {
            int rest = fw_power_ready(gW, my_god(), pw), fam = fw_family_of(pw);
            if (rest)
                snprintf(gInfo, sizeof gInfo, "%s (resting)", fw_power_names[pw]);
            else if (fam != FAM_NONE)
                snprintf(gInfo, sizeof gInfo, "%s - %s powers, mastery %u", fw_power_names[pw], fw_family_names[fam],
                         gW->god[my_god()].mastery[fam]);
            else
                snprintf(gInfo, sizeof gInfo, "%s", fw_power_names[pw]);
        }
        if (pw != gPal.hover)
            gToolbarDirty = 1;
        gPal.hover = pw;
    } else {
        if (gPal.hover >= 0) {
            gInfo[0] = 0;
            gToolbarDirty = 1;
        }
        gPal.hover = -1;
    }
}

static void click_world(EventRecord *ev, int *painting, int *last_tx, int *last_ty)
{
    Point p;
    int tx, ty, pw = gPal.power, br = gPal.brush, tab = gPal.tab, hit;
    if (gTitle) {
        int b = title_point();
        if (gPg.page != PG_TITLE) {
            if (gPageWin) SelectWindow(gPageWin);
            return;
        }
        if (!b) return;
        gPg.down = gPg.hover = b;
        for (uint32_t f = 1; Button(); f++) {
            gPg.hover = title_point() == b ? b : 0;
            draw_title(f);
            if (gNet) fwn_poll(gNet, gW);
            music_tick(now());
            usleep(12000);
        }
        gPg.down = 0;
        if (gPg.hover == b) sound_play(SN_WARD, 90, 0, now()), page_button(b);
        return;
    }
    EncoreGetMouseInWindow(gWin, &p);
    if (!gSide && p.v >= map_h()) {
        int arg = 0, what = p.v < gCH - STATUS_H ? fw_tray_hit(gW, my_god(), &gPal, &gTray, gCW, p.h, p.v - map_h(), &arg) : 0;
        int can_pace = !gNet || fwn_is_host(gNet);           /* the host sets the pace */
        hit = 0;
        switch (what) {
        case TR_POWER: hit = 1, pw = arg; break;
        case TR_BRUSH: hit = 2, br = arg; break;
        case TR_TAB: hit = 3, tab = arg; break;
        case TR_EVOLUTION: hit = 4; break;
        case TR_PAUSE:
        case TR_SPEED:
            if (!can_pace) snprintf(gInfo, sizeof gInfo, "The host sets the pace for everyone.");
            else if (what == TR_PAUSE) gPaused = !gPaused;
            else gSpeed = arg, gPaused = 0;
            break;
        case TR_ZOOM: zoom(arg); break;
        case TR_OVERLAY: gView.overlay = gView.overlay == arg ? OV_NONE : arg; break;
        case TR_WINDOW:
            if (arg == 0) open_window(&gChronWin, CHRON_W, CHRON_H, 30, 60, "Chronicle"), draw_chronicle();
            else if (arg == 1) open_window(&gKingWin, KING_W, KING_H, 60, 90, "Kingdoms"), draw_kingdoms();
            else if (arg == 2) show_history();
            else show_laws();
            break;
        case TR_CLOSE: open_town(-1); break;
        case TR_TOWN:
            if (gTray.town < 0) break;
            if (arg == 0) {
                gFollow = 0;
                centre_on(gW->vil[gTray.town].cx, gW->vil[gTray.town].cy);
            } else {
                gSel.kind = arg == 1 ? SEL_KINGDOM : SEL_TOWN;
                gSel.index = arg == 1 ? gW->vil[gTray.town].kingdom - 1 : gTray.town;
                if (gSel.index >= 0) show_inspector();
            }
            break;
        }
    } else if (p.h < side_w()) {
        hit = fw_toolbar_hit(gW, my_god(), &gPal, gCH - STATUS_H, p.h, p.v, &pw, &br, &tab);
    } else {
        hit = -1;
    }
    if (hit >= 0) {
        if (hit == 1) {
            if (pw >= PP_DEITY && pw < PP_REMEMBER) {
                gPal.deity = pw - PP_DEITY;          /* all the gods: this one's powers */
                gPal.power = PP_SIGN + gPal.deity;
            } else {
                gPal.power = pw;
            }
            snprintf(gInfo, sizeof gInfo, "%s", fw_pal_name(gW, my_god(), pw));
        } else if (hit == 2) {
            gPal.brush = br;
        } else if (hit == 3) {
            gPal.tab = tab;
        } else if (hit == 4) {
            show_evolution();
        }
        gToolbarDirty = 1;
        update_menus();
        return;
    }
    {
        int vx, vy;
        to_view(p, &vx, &vy);
        if (p.v < map_h() && fw_toast_hit(&gView, vx, vy, &tx, &ty)) {
            gFollow = 0;
            centre_on(tx, ty);
            return;
        }
        if (p.v < map_h() && fw_minimap_hit(gW, &gView, vx, vy, &tx, &ty)) {
            gFollow = 0;
            centre_on(tx, ty);
            return;
        }
    }
    {
        int vx, vy, gx = 0, gy = 0, h;
        FwCommand c;
        to_view(p, &vx, &vy);
        h = p.v < map_h() ? fw_hud_hit(gW, &gView, vx, vy, &gx, &gy) : 0;
        memset(&c, 0, sizeof c);
        c.x = (int16_t)(gView.hud_god - 1);
        switch (h) {
        case 1: gFollow = 0; centre_on(gx, gy); return;
        case 2: gView.no_hud = !gView.no_hud; update_menus(); return;
        case 3:                                  /* the button of the guide, or of the card at the start */
            if (now() - gCoachAt < 0.6) return;      /* the second half of a double click */
            if (gView.brief) gView.brief = 0;
            else if (gView.coach == 2) gView.coach = gStep = 3, gCoachAt = now();
            else gView.coach = 0;
            update_menus();
            return;
        case 5: if (now() - gCoachAt > 0.6) gStep = gView.coach, gView.coach = 0, update_menus(); return;       /* skip */
        case 6: return;                          /* the panel itself */
        case 4: gView.hud_god = gView.hud_god == gx + 1 ? 0 : gx + 1; return;
        case HB_PACT: c.op = C_PACT; send(&c); return;
        case HB_BREAK: c.op = C_BREAK; send(&c); return;
        case HB_GIFT:
            if (gW->god[my_god()].grace < 50) {
                snprintf(gInfo, sizeof gInfo, "You have less than 50 Grace to give.");
                fw_render_say("", gInfo, 0xffb060, -1, -1);
                hear_no(now());
                return;
            }
            c.op = C_GIFT; c.y = 50; send(&c); return;
        case HB_LEVEL:
            c.op = C_AI;
            c.y = (int16_t)(gW->pan.god[gView.hud_god - 1].ai % 3 + 1);
            send(&c);
            return;
        case HB_HOME:
            for (int v = 0, best = 0; v < FW_MAX_VILLAGES; v++)
                if (gW->vil[v].alive && gW->vil[v].patron == gView.hud_god && gW->vil[v].pop > best) {
                    best = gW->vil[v].pop;
                    centre_on(gW->vil[v].cx, gW->vil[v].cy);
                }
            gFollow = 0;
            return;
        }
    }
    if (!gSide) {
        /* a town's plate: its page */
        int vx, vy, town;
        to_view(p, &vx, &vy);
        /* with a power in hand that is painted or thrown, the plate is not in its way */
        if (p.v < map_h() && (town = fw_plate_hit(vx, vy)) && (gPal.power == P_INSPECT || gPal.power >= PP_FIRST || (gPal.power >= P_FOLK && gPal.power <= P_SQUIRREL))) {
            open_town(gTray.town == town - 1 ? -1 : town - 1);
            return;
        }
    }
    if (!map_point(p, &tx, &ty))
        return;
    /* Option-click in a network game: a mark for the others to see (the Titan's stomp keeps its own) */
    if (gNet && (ev->modifiers & optionKey) && !(gPal.power == P_TITAN && gW->titan)) {
        char t[80];
        int v = fw_ctile(gW, tx, ty)->village;
        snprintf(t, sizeof t, v ? "look here, by %s" : "look here", v ? gW->vil[v - 1].name : "");
        fwn_say(gNet, t, tx, ty);
        return;
    }
    if (ev->modifiers & cmdKey) {
        /* Command-drag moves the map */
        Point q = p;
        gFollow = 0;
        while (Button()) {
            Point m;
            int vx0, vy0, vx1, vy1, dx, dy;
            EncoreGetMouseInWindow(gWin, &m);
            to_view(q, &vx0, &vy0);
            to_view(m, &vx1, &vy1);
            dx = (vx1 - vx0) / gView.zoom;
            dy = (vy1 - vy0) / gView.zoom;
            gView.cam_x -= dx;
            gView.cam_y -= dy;
            if (dx) q.h = m.h;
            if (dy) q.v = m.v;
            clamp_camera();
            draw_world(0);
        }
        return;
    }
    gInfo[0] = 0;
    use_power(tx, ty, (ev->modifiers & optionKey) != 0);
    *painting = !one_click(gPal.power) && gPal.power != P_INSPECT;
    *last_tx = tx;
    *last_ty = ty;
}

static void click_evolution(void)
{
    Point p;
    int f, t, b;
    EncoreGetMouseInWindow(gEvoWin, &p);
    if (!fw_evolution_hit(p.h, p.v, &f, &t, &b))
        return;
    if (fw_can_evolve(gW, my_god(), f, t, b) == EVO_OK) {
        FwCommand c;
        memset(&c, 0, sizeof c);
        c.op = C_EVOLVE;
        c.power = (uint8_t)f;
        c.x = (int16_t)t;
        c.y = (int16_t)b;
        c.x2 = (int16_t)(gView.cam_x + gView.w / gView.zoom / 2);   /* where the god looks: the effect shows there */
        c.y2 = (int16_t)(gView.cam_y + gView.h / gView.zoom / 2);
        send(&c);
    }
}

static void click_inspector(void)
{
    Point p;
    FwSelection s;
    memset(&s, 0, sizeof s);
    EncoreGetMouseInWindow(gInsWin, &p);
    switch (fw_inspect_hit(gW, &gSel, p.h, p.v)) {
    case INS_FOLLOW:
        gFollow = gFollow == gSel.id ? 0 : gSel.id;
        break;
    case INS_HOME: {
        const FwCreature *k = fw_find(gW, gSel.id);
        if (k && k->village) {
            s.kind = SEL_TOWN;
            s.index = k->village - 1;
            gFollow = 0;
            select_thing(&s);
            centre_on(gW->vil[s.index].cx, gW->vil[s.index].cy);
        }
        break;
    }
    case INS_KINGDOM: {
        int town = -1;
        if (gSel.kind == SEL_CREATURE) {
            const FwCreature *k = fw_find(gW, gSel.id);
            if (k && k->village) town = k->village - 1;
        } else if (gSel.kind == SEL_TOWN) {
            town = gSel.index;
        }
        if (town >= 0 && gW->vil[town].kingdom) {
            s.kind = SEL_KINGDOM;
            s.index = gW->vil[town].kingdom - 1;
            select_thing(&s);
        }
        break;
    }
    case INS_GO:
        gFollow = 0;
        centre_on(gW->vil[gSel.index].cx, gW->vil[gSel.index].cy);
        break;
    case INS_CAPITAL:
        if (gW->kin[gSel.index].capital) {
            s.kind = SEL_TOWN;
            s.index = gW->kin[gSel.index].capital - 1;
            gFollow = 0;
            select_thing(&s);
            centre_on(gW->vil[s.index].cx, gW->vil[s.index].cy);
        }
        break;
    }
    draw_inspector(0);
}

static void click_laws(void)
{
    Point p;
    int l;
    EncoreGetMouseInWindow(gLawWin, &p);
    l = fw_laws_hit(p.h, p.v);
    if (l && gW->mode < FW_ASCENSION) {
        FwCommand c;
        memset(&c, 0, sizeof c);
        if (l == LAW_COUNT + 1) {
            c.op = C_RIFTS;
            c.x = (int16_t)((gW->pan.rifts + 1) % RS_COUNT);
            send(&c);
            return;
        }
        c.op = C_LAW;
        c.x = (int16_t)(l - 1);
        c.y = (int16_t)!fw_law(gW, l - 1);
        send(&c);
    }
}

static void click_kingdoms(EventRecord *ev)
{
    Point p;
    int row = 0, hit = 0;
    EncoreGetMouseInWindow(gKingWin, &p);
    for (int k = 0; k < FW_MAX_KINGDOMS; k++) {
        int y;
        if (!gW->kin[k].alive)
            continue;
        y = 24 + row * KING_ROW;
        if (p.v >= y && p.v < y + KING_ROW) {
            hit = k + 1;
            break;
        }
        row++;
    }
    if (!hit)
        return;
    if ((ev->modifiers & shiftKey) && gKingSel[0] && gKingSel[0] != hit)
        gKingSel[1] = hit;
    else {
        gKingSel[0] = hit;
        gKingSel[1] = 0;
        /* and the map goes to its capital */
        if (gW->kin[hit - 1].capital) {
            const FwVillage *v = &gW->vil[gW->kin[hit - 1].capital - 1];
            centre_on(v->cx, v->cy);
        }
    }
    draw_kingdoms();
    update_menus();
}

/* ----------------------------------------------------------------- main */

/* The musicians. The title has its own piece. A game begins with the theme of
   the god one plays; after it come pieces that belong to everyone, chosen
   by how the world is, with a little quiet between them, and now and then
   the theme again. An open rift near the end of a day cuts in. */
/* Grace that lies about: once in a game the hand is told what it could become */
static void nudge(double t)
{
    static uint32_t told;
    static double since;
    int me = my_god();
    if (!gPlaying || gTitle || gW->mode < FW_ASCENSION || gW->mode == FW_TRIAL || gW->pan.over || told == (uint32_t)gW->seed || gW->pan.god[me].wonders || gW->pan.god[me].building) {
        since = t;
        return;
    }
    if (gW->god[me].grace < fw_wonder_cost(gW, me)) since = t;
    if (t - since < 45) return;
    for (int v = 0; v < FW_MAX_VILLAGES; v++)
        if (gW->vil[v].alive && gW->vil[v].patron == me + 1 && !fw_may_wonder(gW, me, gW->vil[v].cx, gW->vil[v].cy)) {
            char s[120];
            snprintf(s, sizeof s, "The people of %s would build something great for you: Great Work, in the Pantheon tab.", gW->vil[v].name);
            fw_render_say("", s, 0xffd040, gW->vil[v].cx, gW->vil[v].cy);
            told = (uint32_t)gW->seed;
            return;
        }
    since = t;
}

static void conduct(double t)
{
    static int was = -1, title = -1, common, since, alarmed, over, last = -1;
    static double quiet, calm;
    static uint32_t world;
    int now_playing = music_tick(t), want = -1, me, deity, open = 0;
    if (!gKept.music) return;
    if (gMusicAnew) gMusicAnew = 0, title = -1;
    if (now_playing >= 0) last = now_playing;
    if (now_playing != was) {
        if (now_playing >= 0 && !gInfo[0]) snprintf(gInfo, sizeof gInfo, "Music: %s", music_names[now_playing]);
        if (now_playing < 0) quiet = t + (gPlaying ? 9 : 5);
        was = now_playing;
    }
    if (gTitle || !gPlaying || (gPageShown && title == 1)) {
        if (title != 1) title = 1, music_play(MU_TITLE, t);
        else if (now_playing < 0 && t > quiet) music_play(common++ & 1 ? MU_TITLE : MU_STONES, t);
        return;
    }
    me = my_god(), deity = gW->mode >= FW_ASCENSION || gW->pan.god[me].joined ? gW->pan.god[me].deity : D_NONE;
    if (title != 0 || world != (uint32_t)gW->seed) {
        title = 0, over = gW->pan.over, world = (uint32_t)gW->seed, common = (int)(fw_mix(gW->seed) % 4), since = 0, alarmed = 0;
        music_play(deity > D_NONE && deity < D_ALL ? MU_MAREN + deity - 1 : MU_FIELDS, t);
        return;
    }
    for (int i = 0; i < FW_MAX_RIFTS; i++) open += gW->pan.rift[i].alive && gW->pan.rift[i].state == RA_OPEN;
    if (gW->pan.over && !over) {
        /* it is decided: what follows is the game's own song, at once */
        over = 1;
        music_play(MU_TITLE, t);
        return;
    }
    if (!gW->pan.over) over = 0;
    /* day has come and nothing stands open: the night's music goes with it */
    if (open || fw_is_night(gW)) calm = t;
    if (now_playing == MU_NIGHT && t - calm > 5) {
        music_stop(t);
        quiet = 0;
        return;
    }
    if (!open && !fw_is_night(gW)) alarmed = 0;
    if (open && !alarmed && (gW->mode == FW_NIGHT || open > 1) && now_playing != MU_NIGHT) {
        /* once a night, and without waiting for the piece to end */
        alarmed = 1;
        music_play(gW->mode != FW_NIGHT || gW->pan.night % 3 == 1 ? MU_NIGHT : gW->pan.night % 3 == 2 ? MU_EMBERS : deity > D_NONE && deity < D_ALL ? MU_MAREN + deity - 1 : MU_NIGHT, t);
        return;
    }
    if (now_playing >= 0 || t < quiet) return;
    {
        static const uint8_t pool[4] = { MU_FIELDS, MU_ROADS, MU_STONES, MU_FESTIVAL };
        FwStats st;
        fw_stats(gW, &st);
        since++;
        if (gW->pan.over) want = MU_TITLE;
        else if (open && fw_is_night(gW)) want = MU_NIGHT;
        else if (gW->pan.event.kind == WE_FESTIVAL && since % 2) want = MU_FESTIVAL;
        else if (gW->mode == FW_ASCENSION && fw_last_act(gW)) want = MU_EMBERS;
        else if (deity > D_NONE && deity < D_ALL && since % 4 == 0) want = MU_MAREN + deity - 1;
        else if (since % 2 && gW->era == ERA_FROST) want = MU_FROST;
        else if (since % 2 && (gW->era == ERA_EMBERS || gW->era == ERA_CHAOS || st.wars * 3 > st.kingdoms * 2)) want = MU_EMBERS;
        else if (since % 2 && gW->era == ERA_WONDERS) want = MU_FESTIVAL;
        else if (since % 2 && (gW->era == ERA_FAITH || gW->era == ERA_TWILIGHT || gW->era == ERA_PLAGUES)) want = MU_STONES;
        else want = pool[common++ % 4];
        if (want == last) want = pool[common++ % 4];              /* never the same twice running */
        if (want == last) want = pool[common++ % 4];
        music_play(want, t);
    }
}

/* the heart beneath the stone: even while the seals hold, faltering while
   a rift stands open, and more with each one */
static void beat(double t)
{
    static double next;
    static uint32_t n;
    int open = 0;
    double gap;
    if (!gListen || gPaused || t < next)
        return;
    for (int i = 0; i < FW_MAX_RIFTS; i++) open += gW->pan.rift[i].alive && gW->pan.rift[i].state == RA_OPEN;
    n++;
    gap = 1.35;
    if (open) {
        uint32_t r = (uint32_t)fw_mix(n * 7919ull);
        gap += ((int)(r % 100) - 40) / 100.0 * (open > 4 ? 1.6 : 0.4 * open);
        if (r / 100 % 9 < (uint32_t)open) gap += 1.2;            /* one is missed */
    }
    sound_play(SN_HEART, 200, 0, t);
    next = t + gap;
}

static void run_tick(void)
{
    double a = now();
    fw_tick(gW, gThreads);
    gTickMs = gTickMs * 0.9 + (now() - a) * 1000 * 0.1;
    hear_tick(gW, &gView, my_god(), now());      /* when sounds are off it only keeps up with the news */
    fw_render_take_fx(gW);
    gW->nfx = 0;
    if (gNet)
        fwn_ticked(gNet, gW);
}

/* as large as the screen allows, below the menu bar and above the Control Strip */
static void best_size(int *w, int *h, Rect *screen)
{
    EncoreGetScreenBounds(screen);
#ifdef FW_DESK
    desk_room(w, h);                           /* the window is the system's: all of it */
    return;
#endif
    if (screen->right - screen->left < 400 || screen->bottom - screen->top < 400)
        SetRect(screen, 0, 0, 640, 480);       /* no screen size: a small one */
    *w = screen->right - screen->left - 20;
    *h = screen->bottom - screen->top - 84;    /* room for the menu bar, title and Control Strip */
    if (*w > 1920) *w = 1920;
    if (*h > 1120) *h = 1120;
    if (*h < 380) *h = 380;
}

/* the Monitors control panel was used: the window takes the new screen's size */
static void follow_screen(void)
{
    static Rect was;
    Rect screen, area;
    uint32_t *px;
    int w, h, cx = gView.cam_x + gView.w / gView.zoom / 2, cy = gView.cam_y + gView.h / gView.zoom / 2;
    best_size(&w, &h, &screen);
    if (!was.right || EqualRect(&was, &screen)) {
        was = screen;
        return;
    }
    was = screen;
    if ((w == gCW && h == gCH) || !(px = calloc((size_t)w * (size_t)h, sizeof *px))) return;
    free(gPx);
    gPx = px, gCW = w, gCH = h;
    gSide = gKept.side || gCW < 760;
    MoveWindow(gWin, (short)((screen.right - screen.left - w) / 2), 44, false);
    SizeWindow(gWin, (short)w, (short)h, true);
    gMacMapW = w - side_w();
    gMacMapH = map_h();
    if (gPres) {
        if (gTitle) SetRect(&area, 0, 0, (short)gCW, (short)gCH);
        else SetRect(&area, (short)side_w(), 0, (short)gCW, (short)map_h());
        present_area(gPres, &area);
        present_moved(gPres);
    } else {
        gView.x = side_w(), gView.w = gMacMapW, gView.h = gMacMapH;
        centre_on(cx, cy);
    }
    if (gPageWin) {
        MoveWindow(gPageWin, (short)((screen.right - screen.left - FW_PAGE_W) / 2), (short)in_view((screen.bottom - screen.top - FW_PAGE_H) / 2 + 10 < 44 ? 44 : (screen.bottom - screen.top - FW_PAGE_H) / 2 + 10, FW_PAGE_H), false);
    }
    gToolbarDirty = 1;
}

int main(void)
{
    Rect r, screen;
    EventRecord ev;
    double painted = 0, last_tick, last_draw = 0, last_status = 0, last_side = 0;
    uint32_t frame = 0;
    int painting = 0, last_tx = -1, last_ty = -1;
    FSSpec doc;
    Boolean print;

    gW = calloc(1, sizeof *gW);
#ifdef FW_DESK
    gThreads = desk_processors();
#else
    gThreads = (int)sysconf(_SC_NPROCESSORS_ONLN);
#endif
    if (gThreads < 1) gThreads = 1;
    EncoreInitToolbox();
    pack_read = EncoreReadAppData;
    EncoreSetArrowCursor();
    make_menus();

    /* as large as the screen allows */
    best_size(&gCW, &gCH, &screen);
    SetRect(&r, 0, 0, (short)gCW, (short)gCH);
    OffsetRect(&r, (short)((screen.right - screen.left - gCW) / 2), 44);
    gWin = NewCWindow(NULL, &r, "\pGrace & Dread", true, noGrowDocProc, (WindowPtr)-1, true, 0);
    gPx = calloc((size_t)gCW * (size_t)gCH, sizeof *gPx);
    gKept.music = 2;
    recall();
    if (gKept.music > 2) gKept.music = 2;
    music_volume(kMusic[gKept.music]);
    gSide = gKept.side || gCW < 760;             /* a small screen has no room for the tray */
    gView.x = side_w();
    gView.y = 0;
    gView.w = gCW - side_w();
    gView.h = map_h();
    gView.minimap = 1;
    gView.threads = gThreads;
    gView.zoom = 4;
    gMacMapW = gView.w;
    gMacMapH = gView.h;
    {
        Rect area;
        SetRect(&area, (short)side_w(), 0, (short)gCW, (short)map_h());
        if ((gPres = present_new(gWin, &area))) {
            gView.x = 0;
            gView.y = 0;
            present_size(gPres, &gView.w, &gView.h);
        }
    }
    /* the world behind the title, grown beforehand; any other, if it is not there */
    {
        PackFile f;
        if (pack_begin(&f, "stage.world") && pack_more(&f, f.size) == 1 && (gStage = calloc(1, sizeof *gStage)) && !fw_load(gStage, f.data, (size_t)f.size)) free(gStage), gStage = NULL;
        pack_end(&f);
        fw_generate(gW, (uint64_t)time(NULL) ^ ((uint64_t)getpid() << 32), SZ_SMALL);
    }
    reset_view();
    set_title();
    while (EncoreNextDocument(&doc, &print))
        open_spec(&doc);
    if (!gPlaying) {
        long n = 0;
        uint8_t *kept = keep_read("Grace & Dread World", &n);
        gPg.can_continue = kept != NULL;
        free(kept);
        show_page(PG_TITLE);
    }
#ifdef FW_DESK
    invited();
#endif
    last_tick = now();

    while (!EncoreQuitRequested()) {
        double t;
        if (WaitNextEvent(everyEvent, &ev, 0, NULL)) {
            WindowPtr w;
            switch (ev.what) {
            case kHighLevelEvent:
                while (EncoreNextDocument(&doc, &print))
                    open_spec(&doc);
#ifdef FW_DESK
                invited();
#endif
                break;
            case updateEvt:
                w = EncoreEventWindow(&ev);
                BeginUpdate(w);
                if (w == gWin) {
                    gToolbarDirty = 1;
                    draw_world(frame);
                    if (gPres)
                        present_key(gPres);
                    draw_status();
                } else if (w == gPageWin) {
                    draw_page(frame);
                } else if (w == gEvoWin) {
                    draw_evolution(frame);
                } else if (w == gChronWin) {
                    draw_chronicle();
                } else if (w == gKingWin) {
                    draw_kingdoms();
                } else if (w == gInsWin) {
                    draw_inspector(frame);
                } else if (w == gHistWin) {
                    draw_history();
                } else if (w == gLawWin) {
                    draw_laws(frame);
                }
                EndUpdate(w);
                break;
            case keyDown:
            case autoKey:
                key((char)(ev.message & charCodeMask), (ev.modifiers & cmdKey) != 0);
                break;
            case mouseDown:
                switch (FindWindow(ev.where, &w)) {
                case inMenuBar:
                    update_menus();
                    fwn_busy(gNet, 1);
                    {
                        long pick = MenuSelect(ev.where);
                        fwn_busy(gNet, 0);
                        do_menu(pick);
                    }
                    break;
                case inDrag: {
                    Rect lim;
                    EncoreGetScreenBounds(&lim);
                    fwn_busy(gNet, 1);
                    DragWindow(w, ev.where, &lim);
                    fwn_busy(gNet, 0);
                    if (w == gWin && gPres)
                        present_moved(gPres);
                    break;
                }
                case inGoAway:
                    if (TrackGoAway(w, ev.where)) {
                        if (w == gWin)
                            quit_now();
                        if (w == gPageWin) {
                            if (gPlaying) hide_page();
                            else quit_now();
                        } else {
                            HideWindow(w);
                        }
                    }
                    break;
                case inSysWindow:
                    break;
                case inContent:
                    if (w == gWin && gPageShown && gPg.page != PG_TITLE)
                        w = gPageWin;            /* the page is dealt with first */
                    if (w == gWin && !gPageShown && !gTitle && FrontWindow() != gWin && FrontWindow() && FrontWindow() != gPageWin) {
                        /* the Chronicle, the Inspector and the others stay in front of the map, and the click acts */
                    } else if (w != FrontWindow()) {
                        /* a click on another window only brings it forward, but the tray answers at once */
                        Point at;
                        SelectWindow(w);
                        EncoreGetMouseInWindow(w, &at);
                        if (w != gWin || gSide || at.v < map_h()) break;
                    }
                    if (w == gWin)
                        click_world(&ev, &painting, &last_tx, &last_ty);
                    else if (w == gPageWin)
                        click_page();
                    else if (w == gEvoWin)
                        click_evolution();
                    else if (w == gKingWin)
                        click_kingdoms(&ev);
                    else if (w == gInsWin)
                        click_inspector();
                    else if (w == gLawWin)
                        click_laws();
                    break;
                }
                break;
            }
        }

        /* holding the button: the power goes on where the mouse is */
        if (painting) {
            if (!Button()) {
                painting = 0;
            } else {
                Point p;
                int tx, ty;
                EncoreGetMouseInWindow(gWin, &p);
                if (map_point(p, &tx, &ty) && (tx != last_tx || ty != last_ty ? now() - painted > 0.016 : now() - painted > 0.066)) {
                    painted = now();
                    use_power(tx, ty, 0);
                    last_tx = tx;
                    last_ty = ty;
                }
            }
        }

        /* the world: whole ticks at the chosen speed; in a network game the
           others run what the host has allowed */
        t = now();
        if (gNet) {
            fwn_poll(gNet, gW);
            if (fwn_ended(gNet)) {
                unsigned char m[160];
                pstr(m, fwn_ended(gNet));
                leave_game();
                if (gPlaying && !gPageShown && gW->mode >= FW_ASCENSION) {
                    pstr(m, "The host left. The world is yours to go on with: the computer plays the other gods.");
                }
                EncoreAlert(2, "\pThe network game is over.", m);
                if (gPageShown) show_page(PG_TITLE);
                else gPaused = 1;                /* the world stays, to go on with alone */
                update_menus();
            } else {
                int n;
                const FwChatLine *l = fwn_chat(gNet, &n);
                for (; gChatSeen < n; gChatSeen++) {
                    const FwChatLine *k = &l[gChatSeen % FW_CHAT_LINES];
                    if (k->from != fwn_player(gNet)) sound_play(SN_TALK, 200, 0, now());
                    if (gPlaying && !gPageShown)
                        fw_render_say(k->from < FW_MAX_GODS ? fwn_table(gNet)->seat[k->from].name : "", k->text,
                                      k->from < FW_MAX_GODS ? fw_god_colour[k->from] : 0xc0c0c0, k->x, k->y);
                }
                if (!fwn_is_host(gNet)) {
                    if (fwn_world_came(gNet)) {
                        if (!gPlaying || gPageShown) {
                            play();
                            if (gW->tick < gW->pan.start + 100) begin_card();
                        }
                        gW->nfx = 0;
                    }
                    /* the host has cleared the table for another */
                    {
                        static int started;
                        int is = fwn_table(gNet)->started;
                        if (gPlaying && !is && (!gPageShown || (started && gPg.page != PG_TABLE))) show_page(PG_TABLE);
                        started = is;
                    }
                } else {
                    fwn_pause(gNet, gPaused);
                }
            }
        }
        if (gNet && !fwn_is_host(gNet)) {
            int k = 0;
            /* catching up, but never so long that the picture stands still */
            while (fwn_table(gNet)->started && gW->tick < fwn_allowed(gNet) && k++ < 16 && (k == 1 || now() - t < 0.03))
                run_tick();
            last_tick = t;
        } else if (gNet && fwn_hold(gNet, gW)) {
            int s = fwn_hold(gNet, gW);         /* someone's machine cannot keep up: the world waits for it */
            snprintf(gInfo, sizeof gInfo, "Waiting for %s's computer to catch up.", fwn_table(gNet)->seat[s].name);
            last_tick = t;
        } else if (gPaused || (gTitle && !gNet) || (gNet && !fwn_table(gNet)->started) || (gPlaying && gPageShown && !gNet)) {
            last_tick = t;
        } else {
            double step = 1.0 / kTicksPerSecond[gSpeed];
            int n = 0;
            while (t - last_tick >= step && n < 8) {
                run_tick();
                last_tick += step;
                n++;
            }
            if (t - last_tick > 1)
                last_tick = t;           /* behind: do not try to catch up */
        }
        /* it is over: the last picture for a moment, then the closing page */
        if (gPlaying && (gW->winner || gW->pan.over) && !gWinnerShown) {
            gWinnerShown = 1;
            gCloseAt = t + 4;
            count_deeds();
        }
        if (gCloseAt > 0 && t >= gCloseAt) {
            gCloseAt = 0;
            show_page(PG_CLOSING);
        }
        beat(t);
        conduct(t);
        nudge(t);
        if (!gKept.quiet) {
            FwView stage;
            if (gTitle && gStage && fw_title_view(&stage)) hear_view(gStage, &stage, !gKept.nobeds, 1, t);
            else hear_view(gW, &gView, !gKept.nobeds, !gPaused && !gPageShown, t);
        }
        /* the guide goes on when a step is done */
        if (gView.coach && gPlaying && fw_coach_done(gW, my_god(), gView.coach - 1)) {
            gView.coach++;
            gStep = gView.coach, gCoachAt = t;
            if (gView.coach == 6) {
                FwCommand c;
                memset(&c, 0, sizeof c);
                c.op = C_CRACK;
                c.power = 1;
                c.x = -1;
                send(&c);
                gPal.tab = TAB_WEATHER, gPal.power = P_LIGHTNING;     /* in hand: what shuts it */
            } else if (gView.coach == 7) {
                gPal.tab = TAB_PANTHEON;
            }
            gToolbarDirty = 1;
        }
        if (gView.brief && (t > gBriefUntil || (gW->mode == FW_NIGHT && gW->pan.night))) gView.brief = 0;
        if (gView.coach == 6 && !gFollow) {
            /* go and look at it, once */
            static uint32_t seen;
            for (int i = 0; i < FW_MAX_RIFTS; i++)
                if (gW->pan.rift[i].alive && gW->pan.rift[i].state == RA_OPEN && gW->pan.rift[i].opened != seen)
                    seen = gW->pan.rift[i].opened, centre_on(gW->pan.rift[i].x, gW->pan.rift[i].y);
        }
        /* drawing: up to 30 frames a second, the rest twice a second */
        if (gPres && present_poll(gPres)) {
            int cx = gView.cam_x + gView.w / gView.zoom / 2, cy = gView.cam_y + gView.h / gView.zoom / 2;
            present_size(gPres, &gView.w, &gView.h);
            centre_on(cx, cy);
        }
        if (t - last_draw >= (gPres ? 0.016 : 0.033)) {
            frame++;
            hover();
            if (gFollow) {
                const FwCreature *k = fw_find(gW, gFollow);
                if (k)
                    centre_on(k->x, k->y);
                else
                    gFollow = 0;
            }
            if (gInsWin && frame % 3 == 0)
                draw_inspector(frame);
            draw_world(frame);
            if (gPageShown && frame % 2 == 0)
                draw_page(frame);
            if (gEvoWin && FrontWindow() == gEvoWin && frame % 3 == 0)
                draw_evolution(frame);
            last_draw = t;
        }
        if (t - last_status >= 0.5) {
            draw_status();
            last_status = t;
            if (!painting && gPal.hover < 0 && gPal.power != P_INSPECT)
                gInfo[0] = 0;
        }
        if (t - last_side >= 1.0) {
            static int minute;
            count_deeds();
            follow_screen();
            if (gPageShown && gPg.page == PG_JOIN) gPg.nfound = fwn_look(gPg.found, FW_MAX_FOUND);
            if (++minute % 180 == 0 && gPlaying && !gPaused) keep_world();
            if (gChronWin && gW->nchron != gChronSeen)
                draw_chronicle();
            if (gKingWin && frame % 2 == 0)
                draw_kingdoms();
            if (gEvoWin && FrontWindow() != gEvoWin)
                draw_evolution(frame);
            draw_history();
            draw_laws(frame);
            last_side = t;
        }
        if (t - last_draw < 0.025)
            usleep(2000);
    }
    keep_world();
    if (gNet) leave_game();
    return 0;
}
