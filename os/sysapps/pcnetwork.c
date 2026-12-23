/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * PC Network: the PC's own connections from Mac OS 9 (roadmap "Everything
 * reachable from Mac OS 9", Network), laid out after Apple's TCP/IP
 * control panel: choose a connection, "Using DHCP" or "Manually", and the
 * addresses. encored (network.rs) gives them to NetworkManager and takes
 * back settings the PC cannot connect with. Mac OS's own TCP/IP settings
 * are behind the PC's connection and need no change.
 *
 * VPN... lists the PC's WireGuard VPNs: add one from its configuration
 * file, switch it on and off, remove it. The whole PC uses it, Mac OS too.
 */
#include "sysapp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { kBtn = 4, kCheck = 5, kRadio = 6, kStat = 8 | 128, kEdit = 16, kUser = 0 | 128 };
enum { iApply = 1, iDone, iListLabel, iList, iConfigure, iDHCP, iManual, iL1, iAddr, iL2, iMask, iL3, iRouter, iL4, iDNS,
       iNote, iVPN, iL5, iSix, iPlane, iIdle = 99 };

typedef struct {
    char device[24], kind[12], state[16], name[96], method[8], address[20], mask[20], router[20], dns[128], own[4], speed[16], ipv6[48];
} Link;

static Link gLink[8], gNew[8];
static short gCount, gNewCount, gSel;
static Boolean gManual, gBusy, gPlane;
static Str255 gLoaded[4];              /* the fields as they were filled in */
static ListHandle gList;
static unsigned long gNext;

static void ModalApp(ModalFilterUPP f, short *item) { ModalDialog(f, item); }

static Handle Item(DialogPtr d, short item, Rect *r)
{
    short kind; Handle h;
    GetDialogItem(d, item, &kind, &h, r);
    return h;
}

static void SetText(DialogPtr d, short item, const char *mac)
{
    Rect r; Str255 s, old;
    Handle h = Item(d, item, &r);
    wm_pstr(s, mac);
    GetDialogItemText(h, old);
    if (memcmp(s, old, (size_t)s[0] + 1)) SetDialogItemText(h, s);
}

static void GetText(DialogPtr d, short item, Str255 s)
{
    Rect r;
    GetDialogItemText(Item(d, item, &r), s);
}

static const short kField[4] = { iAddr, iMask, iRouter, iDNS };

static Boolean Changed(DialogPtr d, short i)
{
    Str255 s;
    GetText(d, kField[i], s);
    return memcmp(s, gLoaded[i], (size_t)s[0] + 1) != 0;
}

static Link *Sel(void) { return gSel < gCount ? &gLink[gSel] : NULL; }

static Boolean Dirty(DialogPtr d)
{
    Link *l = Sel();
    return l && !strcmp(l->state, "connected") &&
           (gManual != !strcmp(l->method, "manual") || Changed(d, 0) || Changed(d, 1) || Changed(d, 2) || Changed(d, 3));
}

static void Buttons(DialogPtr d)
{
    Rect r;
    Link *l = Sel();
    Boolean on = l && !strcmp(l->state, "connected") && !gBusy;
    SetControlValue((ControlHandle)Item(d, iDHCP, &r), !gManual);
    SetControlValue((ControlHandle)Item(d, iManual, &r), gManual);
    HiliteControl((ControlHandle)Item(d, iDHCP, &r), on ? 0 : 255);
    HiliteControl((ControlHandle)Item(d, iManual, &r), on ? 0 : 255);
    HiliteControl((ControlHandle)Item(d, iApply, &r), on && Dirty(d) ? 0 : 255);
}

static void Fill(DialogPtr d, const char *a, const char *m, const char *r, const char *n)
{
    short i;
    SetText(d, iAddr, a);
    SetText(d, iMask, m);
    SetText(d, iRouter, r);
    SetText(d, iDNS, n);
    for (i = 0; i < 4; i++) GetText(d, kField[i], gLoaded[i]);
}

