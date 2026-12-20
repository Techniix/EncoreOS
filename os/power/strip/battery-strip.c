/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Battery: the Control Strip module for the PC's battery.
 *
 * In the spirit of the PowerBook's battery module (docs/design/
 * host-settings-map.md, "Battery"): the cell shows a battery whose fill
 * is the charge, a plug while on mains power and a bolt while charging,
 * and beside it the percentage or the time left. A click opens:
 *
 *     Battery: 60% (On Battery)                 (dimmed)
 *     About 2 hours 35 minutes left             (dimmed, when known)
 *     Battery condition: Good (88% of new)      (dimmed, when known)
 *     -----------------
 *   • Show Percentage
 *     Show Time Remaining
 *     Show Battery Only
 *     -----------------
 *     Sleep
 *
 * At 10 % and again at 5 % on battery, a Notification Manager alert says
 * so, as a PowerBook does. A PC with no battery leaves the module out.
 *
 * Data: the Encore Bridge, power.status every 5 s (encored reads sysfs;
 * no waiting on hardware). The display choice is kept by encored
 * (power-strip-show) so it survives restarts.
 *
 * Built and packaged like EncoreOS Wi-Fi's module (os/wifi/strip): a
 * PowerPC fragment in the data fork exporting ControlStripModule, type
 * 'sdev'; all state in one system-heap block; the cell redraws itself at
 * tickle time through a port proven alive. The battery drawing is
 * EncoreOS's own, made with QuickDraw.
 */
#include <Multiverse.h>
#include <string.h>
#include <stdio.h>

#include "../../wifi/strip/strip_compat.h"
#include "../../wifi/core/wifimac.h"
#include "../core/powercore.h"

#define kMenuID     246
#define kPollTicks  300               /* every 5 s */
#define kBufSize    4096
#define kBattW      22                /* body 20 + nub 2 */
#define kBattH      11

typedef struct {
    wm_bridge bridge;
    uint8_t *buf;
    pc_status s;
    Boolean have;                     /* s holds an answer */
    unsigned long lastPoll;
    int mode;                         /* PC_SHOW_* */
    int warned;                       /* pc_warning's memory */
    /* drawing */
    GrafPtr cachePort;
    Rect cacheRect;
    Boolean haveCache;
    char shownText[16];
    uint32_t shownPercent;
    uint32_t shownAc;
    char shownState[16];
    short width;
    /* a low-battery notice */
    NMRec nm;
    Str255 nmText;
    Boolean nmUp;
} State;

static void GetMode(void *user, const char *key, const char *value)
{
    State *st = (State *)user;
    if (strcmp(key, "power-strip-show")) return;
    st->mode = !strcmp(value, "time") ? PC_SHOW_TIME : !strcmp(value, "nothing") ? PC_SHOW_NOTHING : PC_SHOW_PERCENT;
}

static void Notify(State *st, const char *msg)
{
    size_t n = strlen(msg);
    if (n > 255) n = 255;
    if (st->nmUp) NMRemove(&st->nm);
    st->nmText[0] = (unsigned char)n;
    memcpy(st->nmText + 1, msg, n);
    memset(&st->nm, 0, sizeof st->nm);
    st->nm.qType = 8;                         /* nmType */
    st->nm.nmSound = (Handle)-1;              /* the system alert sound */
    st->nm.nmStr = st->nmText;
    st->nm.nmResp = (ProcPtr)-1;              /* removes itself when dismissed */
    st->nmUp = NMInstall(&st->nm) == noErr;
}

