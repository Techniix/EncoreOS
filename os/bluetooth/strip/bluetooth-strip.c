/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Bluetooth: a Control Strip module with the paired devices.
 *
 *   Bluetooth is On
 *   Turn Bluetooth Off
 *   ---------------
 *     * Bluetooth Keyboard (85%)
 *       Old Mouse
 *   ---------------
 *   Open Bluetooth...
 *
 * Choosing a device connects or disconnects it; new devices are paired in
 * the Bluetooth control panel, which reports what went wrong as well.
 *
 * Built and packaged like EncoreOS's other modules (os/wifi/strip).
 */
#include <Multiverse.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "../../installer/appearance_compat.h"
#include "../../wifi/strip/strip_compat.h"
#include "../../wifi/strip/strip_port.h"
#include "../../wifi/core/wifimac.h"

#define kMenuID    247
#define kBufSize   8192
#define kMax       16
#define kCellW     32
#define kCheckEvery 600         /* ticks between looks at the adapter */

typedef struct {
    char address[20];
    char name[80];              /* Mac OS Roman, with the battery */
    Boolean connected;
} Dev;

typedef struct {
    wm_bridge bridge;
    uint8_t *buf;
    Dev dev[kMax];
    short count;
    Boolean on;                 /* the state drawn */
    unsigned long next;
    GrafPtr port;               /* of the last draw message */
    Rect cell;
    char state[16], job[16];
} State;

static void Field(const char **s, char *out, size_t size)
{
    size_t n = 0;
    while (**s && **s != '\t') { if (n + 1 < size) out[n++] = **s; (*s)++; }
    out[n] = 0;
    if (**s) (*s)++;
}

/* address TAB name TAB kind TAB paired TAB connected TAB battery */
static void AddDev(void *user, const char *line)
{
    State *st = (State *)user;
    char address[20], utf8[160], mac[64], f[24];
    Dev *d;
    Field(&line, address, sizeof address);
    Field(&line, utf8, sizeof utf8);
    Field(&line, f, sizeof f);
    Field(&line, f, sizeof f);
    if (f[0] != '1' || st->count >= kMax) return;      /* not paired: the panel's */
    d = &st->dev[st->count++];
    strcpy(d->address, address);
    Field(&line, f, sizeof f);
    d->connected = f[0] == '1';
    Field(&line, f, sizeof f);
    wc_utf8_to_mac(utf8, mac, sizeof mac);
    if (d->connected && f[0] >= '0' && f[0] <= '9') snprintf(d->name, sizeof d->name, "%s (%.3s%%)", mac, f);
    else strcpy(d->name, mac);
}

static Boolean ReadStatus(State *st)
{
    uint32_t scanning;
    char address[20], code[16], message[200];
    eb_conn *c = wm_conn(&st->bridge);
    return c && wm_done(&st->bridge, eb_bluetooth_status(c, st->state, sizeof st->state, &scanning, st->job, sizeof st->job,
                                                         address, sizeof address, code, sizeof code,
                                                         message, sizeof message)) == EB_OK;
}

/* A key with radio waves over it (EncoreOS's own drawing, not the
   Bluetooth mark); without waves while Bluetooth is off. */
