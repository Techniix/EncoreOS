/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Backstage: every part of the real PC behind this Mac (planned in
 * docs/design/system-apps.md). Apple System Profiler shows the Mac that
 * Mac OS believes in; this shows the PC, each part with its Linux driver
 * and what the kernel said about it.
 *
 *   +-----------------------------------------------+
 *   | Overview   |  MediaTek MT7922 - no driver      |
 *   | Processor  |  Realtek RTL8125                  |
 *   | Memory     |-----------------------------------|
 *   | Graphics   |        Kind  Wi-Fi               ^|
 *   | ...        |      Driver  mt7921e             v|
 *   +-----------------------------------------------+
 *
 * encored gives one group at a time (system.backstage). Nothing is changed.
 */
#include "sysapp.h"
#include "../wifi/core/greydialog.h"

#include <stdio.h>
#include <string.h>

enum { W = 606, H = 402, kLeft = 138, kTop = 128 };
enum { kGroups = 16, kParts = 400, kPool = 98304, kLabelW = 132 };
enum { kCopyPart = 4, kCopyAll = 8, kRefresh = 9 };    /* Edit menu */

typedef struct { char *pool; long used; long part[kParts]; short parts; } Data;

static WindowPtr gWin;
static ListHandle gGroupList, gPartList;
static ControlHandle gBar;
static Rect gGroupBox, gPartBox, gText;
static char gGroup[kGroups][32];
static short gGroups, gAt;
static Data gNow, gNew;
static Boolean gDown;
static unsigned long gNext;
static MenuHandle gEdit;

/* --- what encored said ---------------------------------------------- */

static void AddGroup(void *user, const char *item)
{
    (void)user;
    if (gGroups < kGroups) wc_utf8_to_mac(item, gGroup[gGroups++], sizeof gGroup[0]);
}

static void AddLine(void *user, const char *item)
{
    Data *d = (Data *)user;
    long room = kPool - d->used - 1;            /* an empty line ends it all */
    if (room < 2 || (item[0] == '*' && d->parts >= kParts) || (item[0] != '*' && !d->parts)) return;
    if (item[0] == '*') d->part[d->parts++] = d->used;
    sa_utf8_fields(item, d->pool + d->used, (size_t)(room > 400 ? 400 : room));
    d->used += (long)strlen(d->pool + d->used) + 1;
    d->pool[d->used] = 0;
}

static Boolean Ask(Data *d, short group)
{
    eb_conn *c = wm_conn(&gBridge);
    d->used = d->parts = 0;
    d->pool[0] = 0;
    gGroups = 0;
    return c && wm_done(&gBridge, eb_system_backstage(c, (uint32_t)group, AddGroup, NULL, AddLine, d)) == EB_OK;
}

/* name and state of a part; the state's ! is taken off and told by *trouble */
static void Title(const Data *d, short i, char *name, char *state, Boolean *trouble)
{
    const char *s = d->pool + d->part[i] + 1, *tab = strchr(s, '\t');
    size_t n = tab ? (size_t)(tab - s) : strlen(s);
    *trouble = tab && tab[1] == '!';
    if (n > 200) n = 200;
    memcpy(name, s, n);
    name[n] = 0;
    snprintf(state, 100, "%s", tab ? tab + 1 + *trouble : "");
}

/* --- drawing -------------------------------------------------------- */

static void Font(void)
{
    TextFont(applFont);         /* Geneva */
    TextSize(10);
    TextFace(normal);
}

static short Chosen(ListHandle l)
{
    Cell c = { 0, 0 };
    return LGetSelect(true, &c, l) ? c.v : -1;
}

/* The chosen part's details in gText, moved up by the scroll bar's value;
   returns how high all of them are. */
