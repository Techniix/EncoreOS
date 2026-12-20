/*
 * Firmament: a god game for EncoreOS (docs/design/firmament.md). The Mac
 * OS 9 side: window, menus, toolbar, Standard File, the event loop; the
 * world runs in sim.c on every core, and is drawn by render.c.
 *
 * Every change the player makes is a command for the next tick
 * (fw_command), never a direct edit, so the same path will carry other
 * players' commands when multiplayer comes.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include <Encore/Encore.h>

#include "render.h"
#include "sim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { mApple = 128, mFile, mWorld, mPowers, mBrush };
enum { iAbout = 1 };
enum { iNew = 1, iOpen, iSep1, iSave, iSaveAs, iSep2, iQuit };
enum { iPause = 1, iSep3, iSlow, iNormal, iFast, iFastest, iSep4, iZoomIn, iZoomOut, iSep5, iKingdoms };

#define STATUS_H 20
#define FILE_TYPE 0x46774c64u     /* 'FwLd' */
#define CREATOR 0x456e466du       /* 'EnFm' */

static FwWorld *gW;
static WindowPtr gWin;
static uint32_t *gPx;
static int gCW, gCH;              /* content size */
static FwView gView;
static int gPower = P_FOLK, gBrush = 1, gSpeed = 1, gPaused, gThreads;
static MenuHandle gMenus[5];
static FSSpec gFile;
static int gHaveFile, gDirty;
static char gInfo[200];
static double gTickMs;

static const int kTicksPerSecond[4] = { 4, 10, 20, 40 };

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}

static void pstr(unsigned char *p, const char *s)
{
    size_t n = strlen(s);
    if (n > 255) n = 255;
    p[0] = (unsigned char)n;
    memcpy(p + 1, s, n);
}

static void set_title(void)
{
    unsigned char t[80];
    char name[64];
    if (gHaveFile) {
        memcpy(name, gFile.name + 1, gFile.name[0]);
        name[gFile.name[0]] = 0;
    } else {
        strcpy(name, "Untitled World");
    }
    snprintf((char *)t + 1, 79, "Firmament - %s", name);
    t[0] = (unsigned char)strlen((char *)t + 1);
    SetWTitle(gWin, t);
}

/* ------------------------------------------------------------ the view */

static void clamp_camera(void)
{
    int vw = gView.w / gView.zoom, vh = gView.h / gView.zoom;
    if (gView.cam_x > FW_W - vw) gView.cam_x = FW_W - vw;
    if (gView.cam_y > FW_H - vh) gView.cam_y = FW_H - vh;
    if (gView.cam_x < 0) gView.cam_x = 0;
    if (gView.cam_y < 0) gView.cam_y = 0;
    if (vw >= FW_W) gView.cam_x = -(vw - FW_W) / 2;
    if (vh >= FW_H) gView.cam_y = -(vh - FW_H) / 2;
}

static void zoom(int dz)
{
    int z = gView.zoom + dz;
    int cx = gView.cam_x + gView.w / gView.zoom / 2, cy = gView.cam_y + gView.h / gView.zoom / 2;
    if (z < 1 || z > 8)
        return;
    gView.zoom = z;
    gView.cam_x = cx - gView.w / z / 2;
    gView.cam_y = cy - gView.h / z / 2;
    clamp_camera();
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
    else
        snprintf(line, sizeof line, "%s%s - day %u - %d people, %d villages, %d kingdoms, %d animals - "
                 "%d cores, %.1f ms a tick", gPaused ? "Paused" : speeds[gSpeed], gPaused ? "" : " speed",
                 gW->tick / 100, st.people, st.villages, st.kingdoms, st.creatures - st.people,
                 gThreads, gTickMs);
    pstr(s, line);
    SetPortWindowPort(gWin);
    SetRect(&r, 0, gCH - STATUS_H, gCW, gCH);
    EraseRect(&r);
    MoveTo(0, gCH - STATUS_H);
    LineTo(gCW, gCH - STATUS_H);
    TextFont(1);                 /* the application font, Geneva */
    TextSize(10);
    MoveTo(FW_TOOLBAR_W + 6, gCH - 6);
    DrawString(s);
    TextFont(0);
    TextSize(0);
}

static void draw_world(uint32_t frame)
{
    fw_render_toolbar(gPx, gCW, gCH - STATUS_H, gPower, gBrush);
    fw_render_map(gW, &gView, gPx, gCW, frame);
    EncoreDrawPixels(gWin, 0, 0, (short)gCW, (short)(gCH - STATUS_H), gPx, gCW);
}

/* ---------------------------------------------------------- the menus */