static void Poll(State *st)
{
    eb_conn *c;
    st->lastPoll = TickCount();
    if (!(c = wm_conn(&st->bridge))) return;
    if (wm_done(&st->bridge, eb_power_status(c, &st->s.ac, &st->s.batteries, &st->s.percent,
                                             st->s.state, sizeof st->s.state, &st->s.minutes, &st->s.health,
                                             &st->s.cycles, &st->s.limit, &st->s.can_limit,
                                             st->s.profile, sizeof st->s.profile)) != EB_OK)
        return;
    st->have = true;
    switch (pc_warning(&st->s, &st->warned)) {
    case 1: {
        char m[200];
        snprintf(m, sizeof m, "The battery is getting low (%lu%% left). Connect the computer to power soon, "
                 "or save your work.", (unsigned long)st->s.percent);
        Notify(st, m);
        break;
    }
    case 2: {
        char m[200];
        snprintf(m, sizeof m, "The battery is almost empty (%lu%% left). Save your work now and connect the "
                 "computer to power; it will go to sleep or turn off on its own shortly.",
                 (unsigned long)st->s.percent);
        Notify(st, m);
        break;
    }
    }
}

/* --- drawing -------------------------------------------------------------- */

/* The width is fixed per display choice (room for "100%" or "10:00" in
 * Geneva 9), so the strip is not reshuffled as the numbers change and no
 * port is touched to measure text at tickle time. */
static short CellWidth(State *st)
{
    short text = st->mode == PC_SHOW_PERCENT ? 28 : st->mode == PC_SHOW_TIME ? 30 : 0;
    if (!st->s.batteries && st->have) text = 0;
    return (short)(4 + kBattW + text + 10);
}

/* EncoreOS's own battery: a body with a nub on the right, filled from the
 * left by the charge; a plug or a bolt in the middle while on mains. */
static void DrawBattery(State *st, short left, short top)
{
    Rect body, nub, fill;
    RGBColor black = { 0, 0, 0 }, red = { 0xDDDD, 0, 0 }, white = { 0xFFFF, 0xFFFF, 0xFFFF };
    int f;
    SetRect(&body, left, top, (short)(left + kBattW - 2), (short)(top + kBattH));
    SetRect(&nub, body.right, (short)(top + 3), (short)(body.right + 2), (short)(top + kBattH - 3));
    RGBForeColor(&white);
    PaintRect(&body);
    RGBForeColor(&black);
    FrameRect(&body);
    PaintRect(&nub);
    fill = body;
    InsetRect(&fill, 2, 2);
    f = pc_fill(st->s.percent, fill.right - fill.left);
    fill.right = (short)(fill.left + f);
    if (f > 0) {
        if (!st->s.ac && st->s.percent <= 10) RGBForeColor(&red);
        PaintRect(&fill);
        RGBForeColor(&black);
    }
    if (st->s.ac) {
        /* a small white-edged mark in the middle: a bolt when charging,
           a plug otherwise */
        short cx = (short)((body.left + body.right) / 2), cy = (short)(top + kBattH / 2);
        PenState ps;
        GetPenState(&ps);
        if (!strcmp(st->s.state, "charging")) {
            static const signed char bolt[][2] = { {1,-4},{-2,0},{1,0},{-1,4} };
            int pass, i;
            for (pass = 0; pass < 2; pass++) {
                RGBForeColor(pass ? &black : &white);
                PenSize(pass ? 1 : 3, pass ? 1 : 3);
                MoveTo((short)(cx + bolt[0][0] - (pass ? 0 : 1)), (short)(cy + bolt[0][1] - (pass ? 0 : 1)));
                for (i = 1; i < 4; i++)
                    LineTo((short)(cx + bolt[i][0] - (pass ? 0 : 1)), (short)(cy + bolt[i][1] - (pass ? 0 : 1)));
            }
        } else {
            Rect p;
            SetRect(&p, (short)(cx - 2), (short)(cy - 2), (short)(cx + 3), (short)(cy + 2));
            RGBForeColor(&white);
            InsetRect(&p, -1, -1);
            PaintRect(&p);
            InsetRect(&p, 1, 1);
            RGBForeColor(&black);
            PaintRect(&p);
            MoveTo((short)(cx - 1), (short)(cy - 4)); LineTo((short)(cx - 1), (short)(cy - 3));
            MoveTo((short)(cx + 1), (short)(cy - 4)); LineTo((short)(cx + 1), (short)(cy - 3));
            MoveTo(cx, (short)(cy + 2)); LineTo(cx, (short)(cy + 4));
        }
        SetPenState(&ps);
    }
    RGBForeColor(&black);
}