static short Details(Boolean draw)
{
    short i = Chosen(gPartList), y = (short)(gText.top + 6 - GetControlValue(gBar)), from = y, h;
    RgnHandle clip = NewRgn();
    wm_plain p;
    Rect r = gText, none = { 0, 0, 0, 0 };
    GetPort(&p.port);
    SetPort(gWin);
    GetThemeDrawingState(&p.state);
    NormalizeThemeDrawingState();
    Font();
    GetClip(clip);
    ClipRect(draw ? &r : &none);
    if (draw) EraseRect(&r);
    if (gDown || i < 0 || i >= gNow.parts) {
        SetRect(&r, (short)(r.left + 12), (short)(r.top + 10), (short)(r.right - 12), r.bottom);
        sa_para(gDown ? "EncoreOS\325s services are not answering." : gNow.parts ? "" : "This PC has nothing of this kind.", &r, 13);
    } else {
        const char *s = gNow.pool + gNow.part[i];
        for (s += strlen(s) + 1; *s && *s != '*'; s += strlen(s) + 1) {
            const char *tab = strchr(s, '\t');
            char label[40];
            size_t n = tab ? (size_t)(tab - s) : 0;
            if (!tab || n >= sizeof label) continue;
            memcpy(label, s, n);
            label[n] = 0;
            TextFace(bold);
            MoveTo((short)(gText.left + kLabelW - sa_width(label)), (short)(y + 10));
            sa_draw(label);
            TextFace(normal);
            SetRect(&r, (short)(gText.left + kLabelW + 10), y, (short)(gText.right - 8), 32000);
            h = sa_para(tab + 1, &r, 13);
            y += h > 0 ? h + 2 : 15;
        }
    }
    SetClip(clip);
    DisposeRgn(clip);
    SetThemeDrawingState(p.state, true);
    SetPort(p.port);
    return (short)(y - from + 12);
}

static void Fit(void)
{
    short max = (short)(Details(false) - (gText.bottom - gText.top));
    SetControlMaximum(gBar, max > 0 ? max : 0);
}

static void ShowDetails(void)
{
    SetControlValue(gBar, 0);
    Fit();
    Details(true);
}

static void Frame(const Rect *of)
{
    Rect r = *of;
    InsetRect(&r, -1, -1);
    FrameRect(&r);
}

static void Draw(void)
{
    SetPort(gWin);
    EraseRect(&gWin->portRect);
    Frame(&gGroupBox);
    Frame(&gPartBox);
    Frame(&gText);
    LUpdate(gWin->visRgn, gGroupList);
    LUpdate(gWin->visRgn, gPartList);
    DrawControls(gWin);
    Details(true);
}

static void Row(ListHandle l, short row, const char *mac)
{
    Cell c;
    c.h = 0;
    c.v = row;
    LSetCell(mac, (short)strlen(mac), c, l);
}

static void Select(ListHandle l, short row)
{
    Cell c = { 0, 0 };
    short old = Chosen(l);
    if (old == row) return;
    if (old >= 0) { c.v = old; LSetSelect(false, c, l); }
    c.v = row;
    LSetSelect(true, c, l);
    LAutoScroll(l);
}

/* Takes the group's parts from encored; keeps the chosen one by its place.
   quiet: nothing is drawn when nothing changed. */
static void Load(Boolean quiet)
{
    short i, sel = quiet ? Chosen(gPartList) : 0, top;
    Boolean first = !gGroups, down, same;
    Data swap;
    SetPort(gWin);
    Font();
    if (!quiet) SetCursor(*GetCursor(watchCursor));
    down = !Ask(&gNew, gAt);
    InitCursor();
    gNext = TickCount() + 240;
    same = quiet && down == gDown && gNew.used == gNow.used && !memcmp(gNew.pool, gNow.pool, (size_t)gNew.used);
    gDown = down;
    if (same) return;
    swap = gNow;
    gNow = gNew;
    gNew = swap;
    if (first && gGroups) {
        LSetDrawingMode(false, gGroupList);
        LAddRow(gGroups, 0, gGroupList);
        for (i = 0; i < gGroups; i++) Row(gGroupList, i, gGroup[i]);
        LSetDrawingMode(true, gGroupList);
        Select(gGroupList, gAt);
        LUpdate(gWin->visRgn, gGroupList);
    }
    LSetDrawingMode(false, gPartList);
    i = (**gPartList).dataBounds.bottom;
    if (i != gNow.parts) {
        LDelRow(0, 0, gPartList);
        if (gNow.parts) LAddRow(gNow.parts, 0, gPartList);
    }
    for (i = 0; i < gNow.parts; i++) {
        char name[204], state[100], t[300];
        Boolean trouble;
        Title(&gNow, i, name, state, &trouble);
        if (trouble) snprintf(t, sizeof t, "\245 %s \320 %s", name, state);
        else snprintf(t, sizeof t, state[0] ? "%s \320 %s" : "%s", name, state);
        Row(gPartList, i, t);
    }
    if (sel >= gNow.parts) sel = (short)(gNow.parts - 1);
    LSetDrawingMode(true, gPartList);
    if (sel >= 0) Select(gPartList, sel);
    LUpdate(gWin->visRgn, gPartList);
    top = GetControlValue(gBar);
    Fit();
    SetControlValue(gBar, quiet ? top : 0);
    Details(true);
}

