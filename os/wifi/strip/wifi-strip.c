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
#include "../core/wificore.h"
#include "../../../guest/bridge/eb_methods.h"

#define kMenuID       245            /* temporary, for the length of one click */
#define kPollTicks    120            /* status every 2 s ... */
#define kPollFast     30             /* ... every half second while joining */
#define kMaxNets      24
#define kCellW        30
#define kBufSize      16384

enum { kGlyphOff, kGlyphSearch, kGlyphBars1, kGlyphCount = kGlyphBars1 + 4 };

typedef struct {
    short bridgeRef;                 /* .EncoreBridge, 0 = not open */
    Boolean bridgeTried;
    uint8_t *buf;                    /* Bridge message buffer (system heap) */
    eb_conn conn;                    /* one for the module's life: ids keep rising */
    Boolean connReady;
    unsigned long retryAt;           /* after a failed call, when to try again */
    unsigned long backoff;
    /* the last wifi.status */
    char state[24];
    char ssid[96];
    uint32_t signal;
    char security[24];
    char band[16];
    char message[200];
    unsigned long lastPoll;
    Boolean bridgeDown;              /* no encored: the cell shows Off */
    /* drawing */
    Handle glyph[2][kGlyphCount];    /* [lock][kind] icon suites, made once */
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
    /* the password dialog's typed characters (the field shows bullets) */
    char typed[96];
    short typedLen;
    short pwItem;
} State;

/* --- the Encore Bridge ---------------------------------------------------- */

static int BridgeSend(void *ctx, const void *b, uint32_t n)
{
    ParamBlockRec pb;
    memset(&pb, 0, sizeof pb);
    pb.ioParam.ioRefNum = *(short *)ctx;
    pb.ioParam.ioBuffer = (Ptr)b;
    pb.ioParam.ioReqCount = (long)n;
    return PBWriteSync(&pb) || pb.ioParam.ioActCount != (long)n ? -1 : 0;
}

static int BridgeRecv(void *ctx, void *b, uint32_t n)
{
    ParamBlockRec pb;
    memset(&pb, 0, sizeof pb);
    pb.ioParam.ioRefNum = *(short *)ctx;
    pb.ioParam.ioBuffer = (Ptr)b;
    pb.ioParam.ioReqCount = (long)n;
    return PBReadSync(&pb) || pb.ioParam.ioActCount != (long)n ? -1 : 0;
}

/* The connection, if the Bridge is there and not resting after a failure.
 * A call to a host that does not answer waits for the driver's 10-second
 * timeout with the Toolbox held, so after a failure the module waits 30
 * seconds, then a minute, two, up to five, before the next try; one
 * answered call resets that. encored is restarted by systemd in a second,
 * so in practice this only matters when it is missing altogether. */
static eb_conn *Bridge(State *st)
{
    if (!st->bridgeRef && !st->bridgeTried) {
        st->bridgeTried = true;
        if (OpenDriver("\p.EncoreBridge", &st->bridgeRef) != noErr) st->bridgeRef = 0;
    }
    if (!st->bridgeRef || !st->buf) return NULL;
    if (st->retryAt && TickCount() < st->retryAt) return NULL;
    if (!st->connReady) {
        eb_init(&st->conn, (eb_transport){ BridgeSend, BridgeRecv, &st->bridgeRef }, st->buf, kBufSize);
        /* start the ids somewhere of our own, apart from other programs on
         * the same stream (the control panel, the installer) */
        st->conn.next_id = (uint32_t)TickCount() << 8;
        st->connReady = true;
    }
    return &st->conn;
}

/* Note how a call went: a transport failure starts or lengthens the rest. */
static int Done(State *st, int r)
{
    if (r == EB_ERR_TRANSPORT || r == EB_ERR_REPLY) {
        st->backoff = st->backoff ? (st->backoff * 2 > 18000 ? 18000 : st->backoff * 2) : 1800;
        st->retryAt = TickCount() + st->backoff;
    } else {
        st->backoff = 0;
        st->retryAt = 0;
    }
    return r;
}

