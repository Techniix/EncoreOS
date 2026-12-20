/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * PC Monitor (owner request, 2026-12-19): how busy the real PC is, like
 * Windows' Task Manager, as a Mac OS 9 application. Mac OS only knows the
 * emulated Mac; these readings are the PC's own, from encored
 * (system.monitor), once a second.
 *
 *   +----------------------------------------------------+
 *   | Processor 23 %  [graph of the last minute]  ▌▌▌▌▌▌ |  <- per core
 *   | Memory 5.1 of 16 GB  [bar]                         |
 *   | Network  down 1.2 MB/s  up 80 KB/s  [graph]        |
 *   | Disks    read 0 B/s  write 2 MB/s   [graph]        |
 *   |----------------------------------------------------|
 *   | Program                          Processor  Memory |
 *   | Mac OS 9 (macrt)                    18.2 %  1.2 GB |
 *   | ...                                                |
 *   | Up 3:12   Temperature 54 °C                        |
 *   +----------------------------------------------------+
 */
#include "sysapp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { W = 520, H = 400, HIST = 60, MAXCORES = 64, MAXPROCS = 14 };

static WindowPtr gWin;
static GWorldPtr gOff;
static short gCpuHist[HIST], gNetHist[2][HIST], gDiskHist[2][HIST];
static unsigned long gNetMax = 1, gDiskMax = 1;
static int gHist;
static uint32_t gCpu, gMemUsed, gMemTotal, gNetRx, gNetTx, gDiskR, gDiskW, gTemp, gUp;
static short gCores[MAXCORES];
static int gNCores;
static char gProcs[MAXPROCS][160];
static int gNProcs;
static Boolean gOffline;
static unsigned long gNext;

static void CoreEach(void *u, const char *s)
{
    (void)u;
    if (gNCores < MAXCORES) gCores[gNCores++] = (short)atoi(s);
}

static void ProcEach(void *u, const char *s)
{
    (void)u;
    if (gNProcs < MAXPROCS) sa_utf8_fields(s, gProcs[gNProcs++], sizeof gProcs[0]);
}

static void Sample(void)
{
    eb_conn *c = wm_conn(&gBridge);
    gNCores = gNProcs = 0;
    if (!c || wm_done(&gBridge, eb_system_monitor(c, &gCpu, CoreEach, NULL, &gMemUsed, &gMemTotal,
            &gNetRx, &gNetTx, &gDiskR, &gDiskW, &gTemp, &gUp, ProcEach, NULL)) != EB_OK) {
        gOffline = true;
        return;
    }
    gOffline = false;
    memmove(gCpuHist, gCpuHist + 1, sizeof gCpuHist - sizeof gCpuHist[0]);
    gCpuHist[HIST - 1] = (short)gCpu;
    for (int k = 0; k < 2; k++) {
        memmove(gNetHist[k], gNetHist[k] + 1, sizeof gNetHist[k] - sizeof(short));
        memmove(gDiskHist[k], gDiskHist[k] + 1, sizeof gDiskHist[k] - sizeof(short));
    }
    /* network and disk graphs scale to the largest value seen in the
       window, in KB/s */
    gNetHist[0][HIST - 1] = (short)(gNetRx / 1024 > 32767 ? 32767 : gNetRx / 1024);
    gNetHist[1][HIST - 1] = (short)(gNetTx / 1024 > 32767 ? 32767 : gNetTx / 1024);
    gDiskHist[0][HIST - 1] = (short)(gDiskR / 1024 > 32767 ? 32767 : gDiskR / 1024);
    gDiskHist[1][HIST - 1] = (short)(gDiskW / 1024 > 32767 ? 32767 : gDiskW / 1024);
    gNetMax = gDiskMax = 64;
    for (int i = 0; i < HIST; i++)
        for (int k = 0; k < 2; k++) {
            if ((unsigned long)gNetHist[k][i] > gNetMax) gNetMax = gNetHist[k][i];
            if ((unsigned long)gDiskHist[k][i] > gDiskMax) gDiskMax = gDiskHist[k][i];
        }
    if (gHist < HIST) gHist++;
}

/* a graph box: white, black frame, faint grid */
static void GraphBox(const Rect *r)
{
    sa_rgb(0xFFFF, 0xFFFF, 0xFFFF);
    PaintRect(r);
    sa_rgb(0xDDDD, 0xDDDD, 0xEEEE);
    for (short i = 1; i < 4; i++) {
        short y = (short)(r->top + (r->bottom - r->top) * i / 4);
        MoveTo((short)(r->left + 1), y);
        LineTo((short)(r->right - 2), y);
    }
    ForeColor(blackColor);
    FrameRect(r);
}

