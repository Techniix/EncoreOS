/*
 * libencore: the SDK's own calls (sdk/toolbox/pseudo.yaml), native side.
 * The app host's half is sdk/apphost/pseudo.c; numbers must match.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "Encore/Encore.h"
#include "encore_frame.h"
#include "../generated/callbacks.h"

#include <string.h>
#include <time.h>

enum {
    kGetWindowPort = 16, kSetPortWindowPort, kGetPortBounds, kGetWindowPortBounds,
    kEncoreGetScreenBounds, kEncoreSetArrowCursor, kEncoreGetHandleData, kEncoreSetHandleData,
    kGetWindowKind, kGetDialogWindow, kEncoreGetMouseInWindow, kEncoreDrawPixels,
    kEncoreMacMicroseconds, kEncoreAlert, kEncoreSetCursorID, kEncoreQuitRequested,
    kEncoreSetUserItem, kEncoreNextDocument, kEncoreStartupKind,
    kEncoreGetAppFile, kEncoreAsk, kEncoreDrawPixels16, kEncoreGetScreenDepth
};

static void get_rect(Rect *r, const uint8_t *m)
{
    r->top = (short)er16(m);
    r->left = (short)er16(m + 2);
    r->bottom = (short)er16(m + 4);
    r->right = (short)er16(m + 6);
}

static uint32_t call1(uint32_t fn, uint32_t a)
{
    EncoreCall c;
    uint32_t r;
    encore_begin(&c, fn, 1);
    encore_put32(&c, a);
    encore_call(&c);
    r = encore_get32(&c);
    encore_end(&c);
    return r;
}

static Rect *rect_call(uint32_t fn, uint32_t a, Rect *bounds)
{
    EncoreCall c;
    encore_begin(&c, fn, 1);
    encore_put32(&c, a);
    encore_call(&c);
    get_rect(bounds, encore_take(&c, 8));
    encore_end(&c);
    return bounds;
}

CGrafPtr GetWindowPort(WindowPtr window)
{
    return (CGrafPtr)(uintptr_t)call1(kGetWindowPort, (uint32_t)(uintptr_t)window);
}

void SetPortWindowPort(WindowPtr window)
{
    EncoreCall c;
    encore_begin(&c, kSetPortWindowPort, 0);
    encore_put32(&c, (uint32_t)(uintptr_t)window);
    encore_send(&c);
}

Rect *GetPortBounds(CGrafPtr port, Rect *bounds)
{
    return rect_call(kGetPortBounds, (uint32_t)(uintptr_t)port, bounds);
}

Rect *GetWindowPortBounds(WindowPtr window, Rect *bounds)
{
    return rect_call(kGetWindowPortBounds, (uint32_t)(uintptr_t)window, bounds);
}

Rect *EncoreGetScreenBounds(Rect *bounds)
{
    return rect_call(kEncoreGetScreenBounds, 0, bounds);
}

void EncoreSetArrowCursor(void)
{
    EncoreCall c;
    encore_begin(&c, kEncoreSetArrowCursor, 0);
    encore_send(&c);
}

static long get_piece(Handle h, long offset, void *buf, long len)
{
    EncoreCall c;
    uint32_t n;
    encore_begin(&c, kEncoreGetHandleData, 1);
    encore_put32(&c, (uint32_t)(uintptr_t)h);
    encore_put32(&c, (uint32_t)offset);
    encore_put32(&c, (uint32_t)len);
    encore_call(&c);
    n = encore_get32(&c);
    if (n)
        memcpy(buf, encore_take(&c, encore_pad4(n)), n);
    encore_end(&c);
    return (long)n;
}

static OSErr set_piece(Handle h, long offset, const void *buf, long len)
{
    EncoreCall c;
    OSErr e;
    encore_begin(&c, kEncoreSetHandleData, 1);
    encore_put32(&c, (uint32_t)(uintptr_t)h);
    encore_put32(&c, (uint32_t)offset);
    encore_put_buf(&c, buf, (uint32_t)len);
    encore_call(&c);
    e = (OSErr)(int32_t)encore_get32(&c);
    encore_end(&c);
    return e;
}

short GetWindowKind(WindowPtr window)
{
    return (short)(int32_t)call1(kGetWindowKind, (uint32_t)(uintptr_t)window);
}

WindowPtr GetDialogWindow(DialogPtr dialog)
{
    return (WindowPtr)(uintptr_t)call1(kGetDialogWindow, (uint32_t)(uintptr_t)dialog);
}

void EncoreGetMouseInWindow(WindowPtr window, Point *where)
{
    EncoreCall c;
    const uint8_t *m;
    encore_begin(&c, kEncoreGetMouseInWindow, 1);
    encore_put32(&c, (uint32_t)(uintptr_t)window);
    encore_call(&c);
    m = encore_take(&c, 4);
    where->v = (short)er16(m);
    where->h = (short)er16(m + 2);
    encore_end(&c);
}

/*
 * Pixels from native memory into a window, as 32-bit 0xAARRGGBB values
 * (alpha ignored), rowPixels apart. Sent in strips of at most 88 KB, each
 * drawn by the app host with CopyBits from a direct PixMap, so Mac OS
 * converts to the screen's depth and clips to the window as usual. The
 * window's port must be the current port's window or not: it is set for
 * the copy and put back.
 *
 * On a screen of 16 bits or fewer they go as 16-bit pixels, made here with
 * ordered dithering: half as much to carry, and Mac OS has little or nothing
 * left to convert.
 */
