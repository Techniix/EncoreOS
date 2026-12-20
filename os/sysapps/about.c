/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * About EncoreOS (owner request, 2026-12-19): the PC this Mac really is,
 * who made EncoreOS and why, in one Platinum window, the way "About This
 * Computer" shows a Mac.
 *
 *   +--------------------------------------------------+
 *   | [badge]  EncoreOS                                 |
 *   |          Mac OS 9, encore.                        |
 *   |--------------------------------------------------|
 *   |     Computer  Acer Nitro AN515-54                 |
 *   |    Processor  Intel Core i5-9300H (4 cores ...)   |
 *   |       Memory  16 GB  (Mac OS 9 uses 1 GB)         |
 *   |          ...                                      |
 *   |--------------------------------------------------|
 *   | Created by Techniix. <the philosophy>             |
 *   | Built with ... (credits)                          |
 *   +--------------------------------------------------+
 *
 * The PC's details come from encored (system.about); Mac OS's own from
 * Gestalt. Everything drawn here is EncoreOS's own.
 */
#include "sysapp.h"

#include <stdio.h>
#include <string.h>

enum { W = 500, H_MAX = 470 };

static WindowPtr gWin;
static char gLines[20][200];
static int gCount;
static Boolean gAsked, gNoBridge;

static void AddLine(void *user, const char *item)
{
    (void)user;
    if (gCount < 20) sa_utf8_fields(item, gLines[gCount++], sizeof gLines[0]);
}

static void Load(void)
{
    eb_conn *c = wm_conn(&gBridge);
    gAsked = true;
    gCount = 0;
    if (!c || wm_done(&gBridge, eb_system_about(c, AddLine, NULL)) != EB_OK) gNoBridge = true;
}

/* EncoreOS's badge: a round, EncoreOS-purple disc with a smile (the same
   mark as the Startup Disk chooser's EncoreOS disk) */
static void Badge(short x, short y, short d)
{
    Rect r;
    SetRect(&r, x, y, (short)(x + d), (short)(y + d));
    sa_rgb(0x6666, 0x6666, 0xCCCC);
    PaintOval(&r);
    sa_rgb(0x3333, 0x3333, 0x8888);
    PenSize(2, 2);
    FrameOval(&r);
    sa_rgb(0xFFFF, 0xFFFF, 0xFFFF);
    PenSize((short)(d / 16 + 1), (short)(d / 16 + 1));
    {
        Rect smile;
        SetRect(&smile, (short)(x + d / 4), (short)(y + d / 4), (short)(x + d * 3 / 4), (short)(y + d * 3 / 4));
        FrameArc(&smile, 110, 140);
    }
    {
        Rect eye;
        SetRect(&eye, (short)(x + d * 11 / 32), (short)(y + d * 9 / 32), (short)(x + d * 15 / 32), (short)(y + d * 13 / 32));
        PaintOval(&eye);
        OffsetRect(&eye, (short)(d * 6 / 32), 0);
        PaintOval(&eye);
    }
    PenNormal();
    ForeColor(blackColor);
}

static void Rule(short y)
{
    sa_rgb(0x8888, 0x8888, 0x8888);
    MoveTo(16, y);
    LineTo(W - 16, y);
    sa_rgb(0xFFFF, 0xFFFF, 0xFFFF);
    MoveTo(16, (short)(y + 1));
    LineTo(W - 16, (short)(y + 1));
    ForeColor(blackColor);
}

