/*
 * Fractals: EncoreOS's native demo application (bundled with EncoreOS;
 * owner request 2026-12-20). A Mandelbrot and Julia explorer whose window,
 * menus and alerts are Mac OS 9's own, while the arithmetic runs as x86-64
 * code on every core of the PC, in 64-bit floating point. It shows what a
 * native application gets that a PowerPC one cannot:
 *
 *   - all the PC's cores (POSIX threads, one band of rows each),
 *   - the PC's processor at full speed (no translation), with the
 *     compiler's vector code,
 *   - memory without the Mac's limits (the picture is computed in the
 *     program's own memory and handed to the window with EncoreDrawPixels).
 *
 * Click to zoom in on a point, Option-click to zoom out. Fractal > Fly In
 * zooms continuously (click to stop). Speed > Benchmark times one core
 * against all of them. Fractal > Julia shows the Julia set of the point at
 * the centre of the Mandelbrot view.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include <Encore/Encore.h>

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { kW = 640, kH = 400, kStatus = 44 };
enum { mApple = 128, mFile, mFractal, mSpeed };
enum { iAbout = 1 };
enum { iClose = 1, iQuit = 3 };
enum { iMandelbrot = 1, iJulia, iBurningShip, iSep1, iFlyIn, iReset, iSep2, iColours };
enum { iAllCores = 1, iOneCore, iSep3, iBenchmark };

typedef enum { kMandelbrot, kJulia, kBurningShip } Kind;

static WindowPtr gWin;
static uint32_t *gPixels;
static double gCx = -0.6, gCy = 0.0, gScale = 3.2 / kW;     /* units per pixel */
static double gJx = -0.8, gJy = 0.156;                       /* Julia constant */
static Kind gKind = kMandelbrot;
static int gCores, gUseCores, gPalette;
static double gLastMs;
static int gLastIter;
static char gStatus[160];
static MenuHandle gMenus[4];

/* --- the picture --- */

static uint32_t Colour(double mu, int maxIter)
{
    double t;
    if (mu >= maxIter)
        return 0xFF000000u;
    t = mu / 64.0;
    switch (gPalette) {
    case 1: {   /* Platinum greys and blue */
        double g = 0.5 + 0.5 * sin(t * 2.0);
        int v = (int)(60 + 180 * g);
        return 0xFF000000u | (uint32_t)(v * 0.8) << 16 | (uint32_t)(v * 0.85) << 8 | (uint32_t)v;
    }
    default: {  /* deep blue to gold, repeating as the zoom deepens */
        double u = fmod(sqrt(mu) / 6.0, 1.0);
        double r = 9.0 * (1 - u) * u * u * u * 2.2;
        double g = 15.0 * (1 - u) * (1 - u) * u * u * 1.1;
        double b = 8.5 * (1 - u) * (1 - u) * (1 - u) * u * 1.6 + 0.12;
        int ri = (int)(255 * (r > 1 ? 1 : r)), gi = (int)(255 * (g > 1 ? 1 : g)), bi = (int)(255 * (b > 1 ? 1 : b));
        (void)t;
        return 0xFF000000u | (uint32_t)ri << 16 | (uint32_t)gi << 8 | (uint32_t)bi;
    }
    }
}

static int MaxIter(void)
{
    /* deeper zooms need more iterations */
    double depth = log2(3.2 / kW / gScale);
    int n = 200 + (int)(depth * 60);
    return n < 200 ? 200 : n > 6000 ? 6000 : n;
}

typedef struct { int first, step, maxIter; } Band;

static void *Render(void *arg)
{
    const Band *b = arg;
    for (int y = b->first; y < kH; y += b->step) {
        uint32_t *row = gPixels + (size_t)y * kW;
        double ci0 = gCy + (y - kH / 2) * gScale;
        for (int x = 0; x < kW; x++) {
            double cr = gCx + (x - kW / 2) * gScale, ci = ci0;
            double zr, zi, r2 = 0, i2 = 0;
            int n = 0;
            if (gKind == kJulia) {
                zr = cr; zi = ci; cr = gJx; ci = gJy;
            } else {
                zr = 0; zi = 0;
            }
            while (n < b->maxIter && r2 + i2 <= 256.0) {
                if (gKind == kBurningShip) {
                    zi = fabs(2 * zr * zi) + ci;
                    zr = r2 - i2 + cr;
                } else {
                    zi = 2 * zr * zi + ci;
                    zr = r2 - i2 + cr;
                }
                r2 = zr * zr;
                i2 = zi * zi;
                n++;
            }
            if (n < b->maxIter) {
                /* smooth colouring */
                double mu = n + 1 - log(log(sqrt(r2 + i2))) / log(2.0);
                row[x] = Colour(mu, b->maxIter);
            } else {
                row[x] = 0xFF000000u;
            }
        }
    }
    return NULL;
}