static void update_menus(void)
{
    for (int i = iSlow; i <= iFastest; i++)
        CheckItem(gMenus[2], (short)i, i - iSlow == gSpeed);
    CheckItem(gMenus[2], iPause, gPaused);
    CheckItem(gMenus[2], iKingdoms, gView.kingdoms);
    for (int p = 0; p < P_COUNT; p++)
        CheckItem(gMenus[3], (short)(p + 1), p == gPower);
    for (int b = 0; b < 4; b++)
        CheckItem(gMenus[4], (short)(b + 1), b == gBrush);
}

static void make_menus(void)
{
    unsigned char s[64];
    gMenus[0] = NewMenu(mApple, "\p\024");
    AppendMenu(gMenus[0], "\pAbout Firmament...;(-");
    AppendResMenu(gMenus[0], 0x44525652u);      /* 'DRVR': desk accessories */
    gMenus[1] = NewMenu(mFile, "\pFile");
    AppendMenu(gMenus[1], "\pNew World/N;Open World.../O;(-;Save/S;Save As...;(-;Quit/Q");
    gMenus[2] = NewMenu(mWorld, "\pWorld");
    AppendMenu(gMenus[2], "\pPause/P;(-;Slow;Normal;Fast;Very Fast;(-;Zoom In/=;Zoom Out/-;(-;Show Kingdoms/K");
    gMenus[3] = NewMenu(mPowers, "\pPowers");
    for (int p = 0; p < P_COUNT; p++) {
        pstr(s, fw_power_names[p]);
        AppendMenu(gMenus[3], "\px");
        SetMenuItemText(gMenus[3], (short)(p + 1), s);
    }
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
    LONGINT n = (LONGINT)FW_STATE_SIZE;
    OSErr e;
    FSpDelete((FSSpecPtr)spec);
    e = FSpCreate((FSSpecPtr)spec, CREATOR, FILE_TYPE, smSystemScript);
    if (e == noErr)
        e = FSpOpenDF((FSSpecPtr)spec, fsRdWrPerm, &ref);
    if (e == noErr) {
        e = FSWrite(ref, &n, gW);
        SetEOF(ref, n);
        FSClose(ref);
    }
    if (e != noErr) {
        unsigned char m[96];
        pstr(m, "The world could not be saved.");
        EncoreAlert(0, m, "\pCheck that the disk has room and is not locked.");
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

static void open_spec(const FSSpec *spec)
{
    static FwWorld load;
    short ref;
    LONGINT n = (LONGINT)FW_STATE_SIZE;
    OSErr e = FSpOpenDF((FSSpecPtr)spec, fsRdPerm, &ref);
    if (e == noErr) {
        e = FSRead(ref, &n, &load);
        FSClose(ref);
    }
    if (e != noErr || n != (LONGINT)FW_STATE_SIZE || load.magic != 0x46774c64 || load.version != 1) {
        EncoreAlert(0, "\pThis is not a Firmament world, or it was made by another version.",
                    "\pFirmament 0.1 opens worlds saved by Firmament 0.1.");
        return;
    }
    memcpy(gW, &load, FW_STATE_SIZE);
    gW->ncmd = 0;
    gFile = *spec;
    gHaveFile = 1;
    gDirty = 0;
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

static void new_world(void)
{
    fw_generate(gW, (uint64_t)time(NULL) ^ ((uint64_t)getpid() << 32));
    gHaveFile = 0;
    gDirty = 0;
    set_title();
}

static void about(void)
{
    EncoreAlert(1, "\pFirmament 0.1",
                "\pA god game for EncoreOS. Its world runs on every core of the PC's processor "
                "as x86-64 code, inside Mac OS 9. Open source (MIT), by Techniix.");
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
        case iQuit: exit(0);
        }
        break;
    case mWorld:
        if (item == iPause) gPaused = !gPaused;
        else if (item >= iSlow && item <= iFastest) gSpeed = item - iSlow, gPaused = 0;
        else if (item == iZoomIn) zoom(1);
        else if (item == iZoomOut) zoom(-1);
        else if (item == iKingdoms) gView.kingdoms = !gView.kingdoms;
        break;
    case mPowers:
        gPower = item - 1;
        break;
    case mBrush:
        gBrush = item - 1;
        break;
    }
    HiliteMenu(0);
    update_menus();
}

/* -------------------------------------------------------------- input */

/* the tile under a point in the window, or -1 */
static int map_point(Point p, int *tx, int *ty)
{
    int x = p.h - gView.x, y = p.v - gView.y;
    if (x < 0 || y < 0 || x >= gView.w || y >= gView.h)
        return 0;
    *tx = gView.cam_x + x / gView.zoom;
    *ty = gView.cam_y + y / gView.zoom;
    return *tx >= 0 && *ty >= 0 && *tx < FW_W && *ty < FW_H;
}

static void use_power(int tx, int ty)
{
    FwCommand c;
    if (gPower == P_INSPECT) {
        fw_describe(gW, tx, ty, gInfo, sizeof gInfo);
        return;
    }
    memset(&c, 0, sizeof c);
    c.tick = gW->tick;            /* applied at the start of the next tick */
    c.player = 0;
    c.power = (uint8_t)gPower;
    c.brush = (uint8_t)gBrush;
    c.x = (int16_t)tx;
    c.y = (int16_t)ty;
    fw_command(gW, &c);
    gDirty = 1;
}

/* powers that act once a click, not while the button is held */
static int one_shot(int p)
{
    return p == P_METEOR || p == P_LIGHTNING || p >= P_FOLK;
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
    case ' ': gPaused = !gPaused; break;
    case 0x1c: gView.cam_x -= 16 / gView.zoom + 2; break;   /* arrows */
    case 0x1d: gView.cam_x += 16 / gView.zoom + 2; break;
    case 0x1e: gView.cam_y -= 16 / gView.zoom + 2; break;
    case 0x1f: gView.cam_y += 16 / gView.zoom + 2; break;
    case '=': case '+': zoom(1); break;
    case '-': zoom(-1); break;
    case 'k': case 'K': gView.kingdoms = !gView.kingdoms; break;
    }
    clamp_camera();
    update_menus();
}

