/*
 * Firmament: a god game for EncoreOS (docs/design/firmament.md). The Mac
 * OS 9 side: windows, menus, the powers palette, dialogs, Standard File
 * and the event loop. The world runs in sim.c on every core; render.c
 * draws it on every core.
 *
 * Every change a player makes is a command for the next tick
 * (fw_command), never a direct edit, so the same path carries the other
 * players' commands in a network game.
 *
 * Windows: the world (palette, map, status line); Evolution (the god's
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
#include "present.h"
#include "render.h"
#include "sim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { mApple = 128, mFile, mWorld, mGods, mBrush };
enum { iAbout = 1 };
enum { iNew = 1, iOpen, iSep1, iSave, iSaveAs, iSep2, iHost, iJoin, iLeave, iSep6, iQuit };
enum { iPause = 1, iSep3, iSlow, iNormal, iFast, iFastest, iSep4, iZoomIn, iZoomOut, iSep5,
       iOvNone, iOvKingdoms, iOvFaith, iOvPlague, iSep7, iMinimap, iNight, iNames };
enum { iEvolution = 1, iChronicle, iKingdoms, iInspector, iHistory, iLaws, iSep8, iWar, iPeace };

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
static FwPalette gPal = { TAB_CREATURES, P_FOLK, 1, -1 };
static int gSpeed = 1, gPaused, gThreads;
static MenuHandle gMenus[5];
static FSSpec gFile;
static int gHaveFile, gDirty;
static char gInfo[240];
static double gTickMs;
static FwNet *gNet;               /* a network game, hosted or joined */
static char gLastHost[64] = "";
static int gEvoHover[3] = { -1, 0, 0 };
static int gKingSel[2] = { 0, 0 };          /* kingdoms chosen in the Kingdoms window (+ 1) */
static uint32_t gChronSeen;                 /* events shown so far */
static int gWinnerShown;
static uint8_t *gSaveBuf;
static Present *gPres;            /* the map through a native surface, if EncoreOS gives one */
static int gMacMapW, gMacMapH;    /* the map's size in the Mac window */
static int gToolbarDirty = 1;

/* new worlds: the choices last made */
static int gNewSize = SZ_MEDIUM, gNewMode = FW_SANDBOX, gNewAlmighty;

static const int kTicksPerSecond[4] = { 5, 10, 20, 40 };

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

