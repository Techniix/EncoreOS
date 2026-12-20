/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Power: the Control Strip module for the PC itself.
 *
 * Restarting and shutting down the whole PC, and starting another system
 * on it, belong where they can always be reached, not inside a control
 * panel (owner, 2026-12-19). The cell shows a power symbol; the menu:
 *
 *     Sleep
 *     Restart...
 *     Shut Down...
 *     -----------------
 *     Restart into Windows...           (each other system the PC can start)
 *     -----------------
 *     Start Up With:                    (dimmed)
 *   • EncoreOS                          (the default; choosing one makes it so)
 *     Windows
 *
 * The systems are the firmware's own boot list (encored's boot service,
 * UEFI PCs). Restart and Restart into set what the PC does next and shut
 * Mac OS down the normal way, so every application is asked to quit
 * first; the PC restarts when Mac OS has finished.
 *
 * Built and packaged like EncoreOS's other modules (os/wifi/strip).
 */
#include <Multiverse.h>
#include <string.h>
#include <stdio.h>

#include "../../installer/appearance_compat.h"
#include "../../wifi/strip/strip_compat.h"
#include "../../wifi/core/wifimac.h"

#define kMenuID    247
#define kBufSize   8192
#define kMaxSys    12
#define kCellW     30

typedef struct {
    char id[8];
    char name[64];              /* Mac OS Roman */
    Boolean current, isDefault;
} Sys;

typedef struct {
    wm_bridge bridge;
    uint8_t *buf;
    Sys sys[kMaxSys];
    short count;
    uint32_t uefi;
} State;

/* --- the systems ----------------------------------------------------------- */

static void AddSys(void *user, const char *line)
{
    State *st = (State *)user;
    char f[5][96];
    int n = 0;
    const char *p = line;
    Sys *s;
    while (n < 5) {
        const char *t = strchr(p, '\t');
        size_t len = t ? (size_t)(t - p) : strlen(p);
        if (len >= sizeof f[0]) len = sizeof f[0] - 1;
        memcpy(f[n], p, len);
        f[n][len] = 0;
        n++;
        if (!t) break;
        p = t + 1;
    }
    if (n < 5 || st->count >= kMaxSys) return;
    s = &st->sys[st->count++];
    memset(s, 0, sizeof *s);
    snprintf(s->id, sizeof s->id, "%.6s", f[0]);
    /* plain names: "Windows Boot Manager" is Windows to anyone */
    if (!strcmp(f[2], "windows")) strcpy(s->name, "Windows");
    else if (!strcmp(f[2], "encoreos")) strcpy(s->name, "EncoreOS");
    else wc_utf8_to_mac(f[1], s->name, sizeof s->name);
    s->current = f[3][0] == '1';
    s->isDefault = f[4][0] == '1';
}

static void LoadSystems(State *st)
{
    eb_conn *c;
    st->count = 0;
    st->uefi = 0;
    if ((c = wm_conn(&st->bridge))) wm_done(&st->bridge, eb_boot_systems(c, &st->uefi, AddSys, st));
}

/* --- drawing ---------------------------------------------------------------- */

/* EncoreOS's own power symbol: a broken ring with a bar through the gap. */
static void DrawCell(const Rect *r)
{
    Rect ring;
    short cx = (short)(r->left + 12), cy = (short)((r->top + r->bottom) / 2), x, y, i;
    PenState ps;
    GetPenState(&ps);
    PenSize(2, 2);
    SetRect(&ring, (short)(cx - 6), (short)(cy - 6), (short)(cx + 7), (short)(cy + 7));
    FrameArc(&ring, 40, 280);                 /* open at the top */
    MoveTo(cx - 1 + 1, (short)(cy - 8));
    LineTo(cx - 1 + 1, (short)(cy - 1));
    SetPenState(&ps);
    x = (short)(r->right - 7);
    y = (short)(r->top + (r->bottom - r->top - 7) / 2);
    for (i = 0; i < 4; i++) {
        MoveTo(x + i, (short)(y + i));
        LineTo(x + i, (short)(y + 6 - i));
    }
}

/* --- actions ------------------------------------------------------------------ */

static void InContext(ModalFilterUPP filter, short *item)
{
    SBModalDialogInContext(filter, item);
}

/* StandardAlert drew no text inside the Control Strip; wm_alert does. */
static short Ask(const char *title, const char *text, const char *button)
{
    return wm_alert(InContext, title, text, button, "Cancel") ? kAlertStdAlertOKButton : kAlertStdAlertCancelButton;
}

static void Tell(const char *title, const char *text)
{
    wm_alert(InContext, title, text, "OK", NULL);
}