static short screen_depth(void)
{
    static short depth;
    static struct timespec asked;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    /* asked again now and then: the person may change it at any time */
    if (!depth || now.tv_sec - asked.tv_sec > 1 || (now.tv_sec - asked.tv_sec) * 1000 + (now.tv_nsec - asked.tv_nsec) / 1000000 > 500) {
        depth = EncoreGetScreenDepth();
        asked = now;
    }
    return depth;
}

short EncoreGetScreenDepth(void)
{
    return (short)(int32_t)call1(kEncoreGetScreenDepth, 0);
}

void EncoreDrawPixels16(WindowPtr window, short left, short top, short width, short height,
                        const uint16_t *pixels, long rowPixels)
{
    int rows_per = width > 0 ? (88 * 1024) / (((width + 1) & ~1) * 2) : 0;
    if (width <= 0 || height <= 0)
        return;
    if (rows_per < 1)
        rows_per = 1;
    for (int y = 0; y < height; y += rows_per) {
        int n = height - y < rows_per ? height - y : rows_per, row = ((width + 1) & ~1) * 2;
        EncoreCall c;
        uint8_t *m;
        encore_begin(&c, kEncoreDrawPixels16, 0);
        encore_put32(&c, (uint32_t)(uintptr_t)window);
        encore_put32(&c, (uint32_t)(uint16_t)left << 16 | (uint16_t)(top + y));
        encore_put32(&c, (uint32_t)(uint16_t)width << 16 | (uint16_t)n);
        m = encore_space(&c, (uint32_t)row * (uint32_t)n);
        for (int r = 0; r < n; r++) {
            const uint16_t *src = pixels + (size_t)(y + r) * (size_t)rowPixels;
            uint8_t *d = m + (size_t)r * (size_t)row;
            for (int x = 0; x < width; x++) {
                d[2 * x] = (uint8_t)(src[x] >> 8);
                d[2 * x + 1] = (uint8_t)src[x];
            }
        }
        encore_send(&c);
    }
}

