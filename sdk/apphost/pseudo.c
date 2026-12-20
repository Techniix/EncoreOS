/*
 * The SDK's own calls (sdk/toolbox/pseudo.yaml), app host side: mostly
 * Carbon's accessors, which Mac OS 9 has only with CarbonLib, done here by
 * reading the classic structures. The native half is
 * sdk/libencore/pseudo.c; numbers must match.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "apphost.h"

enum {
    kGetWindowPort = 16, kSetPortWindowPort, kGetPortBounds, kGetWindowPortBounds,
    kEncoreGetScreenBounds, kEncoreSetArrowCursor, kEncoreGetHandleData, kEncoreSetHandleData,
    kGetWindowKind, kGetDialogWindow, kEncoreGetMouseInWindow
};

static void PutRect(AHOut *out, const Rect *r)
{
    ah_put(out, r, 8);          /* Rect is four big-endian shorts here too */
}

int ah_dispatch_pseudo(uint32_t fn, AHIn *in, AHOut *out)
{
    switch (fn) {
    case kGetWindowPort:
    case kGetDialogWindow: {
        uint32_t w = ah_get32(in);
        if (in->bad) return -2;
        ah_put32(out, w);       /* the same pointer on Mac OS 9 */
        return 0;
    }
    case kSetPortWindowPort: {
        GrafPtr w = (GrafPtr)ah_get32(in);
        if (in->bad || !w) return -2;
        SetPort(w);
        return 0;
    }
    case kGetPortBounds:
    case kGetWindowPortBounds: {
        GrafPtr p = (GrafPtr)ah_get32(in);
        if (in->bad || !p) return -2;
        PutRect(out, &p->portRect);
        return 0;
    }
    case kEncoreGetScreenBounds:
        (void)ah_get32(in);
        PutRect(out, &qd.screenBits.bounds);
        return 0;
    case kEncoreSetArrowCursor:
        SetCursor(&qd.arrow);
        return 0;
    case kGetWindowKind: {
        WindowPeek w = (WindowPeek)ah_get32(in);
        if (in->bad || !w) return -2;
        ah_put32(out, (uint32_t)(int32_t)w->windowKind);
        return 0;
    }
    case kEncoreGetHandleData: {
        Handle h = (Handle)ah_get32(in);
        long off = (long)ah_get32(in), len = (long)ah_get32(in), size;
        void *dst;
        if (in->bad || !h || !*h) return -2;
        size = GetHandleSize(h);
        if (off > size) off = size;
        if (len > size - off) len = size - off;
        ah_put32(out, (uint32_t)len);
        dst = ah_out_space(out, (uint32_t)len);
        if (out->bad) return -2;
        BlockMoveData(*h + off, dst, len);
        return 0;
    }
    case kEncoreSetHandleData: {
        Handle h = (Handle)ah_get32(in);
        long off = (long)ah_get32(in);
        uint32_t len;
        const void *src = ah_take_buf(in, &len);
        OSErr e = noErr;
        if (in->bad || !h) return -2;
        if (GetHandleSize(h) < off + (long)len) {
            SetHandleSize(h, off + (long)len);
            e = MemError();
        }
        if (e == noErr) BlockMoveData(src, *h + off, (long)len);
        ah_put32(out, (uint32_t)(int32_t)e);
        return 0;
    }
    case kEncoreGetMouseInWindow: {
        GrafPtr w = (GrafPtr)ah_get32(in), old;
        Point p;
        if (in->bad || !w) return -2;
        GetPort(&old);
        SetPort(w);
        GetMouse(&p);
        SetPort(old);
        ah_put(out, &p, 4);
        return 0;
    }
    default:
        return -1;
    }
}
