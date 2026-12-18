/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Bridge Test: a Mac OS 9 application that calls encored through
 * EncoreBridgeLib over the ".EncoreBridge" driver (guest/virtio-bridge)
 * and shows what came back, in a window. Used to check the whole path:
 * app -> EncoreBridgeLib -> driver -> virtio console -> QEMU -> encored.
 */
#include <Multiverse.h>
#include <stdio.h>
#include <string.h>

#include "../eb_methods.h"

static short gRef;
static void line(const char *s);

static int d_send(void *ctx, const void *buf, uint32_t len)
{
    ParamBlockRec pb;
    (void)ctx;
    memset(&pb, 0, sizeof pb);
    pb.ioParam.ioRefNum = gRef;
    pb.ioParam.ioBuffer = (Ptr)buf;
    pb.ioParam.ioReqCount = (long)len;
    return PBWriteSync(&pb) || pb.ioParam.ioActCount != (long)len ? -1 : 0;
}

static int d_recv(void *ctx, void *buf, uint32_t len)
{
    char b[80];
    ParamBlockRec pb;
    snprintf(b, sizeof b, "  recv %lu bytes...", (unsigned long)len);
    line(b);
    (void)ctx;
    memset(&pb, 0, sizeof pb);
    pb.ioParam.ioRefNum = gRef;
    pb.ioParam.ioBuffer = (Ptr)buf;
    pb.ioParam.ioReqCount = (long)len;
    return PBReadSync(&pb) || pb.ioParam.ioActCount != (long)len ? -1 : 0;
}

static char gLines[32][120];
static int gCount;
static WindowPtr gWin;

static void line(const char *s)
{
    if (gCount < 32) snprintf(gLines[gCount++], sizeof gLines[0], "%s", s);
    if (gWin) {   /* draw at once, so a hang shows where it happened */
        SetPort(gWin);
        MoveTo(10, 20 + (gCount - 1) * 16);
        DrawText(gLines[gCount - 1], 0, (short)strlen(gLines[gCount - 1]));
    }
}

static void svc(void *u, const char *k, uint32_t v)
{
    char b[120];
    (void)u;
    snprintf(b, sizeof b, "   service %s, version %lu", k, (unsigned long)v);
    line(b);
}

static void kv(void *u, const char *k, const char *v)
{
    char b[120];
    (void)u;
    snprintf(b, sizeof b, "   %s = %s", k, v);
    line(b);
}

int main(void)
{
    static uint8_t buf[65536];
    static uint8_t icns[65536];
    char b[160];
    InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(NULL); InitCursor();

    {
        Rect wr;
        SetRect(&wr, 60, 60, 620, 600);
        gWin = NewWindow(NULL, &wr, "\pBridge Test", true, documentProc, (WindowPtr)-1, false, 0);
        SetPort(gWin);
        TextFont(4); TextSize(9);
    }
    OSErr e = OpenDriver("\p.EncoreBridge", &gRef);
    snprintf(b, sizeof b, "OpenDriver .EncoreBridge: %d (ref %d)", e, gRef);
    line(b);
    if (!e) {
        eb_conn c;
        eb_init(&c, (eb_transport){ d_send, d_recv, NULL }, buf, sizeof buf);
        uint32_t proto = 0;
        line("calling bridge.version...");
        int r = eb_bridge_version(&c, &proto, svc, NULL);
        snprintf(b, sizeof b, "bridge.version: %d, protocol %lu", r, (unsigned long)proto);
        line(b);
        const char *k[] = { "mac-memory-mb" }, *v[] = { "768" };
        r = eb_prefs_set(&c, k, v, 1, NULL, NULL, NULL, NULL);
        snprintf(b, sizeof b, "prefs.set mac-memory-mb=768: %d", r);
        line(b);
        r = eb_prefs_get(&c, kv, NULL);
        snprintf(b, sizeof b, "prefs.get: %d", r);
        line(b);
        size_t n = 0;
        char source[100] = "";
        r = eb_icons_for_app(&c, "libreoffice-writer", icns, sizeof icns, &n, source, sizeof source);
        snprintf(b, sizeof b, "icons.for_app libreoffice-writer: %d, %lu bytes '%.4s'", r, (unsigned long)n, (char *)icns);
        line(b);
    }

    for (;;) {
        EventRecord ev;
        for (int i = 0; i < gCount; i++) {
            MoveTo(10, 20 + i * 16);
            DrawText(gLines[i], 0, (short)strlen(gLines[i]));
        }
        if (WaitNextEvent(everyEvent, &ev, 30, NULL) && (ev.what == keyDown || ev.what == mouseDown)) break;
    }
    return 0;
}
