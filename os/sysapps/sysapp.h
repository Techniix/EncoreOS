/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Small shared pieces of EncoreOS's own Mac OS 9 applications (About
 * EncoreOS, PC Monitor): start-up, menus, the Bridge, text helpers.
 */
#ifndef ENCOREOS_SYSAPP_H
#define ENCOREOS_SYSAPP_H

#include <Multiverse.h>
#include "../wifi/core/wifimac.h"
#include "../installer/appearance_compat.h"

enum { kAppleMenu = 128, kFileMenu = 129, kEditMenu = 130 };

extern wm_bridge gBridge;
extern Boolean gQuit;

/* Toolbox start-up, Appearance, the Apple/File/Edit menus (aboutItem is the
   Apple menu's first item), the Bridge and the Quit Apple event. */
void sa_start(const unsigned char *aboutItem);
/* A menu choice: Apple menu items, Close (Command-W) and Quit (Command-Q).
   Returns true when the app should handle it itself (Apple menu item 1). */
Boolean sa_menu(long choice, WindowPtr win);
/* Standard window handling for a mouse-down; returns true when it was in
   the content of win (the caller handles the click). */
Boolean sa_mouse(EventRecord *ev, WindowPtr win);
/* For apps whose window is a dialog run by ModalDialog: call first in the
   filter. Apple events are handled; once one asked the app to quit (the
   Finder does at Restart and Shut Down), *item becomes quitItem and true
   is returned, so the dialog ends as if the person had quit. The apps are
   high-level event aware (sysapp.r), or Apple events would never come. */
Boolean sa_dialog_event(EventRecord *e, short *item, short quitItem);

/* Text: draw a C string (Mac OS Roman) at the pen; its width */
void sa_draw(const char *s);
short sa_width(const char *s);
/* a C string, UTF-8 from the host, drawn after conversion to Mac OS Roman */
void sa_draw_utf8(const char *s);
/* word-wrapped paragraph in r (Mac OS Roman); returns the height used */
short sa_para(const char *s, const Rect *r, short lineHeight);

/* tab-separated UTF-8 fields to Mac OS Roman, tabs kept */
void sa_utf8_fields(const char *in, char *out, size_t cap);

/* "1.4 MB/s", "820 KB/s" */
void sa_rate(char *buf, size_t cap, unsigned long bytesPerSec);

/* Restarts Mac OS as the Finder's Special menu would, and quits. */
void sa_restart(void);

void sa_rgb(unsigned short r, unsigned short g, unsigned short b);

#endif