/* Mac OS shuts down as usual (applications are asked to quit); what the
 * PC then does was set beforehand. */
static void RestartPC(State *st)
{
    eb_conn *c;
    if (Ask("Restart the computer?", "Mac OS shuts down, then the whole computer restarts.", "Restart")
        != kAlertStdAlertOKButton)
        return;
    if (!(c = wm_conn(&st->bridge)) || wm_done(&st->bridge, eb_system_restart_pc(c)) != EB_OK) {
        Tell("EncoreOS is not answering.", "Choose Shut Down from the Special menu to turn the computer off.");
        return;
    }
    ShutDwnPower();
}

static void ShutDownPC(State *st)
{
    eb_conn *c;
    if (Ask("Shut down the computer?", "Mac OS shuts down, then the computer turns off.", "Shut Down")
        != kAlertStdAlertOKButton)
        return;
    if ((c = wm_conn(&st->bridge))) wm_done(&st->bridge, eb_system_shutdown_pc(c));
    ShutDwnPower();          /* Shut Down turns the PC off in any case */
}

static void RestartInto(State *st, const Sys *s)
{
    char title[128], text[200];
    eb_conn *c;
    snprintf(title, sizeof title, "Restart into %s?", s->name);
    {
        const char *def = "EncoreOS";
        short i;
        for (i = 0; i < st->count; i++)
            if (st->sys[i].isDefault) def = st->sys[i].name;
        snprintf(text, sizeof text, "Mac OS shuts down and the computer starts %s, this time only. "
                 "After that it starts %s again, as usual.", s->name, def);
    }
    if (Ask(title, text, "Restart") != kAlertStdAlertOKButton) return;
    if (!(c = wm_conn(&st->bridge)) || wm_done(&st->bridge, eb_boot_restart_into(c, s->id)) != EB_OK) {
        Tell("The computer cannot start that system now.", c ? c->error : "EncoreOS is not answering.");
        return;
    }
    ShutDwnPower();
}

static void MakeDefault(State *st, const Sys *s)
{
    eb_conn *c;
    if (!(c = wm_conn(&st->bridge)) || wm_done(&st->bridge, eb_boot_set_default(c, s->id)) != EB_OK)
        Tell("The startup system could not be changed.", c ? c->error : "EncoreOS is not answering.");
}

static void SleepPC(State *st)
{
    eb_conn *c;
    if ((c = wm_conn(&st->bridge))) wm_done(&st->bridge, eb_power_sleep(c));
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

static void Click(State *st, const Rect *cell)
{
    MenuHandle m;
    short chosen, sleep, restart, shut, firstInto = 0, firstWith = 0, i;
    short into[kMaxSys];
    char line[96];

    LoadSystems(st);
    m = NewMenu(kMenuID, "\pPower");
    if (!m) return;
    sleep = Add(m, "Sleep", true);
    restart = Add(m, "Restart\311", true);
    shut = Add(m, "Shut Down\311", true);
    /* other systems, when the PC has more than this one */
    if (st->count > 1) {
        AppendMenu(m, "\p(-");
        for (i = 0; i < st->count; i++) {
            into[i] = 0;
            if (st->sys[i].current) continue;
            snprintf(line, sizeof line, "Restart into %s\311", st->sys[i].name);
            into[i] = Add(m, line, true);
            if (!firstInto) firstInto = into[i];
        }
        AppendMenu(m, "\p(-");
        Add(m, "Start Up With:", false);
        firstWith = (short)(CountMItems(m) + 1);
        for (i = 0; i < st->count; i++) {
            short it = Add(m, st->sys[i].name, true);
            if (st->sys[i].isDefault) SetItemMark(m, it, sdevMenuItemMark);
        }
    }
    InsertMenu(m, -1);
    chosen = SBTrackPopupMenu(cell, m);
    DeleteMenu(kMenuID);
    DisposeMenu(m);

    if (chosen <= 0) return;
    if (chosen == sleep) SleepPC(st);
    else if (chosen == restart) RestartPC(st);
    else if (chosen == shut) ShutDownPC(st);
    else if (firstWith && chosen >= firstWith && chosen < firstWith + st->count) {
        const Sys *s = &st->sys[chosen - firstWith];
        if (!s->isDefault) MakeDefault(st, s);
    } else if (firstInto) {
        for (i = 0; i < st->count; i++)
            if (into[i] == chosen) RestartInto(st, &st->sys[i]);
    }
}

static void Help(const Rect *cell)
{
    Str255 s;
    wm_pstr(s, "Sleep, restart or shut down the computer, or start another system on it.");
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
