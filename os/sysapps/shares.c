/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Network Shares (owner request, 2026-12-19): Windows shares, NAS boxes
 * and other file servers, connected from Mac OS 9 the way the Chooser's
 * AppleShare connects AppleShare servers:
 *
 *   choose a server (found on the network, or typed) -> Connect...
 *   "Connect to the file server X as:  ( ) Guest  (o) Registered User"
 *   Name / Password / [x] Remember my password
 *   choose shared folders (several with Shift/Command) -> OK
 *
 * The PC connects them (encored: disks.shares, disks.connect) and serves
 * them to Mac OS beside its own disks, so they appear on the desktop as
 * server volumes through EncoreOS Disks. Remembered ones come back at
 * every start. Connected ones can be disconnected here.
 */
#include "sysapp.h"

#include <stdio.h>
#include <string.h>

enum { kBtn = 4, kCheck = 5, kRadio = 6, kStat = 8 | 128, kEdit = 16, kUser = 0 | 128 };

/* main dialog items */
enum { iDone = 1, iConnect, iServersLabel, iServers, iAddrLabel, iAddr, iConnLabel, iConn, iDisconnect, iStatus };

static ListHandle gServers, gConn;
static char gServerHost[32][128];
static int gNServers;
static char gConnServer[32][128], gConnShare[32][128], gConnMac[32][64];
static int gNConn;

static void ModalApp(ModalFilterUPP f, short *item) { ModalDialog(f, item); }

static void SetText(DialogPtr d, short item, const char *mac)
{
    short kind; Handle h; Rect r; Str255 s;
    wm_pstr(s, mac);
    GetDialogItem(d, item, &kind, &h, &r);
    SetDialogItemText(h, s);
}

static void ShowStatus(DialogPtr d, const char *utf8)
{
    char mac[256];
    wc_utf8_to_mac(utf8, mac, sizeof mac);
    SetText(d, iStatus, mac);
}

static void AddRow(ListHandle l, const char *mac)
{
    Cell c = { 0, 0 };
    c.v = (short)LAddRow(1, 32767, l);
    LSetCell((Ptr)mac, (short)strlen(mac), c, l);
}

static void ServerEach(void *u, const char *line)
{
    char f[300], mac[200];
    const char *tab = strchr(line, '\t');
    (void)u;
    if (gNServers >= 32 || !tab) return;
    snprintf(f, sizeof f, "%.*s", (int)(tab - line), line);
    snprintf(gServerHost[gNServers++], sizeof gServerHost[0], "%s", tab + 1);
    wc_utf8_to_mac(f, mac, sizeof mac);
    AddRow(gServers, mac);
}

static void ConnEach(void *u, const char *line)
{
    char name[128] = "", server[128] = "", share[128] = "", mac[200];
    (void)u;
    if (gNConn >= 32) return;
    if (sscanf(line, "%127[^\t]\t%127[^\t]\t%127[^\t]", name, server, share) < 3) return;
    snprintf(gConnServer[gNConn], sizeof gConnServer[0], "%s", server);
    snprintf(gConnShare[gNConn], sizeof gConnShare[0], "%s", share);
    wc_utf8_to_mac(name, mac, sizeof mac);
    snprintf(gConnMac[gNConn], sizeof gConnMac[0], "%.63s", mac);   /* names are at most 27 characters */
    gNConn++;
    AddRow(gConn, mac);
}

/* Eject the share's volume from the desktop (its name, in Mac OS Roman),
 * as dragging it to the Trash would. noErr when it is not mounted;
 * fBsyErr when files on it are open. */
static OSErr EjectVolume(const char *mac)
{
    HParamBlockRec pb;
    Str255 name;
    short i;
    for (i = 1; ; i++) {
        memset(&pb, 0, sizeof pb);
        name[0] = 0;
        pb.volumeParam.ioNamePtr = name;
        pb.volumeParam.ioVolIndex = i;
        if (PBHGetVInfoSync(&pb) != noErr) return noErr;
        if (name[0] == strlen(mac) && !memcmp(name + 1, mac, name[0]))
            return UnmountVol(NULL, pb.volumeParam.ioVRefNum);
    }
}

