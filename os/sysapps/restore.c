/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Restore Points: Macintosh HD as it was at an earlier start.
 *
 *   Macintosh HD can go back to how it was at one of these times:
 *   | 2026-12-23 12:00   1.2 GB   Saved by you              |
 *   | 2026-12-22 09:10   1.1 GB   Before EncoreOS preview...|
 *   [Go Back...] [Delete...]     [Back Up...] [Save Now...]
 *   At the next start: nothing.
 *
 * The work is done while Mac OS is not running (tools/encoreos/restore.py,
 * from the session), so saving and going back both restart Mac OS.
 *
 * Back Up... makes one on a USB disk or another disk of the PC instead,
 * for when this disk breaks or for another PC (tools/encoreos/backup.py).
 * Backups on the connected disks are in the same list.
 */
#include "sysapp.h"

#include <stdio.h>
#include <string.h>

enum { kBtn = 4, kCheck = 5, kRadio = 6, kStat = 8 | 128, kUser = 0 | 128 };
enum { iSave = 1, iBack, iDelete, iTitle, iList, iAuto, iStatus, iBackUp };
enum { kMaxDisks = 10 };
enum { kMaxPoints = 40, kRow = 16, kDate = 6, kSize = 124, kName = 190 };

static ListHandle gList;
static char gId[kMaxPoints][64], gWhen[kMaxPoints][24];
static int gCount;
static char gDisk[kMaxDisks][100];              /* as the PC names them (UTF-8) */
static int gDisks, gUsb;
static uint32_t gAvailable;
static Boolean gAuto = true;

static void ModalApp(ModalFilterUPP f, short *item) { ModalDialog(f, item); }

static void SetText(DialogPtr d, short item, const char *mac)
{
    short kind; Handle h; Rect r; Str255 s;
    wm_pstr(s, mac);
    GetDialogItem(d, item, &kind, &h, &r);
    SetDialogItemText(h, s);
}

static void Enable(DialogPtr d, short item, Boolean on)
{
    short kind; Handle h; Rect r;
    GetDialogItem(d, item, &kind, &h, &r);
    HiliteControl((ControlHandle)h, on ? 0 : 255);
}

static int Selected(void)
{
    Cell c = { 0, 0 };
    return LGetSelect(true, &c, gList) && c.v < gCount ? c.v : -1;
}

/* A cell is "date TAB size TAB name"; the columns are drawn here, as the
 * standard list has one. */
static void DrawRow(short row, const Rect *box, Boolean on)
{
    char text[200];
    short len = sizeof text - 1, x[3] = { kDate, kSize, kName }, i;
    Cell c = { 0, 0 };
    char *p = text;
    c.v = row;
    LGetCell(text, &len, c, gList);
    text[len] = 0;
    EraseRect(box);
    for (i = 0; i < 3 && p; i++) {
        char *tab = strchr(p, '\t');
        if (tab) *tab++ = 0;
        MoveTo((short)(box->left + x[i]), (short)(box->bottom - 4));
        sa_draw(p);
        p = tab;
    }
    if (on) {
        LMSetHiliteMode((unsigned char)(LMGetHiliteMode() & 0x7F));
        InvertRect(box);
    }
}

static void DrawRows(DialogPtr d)
{
    short kind, row; Handle h; Rect r, box;
    RgnHandle clip = NewRgn();
    ThemeDrawingState state;
    GetDialogItem(d, iList, &kind, &h, &r);
    SetPort(d);
    r.right -= 15;
    GetClip(clip);
    ClipRect(&r);
    GetThemeDrawingState(&state);
    NormalizeThemeDrawingState();                   /* rows are black on white, the window is grey */
    for (row = (*gList)->visible.top; ; row++) {
        Cell c = { 0, 0 };
        box = r;
        box.top = (short)(r.top + (row - (*gList)->visible.top) * kRow);
        box.bottom = (short)(box.top + kRow);
        if (box.top >= r.bottom) break;
        c.v = row;
        if (row < gCount) DrawRow(row, &box, LGetSelect(false, &c, gList));
        else EraseRect(&box);
    }
    SetThemeDrawingState(state, true);
    SetClip(clip);
    DisposeRgn(clip);
}

static pascal void DrawListItem(DialogPtr d, short item)
{
    short kind; Handle h; Rect r;
    GetDialogItem(d, item, &kind, &h, &r);
    InsetRect(&r, -1, -1);
    FrameRect(&r);
    if ((*gList)->vScroll) Draw1Control((*gList)->vScroll);
    DrawRows(d);
}

