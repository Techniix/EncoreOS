/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Bridge Bench: how long a call over the Bridge takes in Mac OS 9, from a
 * program through the ".EncoreBridge" driver to encored and back. Repeats
 * its tests for as long as it runs; the last lines count, once Mac OS has
 * finished starting.
 */
#include <Multiverse.h>
#include <stdio.h>
#include <string.h>

#include "../eb_methods.h"

static short gRef;
static WindowPtr gWin;

static int io(Boolean write, void *buf, uint32_t len)
{
    ParamBlockRec pb;
    memset(&pb, 0, sizeof pb);
    pb.ioParam.ioRefNum = gRef;
    pb.ioParam.ioBuffer = (Ptr)buf;
    pb.ioParam.ioReqCount = (long)len;
    return (write ? PBWriteSync(&pb) : PBReadSync(&pb)) || pb.ioParam.ioActCount != (long)len ? -1 : 0;
}
static int d_send(void *ctx, const void *buf, uint32_t len) { (void)ctx; return io(true, (void *)buf, len); }
static int d_recv(void *ctx, void *buf, uint32_t len) { (void)ctx; return io(false, buf, len); }

static void say(int row, const char *s)
{
    Rect r;
    SetPort(gWin);
    SetRect(&r, 0, row * 16 + 6, 560, row * 16 + 24);
    EraseRect(&r);
    MoveTo(10, 20 + row * 16);
    DrawText((Ptr)s, 0, (short)strlen(s));
}

static void none(void *u, const char *k, const char *v) { (void)u; (void)k; (void)v; }

int main(void)
{
    static uint8_t buf[65536];
    char b[160];
    eb_conn c;
    EventRecord ev;
    Rect wr;
    OSErr e;
    int round = 0;

    InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(NULL); InitCursor();
    SetRect(&wr, 20, 50, 580, 250);
    gWin = NewWindow(NULL, &wr, "\pBridge Bench", true, documentProc, (WindowPtr)-1, false, 0);
    SetPort(gWin);
    TextFont(4); TextSize(9);
    e = OpenDriver("\p.EncoreBridge", &gRef);
    if (e) { snprintf(b, sizeof b, "no .EncoreBridge driver: %d", e); say(0, b); }
    eb_init(&c, (eb_transport){ d_send, d_recv, NULL }, buf, sizeof buf);
    for (;; round++) {
        if (!e) {
            for (int test = 0; test < 2; test++) {
                /* a second of calls, from one tick's change to another's */
                unsigned long t0 = TickCount(), t;
                long n = 0, bad = 0;
                while (TickCount() == t0) ;
                t0 = TickCount();
                do {
                    uint32_t proto;
                    bad += (test ? eb_prefs_get(&c, none, NULL) : eb_bridge_version(&c, &proto, NULL, NULL)) != 0;
                    n++;
                    t = TickCount() - t0;
                } while (t < 60);
                snprintf(b, sizeof b, "%s: %ld us a call, failed %ld of %ld", test ? "prefs.get" : "bridge.version",
                         (long)(t * 16625.0 / n), bad, n);
                say(1 + (round % 5) * 2 + test, b);
            }
        }
        if (WaitNextEvent(everyEvent, &ev, 30, NULL) && ev.what == mouseDown) break;
    }
    return 0;
}
