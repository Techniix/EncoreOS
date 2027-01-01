/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * "Linux App Settings": what each Linux application may use.
 *
 *     +---------------------------------------+
 *     | Firefox ESR                           |
 *     | LibreOffice Writer                    |
 *     +---------------------------------------+
 *     [x] Use the network and the Internet
 *     [x] Open any document on Linux Home and the PC's disks
 *     [x] Play sound and use the microphone
 *     [x] Use cameras
 *     [x] Show notifications
 *     Changes apply when the application is next opened.  [Close]
 *
 * encored keeps it (appsettings.rs), and linux-run builds each
 * application's sandbox from it. A click counts at once, as in Mac OS's own
 * control panels.
 */
#include <Multiverse.h>
#include <string.h>

#include "getapps.h"

#define kMaxApps 128

enum { iClose = 1, iList, iFirstBox, iNote = iFirstBox + 5 };

static ListHandle gList;
static char gIds[kMaxApps][96];
static short gCount, gShown;
static uint32_t gAllowed;
static wm_bridge *gB;

static pascal void DrawList(DialogPtr d, short item)
{
    short kind;
    Handle h;
    Rect r;
    GetDialogItem(d, item, &kind, &h, &r);
    InsetRect(&r, -1, -1);
    FrameRect(&r);
    if (gList) LUpdate(d->visRgn, gList);
}

static void AddApp(void *user, const char *line)
{
    const char *tab = strchr(line, '\t');
    char mac[256];
    Cell c = { 0, 0 };
    (void)user;
    if (!tab || gCount >= kMaxApps || tab - line >= (long)sizeof gIds[0]) return;
    memcpy(gIds[gCount], line, (size_t)(tab - line));
    gIds[gCount][tab - line] = 0;
    wc_utf8_to_mac(tab + 1, mac, sizeof mac);
    c.v = (short)LAddRow(1, 32767, gList);
    LSetCell(mac, (short)strlen(mac), c, gList);
    gCount++;
}

static void Boxes(DialogPtr d, Boolean known)
{
    short i, kind;
    Handle h;
    Rect r;
    for (i = 0; i < 5; i++) {
        GetDialogItem(d, (short)(iFirstBox + i), &kind, &h, &r);
        SetControlValue((ControlHandle)h, known && (gAllowed >> i & 1));
        HiliteControl((ControlHandle)h, known ? 0 : 255);
    }
}

/* The chosen application's settings, if another was chosen */
static void Show(DialogPtr d)
{
    Cell c = { 0, 0 };
    eb_conn *conn;
    Boolean known;
    short now = LGetSelect(true, &c, gList) && c.v < gCount ? c.v : -1;
    if (now == gShown) return;
    gShown = now;
    known = now >= 0 && (conn = wm_conn(gB)) && wm_done(gB, eb_linux_app_settings(conn, gIds[now], &gAllowed)) == EB_OK;
    Boxes(d, known);
}

static pascal Boolean Filter(DialogPtr d, EventRecord *e, short *item)
{
    short kind;
    Handle h;
    Rect r;
    PaintUnder(e);
    if (e->what == keyDown || e->what == autoKey) {
        char ch = (char)(e->message & charCodeMask);
        if (ch == 0x0D || ch == 0x03 || ch == 0x1B || (ch == '.' && (e->modifiers & cmdKey))) { *item = iClose; return true; }
        if (ch == 0x1E || ch == 0x1F) {                     /* up, down */
            Cell c = { 0, 0 };
            short v = (short)(gShown + (ch == 0x1E ? -1 : 1));
            if (v >= 0 && v < gCount) {
                if (gShown >= 0) c.v = gShown, LSetSelect(false, c, gList);
                c.v = v;
                LSetSelect(true, c, gList);
                LAutoScroll(gList);
                Show(d);
            }
            *item = 0;
            return true;
        }
    } else if (e->what == mouseDown) {
        Point p = e->where;
        SetPort(d);
        GlobalToLocal(&p);
        GetDialogItem(d, iList, &kind, &h, &r);
        if (PtInRect(p, &r)) {
            LClick(p, e->modifiers, gList);
            Show(d);
            *item = 0;
            return true;
        }
    }
    return false;
}