static void DrawCell(const State *st, const Rect *r)
{
    Rect a;
    short cx = (short)(r->left + 12), cy = (short)((r->top + r->bottom) / 2), x, y, i;
    PenState ps;
    GetPenState(&ps);
    PenNormal();
    SetRect(&a, (short)(cx - 7), (short)(cy + 1), (short)(cx + 7), (short)(cy + 8));
    FrameRoundRect(&a, 4, 4);
    MoveTo((short)(cx - 4), (short)(cy + 5));
    LineTo((short)(cx + 3), (short)(cy + 5));
    if (st && st->on)
        for (i = 1; i <= 7; i += 3) {
            SetRect(&a, (short)(cx - i), (short)(cy - 1 - i), (short)(cx + i), (short)(cy - 1 + i));
            FrameArc(&a, 315, 90);
        }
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

/* The Bluetooth control panel, to the front when it is open already. */
static void OpenPanel(void)
{
    ProcessSerialNumber psn;
    ProcessInfoRec info;
    LaunchParamBlockRec lp;
    FSSpec spec;
    short vref;
    long dir;

    psn.highLongOfPSN = 0; psn.lowLongOfPSN = 0;
    while (GetNextProcess(&psn) == noErr) {
        memset(&info, 0, sizeof info);
        info.processInfoLength = sizeof info;
        if (GetProcessInformation(&psn, &info) == noErr && info.processSignature == 'EnBH') {
            SetFrontProcess(&psn);
            return;
        }
    }
    memset(&lp, 0, sizeof lp);
    lp.launchBlockID = extendedBlock;
    lp.launchEPBLength = extendedBlockLen;
    lp.launchControlFlags = launchContinue | 0x0800;     /* launchNoFileFlags */
    lp.launchAppSpec = &spec;
    if (FindFolder(kOnSystemDisk, 'ctrl', false, &vref, &dir) != noErr ||
        FSMakeFSSpec(vref, dir, "\pBluetooth", &spec) != noErr || LaunchApplication(&lp) != noErr)
        wm_alert(InContext, "The Bluetooth control panel could not be opened.",
                 "It belongs in the Control Panels folder.", "OK", NULL);
}

static void Click(State *st, const Rect *cell)
{
    MenuHandle m;
    eb_conn *c;
    short chosen, i, items[kMax], power = 0, open;
    Boolean none, ok;

    st->count = 0;
    ok = ReadStatus(st);
    none = !strcmp(st->state, "no-device");
    st->on = ok && !strcmp(st->state, "on");
    if (!ok || (st->on && (!(c = wm_conn(&st->bridge)) ||
                           wm_done(&st->bridge, eb_bluetooth_devices(c, AddDev, st)) != EB_OK))) {
        wm_alert(InContext, "The Bluetooth devices cannot be shown.", "EncoreOS is not answering.", "OK", NULL);
        return;
    }
    m = NewMenu(kMenuID, "\pBluetooth");
    if (!m) return;
    Add(m, none ? "No Bluetooth on this PC" : st->on ? "Bluetooth is On" : "Bluetooth is Off", false);
    if (!none) power = Add(m, st->on ? "Turn Bluetooth Off" : "Turn Bluetooth On", true);
    if (st->on) {
        AppendMenu(m, "\p(-");
        for (i = 0; i < st->count; i++) {
            items[i] = Add(m, st->dev[i].name, true);
            if (st->dev[i].connected) SetItemMark(m, items[i], sdevMenuItemMark);
        }
        if (!st->count) Add(m, "No Paired Devices", false);
    }
    AppendMenu(m, "\p(-");
    open = Add(m, "Open Bluetooth\311", true);
    InsertMenu(m, -1);
    chosen = SBTrackPopupMenu(cell, m);
    DeleteMenu(kMenuID);
    DisposeMenu(m);
    if (chosen <= 0) return;
    if (chosen == open) {
        OpenPanel();
        return;
    }
    if (chosen == power) {
        if (!(c = wm_conn(&st->bridge)) || wm_done(&st->bridge, eb_bluetooth_power(c, st->on ? 0 : 1)) != EB_OK)
            wm_alert(InContext, st->on ? "Bluetooth could not be turned off." : "Bluetooth could not be turned on.",
                     c ? c->error : "EncoreOS is not answering.", "OK", NULL);
        st->next = 0;
        return;
    }
    for (i = 0; i < st->count; i++) {
        if (items[i] != chosen) continue;
        /* it takes a few seconds; the mark tells next time, the panel at once */
        if (!(c = wm_conn(&st->bridge)) ||
            wm_done(&st->bridge, eb_bluetooth_connect(c, st->dev[i].address, st->dev[i].connected ? 0 : 1)) != EB_OK)
            wm_alert(InContext, "The device could not be reached.", c ? c->error : "EncoreOS is not answering.", "OK", NULL);
    }
}

/* Every ten seconds: whether Bluetooth is on, for the drawing. */
static void Tickle(State *st)
{
    Boolean on;
    if ((long)(TickCount() - st->next) < 0) return;
    st->next = TickCount() + kCheckEvery;
    on = ReadStatus(st) && !strcmp(st->state, "on");
    if (on == st->on) return;
    st->on = on;
    if (st->port && SBIsControlStripVisible() && PortLooksAlive(st->port, &st->cell)) {
        GrafPtr save;
        GetPort(&save);
        SetPort(st->port);
        EraseRect(&st->cell);
        DrawCell(st, &st->cell);
        SetPort(save);
    }
}

static void Help(const Rect *cell)
{
    Str255 s;
    wm_pstr(s, "Turn Bluetooth on or off, and connect or disconnect the devices paired with this computer.");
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
        return kCellW;
    case sdevPeriodicTickle:
        if (st) Tickle(st);
        return 0;
    case sdevDrawStatus:
        if (statusPort) SetPort(statusPort);
        if (st && statusRect) {
            st->port = statusPort;
            st->cell = *statusRect;
        }
        if (statusRect) DrawCell(st, statusRect);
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