static void Refresh(DialogPtr d)
{
    eb_conn *c;
    LSetDrawingMode(false, gServers);
    LSetDrawingMode(false, gConn);
    LDelRow(0, 0, gServers);
    LDelRow(0, 0, gConn);
    gNServers = gNConn = 0;
    if ((c = wm_conn(&gBridge))) {
        wm_done(&gBridge, eb_disks_servers(c, ServerEach, NULL));
        if ((c = wm_conn(&gBridge))) wm_done(&gBridge, eb_disks_connected(c, ConnEach, NULL));
        ShowStatus(d, gNServers ? "Select a file server, or type its name or address." :
               "No file servers were found on the network. Type a server's name or address.");
    } else {
        ShowStatus(d, "EncoreOS's services are not answering.");
    }
    LSetDrawingMode(true, gServers);
    LSetDrawingMode(true, gConn);
    SetPort(d);
    InvalRect(&d->portRect);
}

static pascal void DrawLists(DialogPtr d, short item)
{
    short kind; Handle h; Rect r;
    GetDialogItem(d, item, &kind, &h, &r);
    InsetRect(&r, -1, -1);
    FrameRect(&r);
    LUpdate(d->visRgn, item == iServers ? gServers : gConn);
}

static ListHandle MakeList(DialogPtr d, short item)
{
    short kind; Handle h; Rect view, bounds;
    Point cs;
    ListHandle l;
    GetDialogItem(d, item, &kind, &h, &view);
    view.right -= 15;
    SetRect(&bounds, 0, 0, 1, 0);
    cs.h = (short)(view.right - view.left);
    cs.v = 16;
    l = LNew(&view, &bounds, cs, 0, d, true, false, false, true);
    if (l) (*l)->selFlags = 0x80;   /* one at a time */
    return l;
}

/* --- the login dialog (AppleShare style) ------------------------------- */

static Boolean AskLogin(const char *serverMac, char *user, size_t ucap, char *pw, size_t pcap, Boolean *remember)
{
    Handle items = NewHandle(2);
    DialogPtr d;
    short hit = 0, kind;
    Handle ih;
    Rect r;
    Str255 s;
    char prompt[200];
    wm_typed typed;
    ModalFilterUPP upp;
    Boolean guest = false;
    /* 1 Connect, 2 Cancel, 3 prompt, 4 Guest, 5 Registered User, 6 Name:,
       7 name, 8 Password:, 9 password, 10 Remember */
    if (!items) return false;
    memset(&typed, 0, sizeof typed);
    *(short *)*items = -1;
    wm_add_item(items, 160, 300, 180, 380, kBtn, "Connect");
    wm_add_item(items, 160, 206, 180, 286, kBtn, "Cancel");
    snprintf(prompt, sizeof prompt, "Connect to the file server \322%s\323 as:", serverMac);
    wm_add_item(items, 12, 20, 30, 380, kStat, prompt);
    wm_add_item(items, 36, 40, 54, 200, kRadio, "Guest");
    wm_add_item(items, 56, 40, 74, 220, kRadio, "Registered User");
    wm_add_item(items, 85, 60, 101, 140, kStat, "Name:");
    wm_add_item(items, 84, 144, 100, 376, kEdit, "");
    wm_add_item(items, 111, 60, 127, 140, kStat, "Password:");
    wm_add_item(items, 110, 144, 126, 376, kEdit, "");
    wm_add_item(items, 134, 142, 152, 376, kCheck, "Remember my password");
    typed.item = 9;
    SetRect(&r, 0, 0, 396, 192);
    {
        Rect sc = (*GetMainDevice())->gdRect;
        OffsetRect(&r, (short)((sc.right - sc.left - 396) / 2), (short)((sc.bottom - sc.top - 192) / 3));
    }
    d = NewDialog(NULL, &r, "\pNetwork Shares", false, 5, (WindowPtr)-1, false, (long)&typed, items);
    if (!d) return false;
    SetDialogDefaultItem(d, 1);
    SetDialogCancelItem(d, 2);
    GetDialogItem(d, 5, &kind, &ih, &r);
    SetControlValue((ControlHandle)ih, 1);
    if (user[0]) { char mac[128]; wc_utf8_to_mac(user, mac, sizeof mac); SetText(d, 7, mac); }
    ShowWindow(d);
    SelectDialogItemText(d, user[0] ? 9 : 7, 0, 32767);
    upp = NewModalFilterUPP(wm_password_filter);
    for (;;) {
        ModalApp(upp, &hit);
        if (hit == 4 || hit == 5) {
            guest = hit == 4;
            GetDialogItem(d, 4, &kind, &ih, &r); SetControlValue((ControlHandle)ih, guest);
            GetDialogItem(d, 5, &kind, &ih, &r); SetControlValue((ControlHandle)ih, !guest);
            for (short i = 6; i <= 10; i++) {
                GetDialogItem(d, i, &kind, &ih, &r);
                if (i == 10) HiliteControl((ControlHandle)ih, guest ? 255 : 0);
            }
            if (!guest) SelectDialogItemText(d, 7, 0, 32767);
        } else if (hit == 10) {
            GetDialogItem(d, 10, &kind, &ih, &r);
            SetControlValue((ControlHandle)ih, !GetControlValue((ControlHandle)ih));
        } else if (hit == 1 || hit == 2) break;
    }
    if (hit == 1) {
        if (guest) { user[0] = pw[0] = 0; *remember = false; }
        else {
            GetDialogItem(d, 7, &kind, &ih, &r);
            GetDialogItemText(ih, s);
            wc_mac_to_utf8((const char *)s + 1, s[0], user, ucap);
            wc_mac_to_utf8(typed.typed, (size_t)typed.len, pw, pcap);
            GetDialogItem(d, 10, &kind, &ih, &r);
            *remember = GetControlValue((ControlHandle)ih) != 0;
        }
    }
    memset(&typed, 0, sizeof typed);
    DisposeRoutineDescriptor((UniversalProcPtr)upp);
    DisposeDialog(d);
    return hit == 1;
}