static void Poll(State *st)
{
    eb_conn *c;
    char prev[24];
    strcpy(prev, st->state);
    st->lastPoll = TickCount();
    if (!(c = Bridge(st))) { st->bridgeDown = true; strcpy(st->state, "no-device"); return; }
    if (Done(st, eb_wifi_status(c, st->state, sizeof st->state, st->ssid, sizeof st->ssid, &st->signal,
                       st->security, sizeof st->security, st->band, sizeof st->band,
                       NULL, 0, st->message, sizeof st->message)) != EB_OK) {
        st->bridgeDown = true;
        strcpy(st->state, "no-device");
        return;
    }
    st->bridgeDown = false;
    /* a join that started from this menu has failed: say so, once */
    if (!strcmp(prev, "joining") && (!strcmp(st->state, "bad-password") || !strcmp(st->state, "not-found")
                                     || !strcmp(st->state, "failed") || !strcmp(st->state, "unsupported"))) {
        char name[64], msg[200];
        int n;
        wc_utf8_to_mac(st->ssid, name, sizeof name);
        if (!strcmp(st->state, "bad-password"))
            n = snprintf(msg, sizeof msg, "Wi-Fi could not join \322%s\323 because the password is not correct. "
                         "Choose the network again in the Control Strip to type it again.", name);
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

static Handle MakeGlyph(int bars, int lock)
{
    uint8_t px[16][16], ics[64], ics8[256];
    Handle suite = NULL, h1, h8;
    wc_glyph(bars, lock, px);
    wc_ics1(px, ics);
    wc_ics8(px, ics8);
    if (NewIconSuite(&suite) != noErr || !suite) return NULL;
    if (PtrToHand(ics, &h1, 64) == noErr) AddIconToSuite(h1, suite, 'ics#');
    if (PtrToHand(ics8, &h8, 256) == noErr) AddIconToSuite(h8, suite, 'ics8');
    return suite;
}

static Handle Glyph(State *st, int kind, int lock)
{
    if (!st->glyph[lock][kind]) {
        int bars = kind == kGlyphOff ? WC_GLYPH_OFF : kind == kGlyphSearch ? WC_GLYPH_SEARCHING
                 : kind - kGlyphBars1 + 1;
        /* icon suites in the system heap: the strip outlives every application */
        THz save = GetZone();
        SetZone(SystemZone());
        st->glyph[lock][kind] = MakeGlyph(bars, lock);
        SetZone(save);
    }
    return st->glyph[lock][kind];
}

static short CellGlyph(const State *st)
{
    if (!RadioOn(st)) return kGlyphOff;
    if (!Joined(st)) return kGlyphSearch;
    return (short)(kGlyphBars1 + wc_bars(st->signal) - 1);
}

/* Never draw through a cached port that may have gone away (a closed
 * strip window): check that it is still a colour port whose PixMap and
 * rectangle make sense before using it. */
static Boolean PortLooksAlive(GrafPtr p, const Rect *cell)
{
    unsigned long a = (unsigned long)p, h, m;
    short *pr;
    if (a < 0x1000 || (a & 1)) return false;
    if ((*(short *)((char *)p + 6) & 0xC000) != 0xC000) return false;     /* portVersion: CGrafPort */
    h = *(unsigned long *)((char *)p + 2);                                 /* portPixMap */
    if (h < 0x1000 || (h & 1)) return false;
    m = *(unsigned long *)h;
    if (m < 0x1000 || (m & 1)) return false;
    if (!(*(short *)((char *)m + 4) & 0x8000)) return false;              /* rowBytes: a PixMap */
    pr = (short *)((char *)p + 16);                                        /* portRect */
    return cell->top >= pr[0] && cell->left >= pr[1] && cell->bottom <= pr[2] && cell->right <= pr[3];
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
        Handle s = Glyph(st, CellGlyph(st), 0);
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

/* --- the password dialog --------------------------------------------------- */

/* A dialog item list built in memory (the module carries no resources):
 * {placeholder, rect, type, data} per item. */
static void AddItem(Handle h, short t, short l, short b, short r, unsigned char type, const char *text)
{
    long at = GetHandleSize(h);
    size_t n = strlen(text);
    long len = 4 + 8 + 2 + (long)n + (n & 1);
    unsigned char *p;
    SetHandleSize(h, at + len);
    if (MemError()) return;
    p = (unsigned char *)*h + at;
    memset(p, 0, (size_t)len);
    ((short *)(p + 4))[0] = t; ((short *)(p + 4))[1] = l;
    ((short *)(p + 4))[2] = b; ((short *)(p + 4))[3] = r;
    p[12] = type;
    p[13] = (unsigned char)n;
    memcpy(p + 14, text, n);
    (*(short *)*h)++;
}

enum { kBtn = 4, kStat = 8 | 128, kEdit = 16 };

/* The password field shows a bullet for each character; the characters
 * themselves are kept here. Editing is typing and Delete at the end, the
 * way Mac OS password fields worked. */
static pascal Boolean PasswordFilter(DialogPtr d, EventRecord *e, short *item)
{
    State *st = (State *)GetWRefCon(d);     /* no writable globals in a strip module */
    if (e->what == keyDown || e->what == autoKey) {
        unsigned char ch = (unsigned char)(e->message & charCodeMask);
        if (ch == 0x0D || ch == 0x03) { *item = 1; return true; }
        if (ch == 0x1B || (ch == '.' && (e->modifiers & cmdKey))) { *item = 2; return true; }
        if (st && ((DialogPeek)d)->editField + 1 == st->pwItem) {
            if (e->modifiers & cmdKey) { e->what = nullEvent; return false; }   /* no paste into it */
            SelectDialogItemText(d, st->pwItem, 32767, 32767);
            if (ch == 0x08) {
                if (st->typedLen > 0) st->typedLen--;
            } else if (ch >= 0x20 && ch != 0x7F && ch != 0x1C && ch != 0x1D && ch != 0x1E && ch != 0x1F) {
                if (st->typedLen < (short)sizeof st->typed - 1) {
                    st->typed[st->typedLen++] = (char)ch;
                    e->message = (e->message & ~charCodeMask) | 0xA5;      /* a bullet */
                } else e->what = nullEvent;
            } else if (ch != 0x09) e->what = nullEvent;                     /* arrows would desync */
        }
    }
    return false;
}

/* Ask for a password (and, for "Other Network", the name). Returns true
 * when Join was clicked; name and password come back as UTF-8. */
static Boolean AskJoin(State *st, const char *macName, char *nameOut, size_t nameSize, char *pwOut, size_t pwSize)
{
    Handle items = NewHandle(2);
    DialogPtr d;
    short hit = 0, top, nameItem = 0, t;
    Rect r;
    Handle ih;
    Str255 s;
    char prompt[160];
    ModalFilterUPP upp;
    Boolean other = macName == NULL;

    if (!items) return false;
    *(short *)*items = -1;                       /* count minus one */
    AddItem(items, 104, 300, 124, 370, kBtn, "Join");
    AddItem(items, 104, 214, 124, 284, kBtn, "Cancel");
    if (other)
        snprintf(prompt, sizeof prompt, "Type the name of the Wi-Fi network to join, and its password if it has one.");
    else
        snprintf(prompt, sizeof prompt, "The Wi-Fi network \322%s\323 needs a password.", macName);
    AddItem(items, 12, 64, 44, 370, kStat, prompt);
    top = 52;
    if (other) {
        AddItem(items, (short)(top + 3), 64, (short)(top + 19), 140, kStat, "Name:");
        AddItem(items, (short)(top + 2), 144, (short)(top + 18), 366, kEdit, "");
        nameItem = 5;
        top = (short)(top + 26);
        st->pwItem = 7;
    } else {
        st->pwItem = 5;
        top = (short)(top + 12);
    }
    AddItem(items, (short)(top + 3), 64, (short)(top + 19), 140, kStat, "Password:");
    AddItem(items, (short)(top + 2), 144, (short)(top + 18), 366, kEdit, "");
    /* items: 1 Join, 2 Cancel, 3 prompt, [4 Name:, 5 name,] Password:, password */
    SetRect(&r, 0, 0, 382, 136);
    {
        /* centred on the main screen, a little above the middle */
        Rect sc = (*GetMainDevice())->gdRect;
        OffsetRect(&r, (short)((sc.right - sc.left - 382) / 2), (short)((sc.bottom - sc.top - 136) / 3));
    }
    d = NewDialog(NULL, &r, "\pWi-Fi", false, 5 /* movableDBoxProc */, (WindowPtr)-1, false, (long)st, items);
    if (!d) return false;
    SetDialogDefaultItem(d, 1);
    SetDialogCancelItem(d, 2);
    st->typedLen = 0;
    ShowWindow(d);
    SelectDialogItemText(d, other ? nameItem : st->pwItem, 0, 32767);
    /* the network icon at the left, as Mac OS alerts have theirs */
    {
        GrafPtr save;
        Rect ir = { 14, 16, 46, 48 };
        GetPort(&save);
        SetPort(d);
        DrawDialog(d);
        if (Glyph(st, kGlyphBars1 + 3, 1)) PlotIconSuite(&ir, atAbsoluteCenter, ttNone, Glyph(st, kGlyphBars1 + 3, 1));
        SetPort(save);
    }
    upp = NewModalFilterUPP(PasswordFilter);
    do {
        SBModalDialogInContext(upp, &hit);
        if (hit == 1 && other) {
            GetDialogItem(d, nameItem, &t, &ih, &r);
            GetDialogItemText(ih, s);
            if (s[0] == 0) { SysBeep(1); hit = 0; }
        }
    } while (hit != 1 && hit != 2);
    if (hit == 1) {
        if (other) {
            GetDialogItem(d, nameItem, &t, &ih, &r);
            GetDialogItemText(ih, s);
            wc_mac_to_utf8((const char *)s + 1, s[0], nameOut, nameSize);
        }
        wc_mac_to_utf8(st->typed, (size_t)st->typedLen, pwOut, pwSize);
    }
    memset(st->typed, 0, sizeof st->typed);
    st->typedLen = 0;
    DisposeRoutineDescriptor((UniversalProcPtr)upp);
    DisposeDialog(d);
    return hit == 1;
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
    if (!(c = Bridge(st))) { SysBeep(1); return; }
    if (Done(st, eb_wifi_join(c, ssid, password, hidden ? 1 : 0, state, sizeof state)) == EB_OK) {
        strcpy(st->state, "joining");
        strncpy(st->ssid, ssid, sizeof st->ssid - 1);
    } else {
        SysBeep(1);
    }
}

static void Click(State *st, const Rect *cell)
{
    MenuHandle m;
    eb_conn *c;
    short item, head, power = 0, first = 0, other = 0, chosen;
    char line[160];
    char name[64];

    Poll(st);
    st->netCount = 0;
    if (RadioOn(st) && (c = Bridge(st))) Done(st, eb_wifi_scan(c, 0, AddNet, st));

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
                                  Glyph(st, kGlyphBars1 + wc_bars(n->signal) - 1, wc_needs_password(n->security)));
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
    if (chosen == power && (c = Bridge(st))) {
        Done(st, eb_wifi_power(c, RadioOn(st) ? 0 : 1));
        Poll(st);
    } else if (first && chosen >= first && chosen < first + st->netCount) {
        wc_net *n = &st->nets[chosen - first];
        char pw[160];
        if (n->current) return;
        if (n->saved || !wc_needs_password(n->security)) {
            Join(st, n->ssid, "", false);
        } else {
            wc_utf8_to_mac(n->ssid, name, sizeof name);
            if (AskJoin(st, name, NULL, 0, pw, sizeof pw)) Join(st, n->ssid, pw, false);
            memset(pw, 0, sizeof pw);
        }
    } else if (chosen == other) {
        char ssid[96], pw[160];
        if (AskJoin(st, NULL, ssid, sizeof ssid, pw, sizeof pw)) Join(st, ssid, pw, true);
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
        ns->shown = -1;
        Poll(ns);
        return (long)ns;
    }
    case sdevCloseModule:
        if (st) {
            for (int l = 0; l < 2; l++)
                for (int k = 0; k < kGlyphCount; k++)
                    if (st->glyph[l][k]) DisposeIconSuite(st->glyph[l][k], true);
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
