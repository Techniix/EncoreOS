/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Real Hardware: devices of this PC that Mac OS 9 has to itself (owner
 * request 2026-12-24): serial ports and adapters as the modem or printer
 * port, CD and DVD drives and other SCSI devices, and USB devices and PCI
 * cards that Mac OS 9 has drivers for. encored (realhw.rs) lists them, remembers what
 * was chosen and has macrt take them, at once and whenever they are
 * plugged in.
 */
#include "sysapp.h"

#include <stdio.h>
#include <string.h>

enum { kBtn = 4, kRadio = 6, kStat = 8 | 128, kUser = 0 | 128 };
enum { iDone = 1, iListLabel, iList, iUsedBy, iPC, iFirst, iSecond, iNote, iFoot, iIdle = 99 };
enum { kMax = 24 };

typedef struct { char key[120], name[84], kind[12], use[12], state[120]; } Dev;

static Dev gDev[kMax], gNew[kMax];
static short gCount, gNewCount, gSel;
static ListHandle gList;
static unsigned long gNext;
static Boolean gDown;           /* encored does not answer */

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

static Dev *Sel(void) { return gSel < gCount ? &gDev[gSel] : NULL; }
static Boolean Serial(const Dev *v) { return !strcmp(v->kind, "serial"); }
static Boolean Modem(const Dev *v) { return !strcmp(v->key, "serial:internet-modem"); }
static Boolean Card(const Dev *v) { return !strcmp(v->kind, "pci"); }
static Boolean Drive(const Dev *v) { return !strcmp(v->kind, "disc"); }

static void Radio(DialogPtr d, short item, const unsigned char *title, Boolean on, Boolean can, Boolean shown)
{
    Rect r;
    ControlHandle c = (ControlHandle)Item(d, item, &r);
    Str255 now;
    GetControlTitle(c, now);
    if (memcmp(now, title, (size_t)title[0] + 1)) SetControlTitle(c, title);
    SetControlValue(c, on);
    if ((*c)->contrlHilite != (can ? 0 : 255)) HiliteControl(c, can ? 0 : 255);
    if (shown && !(*c)->contrlVis) ShowControl(c);
    if (!shown && (*c)->contrlVis) HideControl(c);
}

static void ShowSel(DialogPtr d)
{
    Dev *v = Sel();
    Boolean ser = !v || Serial(v);
    char t[250], why[120];
    Radio(d, iPC, "\pThis PC", !v || !strcmp(v->use, "none"), v != NULL, true);
    Radio(d, iFirst, ser ? "\pModem port" : "\pMac OS", v && (!strcmp(v->use, "modem") || !strcmp(v->use, "mac")), v != NULL, true);
    Radio(d, iSecond, "\pPrinter port", v && !strcmp(v->use, "printer"), v != NULL, ser);
    if (gDown) strcpy(t, "EncoreOS\325s services are not answering.");
    else if (!v) strcpy(t, "No serial port and no USB device that Mac OS could use is connected. Plug one in and it appears here.");
    else if (!strcmp(v->state, "absent")) strcpy(t, "Not plugged in. Mac OS gets it when it is.");
    else if (!strcmp(v->state, "waiting")) strcpy(t, "Mac OS gets it in a moment.");
    else if (!strcmp(v->state, "restart-pc"))
        strcpy(t, "Mac OS gets this card when this PC has been restarted. If the PC does not start with the setting that cards need, the next start leaves it out.");
    else if (!strcmp(v->state, "restart"))
        strcpy(t, !strcmp(v->use, "mac") ? "Mac OS gets this card when it starts again. Its software from the maker must be installed in Mac OS."
                                         : "This PC gets the card back when Mac OS starts again.");
    else if (!strcmp(v->state, "on") && Card(v))
        strcpy(t, "Mac OS has this card. Linux applications cannot use it meanwhile.");
    else if (!strcmp(v->state, "on"))
        strcpy(t, Modem(v) ? "Dial a bulletin board\325s address (ATDTbbs.example.com), or the IP address of another EncoreOS PC. Calls to this PC ring while a program has the port open." :
                  Drive(v) ? "Discs put into it appear on the desktop, and programs that burn discs find it as a USB drive." :
                  !strcmp(v->kind, "scsi") ? "Mac OS sees it as a USB device that takes SCSI commands. Its program may need to be told so." :
                  ser ? "Programs in Mac OS find it at this port. Linux applications cannot use it meanwhile."
                      : "It is connected to Mac OS, which needs a driver for it from its maker. Linux applications cannot use it meanwhile.");
    else if (v->state[0]) {
        wc_utf8_to_mac(v->state, why, sizeof why);
        snprintf(t, sizeof t, Card(v) ? "%s" : "Mac OS could not have it: %s", why);
    } else
        strcpy(t, Modem(v) ? "A Hayes modem that calls over the Internet: bulletin boards, and games and programs that play or connect by modem." :
                  Drive(v) ? "Mac OS does not see the discs in it." :
                  !strcmp(v->kind, "scsi") ? "Give it to Mac OS to use it with a program there." :
                  ser ? "For modems, printers, organizers and other devices with a serial cable, as if they were on a Mac\325s own port."
                      : "Give it to Mac OS if you have its Mac OS 9 driver. As long as this PC has it, Linux applications can use it.");
    SetText(d, iNote, t);
}