/* --- choosing shared folders ---------------------------------------------- */

static char gShareNames[48][128];
static int gNShares;
static ListHandle gShareList;

/* the server's shared folders, collected before the choosing dialog */
static void ShareEachCollect(void *u, const char *line)
{
    const char *tab = strchr(line, '\t');
    (void)u;
    if (gNShares >= 48) return;
    snprintf(gShareNames[gNShares++], sizeof gShareNames[0], "%.*s",
             tab ? (int)(tab - line) : (int)strlen(line), line);
}

static pascal void DrawShareList(DialogPtr d, short item)
{
    short kind; Handle h; Rect r;
    GetDialogItem(d, item, &kind, &h, &r);
    InsetRect(&r, -1, -1);
    FrameRect(&r);
    LUpdate(d->visRgn, gShareList);
}

static pascal Boolean ShareFilter(DialogPtr d, EventRecord *e, short *item)
{
    short kind; Handle h; Rect r;
    if (sa_dialog_event(e, item, 2)) return true;       /* as Cancel; the main dialog then quits */
    if (e->what == keyDown) {
        char ch = (char)(e->message & charCodeMask);
        if (ch == 0x0D || ch == 0x03) { *item = 1; return true; }
        if (ch == 0x1B || (ch == '.' && (e->modifiers & cmdKey))) { *item = 2; return true; }
    } else if (e->what == mouseDown) {
        Point p = e->where;
        SetPort(d);
        GlobalToLocal(&p);
        GetDialogItem(d, 4, &kind, &h, &r);
        if (PtInRect(p, &r)) {
            *item = LClick(p, e->modifiers, gShareList) ? 1 : 0;
            return *item != 0;
        }
    }
    return false;
}

/* returns how many were chosen; they are left selected in gShareList */
static int ChooseShares(const char *serverMac)
{
    Handle items = NewHandle(2);
    DialogPtr d;
    short hit = 0, kind;
    Handle ih;
    Rect r, view, bounds;
    Point cs;
    char prompt[200];
    ModalFilterUPP upp;
    UserItemUPP draw;
    int chosen = 0;
    Cell c;
    if (!items) return 0;
    *(short *)*items = -1;
    wm_add_item(items, 236, 300, 256, 380, kBtn, "OK");
    wm_add_item(items, 236, 206, 256, 286, kBtn, "Cancel");
    snprintf(prompt, sizeof prompt, "\322%s\323: select the shared folders to use (Shift-click for more than one).", serverMac);
    wm_add_item(items, 12, 20, 44, 380, kStat, prompt);
    wm_add_item(items, 52, 21, 196, 379, kUser, "");
    wm_add_item(items, 206, 20, 226, 380, kStat, "Selected folders appear on the desktop like disks.");
    SetRect(&r, 0, 0, 396, 268);
    {
        Rect sc = (*GetMainDevice())->gdRect;
        OffsetRect(&r, (short)((sc.right - sc.left - 396) / 2), (short)((sc.bottom - sc.top - 268) / 3));
    }
    d = NewDialog(NULL, &r, "\pNetwork Shares", false, 5, (WindowPtr)-1, false, 0, items);
    if (!d) return 0;
    SetPort(d);
    GetDialogItem(d, 4, &kind, &ih, &view);
    view.right -= 15;
    SetRect(&bounds, 0, 0, 1, 0);
    cs.h = (short)(view.right - view.left);
    cs.v = 16;
    gShareList = LNew(&view, &bounds, cs, 0, d, true, false, false, true);
    if (!gShareList) { DisposeDialog(d); return 0; }
    draw = NewUserItemUPP(DrawShareList);
    GetDialogItem(d, 4, &kind, &ih, &r);
    SetDialogItem(d, 4, kind, (Handle)draw, &r);
    SetDialogDefaultItem(d, 1);
    SetDialogCancelItem(d, 2);
    for (int i = 0; i < gNShares; i++) {
        char mac[200];
        wc_utf8_to_mac(gShareNames[i], mac, sizeof mac);
        AddRow(gShareList, mac);
    }
    ShowWindow(d);
    upp = NewModalFilterUPP(ShareFilter);
    do ModalDialog(upp, &hit); while (hit != 1 && hit != 2);
    if (hit == 1) {
        SetPt(&c, 0, 0);
        while (LGetSelect(true, &c, gShareList)) { chosen++; if (!LNextCell(true, true, &c, gShareList)) break; }
    }
    if (hit == 2) chosen = -1;
    DisposeRoutineDescriptor((UniversalProcPtr)upp);
    DisposeRoutineDescriptor((UniversalProcPtr)draw);
    if (chosen <= 0) { LDispose(gShareList); gShareList = NULL; }
    DisposeDialog(d);
    return chosen;
}

