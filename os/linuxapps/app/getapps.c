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
 *     [Remove Linux System...] [Update All]     [Close] [Install]
 *
 * "Show Installed" lists the applications there are, and Install becomes
 * Remove; the next search brings Flathub back.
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

enum { iInstall = 1, iClose, iPrompt, iWords, iSearch, iList, iStatus, iRemoveSys, iShow, iUpdate };

static ListHandle gList;
static char gIds[kMaxHits][96];
static int gHits;
static Boolean gInstalled;          /* the list shows what is installed */
static Boolean gWatching;           /* a job started here is under way */
enum { kJobInstall, kJobRemove, kJobUpdate, kJobRemoveSys };
static short gJob;                  /* which */
static char gWatchName[200];        /* the application's, UTF-8 */
static unsigned long gNextPoll;
static wm_bridge *gB;

/* --- the dialog, built in memory (Dialog Manager item list) ------------------ */

void DlgAddItem(Handle h, short t, short l, short b, short r, unsigned char type, const char *text)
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

void DlgSetText(DialogPtr d, short item, const char *utf8)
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

/* The list as Flathub's hits, or as what is installed */
static void Mode(DialogPtr d, Boolean installed)
{
    short kind;
    Handle h;
    Rect r;
    gInstalled = installed;
    GetDialogItem(d, iInstall, &kind, &h, &r);
    SetControlTitle((ControlHandle)h, installed ? "\pRemove" : "\pInstall");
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

static void Redraw(DialogPtr d)
{
    short kind;
    Handle h;
    Rect r;
    LSetDrawingMode(true, gList);
    SetPort(d);
    GetDialogItem(d, iList, &kind, &h, &r);
    InvalRect(&r);
    EraseRect(&r);
    DrawList(d, iList);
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
    Mode(d, false);
    DlgSetText(d, iStatus, "Searching Flathub\xE2\x80\xA6");
    LSetDrawingMode(false, gList);
    LDelRow(0, 0, gList);
    gHits = 0;
    if (!(c = wm_conn(gB))) {
        DlgSetText(d, iStatus, "EncoreOS is not answering.");
    } else if ((res = wm_done(gB, eb_linux_search(c, utf8, AddHit, NULL))) != EB_OK) {
        DlgSetText(d, iStatus, res == EB_ERR_HOST && c->message[0] ? c->message : "Flathub could not be reached.");
    } else {
        char line[80];
        snprintf(line, sizeof line, gHits ? "%d found. Choose one and click Install." : "Nothing found.", gHits);
        DlgSetText(d, iStatus, line);
    }
    Redraw(d);
}

static void ShowInstalled(DialogPtr d)
{
    eb_conn *c;
    char line[120];
    Mode(d, true);
    LSetDrawingMode(false, gList);
    LDelRow(0, 0, gList);
    gHits = 0;
    if (!(c = wm_conn(gB)) || wm_done(gB, eb_linux_installed(c, AddHit, NULL)) != EB_OK)
        DlgSetText(d, iStatus, "EncoreOS is not answering.");
    else {
        snprintf(line, sizeof line, gHits ? "%d installed from Flathub." : "Nothing is installed from Flathub yet.", gHits);
        DlgSetText(d, iStatus, line);
    }
    Redraw(d);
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
        DlgSetText(d, iStatus, line);
    }
    GetDialogItem(d, iRemoveSys, &kind, &h, &r);
    HiliteControl((ControlHandle)h, set_up ? 0 : 255);
    GetDialogItem(d, iUpdate, &kind, &h, &r);
    HiliteControl((ControlHandle)h, set_up ? 0 : 255);
}

/* row: the application's line in the list, or -1 */
static void Watch(short job, short row)
{
    char mac[200], *dash;
    short len = sizeof mac - 1;
    Cell c = { 0, 0 };
    gWatchName[0] = 0;
    if (row >= 0) {
        c.v = row;
        LGetCell(mac, &len, c, gList);
        mac[len] = 0;
        if ((dash = strstr(mac, " \321 "))) *dash = 0;     /* "Firefox - what it is" */
        wc_mac_to_utf8(mac, strlen(mac), gWatchName, sizeof gWatchName);
    }
    gJob = job;
    gWatching = true;
    gNextPoll = 0;
}

/* One application, after the person agrees */
static void RemoveApp(DialogPtr d)
{
    Cell c = { 0, 0 };
    AlertStdAlertParamRec p;
    short hit = 0, len = 200;
    char name[200], q[256];
    Str255 s;
    eb_conn *conn;
    int res;
    if (!LGetSelect(true, &c, gList) || c.v >= gHits) { SysBeep(1); return; }
    LGetCell(name, &len, c, gList);
    name[len < 199 ? len : 199] = 0;
    snprintf(q, sizeof q, "Remove \322%.180s\323?", name);
    wm_pstr(s, q);
    memset(&p, 0, sizeof p);
    p.movable = true;
    p.defaultText = (ConstStringPtr)"\pRemove";
    p.cancelText = (ConstStringPtr)"\pCancel";
    p.defaultButton = kAlertStdAlertOKButton;
    p.cancelButton = kAlertStdAlertCancelButton;
    StandardAlert(kAlertCautionAlert, s, "\pYour documents and the application\325s settings are kept. You can get it again later.", &p, &hit);
    if (hit != kAlertStdAlertOKButton) return;
    if (!(conn = wm_conn(gB))) { DlgSetText(d, iStatus, "EncoreOS is not answering."); return; }
    res = wm_done(gB, eb_linux_remove(conn, gIds[c.v]));
    if (res != EB_OK) {
        DlgSetText(d, iStatus, res == EB_ERR_HOST && conn->message[0] ? conn->message : "The application could not be removed.");
        return;
    }
    Watch(kJobRemove, c.v);
    DlgSetText(d, iStatus, "Removing\xE2\x80\xA6");
}

