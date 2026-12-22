/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Wi-Fi: the Control Strip module.
 *
 * The PC's Wi-Fi managed from inside Mac OS 9 (docs/PROJECT.md, "Wi-Fi
 * managed inside Mac OS 9"). The cell shows the signal of the network the
 * PC is on; a click opens a menu in the style of Mac OS 9's own Control
 * Strip modules:
 *
 *     Wi-Fi: On                      (status, dimmed)
 *     Turn Wi-Fi Off
 *     -----------------
 *   • Singleton Mesh          [fan+lock]
 *     Neighbour 6E            [fan+lock]
 *     Shop Guest              [fan]
 *     -----------------
 *     Other Network...
 *
 * Choosing a saved or open network joins it at once; a new secured one
 * asks for its password first. Joining happens on the PC (encored's wifi
 * service, NetworkManager); Mac OS keeps seeing its ordinary Ethernet
 * link, so every Mac program works throughout. A wrong password comes
 * back as a Notification Manager alert, since by then the menu is gone.
 *
 * Data: the Encore Bridge (EncoreBridgeLib over the .EncoreBridge driver):
 * wifi.status every 2 s (encored answers from a cache, so this is a quick
 * round trip, never a wait on the radio), wifi.scan when the menu opens.
 *
 * Built the way the Control Strip expects (strip/README.md): a PowerPC
 * code fragment with the PEF in the data fork, exporting
 * ControlStripModule, file type 'sdev'.
 *
 * Lessons from UnexpectedBomb's MacOS9-Airport-Extreme Control Strip
 * module (GPL-2), each learnt on real hardware there and followed here:
 * all state in one system-heap block whose address the strip keeps for
 * us (no writable globals); the cell redraws itself at tickle time, since
 * the strip only redraws a module when its width changes, and only
 * through a port proven still alive; the menu is tracked on mouse-down
 * (sdevDontAutoTrack); menu item numbers are counted, never literal. No
 * code or art of that project, or of Apple, is in this file: the glyphs
 * are EncoreOS's own (os/wifi/core).
 */
#include <Multiverse.h>
#include <string.h>
#include <stdio.h>

#include "strip_compat.h"
#include "strip_port.h"
#include "../core/wifimac.h"

#define kMenuID       245            /* temporary, for the length of one click */
#define kPollTicks    120            /* status every 2 s ... */
#define kPollFast     30             /* ... every half second while joining */
#define kMaxNets      24
#define kCellW        30
#define kBufSize      16384


typedef struct {
    wm_bridge bridge;
    Boolean joinedHere;              /* the join in progress started from this menu */
    uint8_t *buf;                    /* Bridge message buffer (system heap) */
    /* the last wifi.status */
    char state[24];
    char ssid[96];
    uint32_t signal;
    char security[24];
    char band[16];
    char message[200];
    uint32_t portal;                 /* the network wants a sign-in page */
    char portalUrl[256];
    unsigned long lastPoll;
    Boolean bridgeDown;              /* no encored: the cell shows Off */
    /* drawing */
    wm_glyphs glyphs;                /* icon suites, made once, system heap */
    GrafPtr cachePort;
    Rect cacheRect;
    Boolean haveCache;
    short shown;                     /* the glyph the cell shows */
    /* the network list behind the open menu */
    wc_net nets[kMaxNets];
    short netCount;
    /* a wrong-password notice */
    NMRec nm;
    Str255 nmText;
    Boolean nmUp;
} State;

