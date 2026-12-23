/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "sysapp.h"

#include <stdio.h>
#include <string.h>

wm_bridge gBridge;
Boolean gQuit;

Boolean sa_dialog_event(EventRecord *e, short *item, short quitItem)
{
    if (e->what == kHighLevelEvent) AEProcessAppleEvent(e);
    if (gQuit) { *item = quitItem; return true; }
    return false;
}
static uint8_t gBuf[65536];

static pascal OSErr QuitEvent(const AppleEvent *e, AppleEvent *r, long ref)
{
    (void)e; (void)r; (void)ref;
    gQuit = true;
    return noErr;
}

void sa_start(const unsigned char *aboutItem)
{
    MenuHandle apple, file, edit;
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    RegisterAppearanceClient();
    apple = NewMenu(kAppleMenu, "\p\x14");
    AppendMenu(apple, aboutItem);
    AppendResMenu(apple, 'DRVR');
    file = NewMenu(kFileMenu, "\pFile");
    AppendMenu(file, "\pClose/W;Quit/Q");
    edit = NewMenu(kEditMenu, "\pEdit");
    AppendMenu(edit, "\p(Undo/Z;(-;(Cut/X;(Copy/C;(Paste/V;(Clear");
    InsertMenu(apple, 0);
    InsertMenu(file, 0);
    InsertMenu(edit, 0);
    DrawMenuBar();
    AEInstallEventHandler(kCoreEventClass, kAEQuitApplication, NewAEEventHandlerUPP(QuitEvent), 0, false);
    wm_bridge_init(&gBridge, gBuf, sizeof gBuf);
}

Boolean sa_menu(long choice, WindowPtr win)
{
    short menu = (short)(choice >> 16), item = (short)(choice & 0xFFFF);
    Boolean mine = false;
    if (menu == kAppleMenu) {
        if (item == 1) mine = true;
        else {
            Str255 name;
            GetMenuItemText(GetMenuHandle(kAppleMenu), item, name);
            OpenDeskAcc(name);
        }
    } else if (menu == kFileMenu) {
        if (item == 1 && win) gQuit = true;     /* one window: closing it quits */
        if (item == 2) gQuit = true;
    }
    HiliteMenu(0);
    return mine;
}

Boolean sa_mouse(EventRecord *ev, WindowPtr win)
{
    WindowPtr w;
    short part = FindWindow(ev->where, &w);
    switch (part) {
    case inMenuBar:
        sa_menu(MenuSelect(ev->where), win);
        break;
    case inSysWindow:
        SystemClick(ev, w);
        break;
    case inDrag:
        DragWindow(w, ev->where, &(*GetGrayRgn())->rgnBBox);
        break;
    case inGoAway:
        if (TrackGoAway(w, ev->where)) gQuit = true;
        break;
    case inContent:
        if (w != FrontWindow()) SelectWindow(w);
        else return w == win;
        break;
    }
    return false;
}

void sa_draw(const char *s)
{
    DrawText((Ptr)s, 0, (short)strlen(s));
}

short sa_width(const char *s)
{
    return TextWidth((Ptr)s, 0, (short)strlen(s));
}

void sa_draw_utf8(const char *s)
{
    char mac[512];
    wc_utf8_to_mac(s, mac, sizeof mac);
    sa_draw(mac);
}

short sa_para(const char *s, const Rect *r, short lh)
{
    short y = r->top, w = (short)(r->right - r->left);
    const char *p = s;
    FontInfo fi;
    GetFontInfo(&fi);
    while (*p) {
        /* the longest run of whole words that fits */
        short n = 0, fit = 0;
        while (p[n] && p[n] != '\n') {
            short m = n;
            while (p[m] && p[m] != ' ' && p[m] != '\n') m++;
            if (TextWidth((Ptr)p, 0, m) > w && fit) break;
            fit = m;
            n = m;
            if (p[n] == ' ') n++;
        }
        if (!fit) fit = n;
        MoveTo(r->left, (short)(y + fi.ascent));
        DrawText((Ptr)p, 0, fit);
        p += fit;
        while (*p == ' ') p++;
        if (*p == '\n') p++;
        y += lh;
    }
    return (short)(y - r->top);
}

void sa_utf8_fields(const char *in, char *out, size_t cap)
{
    /* each tab-separated field converted on its own: the converter turns
       control characters such as the tab into '?' */
    size_t n = 0;
    out[0] = 0;
    while (*in && n + 1 < cap) {
        char field[256], mac[256];
        size_t k = 0;
        while (in[k] && in[k] != '\t' && k < sizeof field - 1) { field[k] = in[k]; k++; }
        field[k] = 0;
        wc_utf8_to_mac(field, mac, sizeof mac);
        n += (size_t)snprintf(out + n, cap - n, "%s%s", mac, in[k] == '\t' ? "\t" : "");
        if (n >= cap) { out[cap - 1] = 0; break; }
        in += k;
        if (*in == '\t') in++;
    }
}

void sa_rate(char *buf, size_t cap, unsigned long b)
{
    if (b >= 1000000UL) snprintf(buf, cap, "%lu.%lu MB/s", b / 1000000UL, (b / 100000UL) % 10);
    else if (b >= 1000UL) snprintf(buf, cap, "%lu KB/s", b / 1000UL);
    else snprintf(buf, cap, "%lu B/s", b);
}

void sa_rgb(unsigned short r, unsigned short g, unsigned short b)
{
    RGBColor c;
    c.red = r; c.green = g; c.blue = b;
    RGBForeColor(&c);
}

void sa_restart(void)
{
    AppleEvent ev, reply;
    AEAddressDesc finder;
    OSType sig = 'MACS';
    OSErr e = -1;
    if (AECreateDesc(typeApplSignature, &sig, sizeof sig, &finder) == noErr) {
        /* kAEFinderEvents, kAERestart: the Finder takes 'rest' in no other
           class (it ignored it as a core event, 9.2.2) */
        if (AECreateAppleEvent('FNDR', 'rest', &finder, kAutoGenerateReturnID, kAnyTransactionID, &ev) == noErr) {
            e = AESend(&ev, &reply, kAENoReply, kAENormalPriority, kAEDefaultTimeout, NULL, NULL);
            AEDisposeDesc(&ev);
        }
        AEDisposeDesc(&finder);
    }
    /* The app is high-level event aware (sysapp.r), so the Finder gets the
       request; should sending fail anyway, restart through the Shutdown
       Manager, as Startup System does. */
    if (e != noErr) ShutDwnStart();
    gQuit = true;
}