/* --- connecting ------------------------------------------------------------ */

static void ConnectTo(DialogPtr main, const char *host, const char *serverMac)
{
    char user[96] = "", pw[96] = "", msg[300];
    Boolean remember = true;
    eb_conn *c;
    int res;
    if (!AskLogin(serverMac, user, sizeof user, pw, sizeof pw, &remember)) return;
    SetCursor(*GetCursor(watchCursor));
    gNShares = 0;
    if (!(c = wm_conn(&gBridge))) { InitCursor(); ShowStatus(main, "EncoreOS's services are not answering."); return; }
    res = wm_done(&gBridge, eb_disks_shares(c, host, user, pw, ShareEachCollect, NULL));
    InitCursor();
    if (res != EB_OK) {
        char why[256];
        wc_utf8_to_mac(res == EB_ERR_HOST && c->message[0] ? c->message : "The server could not be reached.",
                       why, sizeof why);
        wm_alert(ModalApp, why, "Check the server's name, and that it is turned on and shares files.", "OK", NULL);
        memset(pw, 0, sizeof pw);
        return;
    }
    if (!gNShares) {
        wm_alert(ModalApp, "This server has no shared folders you can use.", "", "OK", NULL);
        memset(pw, 0, sizeof pw);
        return;
    }
    if (ChooseShares(serverMac) > 0) {
        Cell cell;
        int ok = 0;
        SetCursor(*GetCursor(watchCursor));
        SetPt(&cell, 0, 0);
        while (LGetSelect(true, &cell, gShareList)) {
            char name[64];
            if ((c = wm_conn(&gBridge)) &&
                wm_done(&gBridge, eb_disks_connect(c, host, gShareNames[cell.v], user, pw, remember ? 1 : 0,
                                                   name, sizeof name)) == EB_OK) ok++;
            else {
                snprintf(msg, sizeof msg, "\322%s\323 could not be connected.", gShareNames[cell.v]);
                InitCursor();
                char why[256] = "";
                if (c && c->message[0]) wc_utf8_to_mac(c->message, why, sizeof why);
                wm_alert(ModalApp, msg, why, "OK", NULL);
            }
            if (!LNextCell(true, true, &cell, gShareList)) break;
        }
        LDispose(gShareList);
        gShareList = NULL;
        InitCursor();
        if (ok) ShowStatus(main, ok == 1 ? "Connected. The shared folder appears on the desktop in a moment."
                                     : "Connected. The shared folders appear on the desktop in a moment.");
        Refresh(main);
    }
    memset(pw, 0, sizeof pw);
}

