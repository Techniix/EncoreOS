/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Brightness: the Control Strip module for a laptop's display
 * brightness, in the spirit of the PowerBook's (rule 10: every PC setting
 * reachable from Mac OS 9). The cell shows a sun; the menu:
 *
 *     Brightness:              (dimmed)
 *     Brightest                (100 %)
 *     ...                      (a level each, the nearest marked)
 *     Dimmest                  (10 %)
 *     ---
 *     Keyboard Light:          (on laptops that have one)
 *     Brightest, ..., Off
 *
 * The PC's backlight (encored power.brightness / power.set_brightness,
 * /sys/class/backlight) and its keyboard's (power.keyboard_light). On PCs
 * with neither (desktops) the module does not load. Built and packaged like EncoreOS's other modules (os/wifi/strip).
 */
#include <Multiverse.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "../../installer/appearance_compat.h"
#include "../../wifi/strip/strip_compat.h"
#include "../../wifi/core/wifimac.h"

#define kMenuID    248
#define kBufSize   4096
#define kCellW     30
#define kAsIs      255          /* power.keyboard_light: only asks */

static const short kLevels[] = { 100, 85, 70, 55, 40, 25, 10 };
enum { kLevelCount = sizeof kLevels / sizeof kLevels[0] };

typedef struct {
    wm_bridge bridge;
    uint8_t *buf;
    Boolean have;          /* encored answered */
    uint32_t available, percent;
    uint32_t levels, light;     /* the keyboard's: levels above off (0: none), and the one it is at */
} State;

static void Poll(State *st)
{
    eb_conn *c;
    if ((c = wm_conn(&st->bridge)) &&
        wm_done(&st->bridge, eb_power_brightness(c, &st->available, &st->percent)) == EB_OK)
        st->have = true;
    if ((c = wm_conn(&st->bridge)) &&
        wm_done(&st->bridge, eb_power_keyboard_light(c, kAsIs, &st->levels, &st->light)) != EB_OK)
        st->levels = 0;         /* an EncoreOS without it */
}

/* --- drawing ---------------------------------------------------------------- */

/* A sun: a disc with eight rays. */
static void DrawCell(const Rect *r)
{
    Rect disc;
    short cx = (short)(r->left + 12), cy = (short)((r->top + r->bottom) / 2), x, y, i;
    static const signed char rays[8][4] = {
        { 0, -8, 0, -6 }, { 0, 6, 0, 8 }, { -8, 0, -6, 0 }, { 6, 0, 8, 0 },
        { -6, -6, -5, -5 }, { 5, 5, 6, 6 }, { -6, 6, -5, 5 }, { 5, -5, 6, -6 },
    };
    SetRect(&disc, (short)(cx - 4), (short)(cy - 4), (short)(cx + 5), (short)(cy + 5));
    PaintOval(&disc);
    for (i = 0; i < 8; i++) {
        MoveTo((short)(cx + rays[i][0]), (short)(cy + rays[i][1]));
        LineTo((short)(cx + rays[i][2]), (short)(cy + rays[i][3]));
    }
    /* the strip's pop-up arrow */
    x = (short)(r->right - 7);
    y = (short)(r->top + (r->bottom - r->top - 7) / 2);
    for (i = 0; i < 4; i++) {
        MoveTo(x + i, (short)(y + i));
        LineTo(x + i, (short)(y + 6 - i));
    }
}

/* --- the menu ------------------------------------------------------------------ */

static short Add(MenuHandle m, const char *text, Boolean enabled)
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

static void InContext(ModalFilterUPP filter, short *item)
{
    SBModalDialogInContext(filter, item);
}

/* StandardAlert drew no text inside the Control Strip; wm_alert does. */
static void Tell(const char *title, const char *text)
{
    wm_alert(InContext, title, text, "OK", NULL);
}

