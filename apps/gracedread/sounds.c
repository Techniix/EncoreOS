/*
 * Sounds as 'snd ' handles in the Mac's memory (format 1, 16 bits, an
 * extended sound header). Effects are unpacked when first wanted and kept;
 * six channels play them, a new sound taking the one that has been quiet
 * the longest. Music and the background are streams: a ring of handles
 * filled in turn and queued on a channel of their own.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include <Encore/Encore.h>
#include <Encore/Toolbox.h>
#include <stdlib.h>
#include <string.h>

#include "sounds.h"

#define CHANNELS 6
#define TAKES 8
#define KEEP (12L << 20)          /* unpacked effects kept at most, in bytes */
#define volumeCmd 46              /* Sound Manager 3's, not in Multiversal Interfaces */
#define HEAD (20 + 64)

static struct { Handle h[TAKES]; int n[TAKES]; double used[TAKES], last, again[TAKES]; uint8_t turn; } gSnd[SN_COUNT];
static struct { SndChannelPtr c; double until; int small; } gCh[CHANNELS];
static int gOff, gBroken;
static long gKept;

static void w16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void w32(uint8_t *p, uint32_t v) { w16(p, v >> 16); w16(p + 2, v & 0xffff); }

/* the 84 bytes before the samples */
static void head(uint8_t *b, int channels, int n, int rate)
{
    uint8_t *x = b + 20;
    memset(b, 0, HEAD);
    w16(b, 1);                           /* format 1 */
    w16(b + 2, 1);                       /* one kind of synthesiser: */
    w16(b + 4, 5);                       /* sampled sound */
    w32(b + 6, channels == 2 ? 0xc0 : 0x80);
    w16(b + 10, 1);                      /* one command: */
    w16(b + 12, 0x8000 | bufferCmd);
    w32(b + 16, 20);                     /* where its header is */
    w32(x + 4, (uint32_t)channels);
    w32(x + 8, (uint32_t)rate << 16);
    x[20] = 0xff;                        /* an extended header */
    x[21] = 60;
    w32(x + 22, (uint32_t)n);
    w16(x + 26, 0x400e);                 /* the rate again, in 80 bits: 44100 = 1.0101100010001 x 2^15 */
    w16(x + 28, 0xac44);
    w16(x + 48, 16);
}

static Handle room(long size)
{
    OSErr e = noErr;                     /* the system's spare memory first; the application's own is small */
    Handle h = TempNewHandle(size, &e);
    if (e != noErr || !h) h = NewHandle(size);
    return h;
}

static int pour(Handle h, const uint8_t *b, long len)
{
    for (long at = 0; at < len; at += 32768)
        if (EncoreSetHandleData(h, at, b + at, len - at < 32768 ? len - at : 32768) != noErr) return 0;
    return 1;
}

/* effects not heard for longest make room for others */
static void sweep(double t)
{
    while (gKept > KEEP) {
        int bw = -1, bk = 0;
        double best = t - 20;
        for (int w = 0; w < SN_COUNT; w++)
            for (int k = 0; k < TAKES; k++)
                if (gSnd[w].h[k] && gSnd[w].used[k] < best) best = gSnd[w].used[k], bw = w, bk = k;
        if (bw < 0) return;
        DisposeHandle(gSnd[bw].h[bk]);
        gKept -= HEAD + (long)gSnd[bw].n[bk] * 2;
        gSnd[bw].h[bk] = NULL, gSnd[bw].again[bk] = 0;
    }
}