/* 5 bits a colour, the rounding spread over four by four pixels */
static void to_16(uint16_t *out, const uint32_t *in, int n, int y)
{
    static const uint8_t bayer[4][4] = { { 0, 4, 1, 5 }, { 6, 2, 7, 3 }, { 1, 5, 0, 4 }, { 7, 3, 6, 2 } };
    const uint8_t *b = bayer[y & 3];
    for (int x = 0; x < n; x++) {
        uint32_t p = in[x], d = b[x & 3], r = (p >> 16 & 255) + d, g = (p >> 8 & 255) + d, l = (p & 255) + d;
        if (r > 255) r = 255;
        if (g > 255) g = 255;
        if (l > 255) l = 255;
        out[x] = (uint16_t)((r >> 3) << 10 | (g >> 3) << 5 | l >> 3);
    }
}

void EncoreDrawPixels(WindowPtr window, short left, short top, short width, short height,
                      const uint32_t *pixels, long rowPixels)
{
    int rows_per;
    if (width <= 0 || height <= 0)
        return;
    if (width <= 4096 && screen_depth() <= 16) {
        uint16_t small[44 * 1024];
        int rows = 44 * 1024 / (width + 1);
        for (int y = 0; y < height; y += rows) {
            int n = height - y < rows ? height - y : rows;
            for (int r = 0; r < n; r++) to_16(small + r * width, pixels + (size_t)(y + r) * (size_t)rowPixels, width, top + y + r);
            EncoreDrawPixels16(window, left, (short)(top + y), width, (short)n, small, width);
        }
        return;
    }
    if (width > 16384) {
        /* wider than any screen: draw it in two halves */
        EncoreDrawPixels(window, left, top, 16384, height, pixels, rowPixels);
        EncoreDrawPixels(window, (short)(left + 16384), top, (short)(width - 16384), height,
                         pixels + 16384, rowPixels);
        return;
    }
    rows_per = (88 * 1024) / (width * 4);
    if (rows_per < 1)
        rows_per = 1;
    for (int y = 0; y < height; y += rows_per) {
        int n = height - y < rows_per ? height - y : rows_per;
        EncoreCall c;
        uint8_t *m;
        encore_begin(&c, kEncoreDrawPixels, 0);
        encore_put32(&c, (uint32_t)(uintptr_t)window);
        encore_put32(&c, (uint32_t)(uint16_t)left << 16 | (uint16_t)(top + y));
        encore_put32(&c, (uint32_t)(uint16_t)width << 16 | (uint16_t)n);
        m = encore_space(&c, (uint32_t)width * n * 4);
        for (int r = 0; r < n; r++) {
            const uint32_t *src = pixels + (size_t)(y + r) * rowPixels;
            uint8_t *d = m + (size_t)r * width * 4;
            for (int x = 0; x < width; x++)
                ew32(d + 4 * x, src[x] & 0x00FFFFFF);
        }
        encore_send(&c);
    }
}

/* Mac OS's microsecond clock (Microseconds), for timing against the Mac */
unsigned long long EncoreMacMicroseconds(void)
{
    EncoreCall c;
    unsigned long long v;
    encore_begin(&c, kEncoreMacMicroseconds, 1);
    encore_call(&c);
    v = (unsigned long long)encore_get32(&c) << 32;
    v |= encore_get32(&c);
    encore_end(&c);
    return v;
}

/*
 * A Mac OS alert without resources (the Appearance Manager's StandardAlert):
 * alertType 0 stop, 1 note, 2 caution; explanation may be NULL. Returns the
 * item hit (1, OK).
 */
short EncoreAlert(short alertType, ConstStr255Param error, ConstStr255Param explanation)
{
    EncoreCall c;
    short r;
    encore_begin(&c, kEncoreAlert, 1);
    encore_put32(&c, (uint32_t)(int32_t)alertType);
    encore_put_pstr(&c, error);
    encore_put_pstr(&c, explanation);
    encore_call(&c);
    r = (short)(int32_t)encore_get32(&c);
    encore_end(&c);
    return r;
}