static double Now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/* Compute the picture with `cores` threads; returns milliseconds. */
static double Compute(int cores)
{
    pthread_t th[256];
    Band b[256];
    double t0 = Now();
    int maxIter = MaxIter();
    if (cores > 256) cores = 256;
    for (int i = 0; i < cores; i++) {
        b[i].first = i;
        b[i].step = cores;
        b[i].maxIter = maxIter;
        pthread_create(&th[i], NULL, Render, &b[i]);
    }
    for (int i = 0; i < cores; i++)
        pthread_join(th[i], NULL);
    gLastIter = maxIter;
    return (Now() - t0) * 1000.0;
}

/* --- the window --- */

static void PStr(unsigned char *p, const char *s)
{
    size_t n = strlen(s);
    if (n > 255) n = 255;
    p[0] = (unsigned char)n;
    memcpy(p + 1, s, n);
}

static void SetStatus(void)
{
    static const char *const names[] = { "Mandelbrot set", "Julia set", "Burning Ship" };
    double zoom = 3.2 / kW / gScale;
    snprintf(gStatus, sizeof gStatus, "%s, zoom %.3gx, %d iterations: %.1f ms on %d core%s (x86-64)",
             names[gKind], zoom, gLastIter, gLastMs, gUseCores, gUseCores == 1 ? "" : "s");
}

static void DrawStatus(void)
{
    Rect r;
    unsigned char p[256];
    SetPortWindowPort(gWin);
    SetRect(&r, 0, kH, kW, kH + kStatus);
    EraseRect(&r);
    MoveTo(0, kH);
    LineTo(kW, kH);
    TextFont(0);            /* system font */
    TextSize(12);
    MoveTo(10, kH + 18);
    PStr(p, gStatus);
    DrawString(p);
    TextFont(1);            /* application font */
    TextSize(9);
    MoveTo(10, kH + 35);
    DrawString("\pClick to zoom in, Option-click to zoom out. Fractal > Fly In zooms by itself.");
}

static void Show(void)
{
    EncoreDrawPixels(gWin, 0, 0, kW, kH, gPixels, kW);
    DrawStatus();
}

static void Redraw(void)
{
    EncoreSetCursorID(4);   /* the watch while computing */
    gLastMs = Compute(gUseCores);
    SetStatus();
    Show();
    EncoreSetCursorID(0);
}

/* --- menus --- */

static void Menus(void)
{
    char item[64];
    unsigned char p[256];
    gMenus[0] = NewMenu(mApple, "\p\x14");
    AppendMenu(gMenus[0], "\pAbout Fractals\311;(-");
    AppendResMenu(gMenus[0], 'DRVR');
    gMenus[1] = NewMenu(mFile, "\pFile");
    AppendMenu(gMenus[1], "\pClose/W;(-;Quit/Q");
    gMenus[2] = NewMenu(mFractal, "\pFractal");
    AppendMenu(gMenus[2], "\pMandelbrot/M;Julia/J;Burning Ship/B;(-;Fly In/F;Reset View/R;(-;Platinum Colours");
    gMenus[3] = NewMenu(mSpeed, "\pSpeed");
    snprintf(item, sizeof item, "All %d Cores", gCores);
    PStr(p, "x");
    AppendMenu(gMenus[3], p);
    PStr(p, item);
    SetMenuItemText(gMenus[3], iAllCores, p);
    AppendMenu(gMenus[3], "\pOne Core;(-;Benchmark/K");
    for (int i = 0; i < 4; i++)
        InsertMenu(gMenus[i], 0);
    DrawMenuBar();
}

static void CheckMarks(void)
{
    CheckItem(gMenus[2], iMandelbrot, gKind == kMandelbrot);
    CheckItem(gMenus[2], iJulia, gKind == kJulia);
    CheckItem(gMenus[2], iBurningShip, gKind == kBurningShip);
    CheckItem(gMenus[2], iColours, gPalette == 1);
    CheckItem(gMenus[3], iAllCores, gUseCores == gCores);
    CheckItem(gMenus[3], iOneCore, gUseCores == 1);
}

static void ShowNote(const char *title, const char *text)
{
    unsigned char a[256], b[256];
    PStr(a, title);
    PStr(b, text);
    EncoreAlert(1 /* note */, a, b);
}

static void About(void)
{
    char text[256];
    snprintf(text, sizeof text,
             "This program runs as x86-64 code on all %d of the PC's cores, while its window and "
             "menus are Mac OS 9's own. EncoreOS native application demo.", gCores);
    ShowNote("Fractals", text);
}

static void Benchmark(void)
{
    char text[256];
    double one, all;
    EncoreSetCursorID(4);
    one = Compute(1);
    all = Compute(gCores);
    Show();
    snprintf(text, sizeof text, "One core: %.0f ms. All %d cores: %.0f ms, %.1f times as fast.",
             one, gCores, all, one / (all > 0 ? all : 1));
    gLastMs = all;
    SetStatus();
    DrawStatus();
    EncoreSetCursorID(0);
    ShowNote("Benchmark", text);
}

