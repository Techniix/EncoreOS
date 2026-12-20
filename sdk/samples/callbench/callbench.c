/*
 * CallBench: what a Toolbox call costs from native code (docs/native-sdk.md,
 * section 10). Results are drawn in the window and written to
 * $HOME/callbench.txt (the app's data folder on the PC).
 *
 * SPDX-License-Identifier: MIT
 */
#include <Encore/Encore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static void line(short y, const char *s)
{
    unsigned char p[256];
    size_t n = strlen(s);
    if (n > 255) n = 255;
    p[0] = (unsigned char)n;
    memcpy(p + 1, s, n);
    MoveTo(16, y);
    DrawString(p);
}

int main(void)
{
    Rect r;
    WindowPtr w;
    EventRecord ev;
    char res[6][128];
    double t0, t;
    long i, sum = 0;
    enum { kAnswered = 20000, kBatched = 200000, kW = 640, kH = 360 };
    uint32_t *px = malloc(sizeof(uint32_t) * kW * kH);
    FILE *f;

    EncoreInitToolbox();
    SetRect(&r, 40, 50, 40 + kW, 50 + kH + 120);
    w = NewCWindow(NULL, &r, "\pCallBench", true, noGrowDocProc, (WindowPtr)-1, true, 0);
    SetPortWindowPort(w);

    t0 = now();
    for (i = 0; i < kAnswered; i++)
        sum += TickCount();
    t = now() - t0;
    snprintf(res[0], sizeof res[0], "Answered call (TickCount): %.1f us each (%d calls)", t * 1e6 / kAnswered, kAnswered);

    t0 = now();
    for (i = 0; i < kBatched; i++) {
        MoveTo((short)(i % 600), 10);
        LineTo((short)(i % 600), 11);
    }
    (void)TickCount();              /* waits for all of them */
    t = now() - t0;
    snprintf(res[1], sizeof res[1], "Batched call (MoveTo/LineTo): %.2f us each (%d calls)", t * 1e6 / (2 * kBatched), 2 * kBatched);

    for (i = 0; i < kW * kH; i++)
        px[i] = 0xFF000000u | (uint32_t)((i % kW) * 255 / kW) << 16 | (uint32_t)((i / kW) * 255 / kH) << 8 | 0x80;
    t0 = now();
    for (i = 0; i < 10; i++)
        EncoreDrawPixels(w, 0, 0, kW, kH, px, kW);
    (void)TickCount();
    t = now() - t0;
    snprintf(res[2], sizeof res[2], "EncoreDrawPixels %dx%d: %.1f ms each, %.0f MB/s", kW, kH, t * 100,
             10.0 * kW * kH * 4 / t / 1e6);
    snprintf(res[3], sizeof res[3], "(sum %ld)", sum & 1);

    f = fopen("callbench.txt", "w");
    if (f) {
        for (i = 0; i < 3; i++) fprintf(f, "%s\n", res[i]);
        fclose(f);
    }
    for (;;) {
        WaitNextEvent(everyEvent, &ev, 30, NULL);
        if (ev.what == updateEvt) {
            BeginUpdate(w);
            EncoreDrawPixels(w, 0, 0, kW, kH, px, kW);
            for (i = 0; i < 3; i++) line((short)(kH + 30 + 22 * i), res[i]);
            line(kH + 100, "Click to quit.");
            EndUpdate(w);
        } else if (ev.what == mouseDown || ev.what == keyDown) {
            break;
        }
    }
    return 0;
}
