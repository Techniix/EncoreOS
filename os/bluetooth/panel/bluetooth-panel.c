/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Bluetooth: the control panel.
 *
 *   +- Bluetooth ----------------------------------------------------+
 *   | On. Looking for devices...               [Turn Bluetooth Off]   |
 *   | To add a device, hold its pairing button until its light blinks.|
 *   +-----------------------------------------------------------------+
 *   Devices:
 *   +-----------------------------------------------------------+-+
 *   | Bluetooth Keyboard     Keyboard          Connected, 85%    |^|
 *   | Wireless Controller    Game Controller   Not paired        | |
 *   +-----------------------------------------------------------+-+
 *                                            [Forget]     [Pair]
 *
 * An application-style panel ('APPC') like the Wi-Fi one. The PC does the
 * work (encored's bluetooth service, BlueZ): this shows it and asks. The
 * panel searches for as long as it is open. The default button follows the
 * selection: Pair, Connect or Disconnect. While a device pairs, the box at
 * the top gives the code to type on it; a code to compare comes as an
 * alert.
 */
#include <Multiverse.h>
#include <string.h>
#include <stdio.h>

#include "../../installer/appearance_compat.h"
#include "../../wifi/core/wifimac.h"

enum { kProcPushButton = 368, kProcGroupBoxPrimary = 160, kProcScrollBar = 16 };

#define kWinW  480
#define kWinH  352
#define kRowH  20
#define kRows  8
#define kMax   40

typedef struct {
    char address[20], name[64], kind[24];      /* name: Mac OS Roman */
    Boolean paired, connected;
    short battery;                             /* -1: not known */
} Device;

static WindowPtr gWin;
static Boolean gQuit;
static ControlHandle gPower, gForget, gAct, gScroll;
static Rect gList;
static wm_bridge gBridge;
static uint8_t gBuf[16384];
static Device gDev[kMax];
static short gCount, gSel = -1, gTop;
static char gState[16] = "none", gJob[16] = "idle", gJobAddress[20], gCode[16], gMessage[200], gJobName[64];
static uint32_t gScanning;
static unsigned long gNext;

static pascal OSErr QuitEvent(const AppleEvent *e, AppleEvent *reply, int32_t refcon)
{
    (void)e; (void)reply; (void)refcon;
    gQuit = true;
    return noErr;
}

static Boolean Is(const char *a, const char *b) { return !strcmp(a, b); }
static Boolean On(void) { return Is(gState, "on"); }
static Boolean Busy(void)
{
    return Is(gJob, "pairing") || Is(gJob, "type-code") || Is(gJob, "confirm-code") || Is(gJob, "connecting");
}

/* --- alerts --------------------------------------------------------------- */

static Boolean Ask(AlertType kind, const char *text, const char *explain, const char *ok, const char *cancel)
{
    Str255 a, b, o, n;
    AlertStdAlertParamRec p;
    short hit = 0;
    wm_pstr(a, text);
    wm_pstr(b, explain);
    memset(&p, 0, sizeof p);
    p.movable = true;
    if (ok) wm_pstr(o, ok);
    p.defaultText = ok ? o : (ConstStringPtr)-1;
    if (cancel) { wm_pstr(n, cancel); p.cancelText = n; p.cancelButton = kAlertStdAlertCancelButton; }
    p.defaultButton = kAlertStdAlertOKButton;
    p.position = kWindowDefaultPosition;
    StandardAlert(kind, a, b, &p, &hit);
    return hit == kAlertStdAlertOKButton;
}

/* --- the Bridge ------------------------------------------------------------- */

/* The next tab-separated field of *s, cut to size. */
static void Field(const char **s, char *out, size_t size)
{
    size_t n = 0;
    while (**s && **s != '\t') { if (n + 1 < size) out[n++] = **s; (*s)++; }
    out[n] = 0;
    if (**s) (*s)++;
}

static void AddDevice(void *user, const char *line)
{
    Device *d;
    char name[160], f[8];
    long v = 0;
    int neg = 0, i;
    (void)user;
    if (gCount >= kMax) return;
    d = &gDev[gCount++];
    Field(&line, d->address, sizeof d->address);
    Field(&line, name, sizeof name);
    wc_utf8_to_mac(name, d->name, sizeof d->name);
    Field(&line, d->kind, sizeof d->kind);
    Field(&line, f, sizeof f); d->paired = f[0] == '1';
    Field(&line, f, sizeof f); d->connected = f[0] == '1';
    Field(&line, f, sizeof f);
    i = 0;
    if (f[0] == '-') { neg = 1; i = 1; }
    for (; f[i] >= '0' && f[i] <= '9'; i++) v = v * 10 + f[i] - '0';
    d->battery = (short)(neg ? -1 : v);
}

/* Reads everything; returns true when what the window shows has changed. */
static Boolean Read(void)
{
    static Device before[kMax];
    static short countBefore;
    char state[16], job[16], code[16], keep[20] = "";
    uint32_t scanning;
    eb_conn *c = wm_conn(&gBridge);
    Boolean changed;

    gNext = TickCount() + (Busy() ? 30 : 90);
    strcpy(state, gState); strcpy(job, gJob); strcpy(code, gCode); scanning = gScanning;
    if (!c || wm_done(&gBridge, eb_bluetooth_status(c, gState, sizeof gState, &gScanning, gJob, sizeof gJob,
                                                    gJobAddress, sizeof gJobAddress, gCode, sizeof gCode,
                                                    gMessage, sizeof gMessage)) != EB_OK) {
        strcpy(gState, "down");
        strcpy(gJob, "idle");
        gScanning = 0;
        gCount = 0;
    } else {
        if (gSel >= 0 && gSel < gCount) strcpy(keep, gDev[gSel].address);
        memcpy(before, gDev, sizeof before);
        countBefore = gCount;
        gCount = 0;
        if (On()) {
            memset(gDev, 0, sizeof gDev);
            wm_done(&gBridge, eb_bluetooth_devices(c, AddDevice, NULL));
        }
        gSel = -1;                              /* the same device stays selected */
        for (short i = 0; i < gCount; i++) {
            if (keep[0] && Is(gDev[i].address, keep)) gSel = i;
            if (Is(gDev[i].address, gJobAddress)) strcpy(gJobName, gDev[i].name);
        }
        if (gTop > gCount - kRows) gTop = gCount > kRows ? gCount - kRows : 0;
        if (On() && !gScanning && !Busy()) wm_done(&gBridge, eb_bluetooth_scan(c, 1));
    }
    changed = strcmp(state, gState) || strcmp(job, gJob) || strcmp(code, gCode) || scanning != gScanning
        || countBefore != gCount || memcmp(before, gDev, sizeof before);

    /* what a finished or asking job has to say, once */
    if (strcmp(job, gJob)) {
        char text[200];
        if (Is(gJob, "failed") && Busy() == false && !Is(job, "none")) {
            snprintf(text, sizeof text, "\322%s\323 could not be connected.", gJobName);
            if (Is(job, "pairing") || Is(job, "type-code") || Is(job, "confirm-code") || Is(job, "connecting"))
                Ask(kAlertStopAlert, text, gMessage, NULL, NULL);
        } else if (Is(gJob, "confirm-code")) {
            Boolean yes;
            snprintf(text, sizeof text, "Does \322%s\323 show the code %s?", gJobName, gCode);
            yes = Ask(kAlertNoteAlert, text,
                      "Pair only if both codes are the same: it shows that no other device is answering in its place.",
                      "Pair", "Cancel");
            if ((c = wm_conn(&gBridge))) wm_done(&gBridge, eb_bluetooth_answer(c, yes ? 1 : 0));
            gNext = 0;
        }
    }
    return changed;
}

/* --- drawing --------------------------------------------------------------- */

static void Text(short x, short y, const char *s)
{
    MoveTo(x, y);
    DrawText((Ptr)s, 0, (short)strlen(s));
}

static void DrawStatus(void)
{
    char a[120], b[160] = "";
    Rect r;
    SetRect(&r, 20, 28, 326, 72);
    EraseRect(&r);
    if (Is(gState, "down")) strcpy(a, "Bluetooth is not available.");
    else if (Is(gState, "no-device")) strcpy(a, "This computer has no Bluetooth.");
    else if (Is(gState, "off")) strcpy(a, "Bluetooth is off.");
    else if (Is(gJob, "type-code")) {
        snprintf(a, sizeof a, "Type %s on \322%.40s\323,", gCode, gJobName);
        strcpy(b, "then press Return on it.");
    } else if (Is(gJob, "pairing")) snprintf(a, sizeof a, "Pairing with \322%.40s\323\311", gJobName);
    else if (Is(gJob, "confirm-code")) snprintf(a, sizeof a, "Waiting for \322%.40s\323\311", gJobName);
    else if (Is(gJob, "connecting")) snprintf(a, sizeof a, "Connecting \322%.40s\323\311", gJobName);
    else {
        strcpy(a, gScanning ? "Bluetooth is on. Looking for devices\311" : "Bluetooth is on.");
        strcpy(b, "To add a device, hold its pairing button until its light blinks.");
    }
    TextFont(Is(gJob, "type-code") ? 0 : 1);
    TextSize(12);
    Text(24, 44, a);
    TextFont(1);
    TextSize(Is(gJob, "type-code") ? 12 : 10);
    Text(24, 64, b);
    TextSize(12);
}

static void DrawList(void)
{
    Rect r = gList, row;
    RGBColor white = { 0xffff, 0xffff, 0xffff }, hilite = { 0xcccc, 0xcccc, 0xffff }, black = { 0, 0, 0 },
             grey = { 0x7777, 0x7777, 0x7777 };
    InsetRect(&r, -1, -1);
    DrawThemeListBoxFrame(&r, kThemeStateActive);
    InsetRect(&r, 1, 1);
    RGBForeColor(&white);
    PaintRect(&r);
    RGBForeColor(&black);
    TextFont(1);
    TextSize(12);
    if (On() && gCount == 0) {
        RGBForeColor(&grey);
        Text((short)(r.left + 10), (short)(r.top + 18), "No devices found yet.");
        RGBForeColor(&black);
    }
    for (short i = 0; i < kRows && gTop + i < gCount; i++) {
        Device *d = &gDev[gTop + i];
        char what[40];
        SetRect(&row, r.left, (short)(r.top + i * kRowH), r.right, (short)(r.top + (i + 1) * kRowH));
        if (gTop + i == gSel) { RGBForeColor(&hilite); PaintRect(&row); RGBForeColor(&black); }
        {
            Str255 n;
            wm_pstr(n, d->name);
            TextFace(d->connected ? bold : normal);
            TruncString(195, n, 0 /* truncEnd */);
            MoveTo((short)(row.left + 8), (short)(row.bottom - 6));
            DrawString(n);
            TextFace(normal);
        }
        RGBForeColor(&grey);
        Text((short)(row.left + 210), (short)(row.bottom - 6), d->kind);
        if (d->connected && d->battery >= 0) snprintf(what, sizeof what, "Connected, %d%%", d->battery);
        else strcpy(what, d->connected ? "Connected" : d->paired ? "Not connected" : "Not paired");
        Text((short)(row.left + 326), (short)(row.bottom - 6), what);
        RGBForeColor(&black);
    }
}

static void Buttons(void)
{
    Boolean sel = On() && gSel >= 0 && gSel < gCount;
    static short shown = -1;
    short act = !sel || !gDev[gSel].paired ? 0 : gDev[gSel].connected ? 2 : 1;
    static const char *const names[] = { "Pair", "Connect", "Disconnect" };
    static short powerShown = -1;
    short power = Is(gState, "off") ? 1 : 0;
    Str255 t;
    if (act != shown) { wm_pstr(t, names[act]); SetControlTitle(gAct, t); shown = act; }
    if (power != powerShown) {
        wm_pstr(t, power ? "Turn Bluetooth On" : "Turn Bluetooth Off");
        SetControlTitle(gPower, t);
        powerShown = power;
    }
    HiliteControl(gPower, (On() || power) && !Busy() ? 0 : 255);
    HiliteControl(gAct, sel && !Busy() ? 0 : 255);
    HiliteControl(gForget, sel && gDev[gSel].paired && !Busy() ? 0 : 255);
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
    Text(16, 112, "Devices:");
    DrawStatus();
    DrawList();
}

static void Refresh(void)
{
    if (!Read()) return;
    SetPort(gWin);
    Buttons();
    DrawStatus();
    DrawList();
}

/* --- actions --------------------------------------------------------------- */

static void Act(void)
{
    eb_conn *c;
    Device *d;
    int r;
    if (!On() || gSel < 0 || gSel >= gCount || Busy() || !(c = wm_conn(&gBridge))) return;
    d = &gDev[gSel];
    strcpy(gJobName, d->name);
    r = d->paired ? eb_bluetooth_connect(c, d->address, d->connected ? 0 : 1) : eb_bluetooth_pair(c, d->address);
    if (wm_done(&gBridge, r) != EB_OK) { SysBeep(1); return; }
    /* what Read() compares with: a job that ends before the next look
       still has its failure told */
    strcpy(gJob, d->paired ? "connecting" : "pairing");
    gNext = TickCount() + 20;
    SetPort(gWin);
    Buttons();
    DrawStatus();
}

static void Forget(void)
{
    char text[160];
    eb_conn *c;
    if (gSel < 0 || gSel >= gCount || !gDev[gSel].paired) return;
    snprintf(text, sizeof text, "Forget \322%s\323?", gDev[gSel].name);
    if (!Ask(kAlertCautionAlert, text, "It will have to be paired again before it can be used.", "Forget", "Cancel")) return;
    if (!(c = wm_conn(&gBridge)) || wm_done(&gBridge, eb_bluetooth_forget(c, gDev[gSel].address)) != EB_OK) SysBeep(1);
    gNext = 0;
}

static void Power(void)
{
    eb_conn *c = wm_conn(&gBridge);
    Boolean on = Is(gState, "off");
    if (!on) {
        /* the only keyboard or mouse may be one of these */
        for (short i = 0; i < gCount; i++)
            if (gDev[i].connected && (Is(gDev[i].kind, "Keyboard") || Is(gDev[i].kind, "Mouse"))) {
                if (!Ask(kAlertCautionAlert, "Turn Bluetooth off?",
                         "The Bluetooth keyboard or mouse in use stops working until Bluetooth is turned on again.",
                         "Turn Off", "Cancel")) return;
                break;
            }
    }
    if (!c || wm_done(&gBridge, eb_bluetooth_power(c, on ? 1 : 0)) != EB_OK) SysBeep(1);
    gNext = 0;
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

static void Click(Point where, unsigned long when)
{
    static unsigned long lastWhen;
    static short lastRow = -1;
    ControlHandle c;
    short part;
    SetPort(gWin);
    GlobalToLocal(&where);
    if (PtInRect(where, &gList)) {
        short row = (short)((where.v - gList.top) / kRowH) + gTop;
        if (row >= gCount) return;
        gSel = row;
        Buttons();
        DrawList();
        /* a double-click pairs or connects; it never disconnects */
        if (row == lastRow && when - lastWhen <= (unsigned long)LMGetDoubleTime() && !gDev[row].connected) Act();
        lastRow = row;
        lastWhen = when;
        return;
    }
    part = FindControl(where, gWin, &c);
    if (!part) return;
    if (c == gScroll) {
        static ControlActionUPP upp;
        if (part == inThumb) { TrackControl(c, where, NULL); gTop = GetControlValue(c); DrawList(); }
        else {
            if (!upp) upp = NewControlActionUPP(ScrollAction);
            TrackControl(c, where, upp);
        }
        return;
    }
    if (!TrackControl(c, where, NULL)) return;
    if (c == gPower) Power();
    else if (c == gForget) Forget();
    else if (c == gAct) Act();
}

static void Key(char ch)
{
    if (ch == 0x1e || ch == 0x1f) {
        short s = (short)(gSel + (ch == 0x1e ? -1 : 1));
        if (s < 0 || s >= gCount) return;
        gSel = s;
        if (gSel < gTop) gTop = gSel;
        if (gSel >= gTop + kRows) gTop = (short)(gSel - kRows + 1);
        SetPort(gWin);
        Buttons();
        DrawList();
    } else if ((ch == 0x0d || ch == 0x03) && gSel >= 0 && gSel < gCount && !gDev[gSel].connected)
        Act();                      /* Return never disconnects: it may be the keyboard itself */
}

static void Setup(void)
{
    Rect r, screen = qd.screenBits.bounds;
    Boolean yes = true;
    SetRect(&r, 0, 0, kWinW, kWinH);
    OffsetRect(&r, (short)((screen.right - kWinW) / 2), 80);
    gWin = NewCWindow(NULL, &r, "\pBluetooth", true, kWindowDocumentProc, (WindowPtr)-1, true, 0);
    SetPort(gWin);
    SetThemeWindowBackground(gWin, kThemeBrushDialogBackgroundActive, false);
    SetRect(&r, 12, 12, kWinW - 12, 86);
    NewControl(gWin, &r, "\pBluetooth", true, 0, 0, 1, kProcGroupBoxPrimary, 0);
    SetRect(&r, kWinW - 154, 32, kWinW - 24, 52);
    gPower = NewControl(gWin, &r, "\pTurn Bluetooth Off", true, 0, 0, 1, kProcPushButton, 0);
    SetRect(&gList, 16, 122, kWinW - 16 - 16, 122 + kRows * kRowH);
    SetRect(&r, gList.right, gList.top - 1, gList.right + 16, gList.bottom + 1);
    gScroll = NewControl(gWin, &r, "\p", true, 0, 0, 0, kProcScrollBar, 0);
    SetRect(&r, kWinW - 224, kWinH - 36, kWinW - 134, kWinH - 16);
    gForget = NewControl(gWin, &r, "\pForget\311", true, 0, 0, 1, kProcPushButton, 0);
    SetRect(&r, kWinW - 118, kWinH - 36, kWinW - 16, kWinH - 16);
    gAct = NewControl(gWin, &r, "\pPair", true, 0, 0, 1, kProcPushButton, 0);
    SetControlData(gAct, kControlEntireControl, kControlPushButtonDefaultTag, sizeof yes, &yes);
}

int main(void)
{
    EventRecord ev;
    MenuHandle apple, file;
    eb_conn *c;

    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    RegisterAppearanceClient();
    apple = NewMenu(128, "\p\x14");
    AppendMenu(apple, "\pAbout Bluetooth\311;(-");
    AppendResMenu(apple, 'DRVR');
    file = NewMenu(129, "\pFile");
    AppendMenu(file, "\pClose/W;Quit/Q");
    InsertMenu(apple, 0);
    InsertMenu(file, 0);
    DrawMenuBar();
    AEInstallEventHandler(kCoreEventClass, kAEQuitApplication, NewAEEventHandlerUPP(QuitEvent), 0, false);
    wm_bridge_init(&gBridge, gBuf, sizeof gBuf);
    Setup();
    Read();
    Buttons();
    InvalRect(&gWin->portRect);

    while (!gQuit) {
        if (TickCount() >= gNext) Refresh();
        if (!WaitNextEvent(everyEvent, &ev, 15, NULL)) continue;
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
                else if ((m >> 16) == 128 && (m & 0xFFFF) == 1)
                    Ask(kAlertNoteAlert, "Bluetooth 1.0", "EncoreOS Bluetooth: the PC's Bluetooth, managed from Mac OS. By Techniix.", NULL, NULL);
                else if ((m >> 16) == 128) {
                    Str255 name;
                    GetMenuItemText(apple, m & 0xFFFF, name);
                    OpenDeskAcc(name);
                }
                HiliteMenu(0);
            } else if (part == inDrag) DragWindow(w, ev.where, &qd.screenBits.bounds);
            else if (part == inGoAway && TrackGoAway(w, ev.where)) gQuit = true;
            else if (part == inContent && w == gWin) {
                if (w != FrontWindow()) SelectWindow(w);
                else Click(ev.where, ev.when);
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
    if (On() && (c = wm_conn(&gBridge))) wm_done(&gBridge, eb_bluetooth_scan(c, 0));
    return 0;
}