static void Note(DialogPtr d)
{
    Link *l = Sel();
    SetText(d, iSix, l && l->ipv6[0] ? l->ipv6 : "none");
    if (gBusy) SetText(d, iNote, "Connecting with the new settings\311");
    else if (!l) SetText(d, iNote, "This PC has no network connection that EncoreOS can use.");
    else if (gPlane && strcmp(l->kind, "Ethernet"))
        SetText(d, iNote, "Airplane mode is on: Wi-Fi, Bluetooth and other radios of this PC are off.");
    else if (!strcmp(l->state, "unplugged"))
        SetText(d, iNote, strcmp(l->kind, "Ethernet") ? "Wi-Fi is off. Turn it on in the Wi-Fi control panel."
                                                      : "No cable is plugged in.");
    else if (!strcmp(l->state, "disconnected"))
        SetText(d, iNote, strcmp(l->kind, "Ethernet") ? "Not connected. Join a network in the Wi-Fi control panel."
                                                      : "Not connected.");
    else SetText(d, iNote, "These are the PC\325s own settings. Mac OS uses them by itself; TCP/IP needs no change.");
}

static void ShowSel(DialogPtr d)
{
    Link *l = Sel();
    gManual = l && !strcmp(l->method, "manual");
    if (l) Fill(d, l->address, l->mask, l->router, l->dns);
    else Fill(d, "", "", "", "");
    Note(d);
    Buttons(d);
}

/* one tab-separated line of network.list */
static void Each(void *u, const char *line)
{
    static const struct { size_t at, cap; } f[] = {
#define F(m) { offsetof(Link, m), sizeof ((Link *)0)->m }
        F(device), F(kind), F(state), F(name), F(method), F(address), F(mask), F(router), F(dns), F(own), F(speed), F(ipv6)
#undef F
    };
    Link *l = &gNew[gNewCount];
    size_t i;
    (void)u;
    if (gNewCount >= 8) return;
    memset(l, 0, sizeof *l);
    for (i = 0; i < sizeof f / sizeof f[0]; i++) {
        const char *tab = strchr(line, '\t');
        size_t n = tab ? (size_t)(tab - line) : strlen(line);
        if (n >= f[i].cap) n = f[i].cap - 1;
        memcpy((char *)l + f[i].at, line, n);
        if (!tab) break;
        line = tab + 1;
    }
    gNewCount++;
}

static void Row(const Link *l, char *mac, size_t cap)
{
    char name[96];
    wc_utf8_to_mac(l->name, name, sizeof name);
    if (!strcmp(l->state, "connected"))
        snprintf(mac, cap, "%s \320 %s%s%s%s", l->kind, strcmp(l->kind, "Ethernet") ? name : "Connected",
                 l->speed[0] ? " (" : "", l->speed, l->speed[0] ? ")" : "");
    else
        snprintf(mac, cap, "%s \320 %s", l->kind, !strcmp(l->state, "connecting") ? "Connecting\311" :
                 !strcmp(l->state, "unplugged") ? (strcmp(l->kind, "Ethernet") ? "Off" : "No cable") : "Not connected");
}

/* The PC's radios; its own airplane key changes them, too */
static void Plane(DialogPtr d)
{
    eb_conn *c;
    uint32_t radios = 0, on = 0;
    Rect r;
    ControlHandle h = (ControlHandle)Item(d, iPlane, &r);
    if (!(c = wm_conn(&gBridge)) || wm_done(&gBridge, eb_network_airplane(c, &radios, &on)) != EB_OK) return;
    if ((*h)->contrlHilite != (radios ? 0 : 255)) HiliteControl(h, radios ? 0 : 255);
    SetControlValue(h, (short)on);
    if (gPlane != (on != 0)) { gPlane = on != 0; Note(d); }
}