static void DrawCell(State *st, const Rect *r, Boolean erase)
{
    short x, y, i;
    char t[16];
    if (erase) {
        Rect g = *r;
        InsetRect(&g, 1, 1);
        EraseRect(&g);
    }
    DrawBattery(st, (short)(r->left + 4), (short)(r->top + (r->bottom - r->top - kBattH) / 2));
    pc_cell_text(&st->s, st->mode, t, sizeof t);
    if (t[0]) {
        Str255 s;
        wm_pstr(s, t);
        TextFont(1);
        TextSize(9);
        MoveTo((short)(r->left + 4 + kBattW + 3), (short)(r->top + (r->bottom - r->top) / 2 + 4));
        DrawString(s);
        TextFont(0);
        TextSize(0);
    }
    x = (short)(r->right - 7);
    y = (short)(r->top + (r->bottom - r->top - 7) / 2);
    for (i = 0; i < 4; i++) {
        MoveTo(x + i, (short)(y + i));
        LineTo(x + i, (short)(y + 6 - i));
    }
    strcpy(st->shownText, t);
    st->shownPercent = st->s.percent;
    st->shownAc = st->s.ac;
    strcpy(st->shownState, st->s.state);
}

static Boolean Changed(const State *st)
{
    char t[16];
    pc_cell_text(&st->s, st->mode, t, sizeof t);
    return strcmp(t, st->shownText) || st->shownPercent != st->s.percent || st->shownAc != st->s.ac
           || strcmp(st->shownState, st->s.state);
}

/* The same check as EncoreOS Wi-Fi's: never draw through a port that may
 * have gone away. */
static Boolean PortLooksAlive(GrafPtr p, const Rect *cell)
{
    unsigned long a = (unsigned long)p, h, m;
    short *pr;
    if (a < 0x1000 || (a & 1)) return false;
    if ((*(short *)((char *)p + 6) & 0xC000) != 0xC000) return false;
    h = *(unsigned long *)((char *)p + 2);
    if (h < 0x1000 || (h & 1)) return false;
    m = *(unsigned long *)h;
    if (m < 0x1000 || (m & 1)) return false;
    if (!(*(short *)((char *)m + 4) & 0x8000)) return false;
    pr = (short *)((char *)p + 16);
    return cell->top >= pr[0] && cell->left >= pr[1] && cell->bottom <= pr[2] && cell->right <= pr[3];
}

/* --- the menu ------------------------------------------------------------- */

static short AddLine(MenuHandle m, const char *text, Boolean enabled)
{
    Str255 s;
    short item;
    AppendMenu(m, "\px");
    item = CountMItems(m);
    wm_pstr(s, text);
    SetMenuItemText(m, item, s);
    if (!enabled) DisableItem(m, item);
    return item;
}

static void SaveMode(State *st)
{
    static const char *const words[] = { "percent", "time", "nothing" };
    const char *k[1] = { "power-strip-show" }, *v[1];
    eb_conn *c;
    v[0] = words[st->mode];
    if ((c = wm_conn(&st->bridge))) wm_done(&st->bridge, eb_prefs_set(c, k, v, 1, NULL, NULL, NULL, NULL));
}

/* "Power Settings...": the EncoreOS control panel (its Power section has
 * the lid, power button, performance and charge limit), opened by the
 * Finder as if double-clicked. */
#ifndef kOnSystemDisk
#define kOnSystemDisk (-32768)
#endif
#ifndef kControlPanelFolderType
#define kControlPanelFolderType 'ctrl'
#endif