/* one tab-separated line of hardware.list */
static void Each(void *u, const char *line)
{
    static const struct { size_t at, cap; } f[] = {
#define F(m) { offsetof(Dev, m), sizeof ((Dev *)0)->m }
        F(key), F(name), F(kind), F(use), F(state)
#undef F
    };
    Dev *v = &gNew[gNewCount];
    size_t i;
    (void)u;
    if (gNewCount >= kMax) return;
    memset(v, 0, sizeof *v);
    for (i = 0; i < sizeof f / sizeof f[0]; i++) {
        const char *tab = strchr(line, '\t');
        size_t n = tab ? (size_t)(tab - line) : strlen(line);
        if (n >= f[i].cap) n = f[i].cap - 1;
        memcpy((char *)v + f[i].at, line, n);
        if (!tab) break;
        line = tab + 1;
    }
    gNewCount++;
}

static void Row(const Dev *v, char *mac, size_t cap)
{
    char name[84];
    const char *use = !strcmp(v->use, "modem") ? "modem port" : !strcmp(v->use, "printer") ? "printer port" :
                      !strcmp(v->use, "mac") ? "Mac OS" : "";
    wc_utf8_to_mac(v->name, name, sizeof name);
    if (use[0] && strlen(name) > 36) strcpy(name + 35, "\311");       /* room for who has it */
    if (use[0]) snprintf(mac, cap, "%s \320 %s%s", name, use, !strcmp(v->state, "absent") ? ", not plugged in" :
                          v->state[0] && strcmp(v->state, "on") && strcmp(v->state, "waiting") ?
                          strncmp(v->state, "restart", 7) ? ", did not work" : " after a restart" : "");
    else snprintf(mac, cap, "%s", name);
}

/* Ask the PC again; keep the choice in the list. */
static void Refresh(DialogPtr d, Boolean force)
{
    eb_conn *c;
    char key[120] = "", row[160];
    short i;
    Cell cell = { 0, 0 };
    Boolean was = gDown;
    gNext = TickCount() + 2 * 60;
    gNewCount = 0;
    gDown = !(c = wm_conn(&gBridge)) || wm_done(&gBridge, eb_hardware_list(c, Each, NULL)) != EB_OK;
    if (gDown) gNewCount = 0;
    if (!force && was == gDown && gNewCount == gCount && !memcmp(gNew, gDev, sizeof gDev[0] * (size_t)gCount)) return;
    if (Sel()) strcpy(key, Sel()->key);
    memcpy(gDev, gNew, sizeof gDev[0] * (size_t)gNewCount);
    gCount = gNewCount;
    gSel = 0;
    for (i = 0; i < gCount; i++) if (!strcmp(gDev[i].key, key)) gSel = i;
    SetPort(d);
    LSetDrawingMode(false, gList);
    LDelRow(0, 0, gList);
    if (gCount) LAddRow(gCount, 0, gList);
    for (i = 0; i < gCount; i++) {
        cell.v = i;
        Row(&gDev[i], row, sizeof row);
        LSetCell(row, (short)strlen(row), cell, gList);
    }
    cell.v = gSel;
    if (gCount) LSetSelect(true, cell, gList);
    LAutoScroll(gList);
    LSetDrawingMode(true, gList);
    {
        Rect r;
        Item(d, iList, &r);
        InvalRect(&r);
    }
    ShowSel(d);
}

