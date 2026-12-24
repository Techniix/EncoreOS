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
#include "../generated/callbacks.h"

enum {
    kGetWindowPort = 16, kSetPortWindowPort, kGetPortBounds, kGetWindowPortBounds,
    kEncoreGetScreenBounds, kEncoreSetArrowCursor, kEncoreGetHandleData, kEncoreSetHandleData,
    kGetWindowKind, kGetDialogWindow, kEncoreGetMouseInWindow, kEncoreDrawPixels,
    kEncoreMacMicroseconds, kEncoreAlert, kEncoreSetCursorID, kEncoreQuitRequested,
    kEncoreSetUserItem, kEncoreNextDocument, kEncoreStartupKind,
    kEncoreGetAppFile, kEncoreAsk, kEncoreDrawPixels16, kEncoreGetScreenDepth
};

/* Appearance Manager (documented; not in Retro68's interfaces) */
extern pascal OSErr StandardAlert(short alertType, ConstStr255Param error, ConstStr255Param explanation,
                                  const void *param, short *outItemHit);

typedef struct __attribute__((packed)) {     /* AlertStdAlertParamRec, laid out as on a 68K */
    Boolean movable, helpButton;
    ModalFilterUPP filterProc;
    ConstStringPtr defaultText, cancelText, otherText;
    short defaultButton, cancelButton;
    unsigned short position;
} EnAlertParam;

/* Time Manager's microsecond clock (documented; not in Retro68's
   interfaces) */
typedef struct { uint32_t hi, lo; } EnWide;
extern pascal void Microseconds(EnWide *t);

