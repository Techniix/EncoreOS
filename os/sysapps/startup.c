/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Startup System: Mac OS 9's Startup Disk, made real for a PC with several
 * systems (owner requests 2026-12-19: "a boot picker for multi-boot PCs",
 * "detect other operating systems").
 *
 * The window lists the systems the PC can start (EncoreOS, Windows, Linux
 * distributions...) as Startup Disk lists disks: a disk icon and the name,
 * the one running now marked. Selecting one makes it the system the PC
 * starts from now on, at once, as selecting a disk does in Startup Disk.
 * "Restart..." restarts the PC into the selected system.
 *
 * The list is the PC firmware's (encored's boot service: UEFI Boot####,
 * BootOrder, BootCurrent). PCs started the old (BIOS) way have no such
 * list; the window says so and points to the startup chooser (hold Option
 * while the computer starts), which finds Windows there itself.
 */
#include "sysapp.h"

#include <stdio.h>
#include <string.h>

/* Icon Services (Mac OS 8.5 and later), not in Retro68's interfaces;
   declared from the documented API, linked from IconServicesLib. */
typedef struct OpaqueEnIconRef *EnIconRef;
extern pascal OSErr GetIconRef(short vRefNum, OSType creator, OSType iconType, EnIconRef *ref);
extern pascal OSErr PlotIconRef(const Rect *r, short align, short transform, unsigned long flags, EnIconRef ref);
enum { kEnOnSystemDisk = -32768, kEnTransformNone = 0, kEnTransformSelected = 0x4000 };

enum { W = 420, kTop = 44, kRowH = 44, kMaxSys = 12, kBtnH = 20 };

typedef struct {
    char id[8];
    char name[64];       /* Mac OS Roman */
    char kind[16];
    Boolean current, isDefault;
} Sys;

static WindowPtr gWin;
static ControlHandle gRestart;
static Sys gSys[kMaxSys];
static short gCount, gSel = -1;
static uint32_t gUefi;
static Boolean gAnswered;
static EnIconRef gDisk;

static void AddSys(void *u, const char *line)
{
    char f[5][96];
    int n = 0;
    const char *p = line;
    Sys *s;
    (void)u;
    while (n < 5) {
        const char *t = strchr(p, '\t');
        size_t len = t ? (size_t)(t - p) : strlen(p);
        if (len >= sizeof f[0]) len = sizeof f[0] - 1;
        memcpy(f[n], p, len);
        f[n][len] = 0;
        n++;
        if (!t) break;
        p = t + 1;
    }
    if (n < 5 || gCount >= kMaxSys) return;
    s = &gSys[gCount++];
    memset(s, 0, sizeof *s);
    snprintf(s->id, sizeof s->id, "%.6s", f[0]);
    snprintf(s->kind, sizeof s->kind, "%.15s", f[2]);
    /* plain names, as the EncoreOS Power module shows them */
    if (!strcmp(f[2], "windows")) strcpy(s->name, "Windows");
    else if (!strcmp(f[2], "encoreos")) strcpy(s->name, "EncoreOS");
    else wc_utf8_to_mac(f[1], s->name, sizeof s->name);
    s->current = f[3][0] == '1';
    s->isDefault = f[4][0] == '1';
}

static void Load(void)
{
    eb_conn *c;
    short i;
    gCount = 0;
    gSel = -1;
    gUefi = 0;
    gAnswered = false;
    if ((c = wm_conn(&gBridge)) && wm_done(&gBridge, eb_boot_systems(c, &gUefi, AddSys, NULL)) == EB_OK)
        gAnswered = true;
    for (i = 0; i < gCount; i++)
        if (gSys[i].isDefault) gSel = i;
}

static short WinH(void)
{
    short rows = gCount ? gCount : 2;
    return (short)(kTop + rows * kRowH + 16 + kBtnH + 16);
}

static void RowRect(short i, Rect *r)
{
    SetRect(r, 12, (short)(kTop + i * kRowH), W - 12, (short)(kTop + (i + 1) * kRowH));
}

static const char *KindText(const Sys *s)
{
    if (!strcmp(s->kind, "windows")) return "Microsoft Windows";
    if (!strcmp(s->kind, "encoreos")) return "Mac OS 9 on EncoreOS";
    if (!strcmp(s->kind, "linux")) return "Linux";
    if (!strcmp(s->kind, "mac")) return "macOS";
    return "Another system";
}

