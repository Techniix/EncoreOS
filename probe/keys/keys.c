/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * probe_keys: what typing produces in Mac OS 9.
 *
 * Opens a window in front, writes "Results:probe-keys.ready", then
 * records every keyDown and autoKey event for up to a minute, until a
 * Return arrives: the character (Mac OS Roman), the virtual key code and
 * the modifier keys, as Mac OS delivered them. The oracle harness types a
 * known text over QMP once the ready file appears (encoreos oracle run
 * --type), so the keyboard path, from the emulated keyboard through its
 * driver (USB on mac99, EncoreOS's virtio keyboard on paravirt) and the
 * keyboard layout to the Event Manager, is checked without a person.
 *
 * Results: one case, "typed", with the whole text (hex), the number of
 * events, and each event as "char:keycode:modifiers" (hex).
 */
#include <Multiverse.h>
#include <stdio.h>
#include <string.h>

#include "probe_rt.h"

static void ready(void)
{
    FILE *f = fopen("Results:probe-keys.ready", "w");
    if (f) { fputs("ready\n", f); fclose(f); }
    FlushVol((ConstStr63Param)"\x08Results:", 0);
}

int main(void)
{
    WindowPtr w;
    Rect r;
    EventRecord ev;
    unsigned char text[128];
    char events[1600];
    int n = 0, len = 0;
    unsigned long deadline;

    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    FlushEvents(everyEvent, 0);

    SetRect(&r, 60, 80, 460, 180);
    w = NewWindow(NULL, &r, "\pKeyboard probe: typing...", true, documentProc,
                  (WindowPtr)-1L, false, 0);
    SetPort(w);
    SelectWindow(w);

    pr_open("keys");
    ready();
    events[0] = 0;
    deadline = TickCount() + 60 * 60;
    while (TickCount() < deadline && n < (int)sizeof text) {
        if (!WaitNextEvent(everyEvent, &ev, 10, NULL)) continue;
        if (ev.what == keyDown || ev.what == autoKey) {
            unsigned char ch = (unsigned char)(ev.message & charCodeMask);
            unsigned keycode = (unsigned)((ev.message & keyCodeMask) >> 8);
            if (ch == '\r') break;
            text[n++] = ch;
            len += snprintf(events + len, sizeof events - len, "%s%02x:%02x:%04x",
                            len ? "," : "", ch, keycode, (unsigned)ev.modifiers & 0xFF00);
            MoveTo(10, 50);
            DrawChar(ch);
        }
    }
    pr_begin("typed");
    PR_HEX("text", text, n);
    PR_INT("count", n);
    PR_STR("events", events);
    pr_end();
    pr_close(1);
    DisposeWindow(w);
    return 0;
}