static void Poll(State *st)
{
    eb_conn *c;
    char prev[24];
    strcpy(prev, st->state);
    st->lastPoll = TickCount();
    if (!(c = wm_conn(&st->bridge))) { st->bridgeDown = true; strcpy(st->state, "no-device"); return; }
    if (wm_done(&st->bridge, eb_wifi_status(c, st->state, sizeof st->state, st->ssid, sizeof st->ssid, &st->signal,
                       st->security, sizeof st->security, st->band, sizeof st->band,
                       NULL, 0, st->message, sizeof st->message)) != EB_OK) {
        st->bridgeDown = true;
        strcpy(st->state, "no-device");
        return;
    }
    st->bridgeDown = false;
    /* A join started from this menu has failed: say so, once. A join
     * started from the control panel is the panel's to report. */
    if (!st->joinedHere || !strcmp(st->state, "joining")) return;
    st->joinedHere = false;
    if (!strcmp(st->state, "bad-password") || !strcmp(st->state, "not-found")
        || !strcmp(st->state, "failed") || !strcmp(st->state, "unsupported")) {
        char name[64], msg[200];
        int n;
        wc_utf8_to_mac(st->ssid, name, sizeof name);
        if (!strcmp(st->state, "bad-password"))
            n = snprintf(msg, sizeof msg, strcmp(st->security, "Enterprise") && !strstr(st->message, "user name")
                         ? "Wi-Fi could not join \322%s\323 because the password is not correct. "
                           "Choose the network again in the Control Strip to type it again."
                         : "Wi-Fi could not join \322%s\323. The user name or password is not correct, or the network "
                           "could not prove that it is genuine.", name);
        else {
            char why[160];
            wc_utf8_to_mac(st->message, why, sizeof why);
            n = snprintf(msg, sizeof msg, "Wi-Fi could not join \322%s\323. %s", name, why);
        }
        if (n > 255) n = 255;
        if (st->nmUp) NMRemove(&st->nm);
        st->nmText[0] = (unsigned char)n;
        memcpy(st->nmText + 1, msg, (size_t)n);
        memset(&st->nm, 0, sizeof st->nm);
        st->nm.qType = 8;                      /* nmType */
        st->nm.nmStr = st->nmText;
        st->nm.nmResp = (ProcPtr)-1;            /* removes itself when dismissed */
        st->nmUp = NMInstall(&st->nm) == noErr;
    }
}

static int Joined(const State *st) { return !strcmp(st->state, "connected"); }
static int RadioOn(const State *st)
{
    return strcmp(st->state, "off") && strcmp(st->state, "no-device");
}

/* --- drawing -------------------------------------------------------------- */

static short CellGlyph(const State *st)
{
    if (!RadioOn(st)) return WM_GLYPH_OFF;
    if (!Joined(st)) return WM_GLYPH_SEARCH;
    return (short)wm_kind_for_signal(st->signal);
}

