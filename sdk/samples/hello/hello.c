/*
 * Hello: the smallest EncoreOS native application (docs/native-sdk.md).
 * x86-64 code; its window is a real Mac OS 9 window.
 *
 * SPDX-License-Identifier: MIT
 */
#include <Encore/Encore.h>
#include <stdio.h>
#include <sys/utsname.h>

int main(void)
{
    Rect r;
    WindowPtr w;
    EventRecord ev;
    struct utsname u;
    unsigned char line[256];
    Boolean done = false;

    EncoreInitToolbox();
    SetRect(&r, 60, 80, 420, 220);
    w = NewCWindow(NULL, &r, "\pHello from x86-64", true, noGrowDocProc,
                   (WindowPtr)-1, true, 0);
    uname(&u);
    line[0] = (unsigned char)snprintf((char *)line + 1, 255, "Running on %s %s (%s)",
                                      u.sysname, u.release, u.machine);
    while (!done) {
        WaitNextEvent(everyEvent, &ev, 30, NULL);
        switch (ev.what) {
        case updateEvt:
            BeginUpdate(w);
            SetPortWindowPort(w);
            GetWindowPortBounds(w, &r);
            EraseRect(&r);
            MoveTo(20, 40);
            DrawString("\pThis window belongs to an x86-64 program.");
            MoveTo(20, 64);
            DrawString(line);
            MoveTo(20, 100);
            DrawString("\pClick to quit.");
            EndUpdate(w);
            break;
        case mouseDown:
        case keyDown:
            done = true;
            break;
        }
    }
    DisposeWindow(w);
    return 0;
}