static void SetPlane(DialogPtr d)
{
    eb_conn *c;
    char why[256];
    if (!(c = wm_conn(&gBridge)) || wm_done(&gBridge, eb_network_set_airplane(c, !gPlane)) != EB_OK) {
        wc_utf8_to_mac(c && c->message[0] ? c->message : "EncoreOS\342\200\231s services are not answering.", why, sizeof why);
        wm_alert(ModalApp, gPlane ? "Airplane mode is still on." : "Airplane mode was not turned on.", why, "OK", NULL);
    }
    gNext = TickCount() + 60;
    Plane(d);
}

/* Ask the PC again; keep the choice and whatever is being typed. */
static void Refresh(DialogPtr d, Boolean force)
{
    eb_conn *c;
    char device[24] = "", row[160];
    short i;
    Cell cell = { 0, 0 };
    Boolean typing;
    gNext = TickCount() + 3 * 60;
    gNewCount = 0;
    if (!(c = wm_conn(&gBridge)) || wm_done(&gBridge, eb_network_list(c, Each, NULL)) != EB_OK) {
        if (force) SetText(d, iNote, "EncoreOS\325s services are not answering.");
        return;
    }
    Plane(d);
    if (!force && gNewCount == gCount && !memcmp(gNew, gLink, sizeof gLink[0] * (size_t)gCount)) return;
    typing = !force && Dirty(d);
    if (Sel()) strcpy(device, Sel()->device);
    memset(gLink, 0, sizeof gLink);
    memcpy(gLink, gNew, sizeof gLink[0] * (size_t)gNewCount);
    gCount = gNewCount;
    gSel = 0;
    for (i = 0; i < gCount; i++) if (!strcmp(gLink[i].device, device)) gSel = i;
    SetPort(d);
    LSetDrawingMode(false, gList);
    LDelRow(0, 0, gList);
    if (gCount) LAddRow(gCount, 0, gList);
    for (i = 0; i < gCount; i++) {
        cell.v = i;
        Row(&gLink[i], row, sizeof row);
        LSetCell(row, (short)strlen(row), cell, gList);
    }
    cell.v = gSel;
    if (gCount) LSetSelect(true, cell, gList);
    LSetDrawingMode(true, gList);
    {
        Rect r;
        Item(d, iList, &r);
        InvalRect(&r);
    }
    if (typing) Buttons(d);
    else ShowSel(d);
}

static void Apply(DialogPtr d)
{
    Link *l = Sel();
    eb_conn *c;
    char f[4][160], why[256];
    short i;
    int res;
    if (!l) return;
    for (i = 0; i < 4; i++) {
        Str255 s;
        GetText(d, kField[i], s);
        wc_mac_to_utf8((const char *)s + 1, s[0], f[i], sizeof f[i]);
    }
    /* the network's own name servers stay the network's */
    if (!gManual && l->own[0] != '1' && !Changed(d, 3)) f[3][0] = 0;
    res = (c = wm_conn(&gBridge)) ? wm_done(&gBridge, eb_network_set(c, l->device, gManual, f[0], f[1], f[2], f[3])) : EB_ERR_HOST;
    if (res != EB_OK) {
        wc_utf8_to_mac(c && c->message[0] ? c->message : "EncoreOS\342\200\231s services are not answering.", why, sizeof why);
        wm_alert(ModalApp, "The settings were not changed.", why, "OK", NULL);
        return;
    }
    gBusy = true;
    gNext = TickCount() + 60;
    Note(d);
    Buttons(d);
}

/* While the PC changes over: ask how it went */
static void Follow(DialogPtr d)
{
    eb_conn *c;
    char state[16] = "", msg[300] = "", why[256];
    gNext = TickCount() + 60;
    if (!(c = wm_conn(&gBridge)) ||
        wm_done(&gBridge, eb_network_change(c, state, sizeof state, msg, sizeof msg)) != EB_OK) return;
    if (!strcmp(state, "running")) return;
    gBusy = false;
    Refresh(d, true);
    if (!strcmp(state, "failed")) {
        wc_utf8_to_mac(msg, why, sizeof why);
        wm_alert(ModalApp, "The PC could not use the new settings.", why, "OK", NULL);
    }
}