static void Click(State *st, const Rect *cell)
{
    MenuHandle m;
    short chosen, first, keys = 0, i, nearest = 0;
    char line[32];
    eb_conn *c;
    uint32_t now;

    Poll(st);
    m = NewMenu(kMenuID, "\pBrightness");
    if (!m) return;
    Add(m, st->available ? "Brightness:" : "This display has no brightness control", false);
    first = (short)(CountMItems(m) + 1);
    if (st->available) {
        for (i = 0; i < kLevelCount; i++) {
            if (i == 0) snprintf(line, sizeof line, "Brightest");
            else if (i == kLevelCount - 1) snprintf(line, sizeof line, "Dimmest");
            else snprintf(line, sizeof line, "%d%%", kLevels[i]);
            Add(m, line, true);
            if (abs((int)st->percent - kLevels[i]) < abs((int)st->percent - kLevels[nearest])) nearest = i;
        }
        SetItemMark(m, (short)(first + nearest), sdevMenuItemMark);
    }
    if (st->levels) {
        AppendMenu(m, "\p(-");
        Add(m, "Keyboard Light:", false);
        keys = (short)(CountMItems(m) + 1);
        for (i = 0; i <= (short)st->levels; i++) {
            short level = (short)(st->levels - i);
            if (level == 0) snprintf(line, sizeof line, "Off");
            else if (st->levels == 1) snprintf(line, sizeof line, "On");
            else if (i == 0) snprintf(line, sizeof line, "Brightest");
            else snprintf(line, sizeof line, "%d%%", (int)(level * 100 / (short)st->levels));
            Add(m, line, true);
        }
        SetItemMark(m, (short)(keys + st->levels - st->light), sdevMenuItemMark);
    }
    InsertMenu(m, -1);
    chosen = SBTrackPopupMenu(cell, m);
    DeleteMenu(kMenuID);
    DisposeMenu(m);

    if (keys && chosen >= keys && chosen <= keys + (short)st->levels) {
        if (!(c = wm_conn(&st->bridge)) ||
            wm_done(&st->bridge, eb_power_keyboard_light(c, st->levels - (uint32_t)(chosen - keys), &st->levels, &st->light)) != EB_OK)
            Tell("The keyboard's light could not be changed.", c ? c->error : "EncoreOS is not answering.");
        return;
    }
    if (chosen < first || chosen >= first + kLevelCount || !st->available) return;
    if (!(c = wm_conn(&st->bridge)) ||
        wm_done(&st->bridge, eb_power_set_brightness(c, (uint32_t)kLevels[chosen - first], &now)) != EB_OK) {
        Tell("The brightness could not be changed.", c ? c->error : "EncoreOS is not answering.");
        return;
    }
    st->percent = now;
}

static void Help(const Rect *cell)
{
    Str255 s;
    wm_pstr(s, "Make the display, or the light of a laptop's keyboard, brighter or dimmer.");
    SBShowHelpString(cell, s);
}

/* --- the entry point ------------------------------------------------------------ */

pascal long ControlStripModule(long message, long params, Rect *statusRect, GrafPtr statusPort)
{
    State *st = (State *)params;
    switch (message) {
    case sdevInitModule: {
        State *ns = (State *)NewPtrSysClear(sizeof(State));
        if (!ns) return -1;
        ns->buf = (uint8_t *)NewPtrSys(kBufSize);
        wm_bridge_init(&ns->bridge, ns->buf, ns->buf ? kBufSize : 0);
        Poll(ns);
        /* Desktops have neither light: no module. Without an answer yet
           (EncoreOS still starting) the module stays and says so. */
        if (ns->have && !ns->available && !ns->levels) {
            if (ns->buf) DisposePtr((Ptr)ns->buf);
            DisposePtr((Ptr)ns);
            return -1;
        }
        return (long)ns;
    }
    case sdevCloseModule:
        if (st) {
            if (st->buf) DisposePtr((Ptr)st->buf);
            DisposePtr((Ptr)st);
        }
        return 0;
    case sdevFeatures:
        return (1L << sdevWantMouseClicks) | (1L << sdevDontAutoTrack) | (1L << sdevHasCustomHelp);
    case sdevGetDisplayWidth:
        return kCellW;
    case sdevDrawStatus:
        if (statusPort) SetPort(statusPort);
        if (statusRect) DrawCell(statusRect);
        return 0;
    case sdevMouseClick:
        if (st && statusRect) Click(st, statusRect);
        return 0;
    case sdevShowBalloonHelp:
        if (statusRect) Help(statusRect);
        return 0;
    default:
        return 0;
    }
}
