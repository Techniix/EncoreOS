/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * QDBench: measures, each for two seconds, the copies, fills, text and
 * Toolbox calls Mac programs live on. Results are drawn in the window's lower
 * part and written to the file "QDBench Results" next to the program.
 * Runs by itself and stays until a click or key.
 */
#include <Devices.h>
#include <Files.h>
#include <Fonts.h>
#include <MacMemory.h>
#include <Quickdraw.h>
#include <TextEdit.h>
#include <ToolUtils.h>
#include <Windows.h>
#include <Dialogs.h>
#include <Events.h>
#include <stdio.h>
#include <string.h>

enum { kW = 560, kH = 200, kLine = 13 };

static WindowPtr gWin;
static GWorldPtr gWorld;
static Rect gSrc, gDst, gSmall;
static short gRow;
static short gRef;

static double Now(void) { return TickCount() / 60.15; }

static void Say(const char *s)
{
    Str255 p;
    long n = (long)strlen(s), one = 1;
    p[0] = (unsigned char)n;
    BlockMoveData(s, p + 1, n);
    SetPort(gWin);
    ForeColor(blackColor);
    MoveTo(8 + (gRow % 2) * 282, kH + 14 + kLine * (gRow / 2));
    TextMode(srcOr);
    DrawString(p);
    gRow++;
    if (gRef) {
        FSWrite(gRef, &n, s);
        FSWrite(gRef, &one, "\r");
    }
}

/* the drawing must have reached the screen: read a pixel back */
static void Settle(void)
{
    RGBColor c;
    SetPort(gWin);
    GetCPixel(1, 1, &c);
}

static void Copy(void)
{
    PixMapHandle pm = GetGWorldPixMap(gWorld);
    CopyBits((BitMap *)*pm, &gWin->portBits, &gSrc, &gDst, srcCopy, NULL);
}

static void CopySmall(void)
{
    PixMapHandle pm = GetGWorldPixMap(gWorld);
    CopyBits((BitMap *)*pm, &gWin->portBits, &gSmall, &gSmall, srcCopy, NULL);
}

static void Fill(void) { PaintRect(&gDst); }
static void Invert(void) { InvertRect(&gDst); }
static void Scroll(void)
{
    static RgnHandle r;
    if (!r) r = NewRgn();
    ScrollRect(&gDst, 0, -8, r);
}
static void Text(void) { MoveTo(10, 40); DrawString("\pThe quick brown fox jumps over the lazy dog"); }
static void Lines(void) { MoveTo(0, 0); LineTo(300, 150); }
static void Tick(void) { (void)TickCount(); }
static void Mouse(void) { Point p; GetMouse(&p); }
static void Mem(void) { Handle h = NewHandle(64); DisposeHandle(h); }
static void Ptrs(void) { Ptr p = NewPtr(64); DisposePtr(p); }
static void Event(void) { EventRecord e; EventAvail(0, &e); }
static void MakeRegion(void)
{
    static RgnHandle a;
    Rect r;
    if (!a) a = NewRgn();
    SetRect(&r, 1, 2, 30, 40);
    RectRgn(a, &r);
}

/* bytes: what one call moves, for MB/s; 0: time per call */
static void Measure(const char *name, void (*fn)(void), long bytes, Boolean draws)
{
    double t0, t;
    long n, step = 1;
    char s[120];
#ifdef ONLY                     /* -DONLY="Copy, 32 bits": that one, again and again */
    if (strcmp(name, ONLY)) return;
    for (;;) {
#endif
    SetPort(gWin);
    fn();
    Settle();
    n = 0;
    t0 = Now();
    do {
        long i;
        for (i = 0; i < step; i++) fn();
        n += step;
        if (draws) Settle();
        t = Now() - t0;
        if (t < 0.1) step *= 2;
    } while (t < 2.0);
    if (bytes)
        snprintf(s, sizeof s, "%s: %ld us, %ld MB/s", name, (long)(t * 1e6 / n), (long)(n / 1e6 * bytes / t));
    else
        snprintf(s, sizeof s, "%s: %ld.%03ld us", name, (long)(t * 1e6 / n), (long)(t * 1e9 / n) % 1000);
    Say(s);
#ifdef ONLY
    gRow %= 18;
    { Rect r = { kH, 0, kH + 130, 580 }; if (gRow == 0) EraseRect(&r); }
    }
#endif
}

static void World(short depth, const char *name, const char *small)
{
    PixMapHandle pm;
    CGrafPtr port;
    GDHandle dev;
    long x;
    if (NewGWorld(&gWorld, depth, &gSrc, NULL, NULL, 0) != noErr) { Say("no memory for a GWorld"); return; }
    pm = GetGWorldPixMap(gWorld);
    LockPixels(pm);
    GetGWorld(&port, &dev);
    SetGWorld(gWorld, NULL);
    EraseRect(&gSrc);
    for (x = 0; x < kW; x += 4) {
        RGBColor c;
        Rect r;
        c.red = (unsigned short)(x * 117);
        c.green = (unsigned short)(65535 - x * 100);
        c.blue = (unsigned short)(x * 300);
        RGBForeColor(&c);
        SetRect(&r, (short)x, (short)(x / 8), (short)(x + 4), kH);
        PaintRect(&r);
    }
    SetGWorld(port, dev);
    Measure(name, Copy, (long)kW * kH * (depth / 8), true);
    Measure(small, CopySmall, 0, true);
    UnlockPixels(pm);
    DisposeGWorld(gWorld);
    gWorld = NULL;
}

int main(void)
{
    Rect r;
    EventRecord e;
    OSErr err;
    char s[80];
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitCursor();
#ifdef DEPTH                    /* -DDEPTH=32: at that screen depth */
    SetDepth(GetMainDevice(), DEPTH, 1, 1);
#endif
    SetRect(&r, 20, 50, 20 + 580, 50 + kH + 130);
    gWin = NewCWindow(NULL, &r, "\pQDBench", true, documentProc, (WindowPtr)-1, false, 0);
    SetPort(gWin);
    TextFont(kFontIDGeneva);
    TextSize(9);
    SetRect(&gSrc, 0, 0, kW, kH);
    gDst = gSrc;
    SetRect(&gSmall, 0, 0, 32, 32);
    Create("\pQDBench Results", 0, 'ttxt', 'TEXT');
    err = FSOpen("\pQDBench Results", 0, &gRef);
    if (err != noErr) gRef = 0; else SetEOF(gRef, 0);
    snprintf(s, sizeof s, "Screen %d bits deep", (*(*GetMainDevice())->gdPMap)->pixelSize);
    Say(s);
    World(32, "Copy, 32 bits", "Copy 32x32, 32 bits");
    World(16, "Copy, 16 bits", "Copy 32x32, 16 bits");
    World(8, "Copy, 8 bits", "Copy 32x32, 8 bits");
    Measure("Scroll", Scroll, 0, true);
    Measure("PaintRect", Fill, 0, true);
    Measure("InvertRect", Invert, 0, true);
    Measure("DrawString", Text, 0, true);
    Measure("LineTo", Lines, 0, true);
    Measure("TickCount", Tick, 0, false);
    Measure("GetMouse", Mouse, 0, false);
    Measure("EventAvail", Event, 0, false);
    Measure("New/DisposeHandle", Mem, 0, false);
    Measure("New/DisposePtr", Ptrs, 0, false);
    Measure("RectRgn", MakeRegion, 0, false);
    Say("Done");
    if (gRef) FSClose(gRef);
    FlushVol(NULL, 0);
    while (!Button() && !(WaitNextEvent(keyDownMask, &e, 10, NULL))) { }
    return 0;
}