static void DrawRow(short i)
{
    Rect r, icon;
    const Sys *s = &gSys[i];
    char note[96];
    RowRect(i, &r);
    sa_rgb(0xffff, 0xffff, 0xffff);
    PaintRect(&r);
    if (i == gSel) {
        sa_rgb(0xcccc, 0xcccc, 0xffff);           /* the Platinum list highlight */
        PaintRect(&r);
    }
    ForeColor(blackColor);
    SetRect(&icon, (short)(r.left + 8), (short)(r.top + 6), (short)(r.left + 40), (short)(r.top + 38));
    if (gDisk) PlotIconRef(&icon, 0, i == gSel ? kEnTransformSelected : kEnTransformNone, 0, gDisk);
    else FrameRect(&icon);
    TextFont(0);
    TextSize(12);
    MoveTo((short)(r.left + 52), (short)(r.top + 19));
    sa_draw(s->name);
    TextFont(1);
    TextSize(10);
    snprintf(note, sizeof note, "%s%s", KindText(s), s->current ? " \321 running now" : "");
    sa_rgb(0x4444, 0x4444, 0x4444);
    MoveTo((short)(r.left + 52), (short)(r.top + 34));
    sa_draw(note);
    ForeColor(blackColor);
}

static void Draw(void)
{
    Rect r;
    short i;
    SetPort(gWin);
    EraseRect(&gWin->portRect);
    TextFont(1);
    TextSize(10);
    if (!gAnswered || !gCount) {
        SetRect(&r, 16, 16, W - 16, WinH() - kBtnH - 24);
        sa_para(!gAnswered ? "EncoreOS's services are not answering. Try again in a moment." :
                !gUefi ? "This PC was started the older (BIOS) way, which keeps no list of systems. "
                         "To start another system, hold down the Option key while the computer starts "
                         "and choose it in the startup chooser." :
                         "The PC lists no other systems to start.", &r, 13);
        DrawControls(gWin);
        return;
    }
    MoveTo(16, 26);
    sa_draw("Select the system you want to start up the computer with:");
    SetRect(&r, 11, kTop - 1, W - 11, (short)(kTop + gCount * kRowH + 1));
    FrameRect(&r);
    for (i = 0; i < gCount; i++) DrawRow(i);
    DrawControls(gWin);
}

static void Tell(const char *title, const char *text)
{
    Str255 t, m;
    short hit;
    wm_pstr(t, title);
    wm_pstr(m, text);
    StandardAlert(kAlertStopAlert, t, m, NULL, &hit);
}

static void Choose(short i)
{
    eb_conn *c;
    short old = gSel;
    if (i == gSel || i < 0 || i >= gCount) return;
    if (!(c = wm_conn(&gBridge)) || wm_done(&gBridge, eb_boot_set_default(c, gSys[i].id)) != EB_OK) {
        Tell("The startup system could not be changed.", c ? c->error : "EncoreOS is not answering.");
        return;
    }
    gSel = i;
    if (old >= 0) gSys[old].isDefault = false;
    gSys[i].isDefault = true;
    SetPort(gWin);
    if (old >= 0) DrawRow(old);
    DrawRow(i);
}

/* Ask the Finder to restart or shut down ('rest', 'shut'), so open
   applications are asked to save their documents first, as with the
   Special menu; the Toolbox call only if the Finder is not there. */
static void FinderDoes(OSType what)
{
    AppleEvent ev, reply;
    AEAddressDesc finder;
    OSType sig = 'MACS';
    if (AECreateDesc(typeApplSignature, &sig, sizeof sig, &finder) == noErr) {
        if (AECreateAppleEvent(kCoreEventClass, what, &finder, kAutoGenerateReturnID, kAnyTransactionID, &ev) == noErr) {
            OSErr e = AESend(&ev, &reply, kAENoReply, kAENormalPriority, kAEDefaultTimeout, NULL, NULL);
            AEDisposeDesc(&ev);
            AEDisposeDesc(&finder);
            if (e == noErr) { gQuit = true; return; }
        } else {
            AEDisposeDesc(&finder);
        }
    }
    if (what == 'rest') ShutDwnStart(); else ShutDwnPower();
}