/* --- VPN --------------------------------------------------------------------- */

enum { vDone = 1, vSwitch, vAdd, vRemove, vLabel, vList, vNote };
static ListHandle gVpnList;
static struct { char uuid[40], name[64]; Boolean on; } gVpn[16];
static short gVpns;

static void VpnEach(void *u, const char *line)
{
    char on[4] = "";
    (void)u;
    if (gVpns < 16 && sscanf(line, "%63[^\t]\t%39[^\t]\t%3s", gVpn[gVpns].name, gVpn[gVpns].uuid, on) == 3)
        gVpn[gVpns++].on = on[0] == '1';
}

static short VpnSel(void)
{
    Cell c = { 0, 0 };
    return gVpns && LGetSelect(true, &c, gVpnList) && c.v < gVpns ? c.v : -1;
}

static void VpnButtons(DialogPtr d)
{
    Rect r;
    short i = VpnSel();
    SetControlTitle((ControlHandle)Item(d, vSwitch, &r), i >= 0 && gVpn[i].on ? "\pTurn Off" : "\pTurn On");
    HiliteControl((ControlHandle)Item(d, vSwitch, &r), i >= 0 ? 0 : 255);
    HiliteControl((ControlHandle)Item(d, vRemove, &r), i >= 0 ? 0 : 255);
}

static void VpnRefresh(DialogPtr d, const char *select)
{
    eb_conn *c;
    char row[100], name[64];
    Cell cell = { 0, 0 };
    Rect r;
    short i;
    gVpns = 0;
    if (!(c = wm_conn(&gBridge)) || wm_done(&gBridge, eb_network_vpns(c, VpnEach, NULL)) != EB_OK)
        SetText(d, vNote, "EncoreOS\325s services are not answering.");
    else SetText(d, vNote, gVpns ? "A VPN that is on works for Mac OS and the whole PC, and comes back at the next start."
                                 : "Add a VPN with the WireGuard configuration file (.conf) from your VPN service, router or company.");
    LSetDrawingMode(false, gVpnList);
    LDelRow(0, 0, gVpnList);
    if (gVpns) LAddRow(gVpns, 0, gVpnList);
    for (i = 0; i < gVpns; i++) {
        cell.v = i;
        wc_utf8_to_mac(gVpn[i].name, name, sizeof name);
        snprintf(row, sizeof row, "%s \320 %s", name, gVpn[i].on ? "On" : "Off");
        LSetCell(row, (short)strlen(row), cell, gVpnList);
        if (select && !strcmp(select, gVpn[i].name)) LSetSelect(true, cell, gVpnList);
    }
    LSetDrawingMode(true, gVpnList);
    SetPort(d);
    Item(d, vList, &r);
    InvalRect(&r);
    VpnButtons(d);
}

static void VpnSay(const char *what, eb_conn *c)
{
    char why[256];
    wc_utf8_to_mac(c && c->message[0] ? c->message : "EncoreOS\342\200\231s services are not answering.", why, sizeof why);
    wm_alert(ModalApp, what, why, "OK", NULL);
}

/* Add...: a configuration file, in Mac OS Roman or UTF-8 (its keys and
   addresses are plain ASCII either way) */