static void PointEach(void *u, const char *line)
{
    char mac[200];
    const char *p = strchr(line, '\t');
    Cell c = { 0, 0 };
    (void)u;
    if (gCount >= kMaxPoints || !p) return;
    snprintf(gId[gCount], sizeof gId[0], "%.*s", (int)(p - line), line);
    snprintf(gWhen[gCount], sizeof gWhen[0], "%.16s", p + 1);
    sa_utf8_fields(p + 1, mac, sizeof mac);
    LSetDrawingMode(false, gList);
    c.v = (short)LAddRow(1, 32767, gList);
    LSetCell(mac, (short)strlen(mac), c, gList);
    gCount++;
}

static void Setting(void *user, const char *key, const char *value)
{
    (void)user;
    if (!strcmp(key, "restore-auto")) gAuto = strcmp(value, "0") != 0;
}

static void Buttons(DialogPtr d)
{
    Boolean one = Selected() >= 0;
    Enable(d, iSave, gAvailable);
    Enable(d, iBack, one);
    Enable(d, iDelete, one);
    Enable(d, iBackUp, gAvailable);
    Enable(d, iAuto, gAvailable);
}

static void Refresh(DialogPtr d)
{
    char asked[16] = "", id[64] = "";
    short kind; Handle h; Rect r;
    eb_conn *c;
    LDelRow(0, 0, gList);
    gCount = 0;
    gAvailable = 0;
    if (!(c = wm_conn(&gBridge)) ||
        wm_done(&gBridge, eb_restore_list(c, PointEach, NULL, asked, sizeof asked, id, sizeof id, &gAvailable)) != EB_OK) {
        SetText(d, iStatus, "EncoreOS's services are not answering.");
    } else if (!gAvailable) {
        SetText(d, iStatus, "EncoreOS is running from its stick. Restore points are for EncoreOS installed on this "
                "computer's disk.");
    } else {
        SetText(d, iStatus, gCount ? "Going back keeps the disk as it is now as a restore point, too, so it can be undone." :
                "There are no restore points yet.");
    }
    if ((c = wm_conn(&gBridge))) wm_done(&gBridge, eb_prefs_get(c, Setting, NULL));
    GetDialogItem(d, iAuto, &kind, &h, &r);
    SetControlValue((ControlHandle)h, gAuto);
    LSetDrawingMode(true, gList);
    Buttons(d);
    SetPort(d);
    GetDialogItem(d, iList, &kind, &h, &r);
    InvalRect(&r);
}

/* Asks the PC for something at the next start; says why not. */
static Boolean Ask(const char *what, const char *id)
{
    char why[256] = "";
    eb_conn *c = wm_conn(&gBridge);
    int r = c ? wm_done(&gBridge, eb_restore_ask(c, what, id)) : EB_ERR_TRANSPORT;
    if (r == EB_OK) return true;
    if (r == EB_ERR_HOST && c->message[0]) wc_utf8_to_mac(c->message, why, sizeof why);
    wm_alert(ModalApp, "This is not possible now.", why[0] ? why : "EncoreOS's services are not answering.", "OK", NULL);
    return false;
}

/* "name TAB read-only TAB removable TAB kind": the ones a backup can go on. */
static void DiskEach(void *u, const char *line)
{
    const char *p = strchr(line, '\t');
    size_t n = p ? (size_t)(p - line) : 0;
    int at = gDisks;
    (void)u;
    if (gDisks >= kMaxDisks || !n || n >= sizeof gDisk[0] || strlen(p) < 6) return;
    if (p[1] != '0' || (p[5] != 'u' && p[5] != 'p')) return;
    if (p[5] == 'u') {                              /* before the PC's own */
        memmove(gDisk[gUsb + 1], gDisk[gUsb], (size_t)(gDisks - gUsb) * sizeof gDisk[0]);
        at = gUsb++;
    }
    memcpy(gDisk[at], line, n);
    gDisk[at][n] = 0;
    gDisks++;
}

static pascal Boolean ChooseFilter(DialogPtr d, EventRecord *e, short *item)
{
    (void)d;
    if (sa_dialog_event(e, item, 2)) return true;
    if (e->what == keyDown) {
        char ch = (char)(e->message & charCodeMask);
        if (ch == '\r' || ch == 3) { *item = 1; return true; }
        if (ch == 0x1B || (ch == '.' && (e->modifiers & cmdKey))) { *item = 2; return true; }
    }
    return false;
}