static void DrawCell(State *st, const Rect *r, Boolean erase)
{
    Rect g;
    short x, y, i;
    if (erase) {
        /* only the parts we draw on: the strip's own face stays */
        g = *r;
        InsetRect(&g, 1, 1);
        EraseRect(&g);
    }
    g.left = (short)(r->left + 4);
    g.top = (short)(r->top + (r->bottom - r->top - 16) / 2);
    g.right = (short)(g.left + 16);
    g.bottom = (short)(g.top + 16);
    if (st) {
        Handle s = wm_glyph(&st->glyphs, CellGlyph(st), 0);
        if (s) PlotIconSuite(&g, atAbsoluteCenter, ttNone, s);
    }
    /* the pop-up arrow every menu module has, at the right edge */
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

/* --- the menu ------------------------------------------------------------- */

static void AddNet(void *user, const char *line)
{
    State *st = (State *)user;
    if (st->netCount < kMaxNets && wc_parse_net(line, &st->nets[st->netCount]) == 0) st->netCount++;
}

static void PSet(MenuHandle m, short item, const char *text)
{
    Str255 s;
    size_t n = strlen(text);
    if (n > 255) n = 255;
    s[0] = (unsigned char)n;
    memcpy(s + 1, text, n);
    SetMenuItemText(m, item, s);
}

static void Join(State *st, const char *ssid, const char *password, Boolean hidden)
{
    eb_conn *c;
    char state[24];
    if (!(c = wm_conn(&st->bridge))) { SysBeep(1); return; }
    if (wm_done(&st->bridge, eb_wifi_join(c, ssid, password, hidden ? 1 : 0, state, sizeof state)) == EB_OK) {
        strcpy(st->state, "joining");
        st->joinedHere = true;
        strncpy(st->ssid, ssid, sizeof st->ssid - 1);
    } else {
        SysBeep(1);
    }
}

static void JoinAs(State *st, const char *ssid, const char *user, const char *password, Boolean verify)
{
    eb_conn *c;
    char state[24];
    if ((c = wm_conn(&st->bridge)) &&
        wm_done(&st->bridge, eb_wifi_join_enterprise(c, ssid, user, password, verify, state, sizeof state)) == EB_OK) {
        strcpy(st->state, "joining");
        st->joinedHere = true;
        strncpy(st->ssid, ssid, sizeof st->ssid - 1);
    } else {
        SysBeep(1);
    }
}

static void Click(State *st, const Rect *cell)
{
    MenuHandle m;
    eb_conn *c;
    short item, head, power = 0, first = 0, other = 0, signIn = 0, chosen;
    char line[160];
    char name[64];

    Poll(st);
    st->netCount = 0;
    if (RadioOn(st) && (c = wm_conn(&st->bridge))) wm_done(&st->bridge, eb_wifi_scan(c, 0, AddNet, st));
    st->portal = 0;
    if (Joined(st) && (c = wm_conn(&st->bridge))
        && wm_done(&st->bridge, eb_wifi_portal(c, &st->portal, st->portalUrl, sizeof st->portalUrl)) != EB_OK)
        st->portal = 0;

    m = NewMenu(kMenuID, "\pWi-Fi");
    if (!m) return;
    AppendMenu(m, "\px");
    head = 1;
    PSet(m, head, st->bridgeDown ? "Wi-Fi: Not Available"
                  : !strcmp(st->state, "no-device") ? "Wi-Fi: No Wi-Fi Card"
                  : !strcmp(st->state, "off") ? "Wi-Fi: Off" : "Wi-Fi: On");
    DisableItem(m, head);
    if (!st->bridgeDown && strcmp(st->state, "no-device")) {
        AppendMenu(m, "\px");
        power = CountMItems(m);
        PSet(m, power, RadioOn(st) ? "Turn Wi-Fi Off" : "Turn Wi-Fi On");
    }
    if (st->portal && st->portalUrl[0]) {
        /* a captive portal (NetworkManager's connectivity check) */
        AppendMenu(m, "\px");
        signIn = CountMItems(m);
        wc_utf8_to_mac(st->ssid, name, sizeof name);
        snprintf(line, sizeof line, "Sign In to \322%s\323\311", name);
        PSet(m, signIn, line);
    }
    if (RadioOn(st)) {
        AppendMenu(m, "\p(-");
        first = (short)(CountMItems(m) + 1);
        for (int i = 0; i < st->netCount; i++) {
            wc_net *n = &st->nets[i];
            AppendMenu(m, "\px");
            item = CountMItems(m);
            wc_utf8_to_mac(n->ssid, name, sizeof name);
            PSet(m, item, name);
            if (n->current || (!strcmp(st->state, "joining") && !strcmp(n->ssid, st->ssid)))
                SetItemMark(m, item, sdevMenuItemMark);
            SetMenuItemIconHandle(m, item, kMenuIconSuiteType,
                                  wm_glyph(&st->glyphs, wm_kind_for_signal(n->signal), wc_needs_password(n->security)));
        }
        if (st->netCount == 0) {
            AppendMenu(m, "\px");
            item = CountMItems(m);
            PSet(m, item, "No Networks Found");
            DisableItem(m, item);
            first = 0;
        }
        AppendMenu(m, "\p(-");
        AppendMenu(m, "\px");
        other = CountMItems(m);
        snprintf(line, sizeof line, "Other Network\311");
        PSet(m, other, line);
    }

    InsertMenu(m, -1);
    chosen = SBTrackPopupMenu(cell, m);
    DeleteMenu(kMenuID);
    DisposeMenu(m);

    if (chosen <= 0) return;
    if (chosen == power && (c = wm_conn(&st->bridge))) {
        wm_done(&st->bridge, eb_wifi_power(c, RadioOn(st) ? 0 : 1));
        Poll(st);
    } else if (first && chosen >= first && chosen < first + st->netCount) {
        wc_net *n = &st->nets[chosen - first];
        char pw[160];
        if (n->current) return;
        /* a saved network whose password was refused (it was changed) asks
           for the new one, which replaces the saved */
        if (!wc_needs_password(n->security) ||
            (n->saved && (strcmp(st->state, "bad-password") || strcmp(st->ssid, n->ssid)))) {
            Join(st, n->ssid, "", false);
        } else if (!strcmp(n->security, "Enterprise")) {
            char user[160];
            Boolean verify;
            wc_utf8_to_mac(n->ssid, name, sizeof name);
            if (wm_ask_enterprise(InContext, wm_glyph(&st->glyphs, WM_GLYPH_BARS1 + 3, 1), name,
                                  user, sizeof user, pw, sizeof pw, &verify))
                JoinAs(st, n->ssid, user, pw, verify);
            memset(pw, 0, sizeof pw);
        } else {
            wc_utf8_to_mac(n->ssid, name, sizeof name);
            if (wm_ask_join(InContext, wm_glyph(&st->glyphs, WM_GLYPH_BARS1 + 3, 1), name, NULL, 0, pw, sizeof pw))
                Join(st, n->ssid, pw, false);
            memset(pw, 0, sizeof pw);
        }
    } else if (chosen == signIn) {
        OSStatus err = wm_open_url(st->portalUrl);
        if (err != noErr) {
            char why[240];
            snprintf(why, sizeof why, "Open %.100s in a web browser to sign in (Internet Config error %ld).",
                     st->portalUrl, (long)err);
            wm_alert(InContext, "The sign-in page could not be opened.", why, "OK", NULL);
        }
    } else if (chosen == other) {
        char ssid[96], pw[160];
        if (wm_ask_join(InContext, wm_glyph(&st->glyphs, WM_GLYPH_BARS1 + 3, 1), NULL, ssid, sizeof ssid, pw, sizeof pw))
            Join(st, ssid, pw, true);
        memset(pw, 0, sizeof pw);
    }
}

static void Help(State *st, const Rect *cell)
{
    char text[200], name[64];
    Str255 s;
    int n;
    if (st->bridgeDown) snprintf(text, sizeof text, "Wi-Fi is not available: EncoreOS is not answering.");
    else if (!strcmp(st->state, "no-device")) snprintf(text, sizeof text, "This computer has no Wi-Fi card that EncoreOS can use.");
    else if (!strcmp(st->state, "off")) snprintf(text, sizeof text, "Wi-Fi is off. Click to turn it on.");
    else if (Joined(st)) {
        static const char *const words[] = { "Weak", "Fair", "Good", "Excellent" };
        wc_utf8_to_mac(st->ssid, name, sizeof name);
        snprintf(text, sizeof text, "Wi-Fi is connected to \322%s\323 (%s signal, %s). Click to choose another network.",
                 name, words[wc_bars(st->signal) - 1], st->band[0] ? st->band : "Wi-Fi");
    } else if (!strcmp(st->state, "joining")) {
        wc_utf8_to_mac(st->ssid, name, sizeof name);
        snprintf(text, sizeof text, "Wi-Fi is joining \322%s\323\311", name);
    } else snprintf(text, sizeof text, "Wi-Fi is on but not connected. Click to choose a network.");
    n = (int)strlen(text);
    s[0] = (unsigned char)n;
    memcpy(s + 1, text, (size_t)n);
    SBShowHelpString(cell, s);
}

/* --- the entry point ------------------------------------------------------ */

pascal long ControlStripModule(long message, long params, Rect *statusRect, GrafPtr statusPort)
{
    State *st = (State *)params;
    switch (message) {
    case sdevInitModule: {
        State *ns = (State *)NewPtrSysClear(sizeof(State));
        if (!ns) return -1;                    /* the strip leaves the module out */
        ns->buf = (uint8_t *)NewPtrSys(kBufSize);
        wm_bridge_init(&ns->bridge, ns->buf, ns->buf ? kBufSize : 0);
        ns->glyphs.sys = true;
        ns->shown = -1;
        Poll(ns);
        return (long)ns;
    }
    case sdevCloseModule:
        if (st) {
            wm_glyphs_dispose(&st->glyphs);
            if (st->nmUp) NMRemove(&st->nm);
            if (st->buf) DisposePtr((Ptr)st->buf);
            DisposePtr((Ptr)st);
        }
        return 0;
    case sdevFeatures:
        return (1L << sdevWantMouseClicks) | (1L << sdevDontAutoTrack) | (1L << sdevHasCustomHelp);
    case sdevGetDisplayWidth:
        return kCellW;
    case sdevPeriodicTickle:
        if (st) {
            unsigned long every = !strcmp(st->state, "joining") ? kPollFast : kPollTicks;
            if (TickCount() - st->lastPoll >= every) {
                Poll(st);
                if (st->haveCache && CellGlyph(st) != st->shown && SBIsControlStripVisible()) {
                    if (PortLooksAlive(st->cachePort, &st->cacheRect)) {
                        GrafPtr save;
                        GetPort(&save);
                        SetPort(st->cachePort);
                        DrawCell(st, &st->cacheRect, true);
                        SetPort(save);
                        st->shown = CellGlyph(st);
                    } else {
                        st->haveCache = false;
                    }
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
            st->shown = CellGlyph(st);
        }
        if (statusRect) DrawCell(st, statusRect, false);
        return 0;
    case sdevMouseClick:
        if (st && statusRect) Click(st, statusRect);
        return 0;
    case sdevShowBalloonHelp:
        if (st && statusRect) Help(st, statusRect);
        return 0;
    default:
        return 0;
    }
}
