/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * A Linux application's icon in the Finder, and its process in Mac OS
 * (docs/design/seamless-linux-apps.md, "Finder and Application menu").
 * Linux Windows writes one of these into "Applications (Linux)" for each
 * installed Linux app, with the app's name, its classic icon as the
 * custom icon and its desktop ID in 'STR ' 128.
 *
 * Opened (double-click, alias, Apple menu, Startup Items, Launcher), it
 * asks Linux Windows to start the app ('EnLW'/'lnch' with the ID), then
 * stays as long as the app has windows, so the app is in the Application
 * menu and Command-Tab under its own name and icon:
 *
 *   - chosen there (it comes to the front), it asks Linux Windows to bring
 *     the app's windows forward ('frnt'), which draws them;
 *   - Quit (its File menu, Command-Q, or Shut Down) asks the app to close
 *     its windows ('quit');
 *   - every second it asks whether the app still has windows ('runs') and
 *     quits when it has none (after up to 30 s for the app to start).
 */
#include <Multiverse.h>
#include <string.h>

enum { kAppleMenu = 128, kFileMenu = 129 };
#ifndef suspendResumeMessage
#define suspendResumeMessage 1
#endif
#ifndef resumeFlag
#define resumeFlag 1
#endif

static char gID[128];
static Boolean gQuit;

static OSErr Tell(AEEventID what, Boolean *answer)
{
    AEAddressDesc lw;
    AppleEvent ev, reply;
    OSType sig = 'EnLW';
    OSErr e;
    if ((e = AECreateDesc(typeApplSignature, &sig, sizeof sig, &lw)) != noErr) return e;
    if ((e = AECreateAppleEvent('EnLW', what, &lw, kAutoGenerateReturnID, kAnyTransactionID, &ev)) == noErr) {
        AEPutParamPtr(&ev, keyDirectObject, typeChar, gID, (Size)strlen(gID));
        reply.descriptorType = typeNull;
        reply.dataHandle = NULL;
        e = AESend(&ev, &reply, answer ? kAEWaitReply : kAENoReply, kAENormalPriority,
                   answer ? 120 : kAEDefaultTimeout, NULL, NULL);
        if (e == noErr && answer) {
            DescType t;
            Size got;
            Boolean b = false;
            if (AEGetParamPtr(&reply, keyDirectObject, typeBoolean, &t, &b, sizeof b, &got) == noErr) *answer = b;
            else e = errAEDescNotFound;
        }
        if (reply.dataHandle) AEDisposeDesc(&reply);
        AEDisposeDesc(&ev);
    }
    AEDisposeDesc(&lw);
    return e;
}

static pascal OSErr QuitEvent(const AppleEvent *e, AppleEvent *r, long refcon)
{
    (void)e; (void)r; (void)refcon;
    Tell('quit', NULL);
    gQuit = true;
    return noErr;
}

static pascal OSErr OpenAppEvent(const AppleEvent *e, AppleEvent *r, long refcon)
{
    (void)e; (void)r; (void)refcon;
    return noErr;
}

static void Menus(void)
{
    MenuHandle apple = NewMenu(kAppleMenu, "\p\x14"), file = NewMenu(kFileMenu, "\pFile");
    AppendMenu(apple, "\p(-");
    AppendResMenu(apple, 'DRVR');
    AppendMenu(file, "\pQuit/Q");
    InsertMenu(apple, 0);
    InsertMenu(file, 0);
    DrawMenuBar();
}

int main(void)
{
    Handle h;
    EventRecord ev;
    unsigned long start, nextAsk = 0;
    Boolean seen = false;
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    h = GetResource('STR ', 128);
    if (!h || !*h || !**(unsigned char **)h || **(unsigned char **)h >= sizeof gID) return 0;
    memcpy(gID, *h + 1, **(unsigned char **)h);
    gID[**(unsigned char **)h] = 0;
    AEInstallEventHandler(kCoreEventClass, kAEQuitApplication, NewAEEventHandlerUPP(QuitEvent), 0, false);
    AEInstallEventHandler(kCoreEventClass, kAEOpenApplication, NewAEEventHandlerUPP(OpenAppEvent), 0, false);
    Menus();
    /* Opened from Linux Windows' own menu, the first send can fail
       (memFullErr seen on 9.2.2) while Linux Windows is still busy
       launching this program: a few tries, a moment apart */
    {
        short tries;
        OSErr le = noErr;
        for (tries = 0; tries < 10; tries++) {
            if ((le = Tell('lnch', NULL)) == noErr) break;
            WaitNextEvent(0, &ev, 15, NULL);
        }
        if (le != noErr) return 0;                /* Linux Windows is not running */
    }
    start = TickCount();
    while (!gQuit) {
        if (TickCount() >= nextAsk) {
            Boolean has = false;
            nextAsk = TickCount() + 60;
            if (Tell('runs', &has) != noErr) break;          /* Linux Windows quit */
            if (has) seen = true;
            else if (seen || TickCount() - start > 30 * 60) break;   /* closed, or never came */
        }
        if (!WaitNextEvent(everyEvent, &ev, 30, NULL)) continue;
        switch (ev.what) {
        case kHighLevelEvent:
            AEProcessAppleEvent(&ev);
            break;
        case osEvt:
            /* brought to the front (Application menu, Command-Tab, a
               double-click on the icon again): the app's windows come
               forward, drawn by Linux Windows */
            if (((ev.message >> 24) & 0xFF) == suspendResumeMessage && (ev.message & resumeFlag))
                Tell('frnt', NULL);
            break;
        case mouseDown: {
            WindowPtr w;
            if (FindWindow(ev.where, &w) == inMenuBar) {
                long m = MenuSelect(ev.where);
                if ((m >> 16) == kFileMenu) { Tell('quit', NULL); gQuit = true; }
                else if ((m >> 16) == kAppleMenu && (m & 0xFFFF) > 1) {
                    Str255 name;
                    GetMenuItemText(GetMenuHandle(kAppleMenu), (short)(m & 0xFFFF), name);
                    OpenDeskAcc(name);
                }
                HiliteMenu(0);
            }
            break;
        }
        case keyDown:
            if ((ev.modifiers & cmdKey) && ((ev.message & charCodeMask) == 'q' || (ev.message & charCodeMask) == 'Q')) {
                Tell('quit', NULL);
                gQuit = true;
            }
            break;
        }
    }
    return 0;
}