/* The disk to back up to, USB disks first; -1: Cancel, or there is none. */
static int ChooseDisk(void)
{
    enum { iGo = 1, iCancel, iAsk, iWhat, iFirst };
    eb_conn *c = wm_conn(&gBridge);
    Handle items = NewHandle(2);
    ModalFilterUPP filter;
    DialogPtr d;
    Rect r, sc = (*GetMainDevice())->gdRect;
    short kind, hit, high, y = 40;
    Handle h;
    int i, chosen = 0;
    gDisks = gUsb = 0;
    if (!c || wm_done(&gBridge, eb_disks_pc(c, DiskEach, NULL)) != EB_OK) {
        wm_alert(ModalApp, "The PC's disks cannot be used now.", "Try again in a moment.", "OK", NULL);
        return -1;
    }
    if (!gDisks) {
        wm_alert(ModalApp, "Connect a USB disk first.", "A backup goes on another disk than the one EncoreOS is on. "
                 "When the disk is on the desktop, choose Back Up again.", "OK", NULL);
        return -1;
    }
    high = (short)(y + gDisks * 20 + 100);
    *(short *)*items = -1;
    wm_add_item(items, (short)(high - 32), 282, (short)(high - 12), 362, kBtn, "Restart");
    wm_add_item(items, (short)(high - 32), 190, (short)(high - 12), 270, kBtn, "Cancel");
    wm_add_item(items, 14, 16, 30, 362, kStat, "Back up Macintosh HD to:");
    wm_add_item(items, (short)(high - 92), 16, (short)(high - 42), 362, kStat, "Mac OS restarts for it. The backup can take a while; "
                "leave the disk connected until Mac OS is back.");
    for (i = 0; i < gDisks; i++, y += 20) {
        char mac[64];
        wc_utf8_to_mac(gDisk[i], mac, sizeof mac);
        wm_add_item(items, y, 28, (short)(y + 18), 362, kRadio, mac);
    }
    SetRect(&r, 0, 0, 378, high);
    OffsetRect(&r, (short)((sc.right - sc.left - 378) / 2), (short)(40 + (sc.bottom - sc.top - 40 - high) / 3));
    if (!(d = NewColorDialog(NULL, &r, "\p", false, 1, (WindowPtr)-1, false, 0, items))) return -1;
    SetThemeWindowBackground(d, kThemeBrushDialogBackgroundActive, false);
    SetDialogDefaultItem(d, iGo);
    SetDialogCancelItem(d, iCancel);
    GetDialogItem(d, iFirst, &kind, &h, &r);
    SetControlValue((ControlHandle)h, 1);
    ShowWindow(d);
    filter = NewModalFilterUPP(ChooseFilter);
    do {
        ModalDialog(filter, &hit);
        if (hit >= iFirst && hit < iFirst + gDisks) {
            GetDialogItem(d, (short)(iFirst + chosen), &kind, &h, &r);
            SetControlValue((ControlHandle)h, 0);
            chosen = hit - iFirst;
            GetDialogItem(d, hit, &kind, &h, &r);
            SetControlValue((ControlHandle)h, 1);
        }
    } while (hit != iGo && hit != iCancel && !gQuit);
    DisposeModalFilterUPP(filter);
    DisposeDialog(d);
    return hit == iGo ? chosen : -1;
}

static pascal Boolean Filter(DialogPtr d, EventRecord *e, short *item)
{
    short kind; Handle h; Rect r;
    if (sa_dialog_event(e, item, 99)) return true;
    if (e->what == keyDown) {
        char ch = (char)(e->message & charCodeMask);
        if (ch == 0x1B || ((ch == 'w' || ch == 'q' || ch == '.') && (e->modifiers & cmdKey))) { *item = 99; return true; }
    } else if (e->what == mouseDown) {
        Point p = e->where;
        SetPort(d);
        GlobalToLocal(&p);
        GetDialogItem(d, iList, &kind, &h, &r);
        if (PtInRect(p, &r)) {
            if (p.h >= r.right - 15) {
                LClick(p, e->modifiers, gList);
            } else {
                Cell c = { 0, 0 };
                short row = (short)((*gList)->visible.top + (p.v - r.top) / kRow);
                while (LGetSelect(true, &c, gList)) LSetSelect(false, c, gList);
                SetPt(&c, 0, row);
                if (row < gCount) LSetSelect(true, c, gList);
                Buttons(d);
            }
            DrawRows(d);
            *item = 0;
            return true;
        }
    }
    return false;
}