/* Groups whose readings change by themselves are asked again. */
static Boolean Moves(short group)
{
    static const char *const word[] = { "Processor", "Memory", "Network", "USB", "Power", "Sensors" };
    short i;
    for (i = 0; i < 6; i++) if (group < gGroups && !strcmp(gGroup[group], word[i])) return true;
    return false;
}

/* --- copying -------------------------------------------------------- */

static void Put(Handle h, const char *s)
{
    PtrAndHand((Ptr)s, h, (long)strlen(s));
}

static void PutPart(Handle h, const Data *d, short i)
{
    char name[204], state[100];
    Boolean trouble;
    const char *s = d->pool + d->part[i];
    Title(d, i, name, state, &trouble);
    Put(h, name);
    if (state[0]) { Put(h, " \320 "); Put(h, state); }
    Put(h, "\r");
    for (s += strlen(s) + 1; *s && *s != '*'; s += strlen(s) + 1) {
        const char *tab = strchr(s, '\t');
        if (!tab) continue;
        Put(h, "    ");
        PtrAndHand((Ptr)s, h, (long)(tab - s));
        Put(h, ": ");
        Put(h, tab + 1);
        Put(h, "\r");
    }
}

static void Copy(Boolean all)
{
    Handle h = NewHandle(0);
    short g, i, groups = gGroups;
    if (!h) return;
    if (!all) {
        i = Chosen(gPartList);
        if (i >= 0 && i < gNow.parts) PutPart(h, &gNow, i);
    } else {
        SetCursor(*GetCursor(watchCursor));
        for (g = 0; g < groups && Ask(&gNew, g); g++) {
            Put(h, g ? "\r===== " : "===== ");
            Put(h, gGroup[g]);
            Put(h, " =====\r");
            for (i = 0; i < gNew.parts; i++) PutPart(h, &gNew, i);
        }
        gGroups = groups;
        InitCursor();
    }
    if (GetHandleSize(h) > 0 && MemError() == noErr) {
        ZeroScrap();
        HLock(h);
        PutScrap(GetHandleSize(h), 'TEXT', *h);
    } else SysBeep(10);
    DisposeHandle(h);
}

/* --- events --------------------------------------------------------- */

static pascal void Scroll(ControlHandle c, short part)
{
    short page = (short)(gText.bottom - gText.top - 26), old = GetControlValue(c), by = 0;
    if (part == inUpButton) by = -13;
    else if (part == inDownButton) by = 13;
    else if (part == inPageUp) by = (short)-page;
    else if (part == inPageDown) by = page;
    if (!by) return;
    SetControlValue(c, (short)(old + by));
    if (GetControlValue(c) != old) Details(true);
}

static void Click(EventRecord *ev)
{
    static ControlActionUPP scroll;
    Point p = ev->where;
    ControlHandle c;
    short part, was;
    SetPort(gWin);
    Font();
    GlobalToLocal(&p);
    if (!scroll) scroll = NewControlActionUPP(Scroll);
    if (PtInRect(p, &gText)) return;
    if ((part = FindControl(p, gWin, &c)) && c == gBar) {
        if (part == inThumb) {
            TrackControl(c, p, NULL);
            Details(true);
        } else TrackControl(c, p, scroll);
        return;
    }
    if (p.h < kLeft + 8) {
        was = gAt;
        LClick(p, ev->modifiers, gGroupList);
        if (Chosen(gGroupList) >= 0) gAt = Chosen(gGroupList);
        else Select(gGroupList, gAt);
        if (gAt != was) Load(false);
    } else {
        was = Chosen(gPartList);
        LClick(p, ev->modifiers, gPartList);
        if (Chosen(gPartList) < 0 && was >= 0) Select(gPartList, was);
        if (Chosen(gPartList) != was) ShowDetails();
    }
}

static void Key(char ch, Boolean option)
{
    short i;
    SetPort(gWin);
    Font();
    if (ch != 0x1E && ch != 0x1F) return;                   /* up, down */
    if (option) {                                           /* the groups */
        i = (short)(gAt + (ch == 0x1E ? -1 : 1));
        if (i < 0 || i >= gGroups) return;
        gAt = i;
        Select(gGroupList, i);
        Load(false);
    } else {
        i = (short)(Chosen(gPartList) + (ch == 0x1E ? -1 : 1));
        if (i < 0 || i >= gNow.parts) return;
        Select(gPartList, i);
        ShowDetails();
    }
}