static Handle load(int which, int take, double t)
{
    int n = 0;
    int16_t *s;
    uint8_t *b;
    Handle h = NULL;
    if (gSnd[which].h[take] || t < gSnd[which].again[take])
        return gSnd[which].h[take];
    gSnd[which].again[take] = t + 30;    /* no room for it now: not asked again at once */
    sweep(t);
    s = bank_sound(which, take, &n);
    b = s ? malloc(HEAD + (size_t)n * 2) : NULL;
    if (b && (h = room(HEAD + (long)n * 2))) {
        head(b, 1, n, BANK_RATE);
        for (int i = 0; i < n; i++) w16(b + HEAD + i * 2, (uint16_t)s[i]);
        if (pour(h, b, HEAD + (long)n * 2)) {
            HLockHi(h);                  /* it is played from where it lies */
            gKept += HEAD + (long)n * 2;
        } else {
            DisposeHandle(h);
            h = NULL;
        }
    }
    free(s), free(b);
    gSnd[which].h[take] = h;
    gSnd[which].n[take] = n;
    return h;
}

static void now_do(SndChannelPtr c, int cmd, long p2)
{
    SndCommand k;
    memset(&k, 0, sizeof k);
    k.cmd = (short)cmd;
    k.param2 = p2;
    SndDoImmediate(c, &k);
}

static void play(int which, int volume, int pan, double t, int small)
{
    int best = -1, busy = 0, take, n, l, r;
    Handle h;
    if (gOff || gBroken || which < 0 || which >= SN_COUNT || t - gSnd[which].last < 0.25 || volume < 8)
        return;
    n = bank_takes(which) < TAKES ? bank_takes(which) : TAKES;
    take = gSnd[which].turn % n;
    if (!(h = load(which, take, t))) {
        gSnd[which].turn++;
        return;
    }
    for (int k = 0; k < CHANNELS; k++) busy += gCh[k].small && gCh[k].until > t;
    if (small && busy >= CHANNELS / 2)
        return;
    for (int k = 0; k < CHANNELS && best < 0; k++)
        if (gCh[k].until <= t) best = k;
    if (best < 0 && small)
        return;                          /* all are busy: a small sound can be spared */
    /* in place of a small one; or else of what is over first */
    for (int k = 0; k < CHANNELS && best < 0; k++)
        if (gCh[k].small) best = k;
    if (best < 0) {
        best = 0;
        for (int k = 1; k < CHANNELS; k++)
            if (gCh[k].until < gCh[best].until) best = k;
    }
    if (!gCh[best].c && SndNewChannel(&gCh[best].c, sampledSynth, 0x80 /* mono */, NULL) != noErr) {
        gCh[best].c = NULL;
        gBroken = best == 0;             /* no sound here at all: do not ask again */
        gCh[best].until = 1e18;
        return;
    }
    /* the next one is another take, but not always the one after */
    gSnd[which].turn = (uint8_t)(gSnd[which].turn + 1 + (n > 2 && rand() % 3 == 0));
    if (pan < -100) pan = -100;
    if (pan > 100) pan = 100;
    l = pan > 0 ? volume * (130 - pan) / 130 : volume, r = pan < 0 ? volume * (130 + pan) / 130 : volume;
    now_do(gCh[best].c, quietCmd, 0);
    now_do(gCh[best].c, flushCmd, 0);
    now_do(gCh[best].c, volumeCmd, (long)r << 16 | l);    /* 256 is as recorded, each side */
    if (SndPlay(gCh[best].c, h, true) == noErr) {
        gSnd[which].last = gSnd[which].used[take] = t;
        gCh[best].until = t + (double)gSnd[which].n[take] / BANK_RATE;
        gCh[best].small = small;
    }
}

void sound_play(int which, int volume, int pan, double t) { play(which, volume, pan, t, 0); }
void sound_small(int which, int volume, int pan, double t) { play(which, volume, pan, t, 1); }

/* --------------------------------------------------------------- streams */

#define RING 8                             /* so much is ready that a menu can be held open for a while */
#define MOST (BANK_RATE * 2)              /* frames in the largest buffer */

typedef struct {
    Handle h[RING];
    double done[RING];                    /* when the buffer will have been played */
    double end;                           /* when all that is queued is over */
    SndChannelPtr c;
    int frames;                           /* in a buffer */
    int broken, sent, over;               /* sent: the volume the channel has; over: nothing left to read */
} Stream;