int main(void)
{
    Handle items = NewHandle(2), ih;
    DialogPtr d;
    short hit, kind, i;
    Rect r, view, bounds;
    Point cs;
    ModalFilterUPP filter;
    UserItemUPP draw;
    char text[300];
    eb_conn *c;

    sa_start("\pAbout Restore Points\311");
    *(short *)*items = -1;
    wm_add_item(items, 196, 380, 216, 480, kBtn, "Save Now...");
    wm_add_item(items, 196, 16, 216, 116, kBtn, "Go Back...");
    wm_add_item(items, 196, 128, 216, 228, kBtn, "Delete...");
    wm_add_item(items, 12, 16, 28, 480, kStat, "Macintosh HD can go back to how it was at one of these times:");
    wm_add_item(items, 34, 17, 178, 479, kUser, "");
    wm_add_item(items, 228, 14, 246, 480, kCheck, "Save one before each new version of EncoreOS");
    wm_add_item(items, 254, 16, 288, 480, kStat, "");
    wm_add_item(items, 196, 268, 216, 368, kBtn, "Back Up...");
    SetRect(&r, 0, 0, 496, 298);
    {
        Rect sc = (*GetMainDevice())->gdRect;
        OffsetRect(&r, (short)((sc.right - sc.left - 496) / 2), (short)(40 + (sc.bottom - sc.top - 40 - 298) / 3));
    }
    d = NewColorDialog(NULL, &r, "\pRestore Points", false, 5, (WindowPtr)-1, false, 0, items);
    SetThemeWindowBackground(d, kThemeBrushDialogBackgroundActive, false);
    SetPort(d);
    GetDialogItem(d, iList, &kind, &ih, &view);
    r = view;
    view.right -= 15;
    SetRect(&bounds, 0, 0, 1, 0);
    cs.h = (short)(view.right - view.left);
    cs.v = kRow;
    gList = LNew(&view, &bounds, cs, 0, d, true, false, false, true);
    if (!gList) return 0;
    (*gList)->selFlags = 0x80;
    draw = NewUserItemUPP(DrawListItem);
    SetDialogItem(d, iList, kind, (Handle)draw, &r);
    SetDialogDefaultItem(d, iSave);
    ShowWindow(d);
    Refresh(d);
    filter = NewModalFilterUPP(Filter);
    while (!gQuit) {
        ModalDialog(filter, &hit);
        i = (short)Selected();
        if (hit == 99) break;
        if (hit == iSave) {
            if (wm_alert(ModalApp, "Save a restore point of Macintosh HD?",
                         "Mac OS restarts for it, which takes a little longer than usual.", "Restart", "Cancel") &&
                Ask("make", "")) sa_restart();
        } else if (hit == iBackUp) {
            int disk = ChooseDisk();
            if (disk >= 0 && Ask("backup", gDisk[disk])) sa_restart();
        } else if (hit == iBack && i >= 0) {
            snprintf(text, sizeof text, "Go back to Macintosh HD of %s?", gWhen[i]);
            if (wm_alert(ModalApp, text, "Mac OS restarts with everything on the disk as it was then. "
                         "The disk as it is now becomes a restore point.", "Restart", "Cancel") &&
                Ask("back", gId[i])) sa_restart();
        } else if (hit == iDelete && i >= 0) {
            snprintf(text, sizeof text, strchr(gId[i], '/') ? "Delete the backup of %s?" : "Delete the restore point of %s?", gWhen[i]);
            if (wm_alert(ModalApp, text, "Macintosh HD itself is not touched.", "Delete", "Cancel") && (c = wm_conn(&gBridge))) {
                wm_done(&gBridge, eb_restore_remove(c, gId[i]));
                Refresh(d);
            }
        } else if (hit == iAuto) {
            const char *key = "restore-auto", *value;
            gAuto = !gAuto;
            value = gAuto ? "1" : "0";
            if ((c = wm_conn(&gBridge))) wm_done(&gBridge, eb_prefs_set(c, &key, &value, 1, NULL, NULL, NULL, NULL));
            GetDialogItem(d, iAuto, &kind, &ih, &r);
            SetControlValue((ControlHandle)ih, gAuto);
        }
    }
    return 0;
}
