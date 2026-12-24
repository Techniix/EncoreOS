/*
 * Sounds as 'snd ' handles in the Mac's memory (format 1, 16 bits, an
 * extended sound header), made when first wanted. Four channels: a new
 * sound takes the one that has been quiet the longest.
 */
#include <Encore/Encore.h>
#include <Encore/Toolbox.h>
#include <pthread.h>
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

/* ---------------------------------------------------------------- music */

#define RING 4
#define PIECE_FRAMES (MU_RATE * 2)            /* two seconds to a buffer */
#define FADE 1.6

static struct {
    Handle h[RING];
    double done[RING];                        /* when the buffer will have been played */
    SndChannelPtr c;
    int broken, volume, sent;                 /* sent: the volume the channel has */
    int which, next;                          /* playing; to play after the fade (-1 none) */
    int16_t *s;
    int frames, at;
    double end, fade;                         /* when all that is queued is over; when the fade began, 0 none */
} gMu = { .volume = 150, .sent = -1, .which = -1, .next = -1 };

/* the desk where the next piece is worked out */
static struct { pthread_t th; int busy, which, frames; int16_t *s; volatile int stop, ready; } gDesk;

static void *desk_main(void *arg)
{
    (void)arg;
    gDesk.s = music_make(gDesk.which, &gDesk.frames, &gDesk.stop);
    __sync_synchronize();
    gDesk.ready = 1;
    return NULL;
}

static void desk_clear(void)
{
    if (!gDesk.busy) return;
    gDesk.stop = 1;
    pthread_join(gDesk.th, NULL);
    free(gDesk.s);
    memset(&gDesk, 0, sizeof gDesk);
}

static void desk_begin(int which)
{
    desk_clear();
    gDesk.which = which;
    gDesk.busy = pthread_create(&gDesk.th, NULL, desk_main, NULL) == 0;
}

static void silence(void)
{
    SndCommand c;
    memset(&c, 0, sizeof c);
    if (gMu.c) {
        c.cmd = flushCmd;
        SndDoImmediate(gMu.c, &c);
        c.cmd = quietCmd;
        SndDoImmediate(gMu.c, &c);
    }
    for (int k = 0; k < RING; k++) gMu.done[k] = 0;
    gMu.end = gMu.fade = 0;
}

/* one buffer: a 'snd ' of its own, two channels */
static int fill_buffer(int k)
{
    static uint8_t b[HEAD + PIECE_FRAMES * 4];
    uint8_t *x = b + 20;
    int n = gMu.frames - gMu.at < PIECE_FRAMES ? gMu.frames - gMu.at : PIECE_FRAMES;
    if (!gMu.h[k]) {
        OSErr e = noErr;
        gMu.h[k] = TempNewHandle(sizeof b, &e);
        if (e != noErr || !gMu.h[k]) gMu.h[k] = NewHandle(sizeof b);
        if (!gMu.h[k]) return 0;
        HLockHi(gMu.h[k]);
    }
    memset(b, 0, HEAD);
    w16(b, 1), w16(b + 2, 1), w16(b + 4, 5), w32(b + 6, 0xc0);       /* stereo */
    w16(b + 10, 1), w16(b + 12, 0x8000 | bufferCmd), w32(b + 16, 20);
    w32(x + 4, 2), w32(x + 8, (uint32_t)MU_RATE << 16);
    x[20] = 0xff, x[21] = 60;
    w32(x + 22, (uint32_t)n);
    w16(x + 26, 0x400d), w16(x + 28, 0xac44), w16(x + 48, 16);
    for (int i = 0; i < n * 2; i++) w16(b + HEAD + i * 2, (uint16_t)gMu.s[gMu.at * 2 + i]);
    for (long at = 0, len = HEAD + (long)n * 4; at < len; at += 32768)
        if (EncoreSetHandleData(gMu.h[k], at, b + at, len - at < 32768 ? len - at : 32768) != noErr) return 0;
    gMu.at += n;
    return n;
}

static void loudness(int v)
{
    SndCommand c;
    if (!gMu.c || v == gMu.sent) return;
    memset(&c, 0, sizeof c);
    c.cmd = volumeCmd;
    c.param2 = v << 16 | v;
    SndDoImmediate(gMu.c, &c);
    gMu.sent = v;
}

void music_volume(int v)
{
    gMu.volume = v;
    if (!v) {
        silence();
        desk_clear();
        free(gMu.s);
        gMu.s = NULL, gMu.which = gMu.next = -1;
    }
}

void music_play(int which, double t)
{
    if (!gMu.volume || gMu.broken || which < 0 || which >= MU_COUNT || (which == gMu.which && !gMu.fade) || which == gMu.next) return;
    gMu.next = which;
    desk_begin(which);
    if (gMu.s && !gMu.fade) gMu.fade = t;
}

void music_stop(double t)
{
    gMu.next = -1;
    if (gMu.s && !gMu.fade) gMu.fade = t;
}

int music_tick(double t)
{
    if (!gMu.volume || gMu.broken) return -1;
    if (gMu.fade) {
        double k = 1 - (t - gMu.fade) / FADE;
        if (k > 0) loudness((int)(gMu.volume * k));
        else {
            silence();
            free(gMu.s);
            gMu.s = NULL, gMu.which = -1;
        }
    }
    if (gMu.s && gMu.at >= gMu.frames && t > gMu.end) {      /* it is over */
        silence();
        free(gMu.s);
        gMu.s = NULL, gMu.which = -1;
    }
    if (!gMu.s && gMu.next >= 0 && gDesk.busy && gDesk.ready) {
        pthread_join(gDesk.th, NULL);
        gMu.s = gDesk.s, gMu.frames = gDesk.frames, gMu.at = 0, gMu.which = gDesk.which, gMu.next = -1;
        memset(&gDesk, 0, sizeof gDesk);
        if (!gMu.c && SndNewChannel(&gMu.c, sampledSynth, 0xc0, NULL) != noErr) gMu.c = NULL, gMu.broken = 1;
        if (!gMu.s || gMu.broken) return gMu.which = -1;
        gMu.sent = -1;
    }
    if (gMu.s && !gMu.fade) {
        loudness(gMu.volume);
        for (int k = 0; k < RING && gMu.at < gMu.frames; k++) {
            /* the buffers go round in their order: the oldest is the first to be free */
            int o = 0, n;
            for (int j = 1; j < RING; j++) if (gMu.done[j] < gMu.done[o]) o = j;
            if (gMu.done[o] && t < gMu.done[o] + 0.25) break;
            if (!(n = fill_buffer(o))) { gMu.broken = 1; break; }
            if (SndPlay(gMu.c, gMu.h[o], true) != noErr) { gMu.broken = 1; break; }
            if (gMu.end < t) gMu.end = t;
            gMu.done[o] = gMu.end += (double)n / MU_RATE;
        }
    }
    return gMu.next >= 0 ? gMu.next : gMu.which;
}

void sound_close(void)
{
    silence();
    desk_clear();
    if (gMu.c) SndDisposeChannel(gMu.c, true);
    gMu.c = NULL, gMu.volume = 0;
    for (int k = 0; k < CHANNELS; k++)
        if (gCh[k].c) SndDisposeChannel(gCh[k].c, true);
    memset(gCh, 0, sizeof gCh);
    gOff = 1;
}
