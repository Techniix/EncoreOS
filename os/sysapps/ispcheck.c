/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ISp Check: a tiny game that reads its controls the way Mac OS 9 games
 * do, through InputSprocket's high-level API (needs, virtual elements,
 * ISpInit, ISpConfigure), to test EncoreOS's controllers end to end
 * without a commercial game. Not part of the image: built for tests
 * (roadmap M12) and for anyone checking a controller by hand.
 *
 * A dot moves with the "Move" axes; "Fire" lights it; File > Configure
 * Controls... opens InputSprocket's own configuration dialog, where the
 * controller shows under its own name.
 */
#include "sysapp.h"
#include "isp.h"

#include <stdio.h>
#include <string.h>

/* InputSprocket's high-level calls (documented API, "InputSprocket
   Reference"), not in isp.h because only this test uses them */
typedef struct {
    Str63 name;
    short iconSuiteResourceId;
    UInt8 playerNum;
    UInt8 group;
    ISpElementKind theKind;
    ISpElementLabel theLabel;
    UInt32 flags;
    UInt32 reserved1, reserved2, reserved3;
} ISpNeed;
extern OSStatus ISpElement_NewVirtualFromNeeds(UInt32 count, ISpNeed *needs, ISpElementReference *out, UInt32 flags);
extern OSStatus ISpInit(UInt32 count, ISpNeed *needs, ISpElementReference *virtuals, OSType appCreator,
                        OSType subCreator, UInt32 flags, short setListResourceId, UInt32 reserved);
extern OSStatus ISpConfigure(void *eventProc);
extern OSStatus ISpStop(void);

enum { kNeeds = 4, W = 360, H = 260 };
static ISpNeed gNeed[kNeeds];
static ISpElementReference gVirt[kNeeds];
static UInt32 gState[kNeeds];
static OSStatus gInitErr = -1, gConfErr = 1;
static WindowPtr gWin;

static void Need(short i, const char *name, ISpElementKind kind, ISpElementLabel label)
{
    memset(&gNeed[i], 0, sizeof gNeed[i]);
    gNeed[i].name[0] = (unsigned char)(strlen(name) < 63 ? strlen(name) : 63);
    memcpy(gNeed[i].name + 1, name, gNeed[i].name[0]);
    /* icon suites 128-131 in ispcheck.r; the dialog shows them */
    gNeed[i].iconSuiteResourceId = (short)(128 + i);
    gNeed[i].theKind = kind;
    gNeed[i].theLabel = label;
}

static void Draw(void)
{
    Rect r, dot;
    char s[128];
    short x, y;
    SetPort(gWin);
    r = gWin->portRect;
    EraseRect(&r);
    MoveTo(10, 18);
    snprintf(s, sizeof s, "ISpInit %ld, ISpConfigure %ld   Move %08lx %08lx  Fire %lu  Jump %lu", (long)gInitErr, (long)gConfErr,
             (unsigned long)gState[0], (unsigned long)gState[1], (unsigned long)gState[2], (unsigned long)gState[3]);
    TextFont(1);
    TextSize(9);
    sa_draw(s);
    SetRect(&r, 20, 30, W - 20, H - 20);
    FrameRect(&r);
    x = (short)(r.left + (long)(gState[0] >> 16) * (r.right - r.left) / 0xFFFF);
    /* InputSprocket: Y up is high */
    y = (short)(r.bottom - (long)(gState[1] >> 16) * (r.bottom - r.top) / 0xFFFF);
    SetRect(&dot, (short)(x - 8), (short)(y - 8), (short)(x + 8), (short)(y + 8));
    if (gState[2]) sa_rgb(0xdddd, 0x2222, 0x2222);
    else if (gState[3]) sa_rgb(0x2222, 0x9999, 0x2222);
    else sa_rgb(0x3333, 0x6666, 0xcccc);
    PaintOval(&dot);
    sa_rgb(0, 0, 0);
}

int main(void)
{
    EventRecord ev;
    Rect r;
    MenuHandle file;
    /* InputSprocket looks at the free memory of the zone as it is before it
       builds its dialog: without this it saw 25 KB of our 4 MB and answered
       memFullErr */
    MaxApplZone();
    sa_start("\pAbout ISp Check\311");
    file = GetMenuHandle(kFileMenu);
    InsertMenuItem(file, "\pConfigure Controls\311", 0);
    Need(0, "Move Left/Right", kISpElementKind_Axis, 'xaxi');
    Need(1, "Move Up/Down", kISpElementKind_Axis, 'yaxi');
    Need(2, "Fire", kISpElementKind_Button, 'fire');
    Need(3, "Jump", kISpElementKind_Button, 'jump');
    if (ISpStartup() == noErr && ISpElement_NewVirtualFromNeeds(kNeeds, gNeed, gVirt, 0) == noErr)
        gInitErr = ISpInit(kNeeds, gNeed, gVirt, 'EnIC', 0, 0, 0, 0);
    SetRect(&r, 40, 60, 40 + W, 60 + H);
    gWin = NewCWindow(NULL, &r, "\pISp Check", true, noGrowDocProc, (WindowPtr)-1, true, 0);
    /* test mode for the oracle (encoreos oracle run): with
       "Results:ispcheck.auto" present, open the configuration dialog by
       itself and, if it returns at once, write its result to
       "Results:ispcheck.txt"; a dialog that opens stays on screen for the
       harness's screenshot */
    {
        FSSpec spec;
        if (FSMakeFSSpec(0, 0, "\pResults:ispcheck.auto", &spec) == noErr && gInitErr == noErr) {
            FILE *f;
            Draw();
            gConfErr = ISpConfigure(NULL);
            if ((f = fopen("Results:ispcheck.txt", "w")) != NULL) {
                fprintf(f, "ISpInit %ld ISpConfigure %ld\n", (long)gInitErr, (long)gConfErr);
                fclose(f);
            }
        }
    }
    while (!gQuit) {
        short i;
        Boolean changed = false;
        if (WaitNextEvent(everyEvent, &ev, 2, NULL)) {
            switch (ev.what) {
            case updateEvt:
                BeginUpdate((WindowPtr)ev.message);
                Draw();
                EndUpdate((WindowPtr)ev.message);
                break;
            case mouseDown: {
                WindowPtr w;
                if (FindWindow(ev.where, &w) == inMenuBar) {
                    long ch = MenuSelect(ev.where);
                    if ((ch >> 16) == kFileMenu && (ch & 0xFFFF) == 1) {
                        HiliteMenu(0);
                        if (gInitErr == noErr) gConfErr = ISpConfigure(NULL);
                        Draw();
                    } else {
                        /* File's own items moved down by one */
                        if ((ch >> 16) == kFileMenu) ch--;
                        sa_menu(ch, gWin);
                    }
                } else {
                    sa_mouse(&ev, gWin);
                }
                break;
            }
            case keyDown:
                if (ev.modifiers & cmdKey) {
                    long ch = MenuKey((char)(ev.message & charCodeMask));
                    if ((ch >> 16) == kFileMenu) ch--;
                    sa_menu(ch, gWin);
                }
                break;
            case kHighLevelEvent:
                AEProcessAppleEvent(&ev);
                break;
            }
        }
        for (i = 0; gInitErr == noErr && i < kNeeds; i++) {
            UInt32 v = 0;
            if (ISpElement_GetSimpleState(gVirt[i], &v) == noErr && v != gState[i]) {
                gState[i] = v;
                changed = true;
            }
        }
        if (changed) Draw();
    }
    if (gInitErr == noErr) ISpStop();
    ISpShutdown();
    return 0;
}
