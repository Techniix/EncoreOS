/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * A Linux application's icon in the Finder (docs/design/seamless-linux-
 * apps.md, "Finder and Application menu"). Linux Windows writes one of
 * these into "Applications (Linux)" for each installed Linux app, with
 * the app's name, its classic icon as the custom icon, and its desktop ID
 * in 'STR ' 128. Opened (double-click, alias, Apple menu, Startup Items,
 * Launcher), it asks Linux Windows to start the app ('EnLW'/'lnch' Apple
 * event with the ID) and quits; the app's windows then come up as Mac
 * windows.
 */
#include <Multiverse.h>
#include <string.h>

static void Launch(void)
{
    Handle h = GetResource('STR ', 128);
    AEAddressDesc lw;
    AppleEvent ev, reply;
    OSType sig = 'EnLW';
    if (!h || !*h || !**(unsigned char **)h) return;
    if (AECreateDesc(typeApplSignature, &sig, sizeof sig, &lw) != noErr) return;
    if (AECreateAppleEvent('EnLW', 'lnch', &lw, kAutoGenerateReturnID, kAnyTransactionID, &ev) == noErr) {
        HLock(h);
        AEPutParamPtr(&ev, keyDirectObject, typeChar, *h + 1, **(unsigned char **)h);
        HUnlock(h);
        AESend(&ev, &reply, kAENoReply, kAENormalPriority, kAEDefaultTimeout, NULL, NULL);
        AEDisposeDesc(&ev);
    }
    AEDisposeDesc(&lw);
}

int main(void)
{
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    Launch();
    return 0;
}
