/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * "Get Linux Apps": finding and installing Linux applications from
 * Flathub, from inside Mac OS (owner request, 2026-12-19).
 *
 *     Find Linux applications on Flathub:
 *     [ firefox                       ] [Search]
 *     +---------------------------------------+
 *     | Firefox - Fast, Private & Safe Web... |
 *     | Floorp - Customizable Firefox-based...|
 *     +---------------------------------------+
 *     Installing Firefox: 62%
 *                              [Close] [Install]
 *
 * The work is on the PC (encored's linux service, tools/encoreos/
 * linuxsystem.py): the first installation sets up the Linux system
 * (Debian with Flatpak) and can take a few minutes; later ones only
 * download the application. Installing goes on in the background if the
 * window is closed; Linux Windows says when it is done.
 */
#include <Multiverse.h>
#include <string.h>
#include <stdio.h>

#include "../../installer/appearance_compat.h"
#include "../../wifi/core/wifimac.h"
#include "getapps.h"

#define kMaxHits 30

enum { iInstall = 1, iClose, iPrompt, iWords, iSearch, iList, iStatus, iRemoveSys };

static ListHandle gList;
static char gIds[kMaxHits][96];
static int gHits;
static Boolean gWatching;           /* an install started here is under way */
static Boolean gRemovingSys;        /* the job is the Linux system's removal */
static char gWatchApp[96];
static unsigned long gNextPoll;
static wm_bridge *gB;

/* --- the dialog, built in memory (Dialog Manager item list) ------------------ */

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

static void SetText(DialogPtr d, short item, const char *utf8)
{
    short kind;
    Handle h;
    Rect r;
    Str255 s;
    char mac[256];
    wc_utf8_to_mac(utf8, mac, sizeof mac);
    wm_pstr(s, mac);
    GetDialogItem(d, item, &kind, &h, &r);
    SetDialogItemText(h, s);
}

static pascal void DrawList(DialogPtr d, short item)
{
    short kind;
    Handle h;
    Rect r;
    (void)item;
    GetDialogItem(d, iList, &kind, &h, &r);
    InsetRect(&r, -1, -1);
    FrameRect(&r);
    if (gList) LUpdate(d->visRgn, gList);
}

/* --- searching and installing --------------------------------------------- */

static void AddHit(void *user, const char *line)
{
    char name[96], summary[160], row[260], mac[260];
    const char *t1 = strchr(line, '\t'), *t2;
    Cell c = { 0, 0 };
    size_t n;
    (void)user;
    if (gHits >= kMaxHits || !t1) return;
    t2 = strchr(t1 + 1, '\t');
    n = (size_t)(t1 - line);
    if (n >= sizeof gIds[0]) return;
    memcpy(gIds[gHits], line, n);
    gIds[gHits][n] = 0;
    n = t2 ? (size_t)(t2 - t1 - 1) : strlen(t1 + 1);
    if (n >= sizeof name) n = sizeof name - 1;
    memcpy(name, t1 + 1, n);
    name[n] = 0;
    snprintf(summary, sizeof summary, "%s", t2 ? t2 + 1 : "");
    snprintf(row, sizeof row, summary[0] ? "%s \xE2\x80\x94 %s" : "%s", name, summary);
    wc_utf8_to_mac(row, mac, sizeof mac);
    c.v = (short)LAddRow(1, 32767, gList);
    LSetCell(mac, (short)strlen(mac), c, gList);
    gHits++;
}

static void Search(DialogPtr d)
{
    short kind;
    Handle h;
    Rect r;
    Str255 s;
    char mac[256], utf8[300];
    eb_conn *c;
    int res;
    GetDialogItem(d, iWords, &kind, &h, &r);
    GetDialogItemText(h, s);
    if (!s[0]) { SysBeep(1); return; }
    memcpy(mac, s + 1, s[0]);
    mac[s[0]] = 0;
    wc_mac_to_utf8(mac, s[0], utf8, sizeof utf8);
    SetText(d, iStatus, "Searching Flathub\xE2\x80\xA6");
    LSetDrawingMode(false, gList);
    LDelRow(0, 0, gList);
    gHits = 0;
    if (!(c = wm_conn(gB))) {
        SetText(d, iStatus, "EncoreOS is not answering.");
    } else if ((res = wm_done(gB, eb_linux_search(c, utf8, AddHit, NULL))) != EB_OK) {
        SetText(d, iStatus, res == EB_ERR_HOST && c->message[0] ? c->message : "Flathub could not be reached.");
    } else {
        char line[80];
        snprintf(line, sizeof line, gHits ? "%d found. Choose one and click Install." : "Nothing found.", gHits);
        SetText(d, iStatus, line);
    }
    LSetDrawingMode(true, gList);
    SetPort(d);
    GetDialogItem(d, iList, &kind, &h, &r);
    InvalRect(&r);
    EraseRect(&r);
    DrawList(d, iList);
}