static void Draw(void)
{
    Rect r = gWin->portRect;
    short y, labelW = 110;
    long macMem = 0, sysv = 0;
    char t[200];

    SetPort(gWin);
    SetThemeWindowBackground(gWin, kThemeBrushDialogBackgroundActive, false);
    EraseRect(&r);

    /* header: badge, name, motto */
    Badge(18, 14, 52);
    TextFont(kFontIDHelvetica);
    TextFace(bold);
    TextSize(28);
    MoveTo(84, 46);
    sa_draw("EncoreOS");
    TextFace(italic);
    TextSize(12);
    sa_rgb(0x4444, 0x4444, 0x6666);
    MoveTo(86, 64);
    sa_draw("Mac OS 9, encore.");
    ForeColor(blackColor);
    Rule(80);

    /* this PC */
    TextFont(applFont);
    TextFace(normal);
    TextSize(10);
    y = 98;
    if (!gAsked) Load();
    if (gNoBridge) {
        MoveTo(labelW + 24, y);
        sa_draw("The PC's details are not available (EncoreOS services are not running).");
        y += 16;
    }
    for (int i = 0; i < gCount && y < H_MAX - 150; i++) {
        char *tab = strchr(gLines[i], '\t');
        if (!tab) continue;
        *tab = 0;
        TextFace(bold);
        MoveTo((short)(16 + labelW - sa_width(gLines[i])), y);
        sa_draw(gLines[i]);
        TextFace(normal);
        {
            Rect pr;
            SetRect(&pr, (short)(labelW + 26), (short)(y - 10), W - 16, (short)(y + 30));
            /* long values wrap onto a second line */
            if (sa_width(tab + 1) > W - 16 - labelW - 26) {
                y += sa_para(tab + 1, &pr, 13) - 13;
            } else {
                MoveTo((short)(labelW + 26), y);
                sa_draw(tab + 1);
            }
        }
        *tab = '\t';
        y += 15;
    }
    /* Mac OS itself */
    Gestalt(gestaltSystemVersion, &sysv);
    Gestalt(gestaltPhysicalRAMSize, &macMem);
    snprintf(t, sizeof t, "Mac OS %ld.%ld.%ld, with %ld MB of memory", (sysv >> 8) & 0xFF, (sysv >> 4) & 0xF,
             sysv & 0xF, macMem / (1024L * 1024L));
    TextFace(bold);
    MoveTo((short)(16 + labelW - sa_width("Running")), y);
    sa_draw("Running");
    TextFace(normal);
    MoveTo((short)(labelW + 26), y);
    sa_draw(t);
    y += 12;
    Rule(y);
    y += 10;

    /* who and why */
    {
        Rect pr;
        TextFace(bold);
        TextSize(11);
        MoveTo(16, (short)(y + 10));
        sa_draw("Created by Techniix");
        y += 18;
        TextFace(normal);
        TextSize(10);
        SetRect(&pr, 16, y, W - 16, H_MAX);
        y += sa_para(
            "EncoreOS gives Mac OS 9 an encore on the computers of today. Your PC starts up like a Mac, "
            "with the chime and the Happy Mac, and everything you do happens in Mac OS 9: Wi-Fi, sleep, "
            "the PC's disks, the web, even Linux applications appear as Mac applications. It should feel "
            "as if Apple had kept making Mac OS 9 for these machines.", &pr, 13) + 6;
        SetRect(&pr, 16, y, W - 16, H_MAX);
        y += sa_para(
            "Nothing of Apple's is copied: Mac OS comes from your own disc, as it would on a real Mac, "
            "and EncoreOS adds only its own work beside it.", &pr, 13) + 8;
        TextSize(9);
        sa_rgb(0x4444, 0x4444, 0x4444);
        SetRect(&pr, 16, y, W - 16, H_MAX);
        y += sa_para(
            "Built with the work of many: QEMU, Linux, Buildroot, wlroots, netatalk, WRP, Chromium, "
            "Retro68, classicvirtio, Infinite Mac by Mihai Parparita, Macintosh Garden, Fira Sans. "
            "Mac OS is a trademark of Apple Inc.; EncoreOS is not made or endorsed by Apple.", &pr, 12);
        ForeColor(blackColor);
    }
    (void)y;
}

int main(void)
{
    EventRecord ev;
    Rect r;
    short h;
    sa_start("\pAbout EncoreOS\311");
    h = H_MAX;
    {
        Rect sc = qd.screenBits.bounds;
        if (sc.bottom - sc.top - 60 < h) h = (short)(sc.bottom - sc.top - 60);
        SetRect(&r, 0, 0, W, h);
        OffsetRect(&r, (short)((sc.right - sc.left - W) / 2), (short)(40 + (sc.bottom - sc.top - 40 - h) / 3));
    }
    gWin = NewCWindow(NULL, &r, "\pAbout EncoreOS", true, noGrowDocProc, (WindowPtr)-1, true, 0);
    while (!gQuit) {
        if (!WaitNextEvent(everyEvent, &ev, 30, NULL)) continue;
        switch (ev.what) {
        case updateEvt:
            BeginUpdate((WindowPtr)ev.message);
            if ((WindowPtr)ev.message == gWin) Draw();
            EndUpdate((WindowPtr)ev.message);
            break;
        case mouseDown:
            sa_mouse(&ev, gWin);
            break;
        case keyDown:
            if (ev.modifiers & cmdKey) sa_menu(MenuKey((char)(ev.message & charCodeMask)), gWin);
            break;
        case kHighLevelEvent:
            AEProcessAppleEvent(&ev);
            break;
        }
    }
    return 0;
}