/* EncoreDrawPixels' offscreen */
static GWorldPtr gWorld;
static short gWorldW, gWorldH, gWorldDepth;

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
    case kEncoreDrawPixels:
    case kEncoreDrawPixels16: {
        short depth = fn == kEncoreDrawPixels16 ? 16 : 32;
        long row;
        /*
         * Through a 32-bit (or 16-bit) GWorld kept between calls (recreated when a
         * strip is wider or taller), the way classic games put pixels on
         * screen: Mac OS converts to the screen's depth and clips to the
         * window.
         */
        GrafPtr w = (GrafPtr)ah_get32(in), old;
        uint32_t lt = ah_get32(in), wh = ah_get32(in);
        short left = (short)(lt >> 16), top = (short)(lt & 0xFFFF);
        short width = (short)(wh >> 16), height = (short)(wh & 0xFFFF);
        const uint8_t *px;
        PixMapHandle pm;
        Ptr base;
        long rb;
        Rect src, dst;
        CGrafPtr savePort;
        GDHandle saveDev;
        RGBColor black = { 0, 0, 0 }, white = { 0xFFFF, 0xFFFF, 0xFFFF }, saveFore, saveBack;
        if (in->bad || !w || width <= 0 || height <= 0) return -2;
        row = depth == 32 ? (long)width * 4 : (long)((width + 1) & ~1) * 2;
        px = ah_take(in, (uint32_t)row * (uint32_t)height);
        if (in->bad) return -2;
        if (!gWorld || width != gWorldW || height > gWorldH || depth != gWorldDepth) {
            Rect b;
            if (gWorld) DisposeGWorld(gWorld);
            gWorld = NULL;
            SetRect(&b, 0, 0, width, height);
            if (NewGWorld(&gWorld, depth, &b, NULL, NULL, 0) != noErr || !gWorld) return -3;
            gWorldW = width;
            gWorldH = height;
            gWorldDepth = depth;
        }
        pm = GetGWorldPixMap(gWorld);
        if (!LockPixels(pm)) return -3;
        base = GetPixBaseAddr(pm);
        rb = (**pm).rowBytes & 0x3FFF;
        for (short y = 0; y < height; y++)
            BlockMoveData(px + y * row, base + y * rb, depth == 32 ? (long)width * 4 : (long)width * 2);
        SetRect(&src, 0, 0, width, height);
        SetRect(&dst, left, top, (short)(left + width), (short)(top + height));
        GetGWorld(&savePort, &saveDev);
        GetPort(&old);
        SetPort(w);
        /* CopyBits colours by the port's: black and white for an exact
           copy, then the program's own again */
        GetForeColor(&saveFore);
        GetBackColor(&saveBack);
        RGBForeColor(&black);
        RGBBackColor(&white);
        /*
         * srcCopy plus ditherCopy: QuickDraw's own blitter. With plain
         * srcCopy, Mac OS's ATI driver hands the copy to the graphics card
         * (a staging upload and a textured rectangle), which under macrt
         * is about three times slower (measured with the Life sample, 24
         * against 73 frames a second at 640x400; macrt patch 0024 made that
         * path draw correctly). Dithering changes nothing on a thousands-
         * or millions-of-colours screen. -DENCORE_DIRECT_COPY builds the
         * app host with plain srcCopy, for testing the card's path.
         */
#ifdef ENCORE_DIRECT_COPY
        CopyBits((BitMap *)*pm, &w->portBits, &src, &dst, srcCopy, NULL);     /* macrt Radeon test */
#else
        CopyBits((BitMap *)*pm, &w->portBits, &src, &dst, srcCopy + 64 /* ditherCopy */, NULL);
#endif
        {
            OSErr e = QDError();
            UnlockPixels(pm);
            RGBForeColor(&saveFore);
            RGBBackColor(&saveBack);
            SetPort(old);
            if (e) return e < 0 ? e : -9;
        }
        return 0;
    }
    case kEncoreGetScreenDepth: {
        GDHandle d = GetMainDevice();
        (void)ah_get32(in);
        ah_put32(out, (uint32_t)(d && (**d).gdPMap ? (**(**d).gdPMap).pixelSize : 1));
        return 0;
    }
    case kEncoreMacMicroseconds: {
        EnWide t;
        Microseconds(&t);
        ah_put32(out, t.hi);
        ah_put32(out, t.lo);
        return 0;
    }
    case kEncoreAlert: {
        short type = (short)ah_get32(in), hit = 1;
        const unsigned char *err = ah_take_pstr(in), *expl = ah_take_pstr(in);
        if (in->bad) return -2;
        if (type < 0 || type > 3) type = 1;
        InitCursor();
        StandardAlert(type, err, expl[0] ? expl : NULL, NULL, &hit);
        ah_put32(out, (uint32_t)(int32_t)hit);
        return 0;
    }
    case kEncoreAsk: {
        const unsigned char *q = ah_take_pstr(in), *expl = ah_take_pstr(in), *yes = ah_take_pstr(in), *no = ah_take_pstr(in), *cancel = ah_take_pstr(in);
        EnAlertParam p;
        short hit = 2;
        if (in->bad) return -2;
        memset(&p, 0, sizeof p);
        p.defaultText = yes;
        p.cancelText = cancel[0] ? cancel : NULL;
        p.otherText = no[0] ? no : NULL;
        p.defaultButton = 1;
        p.cancelButton = cancel[0] ? 2 : 0;
        InitCursor();
        if (StandardAlert(2 /* caution */, q, expl[0] ? expl : NULL, &p, &hit) != noErr) hit = 2;
        ah_put32(out, (uint32_t)(int32_t)hit);
        return 0;
    }
    case kEncoreSetCursorID: {
        short id = (short)ah_get32(in);
        CursHandle h;
        if (in->bad) return -2;
        if (id && (h = GetCursor(id)) != NULL) SetCursor(*h);
        else SetCursor(&qd.arrow);
        return 0;
    }
    case kEncoreQuitRequested:
        ah_put32(out, gQuitRequested ? 1 : 0);
        return 0;
    case kEncoreStartupKind:
        ah_put32(out, (uint32_t)gStartupKind);
        return 0;
    case kEncoreGetAppFile: {
        ProcessSerialNumber me = { 0, kCurrentProcess };
        ProcessInfoRec info;
        FSSpec f;
        OSErr e;
        memset(&f, 0, sizeof f);
        memset(&info, 0, sizeof info);
        info.processInfoLength = sizeof info;
        info.processAppSpec = &f;
        e = GetProcessInformation(&me, &info);
        ah_put32(out, (uint32_t)(int32_t)e);
        ah_put32(out, (uint32_t)(int32_t)f.vRefNum);
        ah_put32(out, (uint32_t)f.parID);
        ah_put(out, f.name, 64);
        return 0;
    }
    case kEncoreNextDocument: {
        FSSpec f;
        Boolean print;
        if (!ah_next_document(&f, &print)) {
            ah_put32(out, 0);
            return 0;
        }
        ah_put32(out, 1);
        ah_put32(out, print);
        ah_put32(out, (uint32_t)(int32_t)f.vRefNum);
        ah_put32(out, (uint32_t)f.parID);
        ah_put(out, f.name, 64);
        return 0;
    }
    case kEncoreSetUserItem: {
        /* the documented way: a user item's "handle" is its drawing procedure */
        DialogPtr d = (DialogPtr)ah_get32(in);
        short item = (short)ah_get32(in);
        uint32_t id = ah_get32(in);
        short type;
        Handle h;
        Rect box;
        if (in->bad) return -2;
        GetDialogItem(d, item, &type, &h, &box);
        SetDialogItem(d, item, type, (Handle)ah_cb_upp(ENCORE_CB_UserItemUPP, id), &box);
        return 0;
    }
    default:
        return -1;
    }
}