static void ModalApp(ModalFilterUPP f, short *item) { ModalDialog(f, item); }

static void Menu(long choice)
{
    if ((short)(choice >> 16) == kEditMenu) {
        short item = (short)(choice & 0xFFFF);
        if (item == kCopyPart) Copy(false);
        else if (item == kCopyAll) Copy(true);
        else if (item == kRefresh) Load(false);
        HiliteMenu(0);
        return;
    }
    if (sa_menu(choice, gWin))
        wm_alert(ModalApp, "Backstage shows the real PC behind this Mac.",
                 "Apple System Profiler shows the Mac that Mac OS sees. Backstage changes nothing.", "OK", NULL);
}

static ListHandle List(const Rect *box)
{
    Rect r = *box, data = { 0, 0, 0, 1 };
    Point cell = { 15, 0 };
    ListHandle l;
    r.right -= 15;
    cell.h = (short)(r.right - r.left);
    l = LNew(&r, &data, cell, 0, gWin, true, false, false, true);
    if (l) (*l)->selFlags = (char)lOnlyOne;
    return l;
}

int main(void)
{
    EventRecord ev;
    Rect r, sc;
    sa_start("\pAbout Backstage\311");
    gEdit = GetMenuHandle(kEditMenu);
    EnableItem(gEdit, kCopyPart);
    AppendMenu(gEdit, "\p(-;Copy Everything;Read Again/R");
    gNow.pool = NewPtrClear(kPool);
    gNew.pool = NewPtrClear(kPool);
    if (!gNow.pool || !gNew.pool) { SysBeep(10); return 1; }
    sc = qd.screenBits.bounds;
    SetRect(&r, 0, 0, W, H);
    OffsetRect(&r, (short)((sc.right - W) / 2), (short)(42 + (sc.bottom - 42 - H) / 3));
    gWin = NewCWindow(NULL, &r, "\pBackstage", false, noGrowDocProc, (WindowPtr)-1, true, 0);
    SetPort(gWin);
    SetThemeWindowBackground(gWin, kThemeBrushDialogBackgroundActive, false);
    Font();
    SetRect(&gGroupBox, 12, 12, kLeft, H - 12);
    SetRect(&gPartBox, kLeft + 12, 12, W - 12, kTop);
    SetRect(&gText, kLeft + 12, kTop + 12, W - 27, H - 12);
    gGroupList = List(&gGroupBox);
    gPartList = List(&gPartBox);
    SetRect(&r, W - 27, kTop + 11, W - 11, H - 11);
    gBar = NewControl(gWin, &r, "\p", true, 0, 0, 0, 16 /* scrollBarProc */, 0);
    if (!gGroupList || !gPartList || !gBar) { SysBeep(10); return 1; }
    ShowWindow(gWin);
    Load(false);
    while (!gQuit) {
        if (!WaitNextEvent(everyEvent, &ev, 30, NULL)) {
            if (TickCount() > gNext && FrontWindow() == gWin && (gDown || !gGroups || Moves(gAt))) Load(gGroups != 0);
            continue;
        }
        switch (ev.what) {
        case updateEvt:
            BeginUpdate((WindowPtr)ev.message);
            if ((WindowPtr)ev.message == gWin) Draw();
            EndUpdate((WindowPtr)ev.message);
            break;
        case activateEvt:
            LActivate((ev.modifiers & activeFlag) != 0, gGroupList);
            LActivate((ev.modifiers & activeFlag) != 0, gPartList);
            HiliteControl(gBar, ev.modifiers & activeFlag ? 0 : 255);
            break;
        case mouseDown: {
            WindowPtr w;
            if (FindWindow(ev.where, &w) == inMenuBar) Menu(MenuSelect(ev.where));
            else if (sa_mouse(&ev, gWin)) Click(&ev);
            break;
        }
        case keyDown:
        case autoKey:
            if (ev.modifiers & cmdKey) Menu(MenuKey((char)(ev.message & charCodeMask)));
            else Key((char)(ev.message & charCodeMask), (ev.modifiers & optionKey) != 0);
            break;
        case kHighLevelEvent:
            AEProcessAppleEvent(&ev);
            break;
        }
    }
    return 0;
}