static void RestartPC(void)
{
    AlertStdAlertParamRec p;
    Str255 title, text, ok;
    char t[128], m[256];
    short hit;
    eb_conn *c;
    const Sys *s;
    if (gSel < 0) return;
    s = &gSys[gSel];
    snprintf(t, sizeof t, "Restart the computer with %s?", s->name);
    if (s->current)
        snprintf(m, sizeof m, "Mac OS shuts down and the computer restarts into EncoreOS.");
    else
        snprintf(m, sizeof m, "Mac OS shuts down and the computer starts %s. It keeps starting %s "
                 "until you choose another system.", s->name, s->name);
    wm_pstr(title, t);
    wm_pstr(text, m);
    wm_pstr(ok, "Restart");
    memset(&p, 0, sizeof p);
    p.movable = false;      /* as the Finder's own restart alerts */
    p.defaultText = ok;
    p.cancelText = (StringPtr)-1;              /* the standard "Cancel" */
    p.defaultButton = kAlertStdAlertOKButton;
    p.cancelButton = kAlertStdAlertCancelButton;
    p.position = kWindowDefaultPosition;
    StandardAlert(kAlertNoteAlert, title, text, &p, &hit);
    if (hit != kAlertStdAlertOKButton) return;
    if (!s->current) {
        /* the default is already this system; BootNext as well, so the
           restart goes there even if the firmware reorders its list */
        if (!(c = wm_conn(&gBridge)) || wm_done(&gBridge, eb_boot_restart_into(c, s->id)) != EB_OK) {
            Tell("The computer cannot start that system now.", c ? c->error : "EncoreOS is not answering.");
            return;
        }
        FinderDoes('shut');                  /* the session restarts the PC into it */
    } else {
        if ((c = wm_conn(&gBridge))) wm_done(&gBridge, eb_system_restart_pc(c));
        FinderDoes('rest');
    }
}

static void Layout(void)
{
    Rect r;
    short h = WinH();
    SizeWindow(gWin, W, h, true);
    SetRect(&r, W - 16 - 90, (short)(h - 16 - kBtnH), W - 16, (short)(h - 16));
    if (!gRestart) gRestart = NewControl(gWin, &r, "\pRestart\311", true, 0, 0, 1, pushButProc, 0);
    else MoveControl(gRestart, r.left, r.top);
    HiliteControl(gRestart, gSel >= 0 ? 0 : 255);
    InvalRect(&gWin->portRect);
}

static void Click(EventRecord *ev)
{
    Point pt = ev->where;
    ControlHandle ch;
    short i;
    Rect r;
    SetPort(gWin);
    GlobalToLocal(&pt);
    if (FindControl(pt, gWin, &ch) && ch == gRestart) {
        if (TrackControl(ch, pt, NULL)) RestartPC();
        return;
    }
    for (i = 0; i < gCount; i++) {
        RowRect(i, &r);
        if (PtInRect(pt, &r)) {
            Choose(i);
            HiliteControl(gRestart, gSel >= 0 ? 0 : 255);
            return;
        }
    }
}

int main(void)
{
    EventRecord ev;
    Rect r;
    sa_start("\pAbout Startup System\311");
    if (GetIconRef(kEnOnSystemDisk, 'macs', 'hdsk', &gDisk) != noErr) gDisk = NULL;
    Load();
    SetRect(&r, 0, 0, W, WinH());
    {
        Rect sc = qd.screenBits.bounds;
        OffsetRect(&r, (short)((sc.right - sc.left - W) / 2), 70);
    }
    gWin = NewCWindow(NULL, &r, "\pStartup System", true, noGrowDocProc, (WindowPtr)-1, true, 0);
    SetPort(gWin);
    Layout();
    while (!gQuit) {
        if (!WaitNextEvent(everyEvent, &ev, 30, NULL)) continue;
        switch (ev.what) {
        case updateEvt:
            BeginUpdate((WindowPtr)ev.message);
            if ((WindowPtr)ev.message == gWin) Draw();
            EndUpdate((WindowPtr)ev.message);
            break;
        case activateEvt:
            if ((WindowPtr)ev.message == gWin && (ev.modifiers & activeFlag)) {
                /* the list may have changed (EncoreOS Power module) */
                Load();
                Layout();
            }
            break;
        case mouseDown:
            if (sa_mouse(&ev, gWin)) Click(&ev);
            break;
        case keyDown:
            if (ev.modifiers & cmdKey) sa_menu(MenuKey((char)(ev.message & charCodeMask)), gWin);
            else if ((ev.message & charCodeMask) == 0x1E && gSel > 0) Choose((short)(gSel - 1));   /* up */
            else if ((ev.message & charCodeMask) == 0x1F && gSel + 1 < gCount) Choose((short)(gSel + 1));
            else if (((ev.message & charCodeMask) == 0x0D || (ev.message & charCodeMask) == 0x03) && gSel >= 0)
                RestartPC();
            break;
        case kHighLevelEvent:
            AEProcessAppleEvent(&ev);
            break;
        }
    }
    return 0;
}