/*
 * A question with buttons of one's own (the Appearance Manager's standard
 * alert): the default button at the right, "cancel" beside it and "no" at
 * the left, as Save, Cancel and Don't Save stand. An empty string leaves a
 * button out. Returns 1 yes, 2 cancel, 3 no.
 */
short EncoreAsk(ConstStr255Param question, ConstStr255Param explanation, ConstStr255Param yes, ConstStr255Param no, ConstStr255Param cancel)
{
    EncoreCall c;
    short r;
    encore_begin(&c, kEncoreAsk, 1);
    encore_put_pstr(&c, question);
    encore_put_pstr(&c, explanation);
    encore_put_pstr(&c, yes);
    encore_put_pstr(&c, no);
    encore_put_pstr(&c, cancel);
    encore_call(&c);
    r = (short)(int32_t)encore_get32(&c);
    encore_end(&c);
    return r;
}

/* The cursor with this 'CURS' ID (watchCursor is 4); 0 for the arrow. */
void EncoreSetCursorID(short cursorID)
{
    EncoreCall c;
    encore_begin(&c, kEncoreSetCursorID, 0);
    encore_put32(&c, (uint32_t)(int32_t)cursorID);
    encore_send(&c);
}

/*
 * True once Mac OS has asked the application to quit (the Finder's Shut
 * Down or Restart, or another program's quit Apple event). Apple events are
 * handled by the app host when WaitNextEvent (or GetNextEvent, EventAvail)
 * returns kHighLevelEvent; check this then, and at least every event loop.
 */
Boolean EncoreQuitRequested(void)
{
    EncoreCall c;
    Boolean r;
    encore_begin(&c, kEncoreQuitRequested, 1);
    encore_call(&c);
    r = encore_get32(&c) != 0;
    encore_end(&c);
    return r;
}

void EncoreSetUserItem(DialogPtr dialog, short item, UserItemUPP proc)
{
    EncoreCall c;
    encore_begin(&c, kEncoreSetUserItem, 0);
    encore_put32(&c, (uint32_t)(uintptr_t)dialog);
    encore_put32(&c, (uint32_t)(int32_t)item);
    encore_put32(&c, encore_cb_ref(ENCORE_CB_UserItemUPP, (void (*)(void))proc));
    encore_send(&c);
}

/* --- file data larger than a frame (annotations.yaml "chunked") --- */

OSErr encore_whole_FSRead(INTEGER rn, LONGINT *count, void *buffp);
OSErr encore_whole_FSWrite(INTEGER rn, LONGINT *count, const void *buffp);

#define CHUNK (64L << 10)

OSErr FSRead(INTEGER rn, LONGINT *count, void *buffp)
{
    LONGINT want = *count, done = 0;
    OSErr err = noErr;
    while (done < want) {
        LONGINT n = want - done < CHUNK ? want - done : CHUNK, asked = n;
        err = encore_whole_FSRead(rn, &n, (char *)buffp + done);
        if (n < 0 || n > asked)
            n = 0;
        done += n;
        if (err != noErr || n < asked)
            break;
    }
    *count = done;
    return err;
}

OSErr FSWrite(INTEGER rn, LONGINT *count, const void *buffp)
{
    LONGINT want = *count, done = 0;
    OSErr err = noErr;
    while (done < want) {
        LONGINT n = want - done < CHUNK ? want - done : CHUNK, asked = n;
        err = encore_whole_FSWrite(rn, &n, (const char *)buffp + done);
        if (n < 0 || n > asked)
            n = 0;
        done += n;
        if (err != noErr || n < asked)
            break;
    }
    *count = done;
    return err;
}

Boolean EncoreNextDocument(FSSpec *spec, Boolean *print)
{
    EncoreCall c;
    Boolean got, pr;
    encore_begin(&c, kEncoreNextDocument, 1);
    encore_call(&c);
    got = encore_get32(&c) != 0;
    if (got) {
        pr = encore_get32(&c) != 0;
        spec->vRefNum = (INTEGER)(int32_t)encore_get32(&c);
        spec->parID = (LONGINT)encore_get32(&c);
        memcpy(spec->name, encore_take(&c, 64), 64);
        if (print)
            *print = pr;
    }
    encore_end(&c);
    return got;
}

