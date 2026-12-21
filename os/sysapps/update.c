/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Update (owner request, 2026-12-19): new versions of EncoreOS,
 * installed from Mac OS like Apple's Software Update, with an automatic
 * way back: the new system is tried at the next start and kept only once
 * Mac OS has run on it (tools/encoreos/update.py).
 *
 *   EncoreOS Update
 *   This computer has EncoreOS abc1234 (2026-12-20).
 *   A newer EncoreOS is available: preview-20261222-def5678.
 *   [=========            ]  Downloading...
 *                         [Check Now] [Install]
 */
#include "sysapp.h"

#include <stdio.h>
#include <string.h>

enum { kBtn = 4, kStat = 8 | 128 };
enum { iMain = 1, iCheck, iTitle, iCurrent, iStatus, iBar, iNote };

static char gState[32], gCurrent[96], gAvail[96], gNotes[320];
static uint32_t gPct;
static char gJob[32], gJobMsg[300];
static Boolean gWatching;
static unsigned long gNext;

static void ModalApp(ModalFilterUPP f, short *item) { ModalDialog(f, item); }

static void SetText(DialogPtr d, short item, const char *utf8)
{
    short kind; Handle h; Rect r; Str255 s;
    char mac[300];
    wc_utf8_to_mac(utf8, mac, sizeof mac);
    wm_pstr(s, mac);
    GetDialogItem(d, item, &kind, &h, &r);
    SetDialogItemText(h, s);
}

static void MainButton(DialogPtr d, const char *label, Boolean on)
{
    short kind; Handle h; Rect r; Str255 s;
    wm_pstr(s, label);
    GetDialogItem(d, iMain, &kind, &h, &r);
    SetControlTitle((ControlHandle)h, s);
    HiliteControl((ControlHandle)h, on ? 0 : 255);
}

static void Show(DialogPtr d)
{
    char t[300];
    if (!gCurrent[0] || !strcmp(gCurrent, "development"))
        snprintf(t, sizeof t, "This computer has a development version of EncoreOS.");
    else
        snprintf(t, sizeof t, "This computer has EncoreOS %s.", gCurrent);
    SetText(d, iCurrent, t);
    if (!strcmp(gState, "available")) {
        snprintf(t, sizeof t, "A newer EncoreOS is available: %s.", gAvail);
        SetText(d, iStatus, t);
        SetText(d, iNote, gNotes[0] ? gNotes : "Installing keeps Mac OS, your files and settings. The new version "
                "is tried at the next start; if it does not start properly, EncoreOS goes back by itself.");
        MainButton(d, "Install", true);
    } else if (!strcmp(gState, "up-to-date")) {
        SetText(d, iStatus, "EncoreOS is up to date.");
        SetText(d, iNote, "");
        MainButton(d, "Install", false);
    } else if (!strcmp(gState, "ready-to-restart")) {
        SetText(d, iStatus, "An update is ready.");
        SetText(d, iNote, "Restart the computer to start the new EncoreOS.");
        MainButton(d, "Restart", true);
    } else if (!strcmp(gState, "undone")) {
        SetText(d, iStatus, "The last update was undone.");
        SetText(d, iNote, gNotes);
        MainButton(d, "Install", false);
    } else if (!strcmp(gState, "not-installed")) {
        SetText(d, iStatus, "EncoreOS is running from its stick.");
        SetText(d, iNote, "Updates are for EncoreOS installed on this computer. For a newer stick, make one with the "
                "newest EncoreOS Media Creator.");
        MainButton(d, "Install", false);
    }
}

static void Check(DialogPtr d)
{
    eb_conn *c;
    int r;
    SetText(d, iStatus, "Checking for a newer EncoreOS...");
    SetCursor(*GetCursor(watchCursor));
    if (!(c = wm_conn(&gBridge))) { SetText(d, iStatus, "EncoreOS's services are not answering."); InitCursor(); return; }
    r = wm_done(&gBridge, eb_system_update_check(c, gState, sizeof gState, gCurrent, sizeof gCurrent,
                                                 gAvail, sizeof gAvail, gNotes, sizeof gNotes));
    InitCursor();
    if (r != EB_OK) { SetText(d, iStatus, c->message[0] ? c->message : "EncoreOS could not check for updates."); return; }
    Show(d);
}

static void DrawBar(DialogPtr d)
{
    short kind; Handle h; Rect r, f;
    GetDialogItem(d, iBar, &kind, &h, &r);
    SetPort(d);
    if (!gWatching) { EraseRect(&r); return; }
    FrameRect(&r);
    f = r;
    InsetRect(&f, 1, 1);
    f.right = (short)(f.left + (long)(f.right - f.left) * (long)gPct / 100);
    sa_rgb(0x6666, 0x6666, 0xCCCC);
    PaintRect(&f);
    ForeColor(blackColor);
    f.left = f.right;
    f.right = (short)(r.right - 1);
    EraseRect(&f);
}

static pascal void DrawBarItem(DialogPtr d, short item) { (void)item; DrawBar(d); }

