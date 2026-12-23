/*
 * Sounds as 'snd ' handles in the Mac's memory (format 1, 16 bits, an
 * extended sound header), made when first wanted. Four channels: a new
 * sound takes the one that has been quiet the longest.
 */
#include <Encore/Encore.h>
#include <Encore/Toolbox.h>
#include <stdlib.h>
#include <string.h>

#include "sounds.h"

#define CHANNELS 4
#define volumeCmd 46              /* Sound Manager 3's, not in Multiversal Interfaces */
#define HEAD (20 + 64)

static struct { Handle h; int n, tried; double last; } gSnd[TN_COUNT];
static struct { SndChannelPtr c; double until; } gCh[CHANNELS];
static int gOff, gBroken;

static void w16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void w32(uint8_t *p, uint32_t v) { w16(p, v >> 16); w16(p + 2, v & 0xffff); }

static Handle load(int which)
{
    int n = 0;
    int16_t *s;
    uint8_t *b;
    Handle h;
    if (gSnd[which].tried)
        return gSnd[which].h;
    gSnd[which].tried = 1;
    s = tone_make(which, &n);
    b = s ? calloc(1, HEAD + (size_t)n * 2) : NULL;
    h = NULL;
    if (b) {
        OSErr e = noErr;                 /* the system's spare memory first; the application's own is small */
        h = TempNewHandle(HEAD + n * 2, &e);
        if (e != noErr || !h) h = NewHandle(HEAD + n * 2);
    }
    if (h) {
        uint8_t *x = b + 20;
        w16(b, 1);                       /* format 1 */
        w16(b + 2, 1);                   /* one kind of synthesiser: */
        w16(b + 4, 5);                   /* sampled sound */
        w32(b + 6, 0x80);                /* mono */
        w16(b + 10, 1);                  /* one command: */
        w16(b + 12, 0x8000 | bufferCmd);
        w32(b + 16, 20);                 /* where its header is */
        w32(x + 4, 1);                   /* channels */
        w32(x + 8, (uint32_t)TN_RATE << 16);
        x[20] = 0xff;                    /* an extended header */
        x[21] = 60;
        w32(x + 22, (uint32_t)n);
        w16(x + 26, 0x400d);             /* the rate again, in 80 bits: 22050 = 1.0101100010001 x 2^14 */
        w16(x + 28, 0xac44);
        w16(x + 48, 16);
        for (int i = 0; i < n; i++) w16(b + HEAD + i * 2, (uint16_t)s[i]);
        for (long at = 0, len = HEAD + n * 2; at < len; at += 32768)
            if (EncoreSetHandleData(h, at, b + at, len - at < 32768 ? len - at : 32768) != noErr) {
                DisposeHandle(h);
                h = NULL;
                break;
            }
        if (h) HLockHi(h);               /* it is played from where it lies */
    }
    free(s), free(b);
    gSnd[which].h = h;
    gSnd[which].n = n;
    return h;
}

void sound_play(int which, int volume, double t)
{
    int best = 0;
    SndCommand c;
    Handle h;
    if (gOff || gBroken || which < 0 || which >= TN_COUNT || t - gSnd[which].last < 0.25 || volume < 8 || !(h = load(which)))
        return;
    for (int k = 1; k < CHANNELS; k++)
        if (gCh[k].until < gCh[best].until) best = k;
    if (gCh[best].until > t && gSnd[which].n < TN_RATE)
        return;                          /* all are busy: a small sound can be spared */
    if (!gCh[best].c && SndNewChannel(&gCh[best].c, sampledSynth, 0x80 /* mono */, NULL) != noErr) {
        gCh[best].c = NULL;
        gBroken = best == 0;             /* no sound here at all: do not ask again */
        gCh[best].until = 1e18;
        return;
    }
    memset(&c, 0, sizeof c);
    c.cmd = quietCmd;
    SndDoImmediate(gCh[best].c, &c);
    c.cmd = flushCmd;
    SndDoImmediate(gCh[best].c, &c);
    c.cmd = volumeCmd;
    c.param2 = volume << 16 | volume;    /* 256 is as recorded, each side */
    SndDoImmediate(gCh[best].c, &c);
    if (SndPlay(gCh[best].c, h, true) == noErr) {
        gSnd[which].last = t;
        gCh[best].until = t + (double)gSnd[which].n / TN_RATE;
    }
}

void sound_off(int off)
{
    gOff = off;
}

void sound_close(void)
{
    for (int k = 0; k < CHANNELS; k++)
        if (gCh[k].c) SndDisposeChannel(gCh[k].c, true);
    memset(gCh, 0, sizeof gCh);
    gOff = 1;
}