/* Zoom continuously towards a spot full of detail, until a click. */
static void FlyIn(void)
{
    EventRecord ev;
    int frames = 0;
    double t0 = Now();
    if (gKind != kMandelbrot) {
        gKind = kMandelbrot;
        CheckMarks();
    }
    gCx = -0.743643887037151;        /* the Seahorse Valley */
    gCy = 0.131825904205330;
    gScale = 3.2 / kW;
    for (;;) {
        gLastMs = Compute(gUseCores);
        SetStatus();
        snprintf(gStatus + strlen(gStatus), sizeof gStatus - strlen(gStatus), ", %.0f fps",
                 frames / (Now() - t0 + 1e-9));
        Show();
        frames++;
        gScale *= 0.96;
        if (gScale < 1e-14)              /* the limit of 64-bit floating point */
            gScale = 3.2 / kW;
        if (EventAvail(mDownMask | keyDownMask, &ev)) {
            GetNextEvent(mDownMask | keyDownMask, &ev);
            break;
        }
    }
    Redraw();
}

static void DoMenu(long choice)
{
    short menu = (short)(choice >> 16), item = (short)(choice & 0xFFFF);
    switch (menu) {
    case mApple:
        if (item == iAbout) About();
        else {
            unsigned char name[256];
            GetMenuItemText(gMenus[0], item, name);
            OpenDeskAcc(name);
        }
        break;
    case mFile:
        if (item == iClose || item == iQuit) exit(0);
        break;
    case mFractal:
        if (item == iMandelbrot || item == iBurningShip) {
            gKind = item == iMandelbrot ? kMandelbrot : kBurningShip;
            gCx = item == iMandelbrot ? -0.6 : -0.45;
            gCy = item == iMandelbrot ? 0.0 : -0.5;
            gScale = 3.2 / kW;
            Redraw();
        } else if (item == iJulia) {
            if (gKind == kMandelbrot) { gJx = gCx; gJy = gCy; }
            gKind = kJulia;
            gCx = 0; gCy = 0;
            gScale = 3.2 / kW;
            Redraw();
        } else if (item == iFlyIn) {
            HiliteMenu(0);
            FlyIn();
        } else if (item == iReset) {
            gCx = gKind == kMandelbrot ? -0.6 : gKind == kBurningShip ? -0.45 : 0;
            gCy = gKind == kBurningShip ? -0.5 : 0;
            gScale = 3.2 / kW;
            Redraw();
        } else if (item == iColours) {
            gPalette = !gPalette;
            Redraw();
        }
        break;
    case mSpeed:
        if (item == iAllCores) { gUseCores = gCores; Redraw(); }
        else if (item == iOneCore) { gUseCores = 1; Redraw(); }
        else if (item == iBenchmark) { HiliteMenu(0); Benchmark(); }
        break;
    }
    CheckMarks();
    HiliteMenu(0);
}

int main(void)
{
    Rect r, screen;
    EventRecord ev;

    EncoreInitToolbox();
    gCores = (int)sysconf(_SC_NPROCESSORS_ONLN);
    if (gCores < 1) gCores = 1;
    gUseCores = gCores;
    gPixels = calloc((size_t)kW * kH, sizeof *gPixels);
    Menus();
    CheckMarks();
    EncoreGetScreenBounds(&screen);
    SetRect(&r, 0, 0, kW, kH + kStatus);
    OffsetRect(&r, (short)((screen.right - kW) / 2), 60);
    gWin = NewCWindow(NULL, &r, "\pFractals", true, noGrowDocProc, (WindowPtr)-1, true, 0);
    EncoreSetArrowCursor();
    gLastMs = Compute(gUseCores);
    SetStatus();

    for (;;) {
        WindowPtr w;
        if (!WaitNextEvent(everyEvent, &ev, 30, NULL))
            continue;
        switch (ev.what) {
        case updateEvt:
            BeginUpdate(EncoreEventWindow(&ev));
            if (EncoreEventWindow(&ev) == gWin) Show();
            EndUpdate(EncoreEventWindow(&ev));
            break;
        case mouseDown:
            switch (FindWindow(ev.where, &w)) {
            case inMenuBar:
                DoMenu(MenuSelect(ev.where));
                break;
            case inSysWindow:
                SystemClick(&ev, w);
                break;
            case inDrag:
                DragWindow(w, ev.where, &screen);
                break;
            case inGoAway:
                if (TrackGoAway(w, ev.where)) exit(0);
                break;
            case inContent:
                if (w != FrontWindow()) {
                    SelectWindow(w);
                } else {
                    Point p = ev.where;
                    SetPortWindowPort(gWin);
                    GlobalToLocal(&p);
                    if (p.v < kH) {
                        gCx += (p.h - kW / 2) * gScale;
                        gCy += (p.v - kH / 2) * gScale;
                        gScale *= (ev.modifiers & optionKey) ? 2.0 : 0.4;
                        Redraw();
                    }
                }
                break;
            }
            break;
        case keyDown:
            if (ev.modifiers & cmdKey)
                DoMenu(MenuKey((short)(ev.message & charCodeMask)));
            break;
        case kHighLevelEvent:
            /* the app host has handled the Apple event; was it quit? */
            if (EncoreQuitRequested())
                exit(0);
            break;
        }
    }
}