int main(void)
{
    Rect r, screen;
    EventRecord ev;
    double last_tick, last_draw = 0, last_status = 0;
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

    /* as large as the screen allows, up to the whole world at 2x */
    EncoreGetScreenBounds(&screen);
    if (screen.right - screen.left < 400 || screen.bottom - screen.top < 400)
        SetRect(&screen, 0, 0, 640, 480);      /* no screen size: a small one */
    gCW = FW_TOOLBAR_W + FW_W * 2;
    gCH = FW_H * 2 + STATUS_H;
    if (gCW > screen.right - screen.left - 20) gCW = screen.right - screen.left - 20;
    if (gCH > screen.bottom - screen.top - 70) gCH = screen.bottom - screen.top - 70;
    if (gCH < 370) gCH = 370;
    SetRect(&r, 0, 0, (short)gCW, (short)gCH);
    OffsetRect(&r, (short)((screen.right - screen.left - gCW) / 2), 50);
    gWin = NewCWindow(NULL, &r, "\pFirmament", true, noGrowDocProc, (WindowPtr)-1, true, 0);
    gPx = calloc((size_t)gCW * (size_t)gCH, sizeof *gPx);
    gView.x = FW_TOOLBAR_W;
    gView.y = 0;
    gView.w = gCW - FW_TOOLBAR_W;
    gView.h = gCH - STATUS_H;
    gView.zoom = 2;
    gView.cam_x = (FW_W - gView.w / 2) / 2;
    gView.cam_y = (FW_H - gView.h / 2) / 2;
    clamp_camera();
    new_world();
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
                BeginUpdate(gWin);
                draw_world(frame);
                draw_status();
                EndUpdate(gWin);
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
                    break;
                }
                case inGoAway:
                    if (TrackGoAway(w, ev.where))
                        exit(0);
                    break;
                case inSysWindow:
                    break;
                case inContent: {
                    Point p;
                    int tx, ty, pw = gPower, br = gBrush;
                    if (w != FrontWindow()) {
                        SelectWindow(w);
                        break;
                    }
                    EncoreGetMouseInWindow(gWin, &p);
                    if (p.h < FW_TOOLBAR_W) {
                        if (fw_toolbar_hit(p.h, p.v, &pw, &br)) {
                            gPower = pw;
                            gBrush = br;
                            gInfo[0] = 0;
                            snprintf(gInfo, sizeof gInfo, "%s", fw_power_names[gPower]);
                            update_menus();
                        }
                    } else if (map_point(p, &tx, &ty)) {
                        gInfo[0] = 0;
                        use_power(tx, ty);
                        painting = !one_shot(gPower) && gPower != P_INSPECT;
                        last_tx = tx;
                        last_ty = ty;
                    }
                    break;
                }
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
                    use_power(tx, ty);
                    last_tx = tx;
                    last_ty = ty;
                }
            }
        }

        /* the world: whole ticks at the chosen speed */
        t = now();
        if (gPaused) {
            last_tick = t;
        } else {
            double step = 1.0 / kTicksPerSecond[gSpeed];
            int n = 0;
            while (t - last_tick >= step && n < 8) {
                double a = now();
                fw_tick(gW, gThreads);
                gTickMs = gTickMs * 0.9 + (now() - a) * 1000 * 0.1;
                last_tick += step;
                n++;
            }
            if (t - last_tick > 1)
                last_tick = t;           /* behind: do not try to catch up */
        }
        /* drawing: up to 25 frames a second, the status line twice a second */
        if (t - last_draw >= 0.04) {
            frame++;
            draw_world(frame);
            last_draw = t;
        }
        if (t - last_status >= 0.5) {
            draw_status();
            last_status = t;
            if (!painting && gPower != P_INSPECT)
                gInfo[0] = 0;
        }
        if (t - last_draw < 0.03)
            usleep(2000);
    }
    return 0;
}