static pascal Boolean MainFilter(DialogPtr d, EventRecord *e, short *item)
{
    short kind; Handle h; Rect r;
    if (sa_dialog_event(e, item, iDone)) return true;
    if (e->what == keyDown) {
        char ch = (char)(e->message & charCodeMask);
        if (ch == 0x0D || ch == 0x03) { *item = iConnect; return true; }
        if (ch == 0x1B || ((ch == 'w' || ch == 'q' || ch == '.') && (e->modifiers & cmdKey))) { *item = iDone; return true; }
    } else if (e->what == mouseDown) {
        Point p = e->where;
        SetPort(d);
        GlobalToLocal(&p);
        GetDialogItem(d, iServers, &kind, &h, &r);
        if (PtInRect(p, &r)) {
            Boolean dbl = LClick(p, e->modifiers, gServers);
            *item = dbl ? iConnect : 0;
            return dbl;
        }
        GetDialogItem(d, iConn, &kind, &h, &r);
        if (PtInRect(p, &r)) { LClick(p, e->modifiers, gConn); *item = 0; return false; }
    }
    return false;
}

int main(void)
{
    Handle items;
    DialogPtr d;
    short hit, kind;
    Handle ih;
    Rect r;
    ModalFilterUPP filter;
    UserItemUPP draw;
    sa_start("\pAbout Network Shares\311");
    items = NewHandle(2);
    *(short *)*items = -1;
    wm_add_item(items, 344, 380, 364, 460, kBtn, "Done");
    wm_add_item(items, 160, 360, 180, 460, kBtn, "Connect...");
    wm_add_item(items, 12, 16, 28, 460, kStat, "File servers on the network:");
    wm_add_item(items, 32, 17, 124, 459, kUser, "");
    wm_add_item(items, 134, 16, 150, 200, kStat, "Server name or address:");
    wm_add_item(items, 160, 19, 176, 340, kEdit, "");
    wm_add_item(items, 196, 16, 212, 460, kStat, "Connected shared folders:");
    wm_add_item(items, 216, 17, 290, 459, kUser, "");
    wm_add_item(items, 298, 360, 318, 460, kBtn, "Disconnect");
    wm_add_item(items, 300, 16, 336, 350, kStat, "");
    SetRect(&r, 0, 0, 476, 376);
    {
        Rect sc = (*GetMainDevice())->gdRect;
        OffsetRect(&r, (short)((sc.right - sc.left - 476) / 2), (short)(40 + (sc.bottom - sc.top - 40 - 376) / 3));
    }
    d = NewDialog(NULL, &r, "\pNetwork Shares", false, 5, (WindowPtr)-1, false, 0, items);
    SetPort(d);
    gServers = MakeList(d, iServers);
    gConn = MakeList(d, iConn);
    draw = NewUserItemUPP(DrawLists);
    GetDialogItem(d, iServers, &kind, &ih, &r); SetDialogItem(d, iServers, kind, (Handle)draw, &r);
    GetDialogItem(d, iConn, &kind, &ih, &r); SetDialogItem(d, iConn, kind, (Handle)draw, &r);
    SetDialogDefaultItem(d, iConnect);
    ShowWindow(d);
    Refresh(d);
    filter = NewModalFilterUPP(MainFilter);
    while (!gQuit) {
        ModalDialog(filter, &hit);
        if (hit == iDone) break;
        if (hit == iConnect) {
            Str255 s;
            char host[128] = "", mac[128] = "";
            Cell c = { 0, 0 };
            GetDialogItem(d, iAddr, &kind, &ih, &r);
            GetDialogItemText(ih, s);
            if (s[0]) {
                wc_mac_to_utf8((const char *)s + 1, s[0], host, sizeof host);
                snprintf(mac, sizeof mac, "%.*s", s[0], (const char *)s + 1);
            } else if (LGetSelect(true, &c, gServers) && c.v < gNServers) {
                short len = 127;
                snprintf(host, sizeof host, "%s", gServerHost[c.v]);
                LGetCell(mac, &len, c, gServers);
                mac[len] = 0;
            } else { SysBeep(1); continue; }
            ConnectTo(d, host, mac);
        } else if (hit == iDisconnect) {
            Cell c = { 0, 0 };
            eb_conn *conn;
            if (LGetSelect(true, &c, gConn) && c.v < gNConn && (conn = wm_conn(&gBridge))) {
                /* the volume leaves the desktop first, so Mac OS is never
                   left with a server that has gone away */
                if (EjectVolume(gConnMac[c.v]) == fBsyErr) {
                    ShowStatus(d, "Close the documents and windows open on this share, then disconnect it.");
                    continue;
                }
                wm_done(&gBridge, eb_disks_disconnect(conn, gConnServer[c.v], gConnShare[c.v]));
                ShowStatus(d, "Disconnected.");
                Refresh(d);
            } else SysBeep(1);
        }
    }
    return 0;
}
