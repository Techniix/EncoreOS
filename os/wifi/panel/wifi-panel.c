/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Wi-Fi: the control panel.
 *
 * Everything about the PC's Wi-Fi that the Control Strip menu leaves out,
 * in one Mac OS 9 control panel (an application-style panel, file type
 * 'APPC', like the EncoreOS panel; rule 10: configured inside Mac OS):
 *
 *   +- Wi-Fi --------------------------------------------------------+
 *   | Status:   Connected to "Singleton Mesh"        [Turn Wi-Fi Off] |
 *   | Signal:   Excellent (5 GHz, WPA2/WPA3)                          |
 *   | Address:  192.168.86.31                                         |
 *   +-----------------------------------------------------------------+
 *   Networks in range:                          [Preferred Networks...]
 *   +-----------------------------------------------------------+-+
 *   | [fan+lock] Singleton Mesh            5 GHz   Connected     |^|
 *   | [fan]      Shop Guest                2.4 GHz Saved         | |
 *   +-----------------------------------------------------------+-+
 *   [Refresh]                    [Other Network...] [Forget] [Join]
 *
 * Joining, scanning and the radio are the PC's (encored's wifi service,
 * NetworkManager); Mac OS keeps its ordinary Ethernet link throughout.
 * The status follows by itself every two seconds; the list every ten, or
 * at once with Refresh (which waits for a new scan, a few seconds).
 *
 * Behind a captive portal (NetworkManager's connectivity check says so)
 * the status says the network needs a sign-in and Sign In... opens the
 * portal's page in the browser chosen in the Internet control panel.
 *
 * Preferred Networks... lists the saved networks, in range or not, in the
 * order they are joined when several are in range (Move Up, Move Down;
 * the order is kept as NetworkManager connection priorities).
 */
#include <Multiverse.h>
#include <string.h>
#include <stdio.h>

#include "../../installer/appearance_compat.h"
#include "../core/wifimac.h"

/* Internet Config (InternetConfigLib; not in the multiversal headers):
 * opens an address in the browser chosen in the Internet control panel */
typedef struct OpaqueICInstance *ICInstance;
extern pascal OSStatus ICStart(ICInstance *inst, OSType signature);
extern pascal OSStatus ICStop(ICInstance inst);
extern pascal OSStatus ICFindConfigFile(ICInstance inst, short count, void *folders);
extern pascal OSStatus ICLaunchURL(ICInstance inst, ConstStr255Param hint, const void *data, long len,
                                   long *selStart, long *selEnd);

enum { kProcPushButton = 368, kProcGroupBoxPrimary = 160, kProcScrollBar = 16 };

#define kWinW     480
#define kWinH     372
#define kRowH     20
#define kRows     8
#define kMaxNets  32

static WindowPtr gWin;
static Boolean gQuit;
static ControlHandle gGroup, gPower, gRefresh, gOther, gForget, gJoin, gScroll, gPreferred, gSignIn;
static Rect gList;
static wm_bridge gBridge;
static uint8_t gBuf[16384];
static wm_glyphs gGlyphs;
static wc_net gNets[kMaxNets];
static short gCount, gSel = -1, gTop;
static unsigned long gNextStatus, gNextScan;
static char gState[24], gSsid[96], gSecurity[24], gBand[16], gAddress[48], gMessage[200], gShownMsg[24];
static uint32_t gSignal;
static Boolean gBridgeDown = true;
static uint32_t gPortal;                 /* the network wants a sign-in page */
static char gPortalUrl[256];

/* Shut Down and Restart ask running programs to quit */
static pascal OSErr QuitEvent(const AppleEvent *e, AppleEvent *reply, int32_t refcon)
{
    (void)e; (void)reply; (void)refcon;
    gQuit = true;
    return noErr;
}

static void ModalApp(ModalFilterUPP filter, short *item)
{
    ModalDialog(filter, item);
}

/* --- the Bridge ------------------------------------------------------------- */

static void ReadStatus(void)
{
    eb_conn *c = wm_conn(&gBridge);
    char prev[24];
    strcpy(prev, gState);
    gNextStatus = TickCount() + (strcmp(gState, "joining") ? 120 : 30);
    if (!c || wm_done(&gBridge, eb_wifi_status(c, gState, sizeof gState, gSsid, sizeof gSsid, &gSignal,
                                              gSecurity, sizeof gSecurity, gBand, sizeof gBand,
                                              gAddress, sizeof gAddress, gMessage, sizeof gMessage)) != EB_OK) {
        gBridgeDown = true;
        strcpy(gState, "no-device");
        return;
    }
    gBridgeDown = false;
    /* a join that started here has failed: say so in an alert, once */
    if (!strcmp(prev, "joining") && strcmp(gState, "joining") && strcmp(gState, "connected")
        && strcmp(gState, "idle") && strcmp(gShownMsg, gState)) {
        char name[64], why[200], text[300];
        Str255 a, b;
        AlertStdAlertParamRec p;
        short hit;
        wc_utf8_to_mac(gSsid, name, sizeof name);
        wc_utf8_to_mac(gMessage, why, sizeof why);
        snprintf(text, sizeof text, "Wi-Fi could not join \322%s\323.", name);
        wm_pstr(a, text);
        wm_pstr(b, why);
        memset(&p, 0, sizeof p);
        p.movable = true;
        p.defaultText = (ConstStringPtr)-1;      /* "OK" */
        p.defaultButton = kAlertStdAlertOKButton;
        p.position = kWindowDefaultPosition;
        StandardAlert(kAlertStopAlert, a, b, &p, &hit);
        strcpy(gShownMsg, gState);
    }
    if (!strcmp(gState, "joining")) gShownMsg[0] = 0;
    /* behind a captive portal? (NetworkManager's connectivity check) */
    gPortal = 0;
    if (!strcmp(gState, "connected")
        && wm_done(&gBridge, eb_wifi_portal(c, &gPortal, gPortalUrl, sizeof gPortalUrl)) != EB_OK)
        gPortal = 0;
}

static void AddNet(void *user, const char *line)
{
    (void)user;
    if (gCount < kMaxNets && wc_parse_net(line, &gNets[gCount]) == 0) gCount++;
}

static void Scan(Boolean fresh)
{
    eb_conn *c = wm_conn(&gBridge);
    char keep[96] = "";
    CursHandle watch = NULL;
    if (gSel >= 0 && gSel < gCount) strcpy(keep, gNets[gSel].ssid);
    gNextScan = TickCount() + 600;
    if (!c) return;
    if (fresh) { watch = GetCursor(watchCursor); if (watch) SetCursor(*watch); }
    gCount = 0;
    wm_done(&gBridge, eb_wifi_scan(c, fresh ? 1 : 0, AddNet, NULL));
    if (fresh) InitCursor();
    gSel = -1;                                   /* the same network stays selected */
    for (short i = 0; i < gCount; i++)
        if (keep[0] && !strcmp(gNets[i].ssid, keep)) gSel = i;
    if (gTop > gCount - kRows) gTop = gCount > kRows ? gCount - kRows : 0;
}

static Boolean RadioOn(void) { return strcmp(gState, "off") && strcmp(gState, "no-device"); }

/* --- drawing ---------------------------------------------------------------- */

static void Text(short x, short y, const char *s)
{
    MoveTo(x, y);
    DrawText((Ptr)s, 0, (short)strlen(s));
}

static const char *Words(unsigned signal)
{
    static const char *const w[] = { "Weak", "Fair", "Good", "Excellent" };
    return w[wc_bars(signal) - 1];
}

static void DrawStatus(void)
{
    char line[200], name[64];
    Rect r;
    SetRect(&r, 20, 28, 350, 96);
    EraseRect(&r);
    TextFont(0);
    TextSize(12);
    Text(24, 44, "Status:");
    Text(24, 64, "Signal:");
    Text(24, 84, "Address:");
    TextFont(1);
    TextSize(12);
    wc_utf8_to_mac(gSsid, name, sizeof name);
    if (gBridgeDown) snprintf(line, sizeof line, "Not available (EncoreOS is not answering)");
    else if (!strcmp(gState, "no-device")) snprintf(line, sizeof line, "No Wi-Fi card");
    else if (!strcmp(gState, "off")) snprintf(line, sizeof line, "Off");
    else if (!strcmp(gState, "connected") && gPortal) snprintf(line, sizeof line, "\322%s\323 needs you to sign in", name);
    else if (!strcmp(gState, "connected")) snprintf(line, sizeof line, "Connected to \322%s\323", name);
    else if (!strcmp(gState, "joining")) snprintf(line, sizeof line, "Joining \322%s\323\311", name);
    else if (!strcmp(gState, "idle")) snprintf(line, sizeof line, "On, not connected");
    else snprintf(line, sizeof line, "Could not join \322%s\323", name);
    Text(100, 44, line);
    if (!strcmp(gState, "connected"))
        snprintf(line, sizeof line, "%s (%s%s%s)", Words(gSignal), gBand[0] ? gBand : "Wi-Fi",
                 gSecurity[0] ? ", " : ", ", gSecurity[0] ? gSecurity : "open");
    else line[0] = 0;
    Text(100, 64, line);
    Text(100, 84, !strcmp(gState, "connected") && gAddress[0] ? gAddress : "");
}

static void DrawList(void)
{
    Rect r = gList, row, ir;
    RGBColor white = { 0xffff, 0xffff, 0xffff }, hilite = { 0xcccc, 0xcccc, 0xffff }, black = { 0, 0, 0 },
             grey = { 0x7777, 0x7777, 0x7777 };
    char name[64];
    InsetRect(&r, -1, -1);
    DrawThemeListBoxFrame(&r, kThemeStateActive);
    InsetRect(&r, 1, 1);
    RGBForeColor(&white);
    PaintRect(&r);
    RGBForeColor(&black);
    TextFont(1);
    TextSize(12);
    if (!RadioOn()) {
        RGBForeColor(&grey);
        Text((short)(r.left + 10), (short)(r.top + 18),
             gBridgeDown ? "Wi-Fi is not available." : !strcmp(gState, "off") ? "Wi-Fi is off." : "This computer has no Wi-Fi card.");
        RGBForeColor(&black);
        return;
    }
    if (gCount == 0) {
        RGBForeColor(&grey);
        Text((short)(r.left + 10), (short)(r.top + 18), "No networks found.");
        RGBForeColor(&black);
    }
    for (short i = 0; i < kRows && gTop + i < gCount; i++) {
        wc_net *n = &gNets[gTop + i];
        Handle g;
        const char *what;
        SetRect(&row, r.left, (short)(r.top + i * kRowH), r.right, (short)(r.top + (i + 1) * kRowH));
        if (gTop + i == gSel) { RGBForeColor(&hilite); PaintRect(&row); RGBForeColor(&black); }
        SetRect(&ir, (short)(row.left + 4), (short)(row.top + 2), (short)(row.left + 20), (short)(row.top + 18));
        g = wm_glyph(&gGlyphs, wm_kind_for_signal(n->signal), wc_needs_password(n->security));
        if (g) PlotIconSuite(&ir, atAbsoluteCenter, ttNone, g);
        wc_utf8_to_mac(n->ssid, name, sizeof name);
        TextFace(n->current ? bold : normal);
        Text((short)(row.left + 26), (short)(row.bottom - 6), name);
        TextFace(normal);
        RGBForeColor(&grey);
        Text((short)(row.right - 150), (short)(row.bottom - 6), n->band);
        what = n->current ? "Connected" : n->saved ? "Saved" : n->security[0] ? n->security : "Open";
        Text((short)(row.right - 92), (short)(row.bottom - 6), what);
        RGBForeColor(&black);
    }
}

static void Buttons(void)
{
    Boolean on = RadioOn(), sel = gSel >= 0 && gSel < gCount;
    Str255 t;
    wm_pstr(t, !strcmp(gState, "off") ? "Turn Wi-Fi On" : "Turn Wi-Fi Off");
    SetControlTitle(gPower, t);
    HiliteControl(gPower, gBridgeDown || !strcmp(gState, "no-device") ? 255 : 0);
    HiliteControl(gRefresh, on ? 0 : 255);
    HiliteControl(gOther, on ? 0 : 255);
    HiliteControl(gPreferred, gBridgeDown ? 255 : 0);
    if (gPortal && !strcmp(gState, "connected")) ShowControl(gSignIn); else HideControl(gSignIn);
    HiliteControl(gForget, on && sel && gNets[gSel].saved ? 0 : 255);
    HiliteControl(gJoin, on && sel && !gNets[gSel].current ? 0 : 255);
    SetControlMaximum(gScroll, gCount > kRows ? gCount - kRows : 0);
    SetControlValue(gScroll, gTop);
}

static void Draw(void)
{
    SetPort(gWin);
    EraseRect(&gWin->portRect);
    DrawControls(gWin);
    TextFont(0);
    TextSize(12);
    Text(16, 132, "Networks in range:");
    DrawStatus();
    DrawList();
}

static void Redraw(void)
{
    SetPort(gWin);
    Buttons();
    InvalRect(&gWin->portRect);
}

/* --- actions ------------------------------------------------------------- */

static void JoinSelected(void)
{
    wc_net *n;
    eb_conn *c;
    char pw[160] = "", st[24], name[64];
    if (gSel < 0 || gSel >= gCount) return;
    n = &gNets[gSel];
    if (n->current) return;
    if (!n->saved && wc_needs_password(n->security)) {
        wc_utf8_to_mac(n->ssid, name, sizeof name);
        if (!wm_ask_join(ModalApp, wm_glyph(&gGlyphs, WM_GLYPH_BARS1 + 3, 1), name, NULL, 0, pw, sizeof pw)) return;
    }
    if ((c = wm_conn(&gBridge)) && wm_done(&gBridge, eb_wifi_join(c, n->ssid, pw, 0, st, sizeof st)) == EB_OK) {
        strcpy(gState, "joining");
        strcpy(gSsid, n->ssid);
        gShownMsg[0] = 0;
        gNextStatus = TickCount() + 30;
    } else SysBeep(1);
    memset(pw, 0, sizeof pw);
}

static void JoinOther(void)
{
    char ssid[96], pw[160], st[24];
    eb_conn *c;
    if (!wm_ask_join(ModalApp, wm_glyph(&gGlyphs, WM_GLYPH_BARS1 + 3, 1), NULL, ssid, sizeof ssid, pw, sizeof pw))
        return;
    if ((c = wm_conn(&gBridge)) && wm_done(&gBridge, eb_wifi_join(c, ssid, pw, 1, st, sizeof st)) == EB_OK) {
        strcpy(gState, "joining");
        strcpy(gSsid, ssid);
        gShownMsg[0] = 0;
        gNextStatus = TickCount() + 30;
    } else SysBeep(1);
    memset(pw, 0, sizeof pw);
}

static void Forget(void)
{
    char name[64], text[200];
    Str255 a, b;
    AlertStdAlertParamRec p;
    short hit = 0;
    uint32_t removed = 0;
    eb_conn *c;
    if (gSel < 0 || gSel >= gCount || !gNets[gSel].saved) return;
    wc_utf8_to_mac(gNets[gSel].ssid, name, sizeof name);
    snprintf(text, sizeof text, "Forget the Wi-Fi network \322%s\323?", name);
    wm_pstr(a, text);
    wm_pstr(b, "This computer will no longer join it by itself, and its password is removed.");
    memset(&p, 0, sizeof p);
    p.movable = true;
    p.defaultText = "\pForget";
    p.cancelText = (ConstStringPtr)-1;           /* "Cancel" */
    p.defaultButton = kAlertStdAlertOKButton;
    p.cancelButton = kAlertStdAlertCancelButton;
    p.position = kWindowDefaultPosition;
    StandardAlert(kAlertCautionAlert, a, b, &p, &hit);
    if (hit != kAlertStdAlertOKButton) return;
    if ((c = wm_conn(&gBridge))) wm_done(&gBridge, eb_wifi_forget(c, gNets[gSel].ssid, &removed));
    Scan(false);
    ReadStatus();
}

/* --- preferred networks ---------------------------------------------------- */

#define kPrefMax  32
#define kPrefRows 8
enum { kPrefDone = 1, kPrefUp, kPrefDown, kPrefText, kPrefList };
static char gPref[kPrefMax][96];
static short gPrefCount, gPrefSel = -1;

static void AddSaved(void *user, const char *line)
{
    (void)user;
    if (gPrefCount < kPrefMax) {
        strncpy(gPref[gPrefCount], line, sizeof gPref[0] - 1);
        gPref[gPrefCount][sizeof gPref[0] - 1] = 0;
        gPrefCount++;
    }
}

static void ReadSaved(void)
{
    eb_conn *c = wm_conn(&gBridge);
    gPrefCount = 0;
    if (c) wm_done(&gBridge, eb_wifi_saved(c, AddSaved, NULL));
}

static pascal void DrawPrefList(DialogPtr d, short item)
{
    short kind;
    Handle h;
    Rect r, row;
    RGBColor white = { 0xffff, 0xffff, 0xffff }, hilite = { 0xcccc, 0xcccc, 0xffff }, black = { 0, 0, 0 },
             grey = { 0x7777, 0x7777, 0x7777 };
    char name[64], line[80];
    GetDialogItem(d, item, &kind, &h, &r);
    InsetRect(&r, -1, -1);
    DrawThemeListBoxFrame(&r, kThemeStateActive);
    InsetRect(&r, 1, 1);
    RGBForeColor(&white);
    PaintRect(&r);
    RGBForeColor(&black);
    TextFont(1);
    TextSize(12);
    if (gPrefCount == 0) {
        RGBForeColor(&grey);
        Text((short)(r.left + 10), (short)(r.top + 18), "No saved networks.");
        RGBForeColor(&black);
    }
    for (short i = 0; i < kPrefRows && i < gPrefCount; i++) {
        SetRect(&row, r.left, (short)(r.top + i * kRowH), r.right, (short)(r.top + (i + 1) * kRowH));
        if (i == gPrefSel) { RGBForeColor(&hilite); PaintRect(&row); RGBForeColor(&black); }
        wc_utf8_to_mac(gPref[i], name, sizeof name);
        snprintf(line, sizeof line, "%d.  %s", i + 1, name);
        Text((short)(row.left + 8), (short)(row.bottom - 6), line);
    }
}

static void PrefButtons(DialogPtr d)
{
    short kind;
    Handle h;
    Rect r;
    GetDialogItem(d, kPrefUp, &kind, &h, &r);
    HiliteControl((ControlHandle)h, gPrefSel > 0 ? 0 : 255);
    GetDialogItem(d, kPrefDown, &kind, &h, &r);
    HiliteControl((ControlHandle)h, gPrefSel >= 0 && gPrefSel < gPrefCount - 1 ? 0 : 255);
}

/* Saved networks in the order they are joined; Move Up and Move Down
 * change it at once (encored writes NetworkManager priorities). Only the
 * first kPrefRows are shown: more saved networks than that is rare, and
 * the rest keep their order below them. */
static void Preferred(void)
{
    Handle items = NewHandle(2);
    DialogPtr d;
    short hit = 0, kind;
    Handle h;
    Rect r;
    static UserItemUPP drawUPP;
    if (!items) return;
    ReadSaved();
    gPrefSel = gPrefCount ? 0 : -1;
    *(short *)*items = -1;                       /* count minus one */
    wm_add_item(items, 236, 296, 256, 366, 4, "Done");
    wm_add_item(items, 70, 286, 90, 366, 4, "Move Up");
    wm_add_item(items, 98, 286, 118, 366, 4, "Move Down");
    wm_add_item(items, 12, 16, 60, 366, 8 | 128,
                "When more than one saved network is in range, this computer joins the one nearest the top of the list.");
    wm_add_item(items, 68, 17, (short)(68 + kPrefRows * kRowH), 271, 0, "");     /* the list (user item) */
    SetRect(&r, 0, 0, 382, 268);
    {
        Rect sc = (*GetMainDevice())->gdRect;
        OffsetRect(&r, (short)((sc.right - sc.left - 382) / 2), (short)((sc.bottom - sc.top - 268) / 3));
    }
    /* a colour port, or the selection colour comes out white */
    d = NewColorDialog(NULL, &r, "\pPreferred Networks", false, 5 /* movableDBoxProc */, (WindowPtr)-1, false, 0, items);
    if (!d) return;
    if (!drawUPP) drawUPP = NewUserItemUPP(DrawPrefList);
    GetDialogItem(d, kPrefList, &kind, &h, &r);
    SetDialogItem(d, kPrefList, userItem, (Handle)drawUPP, &r);
    SetDialogDefaultItem(d, kPrefDone);
    SetPort(d);
    PrefButtons(d);
    ShowWindow(d);
    do {
        ModalDialog(NULL, &hit);
        if (hit == kPrefList) {
            Point pt;
            short row;
            GetMouse(&pt);                       /* local to the dialog */
            row = (short)((pt.v - r.top) / kRowH);
            if (row >= 0 && row < gPrefCount && row < kPrefRows) gPrefSel = row;
        } else if ((hit == kPrefUp && gPrefSel > 0) || (hit == kPrefDown && gPrefSel >= 0 && gPrefSel < gPrefCount - 1)) {
            short to = (short)(gPrefSel + (hit == kPrefUp ? -1 : 1));
            char keep[96];
            eb_conn *c = wm_conn(&gBridge);
            strcpy(keep, gPref[gPrefSel]);
            if (c && wm_done(&gBridge, eb_wifi_prefer(c, keep, (uint32_t)to)) == EB_OK) {
                ReadSaved();
                gPrefSel = -1;
                for (short i = 0; i < gPrefCount; i++)
                    if (!strcmp(gPref[i], keep)) gPrefSel = i;
            } else SysBeep(1);
        }
        if (hit == kPrefList || hit == kPrefUp || hit == kPrefDown) {
            PrefButtons(d);
            DrawPrefList(d, kPrefList);
        }
    } while (hit != kPrefDone);
    DisposeDialog(d);
    SetPort(gWin);
}

/* Open the portal's sign-in page: the network redirects any plain-HTTP
 * address to it, so the connectivity check's own address does. */
static void SignIn(void)
{
    ICInstance ic;
    OSStatus err;
    long a = 0, b = (long)strlen(gPortalUrl);
    if (!gPortal || !b) return;
    err = ICStart(&ic, 'EnWF');
    if (err == noErr) {
        /* the user's Internet Preferences (needed before other calls) */
        err = ICFindConfigFile(ic, 0, NULL);
        if (err == noErr) err = ICLaunchURL(ic, "\phttp", gPortalUrl, b, &a, &b);   /* hint: the scheme */
        ICStop(ic);
    }
    if (err != noErr) {
        char why[400];
        Str255 t1, t2;
        AlertStdAlertParamRec p;
        short hit;
        snprintf(why, sizeof why, "Open %s in a web browser to sign in. (Internet Config error %ld; "
                 "the Internet control panel sets which browser opens web pages.)", gPortalUrl, (long)err);
        wm_pstr(t1, "The sign-in page could not be opened.");
        wm_pstr(t2, why);
        memset(&p, 0, sizeof p);
        p.movable = true;
        p.defaultText = (ConstStringPtr)-1;      /* "OK" */
        p.defaultButton = kAlertStdAlertOKButton;
        p.position = kWindowDefaultPosition;
        StandardAlert(kAlertCautionAlert, t1, t2, &p, &hit);
    }
}

static void Power(void)
{
    eb_conn *c = wm_conn(&gBridge);
    if (c) wm_done(&gBridge, eb_wifi_power(c, strcmp(gState, "off") ? 0 : 1));
    ReadStatus();
    Scan(false);
}

static pascal void ScrollAction(ControlHandle c, short part)
{
    short v = GetControlValue(c), max = GetControlMaximum(c);
    switch (part) {
    case inUpButton: v--; break;
    case inDownButton: v++; break;
    case inPageUp: v -= kRows - 1; break;
    case inPageDown: v += kRows - 1; break;
    default: return;
    }
    if (v < 0) v = 0;
    if (v > max) v = max;
    SetControlValue(c, v);
    gTop = v;
    DrawList();
}

static void Click(Point where, short modifiers, unsigned long when)
{
    static unsigned long lastWhen;
    static short lastRow = -1;
    ControlHandle c;
    short part;
    (void)modifiers;
    SetPort(gWin);
    GlobalToLocal(&where);
    if (PtInRect(where, &gList)) {
        short row = (short)((where.v - gList.top) / kRowH) + gTop;
        if (row >= gCount || !RadioOn()) return;
        gSel = row;
        Buttons();
        DrawList();
        if (row == lastRow && when - lastWhen <= (unsigned long)LMGetDoubleTime()) JoinSelected();
        lastRow = row;
        lastWhen = when;
        return;
    }
    part = FindControl(where, gWin, &c);
    if (!part) return;
    if (c == gScroll) {
        if (part == inThumb) {
            TrackControl(c, where, NULL);
            gTop = GetControlValue(c);
            DrawList();
        } else {
            static ControlActionUPP upp;
            if (!upp) upp = NewControlActionUPP(ScrollAction);
            TrackControl(c, where, upp);
        }
        return;
    }
    if (!TrackControl(c, where, NULL)) return;
    if (c == gPower) Power();
    else if (c == gRefresh) Scan(true);
    else if (c == gOther) JoinOther();
    else if (c == gForget) Forget();
    else if (c == gPreferred) Preferred();
    else if (c == gSignIn) SignIn();
    else if (c == gJoin) JoinSelected();
    Redraw();
}

static void Key(char ch)
{
    if (ch == 0x1e || ch == 0x1f) {            /* arrows move in the list */
        short s = (short)(gSel + (ch == 0x1e ? -1 : 1));
        if (s < 0 || s >= gCount) return;
        gSel = s;
        if (gSel < gTop) gTop = gSel;
        if (gSel >= gTop + kRows) gTop = (short)(gSel - kRows + 1);
        Buttons();
        DrawList();
    } else if (ch == 0x0d || ch == 0x03) {
        JoinSelected();
        Redraw();
    }
}

static void Setup(void)
{
    Rect r, screen = qd.screenBits.bounds;
    SetRect(&r, 0, 0, kWinW, kWinH);
    OffsetRect(&r, (short)((screen.right - kWinW) / 2), 80);
    gWin = NewCWindow(NULL, &r, "\pWi-Fi", true, kWindowDocumentProc, (WindowPtr)-1, true, 0);
    SetPort(gWin);
    SetThemeWindowBackground(gWin, kThemeBrushDialogBackgroundActive, false);
    SetRect(&r, 12, 12, kWinW - 12, 108);
    gGroup = NewControl(gWin, &r, "\pWi-Fi", true, 0, 0, 1, kProcGroupBoxPrimary, 0);
    SetRect(&r, kWinW - 136, 32, kWinW - 24, 52);
    gPower = NewControl(gWin, &r, "\pTurn Wi-Fi Off", true, 0, 0, 1, kProcPushButton, 0);
    SetRect(&gList, 16, 142, kWinW - 16 - 16, 142 + kRows * kRowH);
    SetRect(&r, gList.right, gList.top - 1, gList.right + 16, gList.bottom + 1);
    gScroll = NewControl(gWin, &r, "\p", true, 0, 0, 0, kProcScrollBar, 0);
    SetRect(&r, kWinW - 136, 60, kWinW - 24, 80);
    gSignIn = NewControl(gWin, &r, "\pSign In\311", false, 0, 0, 1, kProcPushButton, 0);
    SetRect(&r, kWinW - 192, 115, kWinW - 16, 135);
    gPreferred = NewControl(gWin, &r, "\pPreferred Networks\311", true, 0, 0, 1, kProcPushButton, 0);
    SetRect(&r, 16, kWinH - 36, 104, kWinH - 16);
    gRefresh = NewControl(gWin, &r, "\pRefresh", true, 0, 0, 1, kProcPushButton, 0);
    SetRect(&r, kWinW - 336, kWinH - 36, kWinW - 200, kWinH - 16);
    gOther = NewControl(gWin, &r, "\pOther Network\311", true, 0, 0, 1, kProcPushButton, 0);
    SetRect(&r, kWinW - 192, kWinH - 36, kWinW - 108, kWinH - 16);
    gForget = NewControl(gWin, &r, "\pForget", true, 0, 0, 1, kProcPushButton, 0);
    SetRect(&r, kWinW - 100, kWinH - 36, kWinW - 16, kWinH - 16);
    gJoin = NewControl(gWin, &r, "\pJoin", true, 0, 0, 1, kProcPushButton, 0);
    {
        Boolean yes = true;
        SetControlData(gJoin, kControlEntireControl, kControlPushButtonDefaultTag, sizeof yes, &yes);
    }
}

int main(void)
{
    EventRecord ev;
    MenuHandle apple, file;

    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    RegisterAppearanceClient();
    apple = NewMenu(128, "\p\x14");
    AppendMenu(apple, "\pAbout Wi-Fi\311");
    AppendResMenu(apple, 'DRVR');
    file = NewMenu(129, "\pFile");
    AppendMenu(file, "\pClose/W;Quit/Q");
    InsertMenu(apple, 0);
    InsertMenu(file, 0);
    DrawMenuBar();
    AEInstallEventHandler(kCoreEventClass, kAEQuitApplication, NewAEEventHandlerUPP(QuitEvent), 0, false);
    wm_bridge_init(&gBridge, gBuf, sizeof gBuf);
    Setup();
    ReadStatus();
    Scan(false);
    Redraw();

    while (!gQuit) {
        if (TickCount() >= gNextStatus) {
            char before[24];
            strcpy(before, gState);
            ReadStatus();
            if (strcmp(before, gState)) Scan(false);
            SetPort(gWin);
            Buttons();
            DrawStatus();
            if (strcmp(before, gState)) DrawList();
        }
        if (TickCount() >= gNextScan && RadioOn()) {
            Scan(false);
            SetPort(gWin);
            Buttons();
            DrawList();
        }
        if (!WaitNextEvent(everyEvent, &ev, 30, NULL)) continue;
        switch (ev.what) {
        case updateEvt:
            BeginUpdate((WindowPtr)ev.message);
            Draw();
            EndUpdate((WindowPtr)ev.message);
            break;
        case mouseDown: {
            WindowPtr w;
            short part = FindWindow(ev.where, &w);
            if (part == inMenuBar) {
                long m = MenuSelect(ev.where);
                if ((m >> 16) == 129) gQuit = true;
                else if ((m >> 16) == 128 && (m & 0xFFFF) == 1) {
                    Str255 a, b;
                    AlertStdAlertParamRec p;
                    short hit;
                    wm_pstr(a, "Wi-Fi 1.0");
                    wm_pstr(b, "EncoreOS Wi-Fi: the PC's Wi-Fi, managed from Mac OS. By Techniix.");
                    memset(&p, 0, sizeof p);
                    p.movable = true;
                    p.defaultText = (ConstStringPtr)-1;
                    p.defaultButton = kAlertStdAlertOKButton;
                    StandardAlert(kAlertNoteAlert, a, b, &p, &hit);
                } else if ((m >> 16) == 128) {
                    Str255 name;
                    GetMenuItemText(apple, m & 0xFFFF, name);
                    OpenDeskAcc(name);
                }
                HiliteMenu(0);
            } else if (part == inDrag) DragWindow(w, ev.where, &qd.screenBits.bounds);
            else if (part == inGoAway && TrackGoAway(w, ev.where)) gQuit = true;
            else if (part == inContent && w == gWin) {
                if (w != FrontWindow()) SelectWindow(w);
                else Click(ev.where, ev.modifiers, ev.when);
            }
            break;
        }
        case keyDown:
        case autoKey: {
            char ch = ev.message & charCodeMask;
            if (ev.modifiers & cmdKey) {
                if (ch == 'q' || ch == 'Q' || ch == 'w' || ch == 'W') gQuit = true;
            } else Key(ch);
            break;
        }
        case kHighLevelEvent:
            AEProcessAppleEvent(&ev);
            break;
        }
    }
    wm_glyphs_dispose(&gGlyphs);
    return 0;
}