static void VpnAdd(DialogPtr d)
{
    StandardFileReply reply;
    char *buf, name[200], got[64] = "";
    long n = 16384;
    short ref;
    eb_conn *c;
    OSErr err;
    StandardGetFile(NULL, -1, NULL, &reply);
    if (!reply.sfGood) return;
    if (!(buf = NewPtrClear(n + 1))) { SysBeep(1); return; }
    if ((err = FSpOpenDF(&reply.sfFile, fsRdPerm, &ref)) == noErr) {
        err = FSRead(ref, &n, buf);
        FSClose(ref);
        if (err == eofErr) err = noErr;
    }
    if (err != noErr) wm_alert(ModalApp, "The file could not be read.", "", "OK", NULL);
    else {
        long i;
        for (i = 0; i < n; i++) if ((unsigned char)buf[i] >= 0x80 || !buf[i]) buf[i] = '?';     /* comments only */
        buf[n] = 0;
        wc_mac_to_utf8((const char *)reply.sfFile.name + 1, reply.sfFile.name[0], name, sizeof name);
        if (!(c = wm_conn(&gBridge)) || wm_done(&gBridge, eb_network_vpn_add(c, name, buf, got, sizeof got)) != EB_OK)
            VpnSay("The VPN was not added.", c);
        else VpnRefresh(d, got);
    }
    memset(buf, 0, 16384);                  /* it held a private key */
    DisposePtr(buf);
}

static pascal void DrawVpns(DialogPtr d, short item)
{
    Rect r;
    Item(d, item, &r);
    InsetRect(&r, -1, -1);
    FrameRect(&r);
    LUpdate(d->visRgn, gVpnList);
}

static pascal Boolean VpnFilter(DialogPtr d, EventRecord *e, short *item)
{
    Rect r;
    if (sa_dialog_event(e, item, vDone)) return true;
    if (e->what == keyDown) {
        char ch = (char)(e->message & charCodeMask);
        if (ch == 0x0D || ch == 0x03 || ch == 0x1B || (ch == '.' && (e->modifiers & cmdKey))) { *item = vDone; return true; }
    } else if (e->what == mouseDown) {
        Point p = e->where;
        SetPort(d);
        GlobalToLocal(&p);
        Item(d, vList, &r);
        if (PtInRect(p, &r)) { *item = LClick(p, e->modifiers, gVpnList) && VpnSel() >= 0 ? vSwitch : vList; return true; }
    }
    return false;
}

static void VPNs(void)
{
    Handle items = NewHandle(2), h;
    DialogPtr d;
    short hit = 0, kind;
    Rect r, view, bounds, sc = (*GetMainDevice())->gdRect;
    Point cs;
    ModalFilterUPP filter;
    UserItemUPP draw;
    if (!items) return;
    *(short *)*items = -1;
    wm_add_item(items, 200, 330, 220, 400, kBtn, "Done");
    wm_add_item(items, 36, 310, 56, 400, kBtn, "Turn On");
    wm_add_item(items, 64, 310, 84, 400, kBtn, "Add\311");
    wm_add_item(items, 92, 310, 112, 400, kBtn, "Remove");
    wm_add_item(items, 12, 16, 28, 300, kStat, "VPNs of this PC (WireGuard):");
    wm_add_item(items, 37, 17, 133, 293, kUser, "");
    wm_add_item(items, 146, 16, 194, 400, kStat, "");
    SetRect(&r, 0, 0, 416, 232);
    OffsetRect(&r, (short)((sc.right - sc.left - 416) / 2), (short)(40 + (sc.bottom - sc.top - 40 - 232) / 3));
    if (!(d = NewDialog(NULL, &r, "\pVPN", false, 5, (WindowPtr)-1, false, 0, items))) return;
    SetPort(d);
    Item(d, vList, &view);
    view.right -= 15;
    SetRect(&bounds, 0, 0, 1, 0);
    cs.h = (short)(view.right - view.left);
    cs.v = 16;
    gVpnList = LNew(&view, &bounds, cs, 0, d, true, false, false, true);
    (*gVpnList)->selFlags = 0x80;
    draw = NewUserItemUPP(DrawVpns);
    GetDialogItem(d, vList, &kind, &h, &r);
    SetDialogItem(d, vList, kind, (Handle)draw, &r);
    SetDialogDefaultItem(d, vDone);
    VpnRefresh(d, NULL);
    ShowWindow(d);
    filter = NewModalFilterUPP(VpnFilter);
    while (!gQuit && hit != vDone) {
        eb_conn *c;
        short i;
        ModalDialog(filter, &hit);
        i = VpnSel();
        if (hit == vList) VpnButtons(d);
        else if (hit == vAdd) VpnAdd(d);
        else if (hit == vSwitch && i >= 0) {
            char name[64];
            strcpy(name, gVpn[i].name);
            SetCursor(*GetCursor(watchCursor));
            if (!(c = wm_conn(&gBridge)) || wm_done(&gBridge, eb_network_vpn_switch(c, gVpn[i].uuid, !gVpn[i].on)) != EB_OK) {
                InitCursor();
                VpnSay(gVpn[i].on ? "The VPN is still on." : "The VPN was not turned on.", c);
            }
            InitCursor();
            VpnRefresh(d, name);
        } else if (hit == vRemove && i >= 0) {
            char name[64], q[120];
            wc_utf8_to_mac(gVpn[i].name, name, sizeof name);
            snprintf(q, sizeof q, "Remove the VPN \322%s\323?", name);
            if (wm_alert(ModalApp, q, "Its key is deleted from this PC. To use it again you need the configuration file.",
                         "Remove", "Cancel")) {
                if (!(c = wm_conn(&gBridge)) || wm_done(&gBridge, eb_network_vpn_remove(c, gVpn[i].uuid)) != EB_OK)
                    VpnSay("The VPN was not removed.", c);
                VpnRefresh(d, NULL);
            }
        }
    }
    LDispose(gVpnList);
    DisposeRoutineDescriptor((UniversalProcPtr)filter);
    DisposeRoutineDescriptor((UniversalProcPtr)draw);
    DisposeDialog(d);
}