static int my_player(void)
{
    return gNet ? fwn_player(gNet) : 0;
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
    static const char *const modes[3] = { "", " (Co-op)", " (Ascension)" };
    if (gHaveFile)
        EncorePToCStr(name, sizeof name, gFile.name);
    else
        snprintf(name, sizeof name, "Untitled World");
    EncorePStrPrintf(t, "Firmament - %s%s", name, modes[gW->mode < 3 ? gW->mode : 0]);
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
    fw_stats(gW, &st);
    if (gInfo[0])
        snprintf(line, sizeof line, "%s", gInfo);
    else if (gNet)
        snprintf(line, sizeof line, "%s - year %u - %d people, %d towns, %d kingdoms, %d sick - %.1f ms a tick",
                 fwn_status(gNet), gW->tick / 100, st.people, st.villages, st.kingdoms, st.sick, gTickMs);
    else
        snprintf(line, sizeof line, "%s%s - year %u - %d people, %d towns, %d kingdoms, %d at war, %d sick, "
                 "%d praying - %d cores, %.1f ms a tick", gPaused ? "Paused" : speeds[gSpeed], gPaused ? "" : " speed",
                 gW->tick / 100, st.people, st.villages, st.kingdoms, st.wars, st.sick, st.prayers, gThreads, gTickMs);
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

static void draw_world(uint32_t frame)
{
    gView.god = my_god();
    if (gPres) {
        /* the map straight to the screen; the palette through Mac OS, when it changed */
        uint32_t *buf = present_begin(gPres);
        if (buf) {
            fw_render_map(gW, &gView, buf, gView.w, frame);
            present_end(gPres);
        }
        if (gToolbarDirty || frame % 10 == 0) {
            fw_render_toolbar(gW, &gView, &gPal, gPx, gCW, gCH - STATUS_H, frame);
            EncoreDrawPixels(gWin, 0, 0, FW_TOOLBAR_W, (short)(gCH - STATUS_H), gPx, gCW);
            gToolbarDirty = 0;
        }
        return;
    }
    fw_render_toolbar(gW, &gView, &gPal, gPx, gCW, gCH - STATUS_H, frame);
    fw_render_map(gW, &gView, gPx, gCW, frame);
    EncoreDrawPixels(gWin, 0, 0, (short)gCW, (short)(gCH - STATUS_H), gPx, gCW);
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
    case EV_DISASTER: case EV_MONSTER: return 0x802040;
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
        snprintf(line, sizeof line, "%s (%s): %u people, %u towns%s", K->name, fw_race_plural[K->race < 5 ? K->race : 0],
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
    OffsetRect(&r, (short)x, (short)y);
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
    gSel = *s;
    gView.selected = s->kind == SEL_CREATURE ? s->id : 0;
    show_inspector();
}

/* -------------------------------------------------------------- menus */

static void update_menus(void)
{
    int guest = gNet && !fwn_is_host(gNet);
    for (int i = iSlow; i <= iFastest; i++)
        CheckItem(gMenus[2], (short)i, i - iSlow == gSpeed);
    CheckItem(gMenus[2], iPause, gPaused);
    for (int i = iOvNone; i <= iOvPlague; i++)
        CheckItem(gMenus[2], (short)i, i - iOvNone == gView.overlay);
    CheckItem(gMenus[2], iMinimap, gView.minimap);
    CheckItem(gMenus[2], iNight, !gView.no_night);
    CheckItem(gMenus[2], iNames, !gView.no_names);
    /* in a network game the world is everyone's: the host sets the pace,
       nobody replaces the world */
    if (gNet) {
        DisableItem(gMenus[1], iNew);
        DisableItem(gMenus[1], iOpen);
        DisableItem(gMenus[1], iHost);
        DisableItem(gMenus[1], iJoin);
        EnableItem(gMenus[1], iLeave);
    } else {
        EnableItem(gMenus[1], iNew);
        EnableItem(gMenus[1], iOpen);
        EnableItem(gMenus[1], iHost);
        EnableItem(gMenus[1], iJoin);
        DisableItem(gMenus[1], iLeave);
    }
    for (int i = iPause; i <= iFastest; i++)
        if (guest) DisableItem(gMenus[2], (short)i); else EnableItem(gMenus[2], (short)i);
    /* only a sandbox god meddles in kings' wars; rival gods win hearts instead */
    if (gKingSel[0] && gKingSel[1] && gW->mode != FW_ASCENSION) {
        EnableItem(gMenus[3], iWar);
        EnableItem(gMenus[3], iPeace);
    } else {
        DisableItem(gMenus[3], iWar);
        DisableItem(gMenus[3], iPeace);
    }
    for (int b = 0; b < 4; b++)
        CheckItem(gMenus[4], (short)(b + 1), b == gPal.brush);
}

static void make_menus(void)
{
    gMenus[0] = NewMenu(mApple, "\p\024");
    AppendMenu(gMenus[0], "\pAbout Firmament...;(-");
    AppendResMenu(gMenus[0], 0x44525652u);      /* 'DRVR': desk accessories */
    gMenus[1] = NewMenu(mFile, "\pFile");
    AppendMenu(gMenus[1], "\pNew World.../N;Open World.../O;(-;Save/S;Save As...;(-;"
               "Host Network Game;Join Network Game...;Leave Network Game;(-;Quit/Q");
    gMenus[2] = NewMenu(mWorld, "\pWorld");
    AppendMenu(gMenus[2], "\pPause/P;(-;Slow;Normal;Fast;Very Fast;(-;Zoom In/=;Zoom Out/-;(-;"
               "Plain Map;Kingdoms/K;Faith/F;Plagues/L;(-;Minimap/M;Day and Night;Names");
    gMenus[3] = NewMenu(mGods, "\pGods");
    AppendMenu(gMenus[3], "\pEvolution.../E;Chronicle/R;Kingdoms/J;Inspector/I;History/Y;World Laws...;(-;"
               "Declare War;Make Peace");
    gMenus[4] = NewMenu(mBrush, "\pBrush");
    AppendMenu(gMenus[4], "\pSmall/1;Medium/2;Large/3;Huge/4");
    for (int i = 0; i < 5; i++)
        InsertMenu(gMenus[i], 0);
    DrawMenuBar();
    update_menus();
}

/* -------------------------------------------------------------- files */

static int save_to(const FSSpec *spec)
{
    short ref;
    LONGINT n;
    OSErr e;
    size_t len;
    if (!gSaveBuf)
        gSaveBuf = malloc(fw_save_bound());
    len = gSaveBuf ? fw_save(gW, gSaveBuf, fw_save_bound()) : 0;
    n = (LONGINT)len;
    FSpDelete((FSSpecPtr)spec);
    e = len ? FSpCreate((FSSpecPtr)spec, CREATOR, FILE_TYPE, smSystemScript) : memFullErr;
    if (e == noErr)
        e = FSpOpenDF((FSSpecPtr)spec, fsRdWrPerm, &ref);
    if (e == noErr) {
        e = FSWrite(ref, &n, gSaveBuf);
        SetEOF(ref, n);
        FSClose(ref);
    }
    if (e != noErr) {
        EncoreAlert(0, "\pThe world could not be saved.", "\pCheck that the disk has room and is not locked.");
        return 0;
    }
    gDirty = 0;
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
    StandardPutFile("\pSave this world as:", name, &reply);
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
    gWinnerShown = gW->winner != 0;
    gKingSel[0] = gKingSel[1] = 0;
    memset(&gSel, 0, sizeof gSel);
    gFollow = 0;
    gView.selected = 0;
    gChronSeen = 0;
}

static void open_spec(const FSSpec *spec)
{
    short ref;
    LONGINT n = 0;
    uint8_t *buf = NULL;
    OSErr e = FSpOpenDF((FSSpecPtr)spec, fsRdPerm, &ref);
    int ok = 0;
    if (e == noErr) {
        e = GetEOF(ref, &n);
        if (e == noErr && n > 0 && (size_t)n <= fw_save_bound() && (buf = malloc((size_t)n)))
            e = FSRead(ref, &n, buf);
        FSClose(ref);
        ok = e == noErr && buf && fw_load(gW, buf, (size_t)n);
    }
    free(buf);
    if (!ok) {
        EncoreAlert(0, "\pThis is not a Firmament world, or it was made by another version.",
                    "\pFirmament 0.3 opens worlds saved by Firmament 0.3.");
        return;
    }
    gFile = *spec;
    gHaveFile = 1;
    gDirty = 0;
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

/* ------------------------------------------------------------ dialogs */

/* one item of a dialog item list ('DITL' layout), built in code */
static int put_item(uint8_t *p, short top, short left, short bottom, short right, uint8_t type, const char *text)
{
    size_t n = text ? strlen(text) : 0;
    memset(p, 0, 4);
    p[4] = (uint8_t)(top >> 8); p[5] = (uint8_t)top;
    p[6] = (uint8_t)(left >> 8); p[7] = (uint8_t)left;
    p[8] = (uint8_t)(bottom >> 8); p[9] = (uint8_t)bottom;
    p[10] = (uint8_t)(right >> 8); p[11] = (uint8_t)right;
    p[12] = type;
    p[13] = (uint8_t)n;
    memcpy(p + 14, text, n);
    return (int)((14 + n + 1) & ~1u);
}

enum { DI_BUTTON = 4, DI_CHECK = 5, DI_RADIO = 6, DI_TEXT = 8, DI_EDIT = 16, DI_OFF = 128 };

static DialogPtr make_dialog(const uint8_t *items, int len, int count, int w, int h, const char *title)
{
    Handle hd = NewHandle(len);
    Rect r, screen;
    unsigned char t[64];
    uint8_t head[2] = { (uint8_t)((count - 1) >> 8), (uint8_t)(count - 1) };
    EncoreSetHandleData(hd, 0, items, len);
    EncoreSetHandleData(hd, 0, head, 2);
    EncoreGetScreenBounds(&screen);
    SetRect(&r, 0, 0, (short)w, (short)h);
    OffsetRect(&r, (short)((screen.right - screen.left - w) / 2), 110);
    pstr(t, title);
    return NewColorDialog(NULL, &r, t, true, movableDBoxProc, (WindowPtr)-1, false, 0, hd);
}

static ControlHandle item_control(DialogPtr d, int item)
{
    short type;
    Handle h;
    Rect box;
    GetDialogItem(d, (short)item, &type, &h, &box);
    return (ControlHandle)h;
}

/* asks for the host's address; 0 if cancelled */
static int ask_address(char *out, int cap)
{
    uint8_t b[400];
    int n = 2;
    DialogPtr d;
    short item = 0, type;
    Handle ih;
    Rect box;
    unsigned char text[256];
    n += put_item(b + n, 86, 230, 106, 300, DI_BUTTON, "Join");
    n += put_item(b + n, 86, 150, 106, 220, DI_BUTTON, "Cancel");
    n += put_item(b + n, 12, 14, 46, 300, DI_TEXT | DI_OFF,
                  "Join the Firmament game hosted on another EncoreOS computer. Its address:");
    n += put_item(b + n, 54, 17, 70, 297, DI_EDIT, gLastHost);
    d = make_dialog(b, n, 4, 314, 118, "Join Network Game");
    SetDialogDefaultItem(d, 1);
    SetDialogCancelItem(d, 2);
    SelectDialogItemText(d, 4, 0, 255);
    do {
        ModalDialog(NULL, &item);
    } while (item != 1 && item != 2);
    GetDialogItem(d, 4, &type, &ih, &box);
    GetDialogItemText(ih, text);
    DisposeDialog(d);
    if (item != 1 || text[0] == 0)
        return 0;
    EncorePToCStr(out, cap, text);
    return 1;
}

/* New World: its size, how it is played, and a seed */
static int new_world_dialog(uint64_t *seed)
{
    enum { NW_OK = 1, NW_CANCEL, NW_SIZE_T, NW_SIZE0, NW_MODE_T = NW_SIZE0 + 4, NW_MODE0,
           NW_ALMIGHTY = NW_MODE0 + 3, NW_SEED_T, NW_SEED, NW_HELP, NW_COUNT = NW_HELP };
    static const char *const sizes[4] = { "Small", "Medium", "Large", "Huge" };
    static const char *const modes[3] = { "Sandbox: every god for itself, no winner",
                                          "Co-op: the players are one pantheon",
                                          "Ascension: rival gods; most worshipped wins" };
    uint8_t b[1400];
    int n = 2, size = gNewSize, mode = gNewMode, almighty = gNewAlmighty;
    DialogPtr d;
    short item = 0, type;
    Handle ih;
    Rect box;
    unsigned char text[256];
    char seedtext[24];
    snprintf(seedtext, sizeof seedtext, "%u", (unsigned)(time(NULL) ^ (unsigned)getpid() * 2654435761u));
    n += put_item(b + n, 238, 300, 258, 370, DI_BUTTON, "Create");
    n += put_item(b + n, 238, 220, 258, 290, DI_BUTTON, "Cancel");
    n += put_item(b + n, 12, 14, 28, 120, DI_TEXT | DI_OFF, "Size of the world:");
    for (int i = 0; i < 4; i++)
        n += put_item(b + n, (short)(30 + i * 18), 24, (short)(46 + i * 18), 120, DI_RADIO, sizes[i]);
    n += put_item(b + n, 12, 136, 28, 370, DI_TEXT | DI_OFF, "How it is played:");
    for (int i = 0; i < 3; i++)
        n += put_item(b + n, (short)(30 + i * 18), 146, (short)(46 + i * 18), 380, DI_RADIO, modes[i]);
    n += put_item(b + n, 94, 146, 110, 380, DI_CHECK, "Almighty (sandbox: all evolutions free)");
    n += put_item(b + n, 128, 14, 144, 120, DI_TEXT | DI_OFF, "Seed:");
    n += put_item(b + n, 130, 60, 146, 200, DI_EDIT, seedtext);
    n += put_item(b + n, 160, 14, 228, 380, DI_TEXT | DI_OFF,
                  "The same seed and size make the same world. In a network game everyone plays the world the "
                  "host made, as one god each; in Ascension the great powers rest between uses.");
    d = make_dialog(b, n, NW_COUNT, 390, 270, "New World");
    SetDialogDefaultItem(d, NW_OK);
    SetDialogCancelItem(d, NW_CANCEL);
    SelectDialogItemText(d, NW_SEED, 0, 255);
    for (;;) {
        for (int i = 0; i < 4; i++)
            SetControlValue(item_control(d, NW_SIZE0 + i), i == size);
        for (int i = 0; i < 3; i++)
            SetControlValue(item_control(d, NW_MODE0 + i), i == mode);
        SetControlValue(item_control(d, NW_ALMIGHTY), almighty && mode == FW_SANDBOX);
        ModalDialog(NULL, &item);
        if (item == NW_OK || item == NW_CANCEL)
            break;
        if (item >= NW_SIZE0 && item < NW_SIZE0 + 4) size = item - NW_SIZE0;
        if (item >= NW_MODE0 && item < NW_MODE0 + 3) mode = item - NW_MODE0;
        if (item == NW_ALMIGHTY) almighty = !almighty, mode = FW_SANDBOX;
    }
    GetDialogItem(d, NW_SEED, &type, &ih, &box);
    GetDialogItemText(ih, text);
    DisposeDialog(d);
    if (item != NW_OK)
        return 0;
    EncorePToCStr(seedtext, sizeof seedtext, text);
    *seed = strtoull(seedtext, NULL, 10);
    if (!*seed) {
        /* words make a seed too */
        for (const char *p = seedtext; *p; p++)
            *seed = fw_mix(*seed ^ (unsigned char)*p);
    }
    gNewSize = size;
    gNewMode = mode;
    gNewAlmighty = almighty && mode == FW_SANDBOX;
    return 1;
}

static void make_world(uint64_t seed)
{
    fw_generate(gW, seed, gNewSize);
    gW->mode = (uint8_t)gNewMode;
    gW->almighty = (uint8_t)gNewAlmighty;
    gHaveFile = 0;
    gDirty = 0;
    reset_view();
    set_title();
}

static void new_world(void)
{
    uint64_t seed;
    if (new_world_dialog(&seed))
        make_world(seed);
}

static void about(void)
{
    EncoreAlert(1, "\pFirmament 0.3",
                "\pA god game for EncoreOS. Its world runs, and is drawn, on every core of the PC's processor "
                "as x86-64 code, inside Mac OS 9. Open source (MIT), by Techniix.");
}

/* --- network games --- */

static void net_failed(const char *why)
{
    unsigned char m[200];
    pstr(m, why);
    EncoreAlert(2, "\pThe network game could not start.", m);
}

static void host_game(void)
{
    char err[160];
    gNet = fwn_host(FW_PORT, err, sizeof err);
    if (!gNet)
        net_failed(err);
}

static void join_game(void)
{
    char addr[64], err[160];
    static FwWorld joined;
    if (!ask_address(addr, sizeof addr))
        return;
    snprintf(gLastHost, sizeof gLastHost, "%s", addr);
    EncoreSetCursorID(4);
    gNet = fwn_join(addr, FW_PORT, &joined, err, sizeof err);
    EncoreSetCursorID(0);
    if (!gNet) {
        net_failed(err);
        return;
    }
    memcpy(gW, &joined, FW_STATE_END);
    gW->ncmd = 0;
    gW->nfx = 0;
    gHaveFile = 0;
    reset_view();
    set_title();
}

static void leave_game(void)
{
    fwn_close(gNet);
    gNet = NULL;
}

/* ----------------------------------------------------------- commands */

static void send(FwCommand *c)
{
    c->tick = gW->tick;            /* applied at the start of the next tick */
    c->player = (uint8_t)my_player();
    if (gNet)
        fwn_command(gNet, gW, c);
    else
        fw_command(gW, c);
    gDirty = 1;
}

static void kingdom_command(int op)
{
    FwCommand c;
    memset(&c, 0, sizeof c);
    c.op = (uint8_t)op;
    c.x = (int16_t)gKingSel[0];
    c.y = (int16_t)gKingSel[1];
    send(&c);
}

static void do_menu(long choice)
{
    short menu = (short)(choice >> 16), item = (short)choice;
    switch (menu) {
    case mApple:
        if (item == iAbout)
            about();
        else {
            Str255 da;
            GetMenuItemText(gMenus[0], item, da);
            OpenDeskAcc(da);
        }
        break;
    case mFile:
        switch (item) {
        case iNew: new_world(); break;
        case iOpen: open_dialog(); break;
        case iSave: if (gHaveFile) save_to(&gFile); else save_as(); break;
        case iSaveAs: save_as(); break;
        case iHost: host_game(); break;
        case iJoin: join_game(); break;
        case iLeave: leave_game(); break;
        case iQuit:
            if (gNet)
                leave_game();
            exit(0);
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
        break;
    case mBrush:
        gPal.brush = item - 1;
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
        *vx = (p.h - FW_TOOLBAR_W) * gView.w / gMacMapW;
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
    if (p.h < FW_TOOLBAR_W || p.v >= gCH - STATUS_H)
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
    return p == P_METEOR || p == P_SUNFALL || p == P_LIGHTNING || p == P_VOLCANO || p == P_EARTHQUAKE ||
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
    switch (c) {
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

static void hover(void)
{
    Point p;
    int pw = -1, br, tab;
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
    if (p.h >= 0 && p.h < FW_TOOLBAR_W && p.v >= 0 && p.v < gCH - STATUS_H &&
        fw_toolbar_hit(&gPal, gCH - STATUS_H, p.h, p.v, &pw, &br, &tab) == 1) {
        if (pw != gPal.hover) {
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
    EncoreGetMouseInWindow(gWin, &p);
    if (p.h < FW_TOOLBAR_W) {
        hit = fw_toolbar_hit(&gPal, gCH - STATUS_H, p.h, p.v, &pw, &br, &tab);
        if (hit == 1) {
            gPal.power = pw;
            snprintf(gInfo, sizeof gInfo, "%s", fw_power_names[pw]);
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
        if (p.v < gCH - STATUS_H && fw_toast_hit(&gView, vx, vy, &tx, &ty)) {
            gFollow = 0;
            centre_on(tx, ty);
            return;
        }
        if (p.v < gCH - STATUS_H && fw_minimap_hit(gW, &gView, vx, vy, &tx, &ty)) {
            gFollow = 0;
            centre_on(tx, ty);
            return;
        }
    }
    if (!map_point(p, &tx, &ty))
        return;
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
    if (l && gW->mode != FW_ASCENSION) {
        FwCommand c;
        memset(&c, 0, sizeof c);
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

static void run_tick(void)
{
    double a = now();
    fw_tick(gW, gThreads);
    gTickMs = gTickMs * 0.9 + (now() - a) * 1000 * 0.1;
    fw_render_take_fx(gW);
    gW->nfx = 0;
    if (gNet)
        fwn_ticked(gNet, gW);
}

int main(void)
{
    Rect r, screen;
    EventRecord ev;
    double last_tick, last_draw = 0, last_status = 0, last_side = 0;
    uint32_t frame = 0;
    int painting = 0, last_tx = -1, last_ty = -1;
    FSSpec doc;
    Boolean print;

    gW = calloc(1, sizeof *gW);
    gThreads = (int)sysconf(_SC_NPROCESSORS_ONLN);
    if (gThreads < 1) gThreads = 1;
    EncoreInitToolbox();
    EncoreSetArrowCursor();
    make_menus();

    /* as large as the screen allows */
    EncoreGetScreenBounds(&screen);
    if (screen.right - screen.left < 400 || screen.bottom - screen.top < 400)
        SetRect(&screen, 0, 0, 640, 480);      /* no screen size: a small one */
    gCW = screen.right - screen.left - 20;
    gCH = screen.bottom - screen.top - 84;   /* room for the menu bar, title and Control Strip */
    if (gCW > 1600) gCW = 1600;
    if (gCH > 1000) gCH = 1000;
    if (gCH < 380) gCH = 380;
    SetRect(&r, 0, 0, (short)gCW, (short)gCH);
    OffsetRect(&r, (short)((screen.right - screen.left - gCW) / 2), 44);
    gWin = NewCWindow(NULL, &r, "\pFirmament", true, noGrowDocProc, (WindowPtr)-1, true, 0);
    gPx = calloc((size_t)gCW * (size_t)gCH, sizeof *gPx);
    gView.x = FW_TOOLBAR_W;
    gView.y = 0;
    gView.w = gCW - FW_TOOLBAR_W;
    gView.h = gCH - STATUS_H;
    gView.minimap = 1;
    gView.threads = gThreads;
    gView.zoom = 4;
    gMacMapW = gView.w;
    gMacMapH = gView.h;
    {
        Rect area;
        SetRect(&area, FW_TOOLBAR_W, 0, (short)gCW, (short)(gCH - STATUS_H));
        if ((gPres = present_new(gWin, &area))) {
            gView.x = 0;
            gView.y = 0;
            present_size(gPres, &gView.w, &gView.h);
        }
    }
    make_world((uint64_t)time(NULL) ^ ((uint64_t)getpid() << 32));
    last_tick = now();

    while (!EncoreQuitRequested()) {
        double t;
        if (WaitNextEvent(everyEvent, &ev, 0, NULL)) {
            WindowPtr w;
            switch (ev.what) {
            case kHighLevelEvent:
                while (EncoreNextDocument(&doc, &print))
                    open_spec(&doc);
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
                    do_menu(MenuSelect(ev.where));
                    break;
                case inDrag: {
                    Rect lim;
                    EncoreGetScreenBounds(&lim);
                    DragWindow(w, ev.where, &lim);
                    if (w == gWin && gPres)
                        present_moved(gPres);
                    break;
                }
                case inGoAway:
                    if (TrackGoAway(w, ev.where)) {
                        if (w == gWin)
                            exit(0);
                        HideWindow(w);
                    }
                    break;
                case inSysWindow:
                    break;
                case inContent:
                    if (w != FrontWindow()) {
                        SelectWindow(w);
                        break;
                    }
                    if (w == gWin)
                        click_world(&ev, &painting, &last_tx, &last_ty);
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
                if (map_point(p, &tx, &ty) && (tx != last_tx || ty != last_ty || frame % 3 == 0)) {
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
                EncoreAlert(2, "\pThe network game is over.", m);
                update_menus();
            }
        }
        if (gNet && !fwn_is_host(gNet)) {
            int k = 0;
            while (gW->tick < fwn_allowed(gNet) && k++ < 16)
                run_tick();
            last_tick = t;
        } else if (gPaused) {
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
        if (gW->winner && !gWinnerShown) {
            unsigned char m[200];
            int me = gW->winner - 1 == my_god();
            gWinnerShown = 1;
            EncorePStrPrintf(m, "%s worshipped in most of the world for long enough to rise above it. "
                             "The world goes on; its gods' powers are stilled.", me ? "You were" : "A rival god was");
            EncoreAlert(1, me ? "\pYou have ascended!" : "\pA rival god has ascended.", m);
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
    return 0;
}