/* How much the Linux system takes, in the status line, and whether there
 * is one to remove. */
static void ShowStorage(DialogPtr d)
{
    uint32_t set_up = 0, mb = 0;
    eb_conn *c;
    short kind;
    Handle h;
    Rect r;
    char line[160];
    if ((c = wm_conn(gB)) && wm_done(gB, eb_linux_storage(c, &set_up, &mb)) == EB_OK && set_up) {
        if (mb >= 1000)
            snprintf(line, sizeof line, "The Linux system and its applications use %lu.%lu GB.",
                     (unsigned long)(mb / 1000), (unsigned long)(mb % 1000 / 100));
        else
            snprintf(line, sizeof line, "The Linux system and its applications use %lu MB.", (unsigned long)mb);
        SetText(d, iStatus, line);
    }
    GetDialogItem(d, iRemoveSys, &kind, &h, &r);
    HiliteControl((ControlHandle)h, set_up ? 0 : 255);
}

/* Remove the whole Linux system, after the person agrees (Cancel is the
 * default: this removes every Linux application). */
static void RemoveSystem(DialogPtr d)
{
    AlertStdAlertParamRec p;
    short hit = 0;
    eb_conn *c;
    int res;
    memset(&p, 0, sizeof p);
    p.movable = true;
    /* "Remove" and "Cancel", with Cancel the default (Return), so the
       removal always takes a deliberate click. StandardAlert refuses a
       button that is both default and cancel, so Escape is left off. */
    p.defaultText = (ConstStringPtr)"\pRemove";
    p.cancelText = (ConstStringPtr)"\pCancel";
    p.defaultButton = kAlertStdAlertCancelButton;
    p.cancelButton = 0;
    StandardAlert(kAlertCautionAlert, "\pRemove the Linux system and all Linux applications?",
                  "\pThis frees their space on the PC. Open Linux applications are closed. Your files in the Linux home folder are kept. You can get applications again later.",
                  &p, &hit);
    if (hit != kAlertStdAlertOKButton) return;          /* the "Remove" button */
    if (!(c = wm_conn(gB))) { SetText(d, iStatus, "EncoreOS is not answering."); return; }
    res = wm_done(gB, eb_linux_remove_system(c));
    if (res != EB_OK) {
        SetText(d, iStatus, res == EB_ERR_HOST && c->message[0] ? c->message : "The Linux system could not be removed.");
        return;
    }
    gWatchApp[0] = 0;
    gWatching = true;
    gRemovingSys = true;
    gNextPoll = 0;
    SetText(d, iStatus, "Removing the Linux system\xE2\x80\xA6");
}

static void Install(DialogPtr d)
{
    Cell c = { 0, 0 };
    eb_conn *conn;
    int res;
    if (!LGetSelect(true, &c, gList) || c.v >= gHits) { SysBeep(1); return; }
    if (!(conn = wm_conn(gB))) { SetText(d, iStatus, "EncoreOS is not answering."); return; }
    res = wm_done(gB, eb_linux_install(conn, gIds[c.v]));
    if (res != EB_OK) {
        SetText(d, iStatus, res == EB_ERR_HOST && conn->message[0] ? conn->message : "The installation could not start.");
        return;
    }
    strcpy(gWatchApp, gIds[c.v]);
    gWatching = true;
    gNextPoll = 0;
    SetText(d, iStatus, "Starting\xE2\x80\xA6 The first application also sets up the Linux system (a few minutes).");
}

/* The install's progress, in the dialog's status line. True when done. */
Boolean GetAppsPoll(char *doneMsg, size_t cap)
{
    char state[24] = "", msg[200] = "", app[96] = "";
    uint32_t pct = 0;
    eb_conn *c;
    if (!gWatching || TickCount() < gNextPoll) return false;
    gNextPoll = TickCount() + 60;
    if (!(c = wm_conn(gB))) return false;
    if (wm_done(gB, eb_linux_job(c, state, sizeof state, &pct, msg, sizeof msg, app, sizeof app)) != EB_OK)
        return false;
    if (!strcmp(state, "removed-system") || (gRemovingSys && !strcmp(state, "failed"))) {
        gWatching = gRemovingSys = false;
        if (!strcmp(state, "removed-system"))
            snprintf(doneMsg, cap, "The Linux system is removed.");
        else
            snprintf(doneMsg, cap, "The Linux system could not be removed: %s", msg);
        return true;
    }
    if (!strcmp(state, "installed") || !strcmp(state, "failed")) {
        gWatching = false;
        if (!strcmp(state, "installed"))
            snprintf(doneMsg, cap, "%s is installed. Open it from the Applications menu.", app);
        else
            snprintf(doneMsg, cap, "%s could not be installed: %s", gWatchApp, msg);
        return true;
    }
    snprintf(doneMsg, cap, "%s (%lu%%)", msg, (unsigned long)pct);
    return false;
}