OSErr EncoreGetAppFile(FSSpec *spec)
{
    EncoreCall c;
    OSErr e;
    encore_begin(&c, kEncoreGetAppFile, 1);
    encore_call(&c);
    e = (OSErr)(int32_t)encore_get32(&c);
    spec->vRefNum = (INTEGER)(int32_t)encore_get32(&c);
    spec->parID = (LONGINT)encore_get32(&c);
    memcpy(spec->name, encore_take(&c, 64), 64);
    encore_end(&c);
    return e;
}

/* What the packer put behind the app host in the application's own file
   (add_application's DATA): the last 16 bytes say where it lies. */
static short gDataRef;
static long gDataAt, gDataSize = -1;

long EncoreAppDataSize(void)
{
    static const unsigned char mark[8] = "EncoreDT";
    unsigned char t[16];
    FSSpec f;
    LONGINT eof = 0, n = 16;
    if (gDataSize >= 0)
        return gDataSize;
    gDataSize = 0;
    if (EncoreGetAppFile(&f) != noErr || FSpOpenDF(&f, fsRdPerm, &gDataRef) != noErr)
        return 0;
    if (GetEOF(gDataRef, &eof) == noErr && eof > 16 && SetFPos(gDataRef, fsFromStart, eof - 16) == noErr &&
        FSRead(gDataRef, &n, (Ptr)t) == noErr && n == 16 && !memcmp(t, mark, 8)) {
        gDataAt = (long)((uint32_t)t[8] << 24 | (uint32_t)t[9] << 16 | (uint32_t)t[10] << 8 | t[11]);
        gDataSize = (long)((uint32_t)t[12] << 24 | (uint32_t)t[13] << 16 | (uint32_t)t[14] << 8 | t[15]);
        if (gDataAt < 0 || gDataSize < 0 || gDataAt + gDataSize > eof - 16)
            gDataSize = 0;
    }
    return gDataSize;
}

long EncoreReadAppData(long offset, void *buf, long len)
{
    LONGINT n;
    long size = EncoreAppDataSize();
    if (offset < 0 || offset >= size || len <= 0)
        return 0;
    n = (LONGINT)(len < size - offset ? len : size - offset);
    if (SetFPos(gDataRef, fsFromStart, (LONGINT)(gDataAt + offset)) != noErr)
        return 0;
    FSRead(gDataRef, &n, (Ptr)buf);
    return n;
}

short EncoreStartupKind(void)
{
    EncoreCall c;
    short r;
    encore_begin(&c, kEncoreStartupKind, 1);
    encore_call(&c);
    r = (short)encore_get32(&c);
    encore_end(&c);
    return r;
}

/* any size: 64 KB a call (a call's arguments fit in one record) */
long EncoreGetHandleData(Handle h, long offset, void *buf, long len)
{
    long done = 0;
    if (len < 0 || offset < 0)
        return 0;
    while (done < len) {
        long want = len - done < (64 << 10) ? len - done : (64 << 10);
        long n = get_piece(h, offset + done, (char *)buf + done, want);
        done += n;
        if (n < want)
            break;               /* the end of the handle */
    }
    return done;
}

OSErr EncoreSetHandleData(Handle h, long offset, const void *buf, long len)
{
    long done = 0;
    if (len < 0 || offset < 0)
        return -50;              /* paramErr */
    while (done < len) {
        long n = len - done < (64 << 10) ? len - done : (64 << 10);
        OSErr e = set_piece(h, offset + done, (const char *)buf + done, n);
        if (e)
            return e;
        done += n;
    }
    return 0;
}