static pascal void DrawList(DialogPtr d, short item)
{
    Rect r;
    Item(d, item, &r);
    InsetRect(&r, -1, -1);
    FrameRect(&r);
    LUpdate(d->visRgn, gList);
}

static pascal Boolean Filter(DialogPtr d, EventRecord *e, short *item)
{
    Rect r;
    if (sa_dialog_event(e, item, iDone)) return true;
    if (e->what == keyDown) {
        char ch = (char)(e->message & charCodeMask);
        if (ch == 0x0D || ch == 0x03) {
            *item = (*(ControlHandle)Item(d, iApply, &r))->contrlHilite ? iIdle : iApply;
            return true;
        }
        if (ch == 0x1B || ((ch == 'w' || ch == 'q' || ch == '.') && (e->modifiers & cmdKey))) { *item = iDone; return true; }
    } else if (e->what == mouseDown) {
        Point p = e->where;
        SetPort(d);
        GlobalToLocal(&p);
        Item(d, iList, &r);
        if (PtInRect(p, &r)) { if (!gBusy) LClick(p, e->modifiers, gList); *item = iList; return true; }
    } else if (e->what == nullEvent && TickCount() >= gNext) {
        *item = iIdle;
        return true;
    }
    return false;
}

int main(void)
{
    Handle items = NewHandle(2);
    DialogPtr d;
    short hit, i;
    Rect r, view, bounds;
    Point cs;
    ModalFilterUPP filter;
    UserItemUPP draw;
    static const char *const label[4] = { "IP Address:", "Subnet mask:", "Router address:", "Name servers:" };

    sa_start("\pAbout PC Network\311");
    *(short *)*items = -1;
    wm_add_item(items, 344, 330, 364, 400, kBtn, "Apply");
    wm_add_item(items, 344, 244, 364, 314, kBtn, "Done");
    wm_add_item(items, 12, 16, 28, 400, kStat, "Connections of this PC:");
    wm_add_item(items, 32, 17, 80, 399, kUser, "");
    wm_add_item(items, 95, 16, 111, 110, kStat, "Configure:");
    wm_add_item(items, 94, 126, 112, 240, kRadio, "Using DHCP");
    wm_add_item(items, 94, 250, 112, 360, kRadio, "Manually");
    for (i = 0; i < 4; i++) {
        short t = (short)(125 + i * 26);
        wm_add_item(items, t, 16, (short)(t + 16), 122, kStat, label[i]);
        wm_add_item(items, (short)(t - 1), 130, (short)(t + 15), i == 3 ? 398 : 270, kEdit, "");
    }
    wm_add_item(items, 286, 16, 334, 400, kStat, "");
    wm_add_item(items, 344, 16, 364, 86, kBtn, "VPN\311");
    wm_add_item(items, 229, 16, 245, 122, kStat, "IPv6 address:");
    wm_add_item(items, 229, 130, 245, 400, kStat, "");
    wm_add_item(items, 256, 14, 274, 400, kCheck, "Airplane mode (Wi-Fi and Bluetooth off)");
    SetRect(&r, 0, 0, 416, 376);
    {
        Rect sc = (*GetMainDevice())->gdRect;
        OffsetRect(&r, (short)((sc.right - sc.left - 416) / 2), (short)(40 + (sc.bottom - sc.top - 40 - 376) / 3));
    }
    d = NewDialog(NULL, &r, "\pPC Network", false, 5, (WindowPtr)-1, false, 0, items);
    if (!d) return 1;
    SetPort(d);
    Item(d, iList, &view);
    view.right -= 15;
    SetRect(&bounds, 0, 0, 1, 0);
    cs.h = (short)(view.right - view.left);
    cs.v = 16;
    gList = LNew(&view, &bounds, cs, 0, d, true, false, false, true);
    (*gList)->selFlags = 0x80 | 0x02;       /* one at a time, and always one */
    draw = NewUserItemUPP(DrawList);
    {
        short kind; Handle h;
        GetDialogItem(d, iList, &kind, &h, &r);
        SetDialogItem(d, iList, kind, (Handle)draw, &r);
    }
    SetDialogDefaultItem(d, iApply);
    Refresh(d, true);
    ShowWindow(d);
    filter = NewModalFilterUPP(Filter);
    while (!gQuit) {
        ModalDialog(filter, &hit);
        if (hit == iDone) {
            if (!gQuit && Dirty(d) && !gBusy &&
                wm_alert(ModalApp, "Use the new network settings?", "They were not applied yet.", "Apply", "Discard")) {
                Apply(d);
                continue;
            }
            break;
        }
        if (hit == iIdle) {
            if (gBusy) Follow(d); else Refresh(d, false);
        } else if (hit == iList) {
            Cell c = { 0, 0 };
            if (!LGetSelect(true, &c, gList) || c.v >= gCount) { c.v = gSel; if (gCount) LSetSelect(true, c, gList); }
            else if (c.v != gSel) { gSel = c.v; ShowSel(d); }
        } else if (hit == iVPN) {
            VPNs();
            SetPort(d);
        } else if (hit == iPlane) {
            SetPlane(d);
        } else if (hit == iApply) {
            Apply(d);
        } else if (hit == iDHCP && gManual) {
            Link *l = Sel();
            gManual = false;
            /* the addresses come from the network: shown again when they were
               its, else empty until it has given them */
            if (l && !strcmp(l->method, "dhcp")) Fill(d, l->address, l->mask, l->router, l->dns);
            else { SetText(d, iAddr, ""); SetText(d, iMask, ""); SetText(d, iRouter, ""); SetText(d, iDNS, ""); }
            Buttons(d);
        } else if (hit == iManual && !gManual) {
            gManual = true;
            SelectDialogItemText(d, iAddr, 0, 32767);
            Buttons(d);
        } else if (hit >= iAddr && hit <= iDNS) {
            /* typing an address means setting it by hand */
            if (hit != iDNS && !gManual && (Changed(d, 0) || Changed(d, 1) || Changed(d, 2))) gManual = true;
            Buttons(d);
        }
    }
    return 0;
}