static void OpenPowerSettings(void)
{
    short vRef;
    long dir;
    FSSpec spec;
    AliasHandle alias = NULL;
    AEAddressDesc finder;
    AEDescList list;
    AppleEvent ev, reply;
    OSType sig = 'MACS';
    /* at its Power section (the panel reads this note once) */
    {
        short pv, ref;
        long pd, len = 5;
        FSSpec note;
        if (FindFolder(kOnSystemDisk, 'pref', false, &pv, &pd) == noErr &&
            FSMakeFSSpec(pv, pd, "\pEncoreOS Panel Section", &note) != noErr &&
            FSpCreate(&note, 'EnCP', 'TEXT', smSystemScript) == noErr &&
            FSpOpenDF(&note, fsWrPerm, &ref) == noErr) {
            FSWrite(ref, &len, "Power");
            FSClose(ref);
        }
    }
    if (FindFolder(kOnSystemDisk, kControlPanelFolderType, false, &vRef, &dir) != noErr ||
        FSMakeFSSpec(vRef, dir, "\pEncoreOS", &spec) != noErr || NewAliasMinimal(&spec, &alias) != noErr)
        return;
    if (AECreateDesc(typeApplSignature, &sig, sizeof sig, &finder) == noErr) {
        if (AECreateList(NULL, 0, false, &list) == noErr) {
            HLock((Handle)alias);
            AEPutPtr(&list, 1, typeAlias, *alias, GetHandleSize((Handle)alias));
            HUnlock((Handle)alias);
            if (AECreateAppleEvent(kCoreEventClass, kAEOpenDocuments, &finder, kAutoGenerateReturnID,
                                   kAnyTransactionID, &ev) == noErr) {
                AEPutParamDesc(&ev, keyDirectObject, &list);
                AESend(&ev, &reply, kAENoReply, kAENormalPriority, kAEDefaultTimeout, NULL, NULL);
                AEDisposeDesc(&ev);
            }
            AEDisposeDesc(&list);
        }
        AEDisposeDesc(&finder);
    }
    DisposeHandle((Handle)alias);
}

/* Returns true when the cell's width may have changed. */
static Boolean Click(State *st, const Rect *cell)
{
    MenuHandle m;
    short chosen, showPct, showTime, showNone, sleep, settings;
    char line[96];
    eb_conn *c;

    Poll(st);
    m = NewMenu(kMenuID, "\pBattery");
    if (!m) return false;
    pc_head(&st->s, line, sizeof line);
    AddLine(m, st->have ? line : "Battery: Not Available", false);
    pc_time_line(&st->s, line, sizeof line);
    if (line[0]) AddLine(m, line, false);
    pc_condition(&st->s, line, sizeof line);
    if (line[0]) AddLine(m, line, false);
    AppendMenu(m, "\p(-");
    showPct = AddLine(m, "Show Percentage", true);
    showTime = AddLine(m, "Show Time Remaining", true);
    showNone = AddLine(m, "Show Battery Only", true);
    SetItemMark(m, st->mode == PC_SHOW_PERCENT ? showPct : st->mode == PC_SHOW_TIME ? showTime : showNone,
                sdevMenuItemMark);
    AppendMenu(m, "\p(-");
    sleep = AddLine(m, "Sleep", st->have);
    settings = AddLine(m, "Power Settings\311", true);

    InsertMenu(m, -1);
    chosen = SBTrackPopupMenu(cell, m);
    DeleteMenu(kMenuID);
    DisposeMenu(m);

    if (chosen <= 0) return false;
    if (chosen == showPct || chosen == showTime || chosen == showNone) {
        st->mode = chosen == showPct ? PC_SHOW_PERCENT : chosen == showTime ? PC_SHOW_TIME : PC_SHOW_NOTHING;
        SaveMode(st);
        return true;
    }
    if (chosen == settings) {
        OpenPowerSettings();
        return false;
    }
    if (chosen == sleep && (c = wm_conn(&st->bridge))) {
        if (wm_done(&st->bridge, eb_power_sleep(c)) != EB_OK) SysBeep(1);
    }
    return false;
}