static int16_t gPcm[MOST * 2];

static void silence(Stream *s)
{
    if (s->c) now_do(s->c, flushCmd, 0), now_do(s->c, quietCmd, 0);
    for (int k = 0; k < RING; k++) s->done[k] = 0;
    s->end = 0;
}

static int ready(Stream *s)
{
    if (!s->c && !s->broken) {
        if (SndNewChannel(&s->c, sampledSynth, 0xc0 /* stereo */, NULL) != noErr) s->c = NULL, s->broken = 1;
        s->sent = -1;
    }
    return !s->broken;
}

static void loudness(Stream *s, int v)
{
    if (s->c && v != s->sent) now_do(s->c, volumeCmd, (long)v << 16 | v), s->sent = v;
}

/* the buffer to be filled next, or -1 while all are waiting to be played */
static int spare(const Stream *s, double t)
{
    int o = 0;
    for (int j = 1; j < RING; j++) if (s->done[j] < s->done[o]) o = j;
    return s->done[o] && t < s->done[o] + 0.25 ? -1 : o;
}

/* queues n frames of gPcm */
static void queue(Stream *s, int k, int n, double t)
{
    static uint8_t b[HEAD + MOST * 4];
    if (!s->h[k]) {
        if (!(s->h[k] = room(HEAD + (long)s->frames * 4))) { s->broken = 1; return; }
        HLockHi(s->h[k]);
    }
    head(b, 2, n, BANK_RATE);
    for (int i = 0; i < n * 2; i++) w16(b + HEAD + i * 2, (uint16_t)gPcm[i]);
    if (!pour(s->h[k], b, HEAD + (long)n * 4) || SndPlay(s->c, s->h[k], true) != noErr) { s->broken = 1; return; }
    if (s->end < t) s->end = t;
    s->done[k] = s->end += (double)n / BANK_RATE;
}

/* ---------------------------------------------------------------- music */

#define FADE 1.6
#define FETCH (96 << 10)                  /* bytes at a time */

static struct {
    Stream s;
    MuPiece *p;
    int can;                              /* it has been fetched */
    int volume, which, next;              /* playing; to play after the fade (-1 none) */
    double fade;                          /* when the fade began, 0 none */
} gMu = { .s.frames = MU_RATE * 2, .volume = 150, .which = -1, .next = -1 };

static void lay_down(void)
{
    silence(&gMu.s);
    music_shut(gMu.p);
    gMu.p = NULL, gMu.which = -1, gMu.fade = 0;
}

void music_volume(int v)
{
    gMu.volume = v;
    if (!v) lay_down(), gMu.next = -1;
}

void music_play(int which, double t)
{
    if (!gMu.volume || gMu.s.broken || which < 0 || which >= MU_COUNT || (which == gMu.which && !gMu.fade) || which == gMu.next) return;
    gMu.next = which;
    if (gMu.p && !gMu.fade) gMu.fade = t;
}

void music_stop(double t)
{
    gMu.next = -1;
    if (gMu.p && !gMu.fade) gMu.fade = t;
}

int music_tick(double t)
{
    int k;
    if (!gMu.volume || gMu.s.broken) return -1;
    if (gMu.fade) {
        double f = 1 - (t - gMu.fade) / FADE;
        if (f > 0) loudness(&gMu.s, (int)(gMu.volume * f));
        else lay_down();
    }
    if (gMu.p && gMu.s.over && t > gMu.s.end) lay_down();
    if (!gMu.p && gMu.next >= 0) {
        gMu.which = gMu.next, gMu.next = -1;
        if (!ready(&gMu.s) || !(gMu.p = music_open(gMu.which))) return gMu.which = -1;
        gMu.s.over = gMu.can = 0;
    }
    if (gMu.p && !gMu.can && (gMu.can = music_ready(gMu.p, FETCH)) < 0) lay_down();
    if (gMu.p && gMu.can && !gMu.fade) {
        loudness(&gMu.s, gMu.volume);
        if (!gMu.s.over && (k = spare(&gMu.s, t)) >= 0) {
            int n = music_read(gMu.p, gPcm, gMu.s.frames);
            gMu.s.over = n < gMu.s.frames;
            if (n) queue(&gMu.s, k, n, t);
        }
    }
    return gMu.next >= 0 ? gMu.next : gMu.which;
}

