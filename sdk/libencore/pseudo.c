/*
 * libencore: the SDK's own calls (sdk/toolbox/pseudo.yaml), native side.
 * The app host's half is sdk/apphost/pseudo.c; numbers must match.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "Encore/Encore.h"
#include "encore_frame.h"

#include <string.h>

enum {
    kGetWindowPort = 16, kSetPortWindowPort, kGetPortBounds, kGetWindowPortBounds,
    kEncoreGetScreenBounds, kEncoreSetArrowCursor, kEncoreGetHandleData, kEncoreSetHandleData,
    kGetWindowKind, kGetDialogWindow, kEncoreGetMouseInWindow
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

long EncoreGetHandleData(Handle h, long offset, void *buf, long len)
{
    EncoreCall c;
    uint32_t n;
    if (len < 0 || offset < 0)
        return 0;
    if (len > (1 << 19))
        len = 1 << 19;          /* one frame: callers loop for more */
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

OSErr EncoreSetHandleData(Handle h, long offset, const void *buf, long len)
{
    EncoreCall c;
    OSErr e;
    if (len < 0 || offset < 0 || len > (1 << 19))
        return -50;             /* paramErr */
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