void LinuxAppSettings(wm_bridge *b, const char *app)
{
    static const char *const text[] = {
        "Use the network and the Internet",
        "Open any document on Linux Home and the PC\325s disks",
        "Play sound and use the microphone",
        "Use cameras",
        "Show notifications",
    };
    Handle items = NewHandle(2), h;
    Rect r, view, bounds;
    Point cs = { 0, 0 };
    Cell c = { 0, 0 };
    ModalFilterUPP filter;
    UserItemUPP draw;
    DialogPtr d;
    eb_conn *conn;
    short i, hit, kind;
    gB = b;
    gCount = 0;
    gShown = -2;
    if (!items) return;
    *(short *)*items = -1;
    DlgAddItem(items, 300, 312, 320, 382, 4, "Close");
    DlgAddItem(items, 13, 17, 141, 381, 0 | 128, "");
    for (i = 0; i < 5; i++)
        DlgAddItem(items, (short)(152 + i * 22), 16, (short)(170 + i * 22), 382, 4 + 1, text[i]);
    DlgAddItem(items, 266, 16, 320, 300, 8 | 128, "Changes apply when the application is next opened. One that may not open any document has a folder of its own in Private on Linux Home.");
    SetRect(&r, 0, 0, 398, 332);
    {
        Rect sc = (*GetMainDevice())->gdRect;
        OffsetRect(&r, (short)((sc.right - sc.left - 398) / 2), (short)((sc.bottom - sc.top - 332) / 3));
    }
    d = NewDialog(NULL, &r, "\pLinux App Settings", false, 5 /* movableDBoxProc */, (WindowPtr)-1, false, 0, items);
    if (!d) return;
    SetPort(d);
    TextFont(1);
    TextSize(10);
    GetDialogItem(d, iList, &kind, &h, &view);
    r = view;
    view.right -= 15;
    SetRect(&bounds, 0, 0, 1, 0);
    cs.h = (short)(view.right - view.left);
    cs.v = 16;
    gList = LNew(&view, &bounds, cs, 0, d, false, false, false, true);
    if (!gList) { DisposeDialog(d); return; }
    (*gList)->selFlags = 0x80;                                /* lOnlyOne */
    draw = NewUserItemUPP(DrawList);
    SetDialogItem(d, iList, kind, (Handle)draw, &r);
    SetDialogDefaultItem(d, iClose);
    if (!(conn = wm_conn(b)) || wm_done(b, eb_linux_apps(conn, AddApp, NULL)) != EB_OK)
        DlgSetText(d, iNote, "EncoreOS is not answering.");
    for (i = 0; i < gCount; i++) if (!strcmp(gIds[i], app)) c.v = i;
    if (gCount) LSetSelect(true, c, gList);
    LSetDrawingMode(true, gList);
    Show(d);
    ShowWindow(d);
    LAutoScroll(gList);
    filter = NewModalFilterUPP(Filter);
    for (;;) {
        ModalDialog(filter, &hit);
        if (hit == iClose) break;
        if (hit >= iFirstBox && hit < iFirstBox + 5 && gShown >= 0) {
            uint32_t was = gAllowed;
            gAllowed ^= 1UL << (hit - iFirstBox);
            if (!(conn = wm_conn(b)) || wm_done(b, eb_linux_set_app_settings(conn, gIds[gShown], gAllowed)) != EB_OK) {
                gAllowed = was;
                SysBeep(1);
            }
            Boxes(d, true);
        }
    }
    LDispose(gList);
    gList = NULL;
    DisposeDialog(d);
    DisposeRoutineDescriptor((UniversalProcPtr)filter);
    DisposeRoutineDescriptor((UniversalProcPtr)draw);
}