static void Poll(DialogPtr d)
{
    eb_conn *c;
    if (!gWatching || TickCount() < gNext) return;
    gNext = TickCount() + 60;
    if (!(c = wm_conn(&gBridge)) ||
        wm_done(&gBridge, eb_system_update_job(c, gJob, sizeof gJob, &gPct, gJobMsg, sizeof gJobMsg)) != EB_OK)
        return;
    SetText(d, iStatus, gJobMsg);
    DrawBar(d);
    if (!strcmp(gJob, "ready") || !strcmp(gJob, "failed")) {
        gWatching = false;
        DrawBar(d);
        if (!strcmp(gJob, "ready")) { strcpy(gState, "ready-to-restart"); Show(d); }
        else MainButton(d, "Install", true);
    }
}

static pascal Boolean Filter(DialogPtr d, EventRecord *e, short *item)
{
    if (e->what == nullEvent) Poll(d);
    if (e->what == keyDown) {
        char ch = (char)(e->message & charCodeMask);
        if ((ch == 'w' || ch == 'q' || ch == '.') && (e->modifiers & cmdKey)) { *item = 99; return true; }
        if (ch == 0x1B) { *item = 99; return true; }
    }
    return false;
}

static void RestartMac(void)
{
    /* the PC restarts once Mac OS has shut down (system.restart_pc), then
       ask the Finder to restart as the Special menu would */
    eb_conn *c = wm_conn(&gBridge);
    AppleEvent ev, reply;
    AEAddressDesc finder;
    OSType sig = 'MACS';
    OSErr e = -1;
    if (c) wm_done(&gBridge, eb_system_restart_pc(c));
    if (AECreateDesc(typeApplSignature, &sig, sizeof sig, &finder) == noErr) {
        if (AECreateAppleEvent(kCoreEventClass, 'rest', &finder, kAutoGenerateReturnID, kAnyTransactionID, &ev) == noErr) {
            e = AESend(&ev, &reply, kAENoReply, kAENormalPriority, kAEDefaultTimeout, NULL, NULL);
            AEDisposeDesc(&ev);
        }
        AEDisposeDesc(&finder);
    }
    /* The Event Manager refuses Apple events from applications that are not
       high-level event aware (Retro68's default SIZE), so the Finder never
       saw the request and nothing happened. As Startup System does: restart
       through the Shutdown Manager then. */
    if (e != noErr) ShutDwnStart();
    gQuit = true;
}

int main(void)
{
    Handle items;
    DialogPtr d;
    short hit, kind;
    Handle ih;
    Rect r;
    ModalFilterUPP filter;
    UserItemUPP bar;
    sa_start("\pAbout EncoreOS Update\311");
    items = NewHandle(2);
    *(short *)*items = -1;
    wm_add_item(items, 184, 336, 204, 436, kBtn, "Install");
    wm_add_item(items, 184, 224, 204, 324, kBtn, "Check Now");
    wm_add_item(items, 12, 20, 30, 436, kStat, "EncoreOS Update");
    wm_add_item(items, 40, 20, 58, 436, kStat, "");
    wm_add_item(items, 66, 20, 84, 436, kStat, "");
    wm_add_item(items, 92, 20, 104, 436, 0 | 128, "");
    wm_add_item(items, 112, 20, 176, 436, kStat, "");
    SetRect(&r, 0, 0, 452, 216);
    {
        Rect sc = (*GetMainDevice())->gdRect;
        OffsetRect(&r, (short)((sc.right - sc.left - 452) / 2), (short)(60 + (sc.bottom - sc.top - 216) / 4));
    }
    d = NewColorDialog(NULL, &r, "\pEncoreOS Update", false, 5, (WindowPtr)-1, true, 0, items);
    SetPort(d);
    bar = NewUserItemUPP(DrawBarItem);
    GetDialogItem(d, iBar, &kind, &ih, &r);
    SetDialogItem(d, iBar, kind, (Handle)bar, &r);
    SetDialogDefaultItem(d, iMain);
    MainButton(d, "Install", false);
    ShowWindow(d);
    DrawDialog(d);
    Check(d);
    filter = NewModalFilterUPP(Filter);
    while (!gQuit) {
        ModalDialog(filter, &hit);
        if (hit == 99) break;
        if (hit == iCheck) Check(d);
        if (hit == iMain) {
            if (!strcmp(gState, "ready-to-restart")) { RestartMac(); break; }
            if (!strcmp(gState, "available")) {
                eb_conn *c = wm_conn(&gBridge);
                if (c && wm_done(&gBridge, eb_system_update_install(c)) == EB_OK) {
                    gWatching = true;
                    gPct = 0;
                    gNext = 0;
                    MainButton(d, "Install", false);
                    SetText(d, iNote, "You can keep working; the update downloads in the background.");
                } else {
                    wm_alert(ModalApp, "The update could not start.", "", "OK", NULL);
                }
            }
        }
    }
    return 0;
}
