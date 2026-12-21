/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Software Library (owner request, 2026-12-19): classic Mac software from
 * the Macintosh Garden, found and downloaded from inside Mac OS 9.
 *
 *   [ marathon               ] [Search]
 *   +----------------------------------+  Marathon (1994)
 *   | Marathon (1994) - FPS            |  Bungie. System 6 to Mac OS 9,
 *   | Marathon 2: Durandal (1995)      |  68K and PowerPC.
 *   +----------------------------------+  <description>
 *   Files: +------------------------------+
 *          | Marathon.sit   (3.1 MB)      |      [Download]
 *   From the Macintosh Garden, through Infinite Mac (Mihai Parparita).
 *
 * The PC searches and downloads (encored library service,
 * tools/encoreos/library.py); downloads land on the "Downloads" disk on
 * the desktop, where StuffIt Expander opens them.
 */
#include "sysapp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { kBtn = 4, kStat = 8 | 128, kEdit = 16, kUser = 0 | 128 };
enum { iDone = 1, iSearch, iWords, iResults, iInfo, iFilesLabel, iFiles, iDownload, iStatus, iCredit };

static ListHandle gResults, gFiles;
static char gItems[80][16];
static int gNItems;
static char gFileNames[24][128];
static int gNFiles;
static char gInfo[2000];
static char gCurrent[16];
static Boolean gWatching;
static unsigned long gNextPoll, gRetrySearch;

static void ModalApp(ModalFilterUPP f, short *item) { ModalDialog(f, item); }

static void SetText(DialogPtr d, short item, const char *mac)
{
    short kind; Handle h; Rect r; Str255 s;
    wm_pstr(s, mac);
    GetDialogItem(d, item, &kind, &h, &r);
    SetDialogItemText(h, s);
}

static void Say(DialogPtr d, const char *utf8)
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

static void ResultEach(void *u, const char *line)
{
    char f[5][160], row[520], mac[520];
    int n = 0;
    const char *p = line;
    (void)u;
    if (gNItems >= 80) return;
    while (n < 5) {
        const char *t = strchr(p, '\t');
        size_t len = t ? (size_t)(t - p) : strlen(p);
        snprintf(f[n++], sizeof f[0], "%.*s", (int)len, p);
        if (!t) break;
        p = t + 1;
    }
    if (n < 2) return;
    snprintf(gItems[gNItems++], sizeof gItems[0], "%.15s", f[0]);
    if (n >= 5 && f[2][0]) snprintf(row, sizeof row, "%s (%s)  -  %s", f[1], f[2], f[4]);
    else snprintf(row, sizeof row, "%s", f[1]);
    wc_utf8_to_mac(row, mac, sizeof mac);
    AddRow(gResults, mac);
}

static void Redraw(DialogPtr d, short item)
{
    short kind; Handle h; Rect r;
    GetDialogItem(d, item, &kind, &h, &r);
    if (item != iInfo) InsetRect(&r, -1, -1);
    SetPort(d);
    InvalRect(&r);
}

static void Search(DialogPtr d)
{
    short kind; Handle h; Rect r;
    Str255 s;
    char words[200];
    eb_conn *c;
    int res;
    GetDialogItem(d, iWords, &kind, &h, &r);
    GetDialogItemText(h, s);
    if (!s[0]) { SysBeep(1); return; }
    wc_mac_to_utf8((const char *)s + 1, s[0], words, sizeof words);
    LSetDrawingMode(false, gResults);
    LDelRow(0, 0, gResults);
    gNItems = 0;
    gRetrySearch = 0;
    SetCursor(*GetCursor(watchCursor));
    if (!(c = wm_conn(&gBridge))) Say(d, "EncoreOS's services are not answering.");
    else if ((res = wm_done(&gBridge, eb_library_search(c, words, ResultEach, NULL))) != EB_OK) {
        Say(d, res == EB_ERR_HOST && c->message[0] ? c->message : "The library could not be searched.");
        if (res == EB_ERR_HOST && !strcmp(c->error, "updating")) gRetrySearch = TickCount() + 180;
    } else {
        char t[120];
        snprintf(t, sizeof t, gNItems ? "%d found for Mac OS 9. Select one to see it." : "Nothing found for Mac OS 9.", gNItems);
        Say(d, t);
    }
    InitCursor();
    LSetDrawingMode(true, gResults);
    Redraw(d, iResults);
}

static char gTitle[160], gYear[16], gBy[200], gSys[200], gArch[100], gText[900];

static void Append(char *dst, size_t cap, const char *utf8)
{
    char mac[900];
    wc_utf8_to_mac(utf8, mac, sizeof mac);
    strncat(dst, mac, cap - strlen(dst) - 1);
}