static void UpdateAll(DialogPtr d)
{
    eb_conn *c = wm_conn(gB);
    int res = c ? wm_done(gB, eb_linux_update(c)) : EB_ERR_HOST;
    if (res != EB_OK) {
        DlgSetText(d, iStatus, c && res == EB_ERR_HOST && c->message[0] ? c->message : "The update could not start.");
        return;
    }
    Watch(kJobUpdate, -1);
    DlgSetText(d, iStatus, "Looking for updates\xE2\x80\xA6");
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
    if (!(c = wm_conn(gB))) { DlgSetText(d, iStatus, "EncoreOS is not answering."); return; }
    res = wm_done(gB, eb_linux_remove_system(c));
    if (res != EB_OK) {
        DlgSetText(d, iStatus, res == EB_ERR_HOST && c->message[0] ? c->message : "The Linux system could not be removed.");
        return;
    }
    Watch(kJobRemoveSys, -1);
    DlgSetText(d, iStatus, "Removing the Linux system\xE2\x80\xA6");
}

static void Install(DialogPtr d)
{
    Cell c = { 0, 0 };
    eb_conn *conn;
    int res;
    if (!LGetSelect(true, &c, gList) || c.v >= gHits) { SysBeep(1); return; }
    if (!(conn = wm_conn(gB))) { DlgSetText(d, iStatus, "EncoreOS is not answering."); return; }
    res = wm_done(gB, eb_linux_install(conn, gIds[c.v]));
    if (res != EB_OK) {
        DlgSetText(d, iStatus, res == EB_ERR_HOST && conn->message[0] ? conn->message : "The installation could not start.");
        return;
    }
    Watch(kJobInstall, c.v);
    DlgSetText(d, iStatus, "Starting\xE2\x80\xA6 The first application also sets up the Linux system (a few minutes).");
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
    {
        static const char *const end[] = { "installed", "removed", "updated", "removed-system" };
        Boolean failed = !strcmp(state, "failed");
        if (failed || !strcmp(state, end[gJob])) {
            gWatching = false;
            switch (gJob) {
            case kJobInstall:
                if (failed) snprintf(doneMsg, cap, "%s could not be installed: %s", gWatchName, msg);
                else snprintf(doneMsg, cap, "%s is installed. Open it from the Applications menu.", gWatchName);
                break;
            case kJobRemove:
                if (failed) snprintf(doneMsg, cap, "%s could not be removed: %s", gWatchName, msg);
                else snprintf(doneMsg, cap, "%s is removed.", gWatchName);
                break;
            case kJobUpdate:
                if (failed) snprintf(doneMsg, cap, "The Linux applications could not be updated: %s", msg);
                else snprintf(doneMsg, cap, "The Linux applications are up to date.");
                break;
            default:
                if (failed) snprintf(doneMsg, cap, "The Linux system could not be removed: %s", msg);
                else snprintf(doneMsg, cap, "The Linux system is removed.");
            }
            return true;
        }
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
    PaintUnder(e);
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
        Boolean done;
        line[0] = 0;
        done = GetAppsPoll(line, sizeof line);
        if (done && gInstalled) ShowInstalled(d);
        if (done) ShowStorage(d);
        if (line[0]) DlgSetText(d, iStatus, line);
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
    gInstalled = false;
    if (!items) return;
    *(short *)*items = -1;
    DlgAddItem(items, 286, 400, 306, 480, 4, "Install");
    DlgAddItem(items, 286, 310, 306, 390, 4, "Close");
    DlgAddItem(items, 12, 16, 30, 350, 8 | 128, "Find Linux applications on Flathub:");
    DlgAddItem(items, 38, 19, 54, 386, 16, "");
    DlgAddItem(items, 36, 400, 56, 480, 4, "Search");
    DlgAddItem(items, 70, 17, 250, 479, 0 | 128, "");          /* the list */
    DlgAddItem(items, 258, 16, 280, 480, 8 | 128, "Linux applications open in their own Mac windows.");
    DlgAddItem(items, 286, 16, 306, 186, 4, "Remove Linux System\311");   /* Mac OS Roman ellipsis */
    DlgAddItem(items, 9, 366, 29, 480, 4, "Show Installed");
    DlgAddItem(items, 286, 196, 306, 286, 4, "Update All");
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
        if (hit == iInstall) { if (!gInstalled) Install(gDlg); else if (!gWatching) RemoveApp(gDlg); else SysBeep(1); }
        if (hit == iShow) ShowInstalled(gDlg);
        if (hit == iUpdate) { if (!gWatching) UpdateAll(gDlg); else SysBeep(1); }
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