static void Plot(const Rect *r, const short *h, long max, unsigned short cr, unsigned short cg, unsigned short cb)
{
    short w = (short)(r->right - r->left - 2), hh = (short)(r->bottom - r->top - 3);
    sa_rgb(cr, cg, cb);
    PenSize(2, 2);
    for (int i = HIST - gHist; i < HIST; i++) {
        short x = (short)(r->left + 1 + (long)w * i / (HIST - 1));
        short y = (short)(r->bottom - 3 - (long)hh * (h[i] > max ? max : h[i]) / (max ? max : 1));
        if (i == HIST - gHist) MoveTo(x, y);
        else LineTo(x, y);
    }
    PenNormal();
    ForeColor(blackColor);
}

static void Text2(short x, short y, const char *head, const char *value)
{
    MoveTo(x, y);
    TextFace(bold);
    sa_draw(head);
    TextFace(normal);
    sa_draw("  ");
    sa_draw(value);
}

static void Mem(char *buf, size_t cap, uint32_t mb)
{
    if (mb >= 1024) snprintf(buf, cap, "%lu.%lu GB", (unsigned long)mb / 1024, (unsigned long)(mb % 1024) * 10 / 1024);
    else snprintf(buf, cap, "%lu MB", (unsigned long)mb);
}

static void DrawAll(void)
{
    Rect r;
    char t[200], a[40], b[40];
    short y = 22;
    SetRect(&r, 0, 0, W, H);
    SetThemeWindowBackground(gWin, kThemeBrushDialogBackgroundActive, false);
    EraseRect(&r);
    TextFont(applFont);
    TextSize(10);
    if (gOffline) {
        MoveTo(16, y);
        TextFace(bold);
        sa_draw("PC Monitor needs EncoreOS's services, which are not answering.");
        TextFace(normal);
        return;
    }

    /* processor: the last minute, and each core now */
    snprintf(t, sizeof t, "%lu.%lu %%", (unsigned long)gCpu / 10, (unsigned long)gCpu % 10);
    Text2(16, y, "Processor", t);
    SetRect(&r, 16, (short)(y + 6), 330, (short)(y + 86));
    GraphBox(&r);
    {
        short h[HIST];
        for (int i = 0; i < HIST; i++) h[i] = gCpuHist[i];
        Plot(&r, h, 1000, 0x3333, 0x3333, 0xCCCC);
    }
    if (gNCores) {
        short bx = 346, bw = (short)((W - 16 - bx) / (gNCores > 16 ? 16 : gNCores));
        short rows = (short)((gNCores + 15) / 16), bh = (short)(80 / rows);
        for (int i = 0; i < gNCores; i++) {
            Rect c;
            short col = (short)(i % 16), row = (short)(i / 16);
            SetRect(&c, (short)(bx + col * bw), (short)(y + 6 + row * bh), (short)(bx + col * bw + bw - 2),
                    (short)(y + 6 + row * bh + bh - 2));
            sa_rgb(0xFFFF, 0xFFFF, 0xFFFF);
            PaintRect(&c);
            {
                Rect f = c;
                f.top = (short)(c.bottom - (long)(c.bottom - c.top) * gCores[i] / 1000);
                sa_rgb(0x6666, 0x6666, 0xCCCC);
                PaintRect(&f);
            }
            ForeColor(blackColor);
            FrameRect(&c);
        }
        TextSize(9);
        snprintf(t, sizeof t, "%d cores", gNCores);
        MoveTo(bx, y);
        sa_draw(t);
        TextSize(10);
    }
    y += 106;

    /* memory */
    Mem(a, sizeof a, gMemUsed);
    Mem(b, sizeof b, gMemTotal);
    snprintf(t, sizeof t, "%s in use of %s", a, b);
    Text2(16, y, "Memory", t);
    SetRect(&r, 16, (short)(y + 6), W - 16, (short)(y + 20));
    GraphBox(&r);
    if (gMemTotal) {
        Rect f = r;
        InsetRect(&f, 1, 1);
        f.right = (short)(f.left + (long)(f.right - f.left) * gMemUsed / gMemTotal);
        sa_rgb(0x6666, 0x9999, 0x6666);
        PaintRect(&f);
        ForeColor(blackColor);
    }
    y += 40;

    /* network and disks, side by side */
    sa_rate(a, sizeof a, gNetRx);
    sa_rate(b, sizeof b, gNetTx);
    snprintf(t, sizeof t, "in %s, out %s", a, b);
    Text2(16, y, "Network", t);
    sa_rate(a, sizeof a, gDiskR);
    sa_rate(b, sizeof b, gDiskW);
    snprintf(t, sizeof t, "read %s, write %s", a, b);
    Text2(270, y, "Disks", t);
    SetRect(&r, 16, (short)(y + 6), 254, (short)(y + 56));
    GraphBox(&r);
    Plot(&r, gNetHist[0], (long)gNetMax, 0x2222, 0x8888, 0x2222);
    Plot(&r, gNetHist[1], (long)gNetMax, 0xCCCC, 0x6666, 0x0000);
    SetRect(&r, 270, (short)(y + 6), W - 16, (short)(y + 56));
    GraphBox(&r);
    Plot(&r, gDiskHist[0], (long)gDiskMax, 0x2222, 0x8888, 0x2222);
    Plot(&r, gDiskHist[1], (long)gDiskMax, 0xCCCC, 0x6666, 0x0000);
    y += 74;

    /* the busiest programs */
    TextFace(bold);
    MoveTo(16, y);
    sa_draw("Program");
    MoveTo((short)(W - 16 - 150 - sa_width("Processor")), y);
    sa_draw("Processor");
    MoveTo((short)(W - 16 - sa_width("Memory")), y);
    sa_draw("Memory");
    TextFace(normal);
    SetRect(&r, 16, (short)(y + 4), W - 16, (short)(y + 6 + 13 * 10));
    GraphBox(&r);
    y += 16;
    for (int i = 0; i < gNProcs && i < 10; i++, y += 13) {
        char *f[4] = { gProcs[i], NULL, NULL, NULL };
        char line[160];
        strcpy(line, gProcs[i]);
        f[0] = line;
        for (int k = 1; k < 4; k++) {
            char *tab = f[k - 1] ? strchr(f[k - 1], '\t') : NULL;
            if (tab) { *tab = 0; f[k] = tab + 1; }
        }
        if (!f[2]) continue;
        MoveTo(22, y);
        sa_draw(f[0]);
        {
            unsigned long pm = strtoul(f[1], NULL, 10);
            snprintf(t, sizeof t, "%lu.%lu %%", pm / 10, pm % 10);
        }
        MoveTo((short)(W - 16 - 150 - sa_width(t)), y);
        sa_draw(t);
        Mem(a, sizeof a, (uint32_t)strtoul(f[2], NULL, 10));
        MoveTo((short)(W - 22 - sa_width(a)), y);
        sa_draw(a);
    }

    /* up time and temperature */
    y = H - 12;
    snprintf(t, sizeof t, "%lu days %lu:%02lu", (unsigned long)gUp / 86400, (unsigned long)(gUp / 3600) % 24,
             (unsigned long)(gUp / 60) % 60);
    if (gUp < 86400) snprintf(t, sizeof t, "%lu:%02lu", (unsigned long)gUp / 3600, (unsigned long)(gUp / 60) % 60);
    Text2(16, y, "Up", t);
    if (gTemp) {
        snprintf(t, sizeof t, "%lu.%lu \xA1" "C", (unsigned long)gTemp / 10, (unsigned long)gTemp % 10);
        Text2(200, y, "Processor temperature", t);
    }
}

