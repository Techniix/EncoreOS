/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Sound Device: a Control Strip module that chooses where the
 * PC's sound goes (speakers, headphones, a screen, Bluetooth) and which
 * microphone it listens to.
 *
 *   Sound Output:
 *     * Built-in Audio
 *       HDMI Screen
 *   ---------------
 *   Sound Input:
 *     * Built-in Audio
 *   Microphone Level:
 *     Off, Low, Medium, High, * Full
 *
 * While a program listens to a microphone or holds a camera open, the
 * module grows by a sign for each, and its menu begins with the programs'
 * names. Linux Windows keeps the Gestalt value 'EnIU' for that (bit 0 a
 * microphone, bit 1 a camera), so looking costs nothing.
 *
 * The volume stays Mac OS's own (the Sound control panel, Apple's volume
 * module, the keyboard's keys); this is the device behind it, for Mac and
 * Linux programs alike (encored's sound service, WirePlumber).
 *
 * Built and packaged like EncoreOS's other modules (os/wifi/strip).
 */
#include <Multiverse.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "../../installer/appearance_compat.h"
#include "../../wifi/strip/strip_compat.h"
#include "../../wifi/core/wifimac.h"

#define kMenuID    248
#define kBufSize   8192
#define kMax       16
#define kCellW     32
#define kSignW     16
#define kUsers     6
enum { kMicrophone = 1, kCamera = 2, kNoMicrophone = 1000 };

typedef struct {
    uint32_t id;
    char name[64];              /* Mac OS Roman */
    Boolean output, chosen;
} Dev;

typedef struct {
    wm_bridge bridge;
    uint8_t *buf;
    Dev dev[kMax];
    short count;
    struct { short what; char name[64]; } user[kUsers];
    short users;
    long inUse;                 /* as the strip was last told */
} State;

static long InUse(void)
{
    long v;
    return Gestalt('EnIU', &v) == noErr ? v & (kMicrophone | kCamera) : 0;
}

static short Width(long inUse)
{
    return (short)(kCellW + (inUse & kMicrophone ? kSignW : 0) + (inUse & kCamera ? kSignW : 0));
}

/* 1 or 2 TAB name */
static void AddUser(void *user, const char *line)
{
    State *st = (State *)user;
    const char *tab = strchr(line, '\t');
    if (!tab || st->users >= kUsers) return;
    st->user[st->users].what = line[0] == '1' ? kMicrophone : kCamera;
    wc_utf8_to_mac(tab + 1, st->user[st->users++].name, sizeof st->user[0].name);
}

/* output TAB id TAB name TAB chosen */
static void AddDev(void *user, const char *line)
{
    State *st = (State *)user;
    const char *id = strchr(line, '\t'), *name, *end;
    char utf8[160];
    size_t n;
    Dev *d;
    if (!id || !(name = strchr(id + 1, '\t')) || !(end = strrchr(name + 1, '\t')) || st->count >= kMax) return;
    d = &st->dev[st->count++];
    d->output = line[0] == '1';
    d->id = (uint32_t)strtoul(id + 1, NULL, 10);
    n = (size_t)(end - name - 1);
    if (n >= sizeof utf8) n = sizeof utf8 - 1;
    memcpy(utf8, name + 1, n);
    utf8[n] = 0;
    wc_utf8_to_mac(utf8, d->name, sizeof d->name);
    d->chosen = end[1] == '1';
}

/* In red, as on the devices themselves: a microphone, a camera. */
static void DrawSign(short what, short cx, short cy)
{
    RGBColor red = { 0xCCCC, 0, 0 }, black = { 0, 0, 0 };
    Rect a;
    RGBForeColor(&red);
    PenNormal();
    if (what == kMicrophone) {
        SetRect(&a, (short)(cx - 2), (short)(cy - 7), (short)(cx + 2), (short)(cy + 2));
        PaintRoundRect(&a, 4, 4);
        SetRect(&a, (short)(cx - 5), (short)(cy - 5), (short)(cx + 5), (short)(cy + 5));
        FrameArc(&a, 90, 180);
        MoveTo(cx, (short)(cy + 4));
        LineTo(cx, (short)(cy + 6));
        MoveTo((short)(cx - 3), (short)(cy + 7));
        LineTo((short)(cx + 2), (short)(cy + 7));
    } else {
        short i;
        SetRect(&a, (short)(cx - 7), (short)(cy - 4), (short)(cx + 2), (short)(cy + 5));
        PaintRoundRect(&a, 3, 3);
        for (i = 0; i < 4; i++) {
            MoveTo((short)(cx + 3 + i), (short)(cy - i));
            LineTo((short)(cx + 3 + i), (short)(cy + i));
        }
    }
    RGBForeColor(&black);
}

/* Headphones: a band over two cushions (EncoreOS's own drawing). */
static void DrawCell(const Rect *r, long inUse)
{
    Rect a;
    short cx = (short)(r->left + Width(inUse) - kCellW + 12), cy = (short)((r->top + r->bottom) / 2), x, y, i;
    PenState ps;
    GetPenState(&ps);
    PenNormal();
    PenSize(2, 2);
    SetRect(&a, (short)(cx - 7), (short)(cy - 7), (short)(cx + 7), (short)(cy + 7));
    FrameArc(&a, 270, 180);
    SetRect(&a, (short)(cx - 8), cy, (short)(cx - 4), (short)(cy + 7));
    PaintRoundRect(&a, 3, 3);
    SetRect(&a, (short)(cx + 4), cy, (short)(cx + 8), (short)(cy + 7));
    PaintRoundRect(&a, 3, 3);
    x = r->left + 8;
    if (inUse & kMicrophone) { DrawSign(kMicrophone, x, cy); x += kSignW; }
    if (inUse & kCamera) DrawSign(kCamera, x, cy);
    SetPenState(&ps);
    x = (short)(r->right - 7);
    y = (short)(r->top + (r->bottom - r->top - 7) / 2);
    for (i = 0; i < 4; i++) {
        MoveTo(x + i, (short)(y + i));
        LineTo(x + i, (short)(y + 6 - i));
    }
}

static void InContext(ModalFilterUPP filter, short *item)
{
    SBModalDialogInContext(filter, item);
}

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

static void Section(State *st, MenuHandle m, Boolean output, short *items)
{
    short i, any = 0;
    Add(m, output ? "Sound Output:" : "Sound Input:", false);
    for (i = 0; i < st->count; i++) {
        if (st->dev[i].output != output) continue;
        items[i] = Add(m, st->dev[i].name, true);
        if (st->dev[i].chosen) SetItemMark(m, items[i], sdevMenuItemMark);
        any = 1;
    }
    if (!any) Add(m, output ? "No Sound Output" : "No Microphone", false);
}

static void Click(State *st, const Rect *cell)
{
    MenuHandle m;
    eb_conn *c;
    short chosen, i, items[kMax], levels[5], now = -1;
    static const char *const word[5] = { "Off", "Low", "Medium", "High", "Full" };
    static const unsigned char level[5] = { 0, 50, 70, 85, 100 };
    uint32_t mic = kNoMicrophone;

    st->count = 0;
    if (!(c = wm_conn(&st->bridge)) || wm_done(&st->bridge, eb_sound_devices(c, AddDev, st)) != EB_OK) {
        wm_alert(InContext, "The sound devices cannot be shown.", "EncoreOS is not answering.", "OK", NULL);
        return;
    }
    st->users = 0;
    if (InUse() && (c = wm_conn(&st->bridge))) wm_done(&st->bridge, eb_sound_in_use(c, AddUser, st));
    if ((c = wm_conn(&st->bridge)) && wm_done(&st->bridge, eb_sound_microphone(c, &mic)) != EB_OK) mic = kNoMicrophone;
    m = NewMenu(kMenuID, "\pSound");
    if (!m) return;
    memset(items, 0, sizeof items);
    memset(levels, 0, sizeof levels);
    for (i = 0; i < st->users; i++) {
        char text[96];
        if (!i || st->user[i].what != st->user[i - 1].what)
            Add(m, st->user[i].what == kMicrophone ? "Listening to the Microphone:" : "Using the Camera:", false);
        snprintf(text, sizeof text, "   %s", st->user[i].name);
        Add(m, text, true);             /* chosen, it does nothing: it is there to be read */
    }
    if (st->users) AppendMenu(m, "\p(-");
    Section(st, m, true, items);
    AppendMenu(m, "\p(-");
    Section(st, m, false, items);
    if (mic != kNoMicrophone) {
        Add(m, "Microphone Level:", false);
        for (i = 0; i < 5; i++) {       /* the nearest that is not louder */
            levels[i] = Add(m, word[i], true);
            if (mic ? i == 1 || (i && mic >= level[i]) : !i) now = i;
        }
        SetItemMark(m, levels[now], sdevMenuItemMark);
    }
    InsertMenu(m, -1);
    chosen = SBTrackPopupMenu(cell, m);
    DeleteMenu(kMenuID);
    DisposeMenu(m);
    if (chosen <= 0) return;
    for (i = 0; i < 5; i++)
        if (levels[i] && levels[i] == chosen && i != now &&
            (!(c = wm_conn(&st->bridge)) || wm_done(&st->bridge, eb_sound_set_microphone(c, level[i])) != EB_OK))
            wm_alert(InContext, "The microphone could not be changed.", c ? c->error : "EncoreOS is not answering.", "OK", NULL);
    for (i = 0; i < st->count; i++) {
        if (items[i] != chosen || st->dev[i].chosen) continue;
        if (!(c = wm_conn(&st->bridge)) || wm_done(&st->bridge, eb_sound_choose(c, st->dev[i].id)) != EB_OK)
            wm_alert(InContext, "The sound device could not be changed.", c ? c->error : "EncoreOS is not answering.", "OK", NULL);
        else if (st->dev[i].output) SysBeep(1);       /* hear where it goes now */
    }
}

static void Help(const Rect *cell)
{
    Str255 s;
    wm_pstr(s, "Choose the speakers, headphones or screen the computer's sound goes to, and its microphone. A red microphone or camera beside the headphones: a program is using it; its name is in the menu.");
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
        return Width(st ? st->inUse : 0);
    case sdevPeriodicTickle:
        if (st && InUse() != st->inUse) {
            st->inUse = InUse();
            return 1L << sdevResizeDisplay;
        }
        return 0;
    case sdevDrawStatus:
        if (statusPort) SetPort(statusPort);
        if (statusRect) DrawCell(statusRect, st ? st->inUse : 0);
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