static void DetailEach(void *u, const char *line)
{
    const char *tab = strchr(line, '\t');
    (void)u;
    if (!tab) return;
    if (!strncmp(line, "file\t", 5)) {
        const char *t2 = strchr(tab + 1, '\t');
        char name[128], row[200], mac[200];
        unsigned long size = t2 ? strtoul(t2 + 1, NULL, 10) : 0;
        if (gNFiles >= 24) return;
        snprintf(name, sizeof name, "%.*s", t2 ? (int)(t2 - tab - 1) : (int)strlen(tab + 1), tab + 1);
        snprintf(gFileNames[gNFiles++], sizeof gFileNames[0], "%s", name);
        if (size >= 1048576UL) snprintf(row, sizeof row, "%s   (%lu.%lu MB)", name, size / 1048576UL, (size % 1048576UL) * 10 / 1048576UL);
        else snprintf(row, sizeof row, "%s   (%lu KB)", name, (size + 1023) / 1024);
        wc_utf8_to_mac(row, mac, sizeof mac);
        AddRow(gFiles, mac);
        return;
    }
    if (!strncmp(line, "title\t", 6)) { gTitle[0] = 0; Append(gTitle, sizeof gTitle, tab + 1); }
    else if (!strncmp(line, "year\t", 5)) snprintf(gYear, sizeof gYear, "%.15s", tab + 1);
    else if (!strncmp(line, "by\t", 3)) { gBy[0] = 0; Append(gBy, sizeof gBy, tab + 1); }
    else if (!strncmp(line, "systems\t", 8)) { gSys[0] = 0; Append(gSys, sizeof gSys, tab + 1); }
    else if (!strncmp(line, "architectures\t", 14)) { gArch[0] = 0; Append(gArch, sizeof gArch, tab + 1); }
    else if (!strncmp(line, "text\t", 5) && strlen(gText) < sizeof gText - 2) {
        if (gText[0]) strcat(gText, " ");
        Append(gText, sizeof gText, tab + 1);
    }
}

/* the information column: title and year, who, for what, the description */
static void BuildInfo(void)
{
    snprintf(gInfo, sizeof gInfo, "%s%s%s%s\r%s%s%s%s%s%s\r%s", gTitle, gYear[0] ? " (" : "", gYear,
             gYear[0] ? ")" : "", gBy[0] ? "By " : "", gBy, gBy[0] ? ". " : "",
             gSys[0] ? "For " : "", gSys, gArch[0] ? "." : "", gText);
    if (gArch[0]) {
        char t[120];
        snprintf(t, sizeof t, " %s.", gArch);
        /* insert the architectures after the systems line */
        char *cr = strchr(gInfo, '\r');
        cr = cr ? strchr(cr + 1, '\r') : NULL;
        if (cr && strlen(gInfo) + strlen(t) < sizeof gInfo) {
            memmove(cr + strlen(t), cr, strlen(cr) + 1);
            memcpy(cr, t, strlen(t));
        }
    }
}

static void ShowItem(DialogPtr d, int i)
{
    eb_conn *c;
    short kind; Handle h; Rect r;
    if (i < 0 || i >= gNItems || !strcmp(gCurrent, gItems[i])) return;
    snprintf(gCurrent, sizeof gCurrent, "%s", gItems[i]);
    gInfo[0] = gTitle[0] = gYear[0] = gBy[0] = gSys[0] = gArch[0] = gText[0] = 0;
    gNFiles = 0;
    LSetDrawingMode(false, gFiles);
    LDelRow(0, 0, gFiles);
    if ((c = wm_conn(&gBridge))) wm_done(&gBridge, eb_library_details(c, gItems[i], DetailEach, NULL));
    BuildInfo();
    LSetDrawingMode(true, gFiles);
    if (gNFiles) { Cell cell = { 0, 0 }; LSetSelect(true, cell, gFiles); }
    (void)kind; (void)h; (void)r;
    Redraw(d, iFiles);
    Redraw(d, iInfo);
}

static void Download(DialogPtr d)
{
    Cell c = { 0, 0 };
    eb_conn *conn;
    int res;
    if (!gCurrent[0] || !LGetSelect(true, &c, gFiles) || c.v >= gNFiles) { SysBeep(1); return; }
    if (!(conn = wm_conn(&gBridge))) { Say(d, "EncoreOS's services are not answering."); return; }
    res = wm_done(&gBridge, eb_library_download(conn, gCurrent, gFileNames[c.v]));
    if (res != EB_OK) { Say(d, res == EB_ERR_HOST && conn->message[0] ? conn->message : "The download could not start."); return; }
    gWatching = true;
    gNextPoll = 0;
    Say(d, "Starting the download...");
}

static void Poll(DialogPtr d)
{
    char state[24] = "", msg[300] = "", file[128] = "", t[360];
    uint32_t pct = 0;
    eb_conn *c;
    if (gRetrySearch && TickCount() >= gRetrySearch) Search(d);
    if (!gWatching || TickCount() < gNextPoll) return;
    gNextPoll = TickCount() + 30;
    if (!(c = wm_conn(&gBridge)) ||
        wm_done(&gBridge, eb_library_job(c, state, sizeof state, &pct, msg, sizeof msg, file, sizeof file)) != EB_OK)
        return;
    if (!strcmp(state, "downloading")) {
        snprintf(t, sizeof t, "%s (%lu%%)", msg, (unsigned long)pct);
        Say(d, t);
    } else if (!strcmp(state, "done") || !strcmp(state, "failed")) {
        gWatching = false;
        Say(d, msg);
        if (!strcmp(state, "done")) {
            char mac[300];
            wc_utf8_to_mac(msg, mac, sizeof mac);
            wm_alert(ModalApp, mac,
                     "Double-click it on the Downloads disk (on the desktop) to expand it with StuffIt Expander.",
                     "OK", NULL);
        }
    }
}