/* ------------------------------------------------------- the background */

static struct {
    Stream s;
    Bed *b[BED_COUNT];
    float level[BED_COUNT];
    uint8_t want[BED_COUNT], gone[BED_COUNT];
} gBeds = { .s.frames = BANK_RATE };

void beds_want(const uint8_t want[BED_COUNT]) { memcpy(gBeds.want, want, BED_COUNT); }

void beds_tick(double t)
{
    static int16_t one[BANK_RATE * 2];
    static float sum[BANK_RATE * 2];
    int k, any = 0;
    if (gBeds.s.broken || gOff) return;
    for (int i = 0; i < BED_COUNT; i++) {
        if (gBeds.want[i] && !gBeds.b[i] && !gBeds.gone[i] && !(gBeds.b[i] = bed_open(i))) gBeds.gone[i] = 1;
        if (gBeds.b[i] && bed_ready(gBeds.b[i], FETCH) < 0) bed_shut(gBeds.b[i]), gBeds.b[i] = NULL, gBeds.gone[i] = 1;
        any |= gBeds.b[i] != NULL;
    }
    if (!any || (k = spare(&gBeds.s, t)) < 0 || !ready(&gBeds.s)) return;
    loudness(&gBeds.s, 256);
    memset(sum, 0, sizeof sum);
    for (int i = 0; i < BED_COUNT; i++) {
        float from = gBeds.level[i], to = (float)gBeds.want[i] / 256;
        if (!gBeds.b[i] && !gBeds.want[i]) continue;
        if (!gBeds.b[i] || bed_ready(gBeds.b[i], 0) != 1) continue;               /* still on its way */
        if (to > from + 0.34f) to = from + 0.34f;
        if (to < from - 0.34f) to = from - 0.34f;
        bed_read(gBeds.b[i], one, BANK_RATE);
        for (int j = 0; j < BANK_RATE; j++) {
            float v = from + (to - from) * (float)j / BANK_RATE;
            sum[j * 2] += one[j * 2] * v, sum[j * 2 + 1] += one[j * 2 + 1] * v;
        }
        gBeds.level[i] = to;
        if (to <= 0) bed_shut(gBeds.b[i]), gBeds.b[i] = NULL;
    }
    for (int j = 0; j < BANK_RATE * 2; j++) gPcm[j] = (int16_t)(sum[j] > 32000 ? 32000 : sum[j] < -32000 ? -32000 : sum[j]);
    queue(&gBeds.s, k, BANK_RATE, t);
}

void sound_off(int off)
{
    gOff = off;
    if (!off) return;
    for (int k = 0; k < CHANNELS; k++)
        if (gCh[k].c) now_do(gCh[k].c, flushCmd, 0), now_do(gCh[k].c, quietCmd, 0);
    silence(&gBeds.s);
}

void sound_close(void)
{
    lay_down();
    gMu.volume = 0;
    sound_off(1);
    for (int i = 0; i < BED_COUNT; i++) bed_shut(gBeds.b[i]), gBeds.b[i] = NULL;
    if (gMu.s.c) SndDisposeChannel(gMu.s.c, true);
    if (gBeds.s.c) SndDisposeChannel(gBeds.s.c, true);
    gMu.s.c = gBeds.s.c = NULL;
    for (int k = 0; k < CHANNELS; k++)
        if (gCh[k].c) SndDisposeChannel(gCh[k].c, true);
    memset(gCh, 0, sizeof gCh);
}
