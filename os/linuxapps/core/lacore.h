/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Linux windows, the portable part of the Mac side: the window
 * server's events parsed, its text decoded, Mac key codes as Linux ones.
 * Free of the Toolbox so it is tested on Linux (tests/lacore_test.c).
 */
#ifndef ENCOREOS_LACORE_H
#define ENCOREOS_LACORE_H

#include <stddef.h>

typedef enum {
    LA_NONE, LA_HELLO, LA_DOWN, LA_NEW, LA_TITLE, LA_APP, LA_SIZE, LA_CURSOR, LA_WANTS, LA_GONE,
    LA_FAILED            /* a launch did not start: text = desktop ID, reason in text after a NUL */
} la_kind;

typedef struct {
    la_kind kind;
    unsigned id;
    int popup;           /* LA_NEW */
    unsigned parent;     /* LA_NEW popup */
    int x, y;            /* LA_NEW popup: position in the parent's content */
    int w, h;            /* LA_SIZE: points */
    char text[256];      /* LA_TITLE, LA_APP (decoded UTF-8), LA_CURSOR, LA_WANTS */
} la_event;

/* An installed app (linux.apps line "ID TAB Name"): splits it, the name
 * converted for the Mac by the caller. Returns 0 on success. */
int la_parse_app(const char *line, char *id, size_t idcap, char *name, size_t namecap);

/* Parses one event line from encore-ws. LA_NONE for anything else. */
la_kind la_parse(const char *line, la_event *ev);

/* Reverses the window server's percent-encoding into out. */
void la_decode(const char *in, char *out, size_t cap);

/* The Linux (evdev) key code for a Mac virtual key code, 0 for none. */
int la_linux_key(int mac);

/* Mac modifier bits (EventRecord.modifiers) and the Linux keys they
 * stand for: Command is the app's Control (docs/design/
 * seamless-linux-apps.md, keyboard), Option is Alt, Control is the right
 * Control so the two stay apart. */
enum { LA_MOD_CMD = 0x0100, LA_MOD_SHIFT = 0x0200, LA_MOD_OPTION = 0x0800, LA_MOD_CONTROL = 0x1000 };
/* For each modifier that changed from old to now, the key and its new
 * state; returns how many (at most 4). */
int la_mod_changes(unsigned old, unsigned now, int keys[4], int down[4]);

#endif
