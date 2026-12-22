/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Power Key: the alert a Mac shows when its power key is pressed.
 *
 * Mac OS 9 brings the alert up itself only for the keyboards its own ADB
 * and USB software drives. EncoreOS's keyboard is a virtio device, so the
 * PC's power button (or a keyboard's power key) shows in KeyMap and
 * EncoreOS Disks, which is background-only and cannot have windows, opens
 * this program (in the Extensions folder). It asks and leaves:
 *
 *   Are you sure you want to shut down your computer now?
 *   [Restart] [Sleep]                       [Cancel] [Shut Down]
 *
 * Return shuts down, Escape cancels, R and S choose Restart and Sleep.
 * Restart and Shut Down go through the Finder, so open programs are asked
 * to quit first. Sleep is the PC's own (power.sleep over the Bridge).
 */
#include <Multiverse.h>
#include <string.h>

#include "sysapp.h"

enum { kShut = 1, kCancel, kSleep, kRestart };
enum { kBtn = 4, kStat = 8 | 128 };

static pascal Boolean Filter(DialogPtr d, EventRecord *e, short *item)
{
    if (sa_dialog_event(e, item, kCancel)) return true;
    if (e->what == keyDown) {
        char ch = (char)(e->message & charCodeMask);
        short hit = 0, kind;
        if (ch == '\r' || ch == 3) hit = kShut;
        else if (ch == 27 || (ch == '.' && (e->modifiers & cmdKey))) hit = kCancel;
        else if (ch == 's' || ch == 'S') hit = kSleep;
        else if (ch == 'r' || ch == 'R') hit = kRestart;
        if (hit) {
            Handle h;
            Rect r;
            uint32_t t;
            GetDialogItem(d, hit, &kind, &h, &r);
            HiliteControl((ControlHandle)h, 1);
            Delay(8, &t);
            HiliteControl((ControlHandle)h, 0);
            *item = hit;
            return true;
        }
        SysBeep(1);
        return true;
    }
    return false;
}

/* The Finder's own Restart and Shut Down ('FNDR' 'rest' / 'shut'); should
 * the Finder not take it, the Shutdown Manager. */
static void AskFinder(AEEventID what)
{
    OSType finder = 'MACS';
    AEDesc to;
    AppleEvent ev, reply;
    OSErr e = -1;
    if (AECreateDesc(typeApplSignature, &finder, sizeof finder, &to) == noErr) {
        if (AECreateAppleEvent('FNDR', what, &to, kAutoGenerateReturnID, kAnyTransactionID, &ev) == noErr) {
            e = AESend(&ev, &reply, kAENoReply, kAENormalPriority, kAEDefaultTimeout, NULL, NULL);
            AEDisposeDesc(&ev);
        }
        AEDisposeDesc(&to);
    }
    if (e != noErr) {
        if (what == 'rest') ShutDwnStart(); else ShutDwnPower();
    }
}

/* The system's own caution icon (2): a colour icon, else the plain one */
static void DrawCaution(const Rect *r)
{
    CIconHandle c = GetCIcon(2);
    Handle h;
    if (c) { PlotCIcon((Rect *)r, c); DisposeCIcon(c); }
    else if ((h = GetIcon(2)) != NULL) PlotIcon((Rect *)r, h);
}

int main(void)
{
    Handle items;
    DialogPtr d;
    Rect r = { 0, 0, 110, 400 }, sc, icon = { 14, 22, 46, 54 };
    short hit = 0;
    eb_conn *c;

    sa_start("\pAbout EncoreOS Power Key\311");
    items = NewHandle(2);
    if (!items) return 0;
    *(short *)*items = -1;                       /* count minus one */
    wm_add_item(items, 76, 304, 96, 386, kBtn, "Shut Down");
    wm_add_item(items, 76, 208, 96, 290, kBtn, "Cancel");
    wm_add_item(items, 76, 110, 96, 192, kBtn, "Sleep");
    wm_add_item(items, 76, 14, 96, 96, kBtn, "Restart");
    wm_add_item(items, 14, 72, 48, 386, kStat, "Are you sure you want to shut down your computer now?");
    sc = (*GetMainDevice())->gdRect;
    OffsetRect(&r, (short)((sc.right - sc.left - 400) / 2), (short)((sc.bottom - sc.top - 110) / 3));
    d = NewColorDialog(NULL, &r, "\p", false, 1 /* dBoxProc */, (WindowPtr)-1, false, 0, items);
    if (!d) return 0;
    SetThemeWindowBackground(d, kThemeBrushDialogBackgroundActive, false);
    SetDialogDefaultItem(d, kShut);
    SetDialogCancelItem(d, kCancel);
    ShowWindow(d);
    SetPort(d);
    DrawDialog(d);
    DrawCaution(&icon);
    InitCursor();
    do {
        ModalDialog(NewModalFilterUPP(Filter), &hit);
    } while (hit < kShut || hit > kRestart);
    DisposeDialog(d);
    if (hit == kShut) AskFinder('shut');
    else if (hit == kRestart) AskFinder('rest');
    else if (hit == kSleep && (c = wm_conn(&gBridge))) wm_done(&gBridge, eb_power_sleep(c));
    return 0;
}