static pascal void DrawList(DialogPtr d, short item)
{
    short kind; Handle h; Rect r;
    GetDialogItem(d, item, &kind, &h, &r);
    if (item == iInfo) {
        /* the information column: as much of the text as fits, wrapped */
        const char *t = gInfo[0] ? gInfo : "Search for applications and games by name, author, category or year.";
        EraseRect(&r);
        TextFont(applFont);
        TextSize(10);
        TETextBox((Ptr)t, (long)strlen(t), &r, teFlushLeft);
        TextFont(systemFont);
        TextSize(12);
        return;
    }
    InsetRect(&r, -1, -1);
    FrameRect(&r);
    LUpdate(d->visRgn, item == iResults ? gResults : gFiles);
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
    if (l) (*l)->selFlags = 0x80;
    return l;
}

static pascal Boolean Filter(DialogPtr d, EventRecord *e, short *item)
{
    short kind; Handle h; Rect r;
    if (sa_dialog_event(e, item, iDone)) return true;
    if (e->what == nullEvent) { Poll(d); return false; }
    if (e->what == keyDown) {
        char ch = (char)(e->message & charCodeMask);
        if (ch == 0x0D || ch == 0x03) { *item = iSearch; return true; }
        if (ch == 0x1B || ((ch == 'w' || ch == 'q' || ch == '.') && (e->modifiers & cmdKey))) { *item = iDone; return true; }
    } else if (e->what == mouseDown) {
        Point p = e->where;
        SetPort(d);
        GlobalToLocal(&p);
        GetDialogItem(d, iResults, &kind, &h, &r);
        if (PtInRect(p, &r)) {
            Cell c = { 0, 0 };
            LClick(p, e->modifiers, gResults);
            if (LGetSelect(true, &c, gResults)) ShowItem(d, c.v);
            *item = 0;
            return false;
        }
        GetDialogItem(d, iFiles, &kind, &h, &r);
        if (PtInRect(p, &r)) {
            *item = LClick(p, e->modifiers, gFiles) ? iDownload : 0;
            return *item != 0;
        }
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
    short W = 560, H = 420;
    sa_start("\pAbout Software Library\311");
    items = NewHandle(2);
    *(short *)*items = -1;
    wm_add_item(items, (short)(H - 34), (short)(W - 96), (short)(H - 14), (short)(W - 16), kBtn, "Done");
    wm_add_item(items, 12, (short)(W - 96), 32, (short)(W - 16), kBtn, "Search");
    wm_add_item(items, 14, 19, 30, (short)(W - 110), kEdit, "");
    wm_add_item(items, 44, 17, 236, 290, kUser, "");
    wm_add_item(items, 44, 304, 236, (short)(W - 16), kUser, "");
    wm_add_item(items, 248, 16, 264, 120, kStat, "Files:");
    wm_add_item(items, 268, 17, 336, (short)(W - 120), kUser, "");
    wm_add_item(items, 268, (short)(W - 106), 288, (short)(W - 16), kBtn, "Download");
    wm_add_item(items, 344, 16, 376, (short)(W - 16), kStat, "");
    wm_add_item(items, (short)(H - 32), 16, (short)(H - 12), (short)(W - 110), kStat,
                "From the Macintosh Garden, through Infinite Mac (Mihai Parparita).");
    SetRect(&r, 0, 0, W, H);
    {
        Rect sc = (*GetMainDevice())->gdRect;
        OffsetRect(&r, (short)((sc.right - sc.left - W) / 2), (short)(40 + (sc.bottom - sc.top - 40 - H) / 3));
        if (r.top < 40) OffsetRect(&r, 0, (short)(40 - r.top));
    }
    d = NewColorDialog(NULL, &r, "\pSoftware Library", false, 5, (WindowPtr)-1, false, 0, items);
    SetPort(d);
    gResults = MakeList(d, iResults);
    gFiles = MakeList(d, iFiles);
    draw = NewUserItemUPP(DrawList);
    GetDialogItem(d, iResults, &kind, &ih, &r); SetDialogItem(d, iResults, kind, (Handle)draw, &r);
    GetDialogItem(d, iFiles, &kind, &ih, &r); SetDialogItem(d, iFiles, kind, (Handle)draw, &r);
    GetDialogItem(d, iInfo, &kind, &ih, &r); SetDialogItem(d, iInfo, kind, (Handle)draw, &r);
    SetDialogDefaultItem(d, iSearch);
    ShowWindow(d);
    filter = NewModalFilterUPP(Filter);
    while (!gQuit) {
        ModalDialog(filter, &hit);
        if (hit == iDone) break;
        if (hit == iSearch) Search(d);
        if (hit == iDownload) Download(d);
    }
    return 0;
}
