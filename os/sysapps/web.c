/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Web Browser (owner request, 2026-12-19: a real browser, since Full web's
 * pictures of pages are clumsy and cannot play video): opens Firefox, the
 * Linux version from Flathub, in Mac OS windows through Linux Windows. The
 * first time it offers to install it (Get Linux Apps' machinery, about
 * 100 MB), then it only opens it. Double-clicking this is all a person
 * needs to know.
 */
#include "sysapp.h"

#include <stdio.h>
#include <string.h>

#define FIREFOX "org.mozilla.firefox"

static Boolean gHave;
static char gDesktopId[96];

static void ModalApp(ModalFilterUPP f, short *item) { ModalDialog(f, item); }

static void AppEach(void *u, const char *line)
{
    (void)u;
    /* "desktop-id TAB name": Firefox from Flathub is org.mozilla.firefox(.desktop) */
    if (!strncmp(line, FIREFOX, strlen(FIREFOX))) {
        const char *tab = strchr(line, '\t');
        size_t n = tab ? (size_t)(tab - line) : strlen(line);
        if (n >= sizeof gDesktopId) n = sizeof gDesktopId - 1;
        memcpy(gDesktopId, line, n);
        gDesktopId[n] = 0;
        gHave = true;
    }
}

static Boolean Look(void)
{
    eb_conn *c = wm_conn(&gBridge);
    gHave = false;
    return c && wm_done(&gBridge, eb_linux_apps(c, AppEach, NULL)) == EB_OK;
}

/* a small window with a progress line while Firefox is installed */
static Boolean Install(void)
{
    WindowPtr w;
    Rect r;
    eb_conn *c;
    char state[24] = "", msg[200] = "", app[96] = "", mac[220];
    uint32_t pct = 0;
    if (!(c = wm_conn(&gBridge)) || wm_done(&gBridge, eb_linux_install(c, FIREFOX)) != EB_OK) {
        char why[256] = "";
        if (c && c->message[0]) wc_utf8_to_mac(c->message, why, sizeof why);
        wm_alert(ModalApp, "The web browser could not be installed.", why, "OK", NULL);
        return false;
    }
    SetRect(&r, 0, 0, 420, 90);
    {
        Rect sc = (*GetMainDevice())->gdRect;
        OffsetRect(&r, (short)((sc.right - sc.left - 420) / 2), (short)((sc.bottom - sc.top - 90) / 3));
    }
    w = NewCWindow(NULL, &r, "\pWeb Browser", true, movableDBoxProc, (WindowPtr)-1, false, 0);
    for (;;) {
        EventRecord ev;
        WaitNextEvent(everyEvent, &ev, 60, NULL);
        if (ev.what == kHighLevelEvent) AEProcessAppleEvent(&ev);
        if (gQuit) break;
        if (!(c = wm_conn(&gBridge)) ||
            wm_done(&gBridge, eb_linux_job(c, state, sizeof state, &pct, msg, sizeof msg, app, sizeof app)) != EB_OK)
            continue;
        SetPort(w);
        EraseRect(&w->portRect);
        TextFont(systemFont);
        MoveTo(16, 24);
        sa_draw("Installing the web browser (Firefox)...");
        TextFont(applFont);
        TextSize(10);
        wc_utf8_to_mac(msg, mac, sizeof mac);
        MoveTo(16, 46);
        sa_draw(mac);
        {
            Rect bar, f;
            SetRect(&bar, 16, 58, 404, 70);
            FrameRect(&bar);
            f = bar;
            InsetRect(&f, 1, 1);
            f.right = (short)(f.left + (long)(f.right - f.left) * (long)pct / 100);
            sa_rgb(0x6666, 0x6666, 0xCCCC);
            PaintRect(&f);
            ForeColor(blackColor);
        }
        if (!strcmp(state, "installed") || !strcmp(state, "failed")) break;
    }
    DisposeWindow(w);
    if (strcmp(state, "installed")) {
        wc_utf8_to_mac(msg, mac, sizeof mac);
        wm_alert(ModalApp, "The web browser could not be installed.", mac, "OK", NULL);
        return false;
    }
    return Look() && gHave;
}

int main(void)
{
    eb_conn *c;
    sa_start("\pAbout Web Browser\311");
    if (!Look()) {
        wm_alert(ModalApp, "The web browser is not available.",
                 "EncoreOS's services are not answering.", "OK", NULL);
        return 0;
    }
    if (!gHave) {
        if (!wm_alert(ModalApp, "Install the web browser?",
                      "EncoreOS uses Firefox for today's web, shown in Mac OS windows. Installing it downloads "
                      "about 100 MB (more the first time a Linux application is installed). It takes a few "
                      "minutes.", "Install", "Cancel"))
            return 0;
        if (!Install()) return 0;
    }
    if ((c = wm_conn(&gBridge))) {
        char line[128];
        const char *lines[1];
        uint32_t sent = 0;
        snprintf(line, sizeof line, "launch %s", gDesktopId[0] ? gDesktopId : FIREFOX);
        lines[0] = line;
        if (wm_done(&gBridge, eb_linux_send(c, lines, 1, &sent)) != EB_OK)
            wm_alert(ModalApp, "The web browser could not be opened.", "", "OK", NULL);
    }
    return 0;
}