static DialogPtr gDlg;

static pascal Boolean Filter(DialogPtr d, EventRecord *e, short *item)
{
    short kind;
    Handle h;
    Rect r;
    if (e->what == keyDown || e->what == autoKey) {
        char ch = (char)(e->message & charCodeMask);
        if (ch == 0x0D || ch == 0x03) { *item = iSearch; return true; }
        if (ch == 0x1B || (ch == '.' && (e->modifiers & cmdKey))) { *item = iClose; return true; }
    } else if (e->what == mouseDown) {
        Point p = e->where;
        SetPort(d);
        GlobalToLocal(&p);
        GetDialogItem(d, iList, &kind, &h, &r);
        if (PtInRect(p, &r)) {
            if (LClick(p, e->modifiers, gList)) *item = iInstall;   /* double-click */
            else *item = 0;
            return *item != 0;
        }
    } else if (e->what == nullEvent && gWatching) {
        char line[220];
        Boolean removing = gRemovingSys;
        Boolean done = GetAppsPoll(line, sizeof line);
        if (line[0]) SetText(d, iStatus, line);
        if (done && removing) ShowStorage(d);   /* nothing left to remove */
    }
    return false;
}

void GetLinuxApps(wm_bridge *b)
{
    Handle items = NewHandle(2);
    Rect r, view, bounds;
    short hit, kind;
    Handle h;
    ModalFilterUPP filter;
    UserItemUPP draw;
    Point cs = { 0, 0 };
    gB = b;
    if (!items) return;
    *(short *)*items = -1;
    AddItem(items, 286, 400, 306, 480, 4, "Install");
    AddItem(items, 286, 310, 306, 390, 4, "Close");
    AddItem(items, 12, 16, 30, 480, 8 | 128, "Find Linux applications on Flathub:");
    AddItem(items, 38, 19, 54, 386, 16, "");
    AddItem(items, 36, 400, 56, 480, 4, "Search");
    AddItem(items, 70, 17, 250, 479, 0 | 128, "");          /* the list */
    AddItem(items, 258, 16, 280, 480, 8 | 128, "Linux applications open in their own Mac windows.");
    AddItem(items, 286, 16, 306, 186, 4, "Remove Linux System\311");   /* Mac OS Roman ellipsis */
    SetRect(&r, 0, 0, 496, 318);
    {
        Rect sc = (*GetMainDevice())->gdRect;
        OffsetRect(&r, (short)((sc.right - sc.left - 496) / 2), (short)((sc.bottom - sc.top - 318) / 3));
    }
    gDlg = NewDialog(NULL, &r, "\pGet Linux Apps", false, 5 /* movableDBoxProc */, (WindowPtr)-1, false, 0, items);
    if (!gDlg) return;
    SetPort(gDlg);
    TextFont(1);
    TextSize(10);
    GetDialogItem(gDlg, iList, &kind, &h, &view);
    view.right -= 15;                                         /* the scroll bar */
    SetRect(&bounds, 0, 0, 1, 0);
    cs.h = (short)(view.right - view.left);
    cs.v = 16;
    gList = LNew(&view, &bounds, cs, 0, gDlg, true, false, false, true);
    if (gList) (*gList)->selFlags = 0x80;                     /* lOnlyOne */
    draw = NewUserItemUPP(DrawList);
    GetDialogItem(gDlg, iList, &kind, &h, &r);
    SetDialogItem(gDlg, iList, kind, (Handle)draw, &r);
    SetDialogDefaultItem(gDlg, iSearch);
    SetDialogCancelItem(gDlg, iClose);
    ShowWindow(gDlg);
    SelectDialogItemText(gDlg, iWords, 0, 32767);
    ShowStorage(gDlg);
    filter = NewModalFilterUPP(Filter);
    for (;;) {
        ModalDialog(filter, &hit);
        if (hit == iClose) break;
        if (hit == iSearch) Search(gDlg);
        if (hit == iInstall) Install(gDlg);
        if (hit == iRemoveSys && !gWatching) RemoveSystem(gDlg);
    }
    if (gList) LDispose(gList);
    gList = NULL;
    DisposeDialog(gDlg);
    gDlg = NULL;
    DisposeRoutineDescriptor((UniversalProcPtr)filter);
    DisposeRoutineDescriptor((UniversalProcPtr)draw);
}

Boolean GetAppsWatching(void) { return gWatching; }