static void Choose(DialogPtr d, const char *use)
{
    Dev *v = Sel();
    eb_conn *c;
    char why[256];
    short i;
    if (!v || !strcmp(v->use, use)) return;
    for (i = 0; i < gCount; i++)
        if (i != gSel && Serial(v) && strcmp(use, "none") && !strcmp(gDev[i].use, use)) {
            char name[84], q[160];
            wc_utf8_to_mac(gDev[i].name, name, sizeof name);
            snprintf(q, sizeof q, "The %s is used by \322%s\323.", !strcmp(use, "modem") ? "modem port" : "printer port", name);
            if (!wm_alert(ModalApp, q, "A port has one device. The other one goes back to this PC.", "Replace", "Cancel")) return;
        }
    SetCursor(*GetCursor(watchCursor));
    if (!(c = wm_conn(&gBridge)) || wm_done(&gBridge, eb_hardware_choose(c, v->key, use)) != EB_OK) {
        InitCursor();
        wc_utf8_to_mac(c && c->message[0] ? c->message : "EncoreOS\342\200\231s services are not answering.", why, sizeof why);
        wm_alert(ModalApp, "The device was not changed.", why, "OK", NULL);
    }
    InitCursor();
    Refresh(d, true);
}

static pascal void DrawList(DialogPtr d, short item)
{
    Rect r;
    Item(d, item, &r);
    InsetRect(&r, -1, -1);
    FrameRect(&r);
    r = (*gList)->rView;
    EraseRect(&r);          /* below the last row, too */
    LUpdate(d->visRgn, gList);
}

static pascal Boolean Filter(DialogPtr d, EventRecord *e, short *item)
{
    Rect r;
    if (sa_dialog_event(e, item, iDone)) return true;
    if (e->what == keyDown) {
        char ch = (char)(e->message & charCodeMask);
        if (ch == 0x0D || ch == 0x03 || ch == 0x1B || ((ch == 'w' || ch == 'q' || ch == '.') && (e->modifiers & cmdKey))) {
            *item = iDone;
            return true;
        }
    } else if (e->what == mouseDown) {
        Point p = e->where;
        SetPort(d);
        GlobalToLocal(&p);
        Item(d, iList, &r);
        if (PtInRect(p, &r)) { LClick(p, e->modifiers, gList); *item = iList; return true; }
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
    short hit;
    Rect r, view, bounds;
    Point cs;
    ModalFilterUPP filter;
    UserItemUPP draw;

    sa_start("\pAbout Real Hardware\311");
    *(short *)*items = -1;
    wm_add_item(items, 286, 330, 306, 400, kBtn, "Done");
    wm_add_item(items, 12, 16, 28, 400, kStat, "Devices of this PC that Mac OS can use directly:");
    wm_add_item(items, 33, 17, 145, 399, kUser, "");
    wm_add_item(items, 158, 16, 174, 80, kStat, "Used by:");
    wm_add_item(items, 157, 84, 175, 172, kRadio, "This PC");
    wm_add_item(items, 157, 176, 175, 284, kRadio, "Modem port");
    wm_add_item(items, 157, 288, 175, 400, kRadio, "Printer port");
    wm_add_item(items, 184, 16, 232, 400, kStat, "");
    wm_add_item(items, 240, 16, 274, 400, kStat,
                "Keyboards, mice, disks and network adapters stay with this PC; Mac OS uses them already.");
    SetRect(&r, 0, 0, 416, 318);
    {
        Rect sc = (*GetMainDevice())->gdRect;
        OffsetRect(&r, (short)((sc.right - sc.left - 416) / 2), (short)(40 + (sc.bottom - sc.top - 40 - 318) / 3));
    }
    d = NewDialog(NULL, &r, "\pReal Hardware", false, 5, (WindowPtr)-1, false, 0, items);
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
    SetDialogDefaultItem(d, iDone);
    Refresh(d, true);
    ShowWindow(d);
    filter = NewModalFilterUPP(Filter);
    while (!gQuit) {
        ModalDialog(filter, &hit);
        if (hit == iDone) break;
        if (hit == iIdle) {
            Refresh(d, false);
        } else if (hit == iList) {
            Cell c = { 0, 0 };
            if (!LGetSelect(true, &c, gList) || c.v >= gCount) { c.v = gSel; if (gCount) LSetSelect(true, c, gList); }
            else if (c.v != gSel) { gSel = c.v; ShowSel(d); }
        } else if (hit == iPC) {
            Choose(d, "none");
        } else if (hit == iFirst && Sel()) {
            Choose(d, Serial(Sel()) ? "modem" : "mac");
        } else if (hit == iSecond) {
            Choose(d, "printer");
        }
    }
    return 0;
}