static void Help(State *st, const Rect *cell)
{
    char text[300], a[96], b[96];
    Str255 s;
    if (!st->have) {
        snprintf(text, sizeof text, "Battery information is not available: EncoreOS is not answering.");
    } else {
        pc_head(&st->s, a, sizeof a);
        pc_time_line(&st->s, b, sizeof b);
        snprintf(text, sizeof text, "%s%s%s. Click for battery choices and Sleep.", a, b[0] ? ". " : "", b);
    }
    wm_pstr(s, text);
    SBShowHelpString(cell, s);
}

/* --- the entry point ------------------------------------------------------ */

pascal long ControlStripModule(long message, long params, Rect *statusRect, GrafPtr statusPort)
{
    State *st = (State *)params;
    switch (message) {
    case sdevInitModule: {
        eb_conn *c;
        State *ns = (State *)NewPtrSysClear(sizeof(State));
        if (!ns) return -1;
        ns->buf = (uint8_t *)NewPtrSys(kBufSize);
        wm_bridge_init(&ns->bridge, ns->buf, ns->buf ? kBufSize : 0);
        Poll(ns);
        /* Desktops have no battery: no module. Without an answer yet
           (EncoreOS still starting) the module stays and finds out. */
        if (ns->have && ns->s.batteries == 0) {
            if (ns->buf) DisposePtr((Ptr)ns->buf);
            DisposePtr((Ptr)ns);
            return -1;
        }
        if ((c = wm_conn(&ns->bridge))) wm_done(&ns->bridge, eb_prefs_get(c, GetMode, ns));
        ns->width = CellWidth(ns);
        return (long)ns;
    }
    case sdevCloseModule:
        if (st) {
            if (st->nmUp) NMRemove(&st->nm);
            if (st->buf) DisposePtr((Ptr)st->buf);
            DisposePtr((Ptr)st);
        }
        return 0;
    case sdevFeatures:
        return (1L << sdevWantMouseClicks) | (1L << sdevDontAutoTrack) | (1L << sdevHasCustomHelp);
    case sdevGetDisplayWidth:
        if (st) st->width = CellWidth(st);
        return st ? st->width : 4 + kBattW + 10;
    case sdevPeriodicTickle:
        if (!st) return 0;
        if (TickCount() - st->lastPoll >= kPollTicks) {
            Poll(st);
            if (CellWidth(st) != st->width) return 1L << sdevResizeDisplay;
            if (st->haveCache && Changed(st) && SBIsControlStripVisible()) {
                if (PortLooksAlive(st->cachePort, &st->cacheRect)) {
                    GrafPtr save;
                    GetPort(&save);
                    SetPort(st->cachePort);
                    DrawCell(st, &st->cacheRect, true);
                    SetPort(save);
                } else {
                    st->haveCache = false;
                }
            }
        }
        return 0;
    case sdevDrawStatus:
        if (statusPort) SetPort(statusPort);
        if (st && statusRect && statusPort) {
            st->cachePort = statusPort;
            st->cacheRect = *statusRect;
            st->haveCache = true;
            DrawCell(st, statusRect, false);
        }
        return 0;
    case sdevMouseClick:
        if (st && statusRect && Click(st, statusRect) && CellWidth(st) != st->width)
            return 1L << sdevResizeDisplay;
        if (st && statusRect && st->haveCache && PortLooksAlive(st->cachePort, &st->cacheRect)) {
            GrafPtr save;
            GetPort(&save);
            SetPort(st->cachePort);
            DrawCell(st, &st->cacheRect, true);
            SetPort(save);
        }
        return 0;
    case sdevShowBalloonHelp:
        if (st && statusRect) Help(st, statusRect);
        return 0;
    default:
        return 0;
    }
}