static void Paint(void)
{
    CGrafPtr port;
    GDHandle dev;
    if (!gOff) {
        Rect r;
        SetRect(&r, 0, 0, W, H);
        NewGWorld(&gOff, 0, &r, NULL, NULL, 0);
    }
    GetGWorld(&port, &dev);
    if (gOff && LockPixels(GetGWorldPixMap(gOff))) {
        SetGWorld(gOff, NULL);
        DrawAll();
        SetGWorld(port, dev);
        SetPort(gWin);
        ForeColor(blackColor);
        BackColor(whiteColor);
        CopyBits((BitMap *)*GetGWorldPixMap(gOff), &gWin->portBits, &gOff->portRect, &gWin->portRect, srcCopy, NULL);
        UnlockPixels(GetGWorldPixMap(gOff));
    } else {
        SetPort(gWin);
        DrawAll();
    }
}

int main(void)
{
    EventRecord ev;
    Rect r;
    sa_start("\pAbout PC Monitor\311");
    {
        Rect sc = qd.screenBits.bounds;
        SetRect(&r, 0, 0, W, H);
        OffsetRect(&r, (short)((sc.right - sc.left - W) / 2), (short)(44 + (sc.bottom - sc.top - 44 - H) / 3));
        if (r.top < 40) OffsetRect(&r, 0, (short)(40 - r.top));
    }
    gWin = NewCWindow(NULL, &r, "\pPC Monitor", true, noGrowDocProc, (WindowPtr)-1, true, 0);
    while (!gQuit) {
        if (TickCount() >= gNext) {
            Sample();
            SetPort(gWin);
            Paint();
            gNext = TickCount() + 60;
        }
        if (!WaitNextEvent(everyEvent, &ev, 10, NULL)) continue;
        switch (ev.what) {
        case updateEvt:
            BeginUpdate((WindowPtr)ev.message);
            if ((WindowPtr)ev.message == gWin) Paint();
            EndUpdate((WindowPtr)ev.message);
            break;
        case mouseDown:
            sa_mouse(&ev, gWin);
            break;
        case keyDown:
            if (ev.modifiers & cmdKey) {
                if (sa_menu(MenuKey((char)(ev.message & charCodeMask)), gWin)) {}
            }
            break;
        case kHighLevelEvent:
            AEProcessAppleEvent(&ev);
            break;
        }
    }
    return 0;
}
