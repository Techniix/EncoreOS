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
    LA_FAILED,           /* a launch did not start: text = desktop ID, reason in text after a NUL */
    LA_PICTURE,          /* a Linux app copied a picture: id = its serial (linux.picture_get) */
    LA_CLIP,             /* a Linux app copied text: id = its serial (fetch with linux.clip_get) */
    LA_NOTIFY,           /* a Linux app's notification: image = "APP TAB SUMMARY TAB BODY" (UTF-8), in the line given */
    LA_LINK,             /* a link clicked in a Linux app: image = the address, in the line given */
    LA_DOCUMENT,         /* a document to open with its Mac program: image = "TYPE PATH", encoded, in the line given */
    LA_TRASH,            /* a file a Linux app threw away, for the Finder: image = its path, encoded */
    LA_CHANGED,          /* a folder changed without Mac OS doing it: image = its path, encoded */
    LA_INUSE,            /* id: 1 a microphone, 2 a camera is in use (bits; 0: neither any more) */
    LA_MENUS,            /* an app's own menus changed: text = its desktop ID */
    LA_OPENED,           /* an app was given a link: text = its desktop ID; its windows come forward */
    LA_CRASHED,          /* a launched app crashed: text = desktop ID, x = its fatal signal */
    LA_ASK,              /* a Linux command wants root: id = the question (linux.allow), text = the command */
    LA_CHOOSE,           /* an app wants a file opened or saved: id = the question (linux.choice) */
    LA_APPS,             /* apps may have been installed or removed: list them again */
    LA_DIALOG,           /* toplevel id is a dialog of window parent */
    LA_DRAGGING,         /* an app drags something: id = its serial (linux.drag_get) */
    LA_FOCUSED,          /* after LA_HELLO: window id was in front */
    LA_REFUSED           /* nothing in window id took what was dropped */
} la_kind;

typedef struct {
    la_kind kind;
    unsigned id;
    int popup;           /* LA_NEW */
    unsigned parent;     /* LA_NEW popup */
    int x, y;            /* LA_NEW popup: position in the parent's content */
    int w, h;            /* LA_SIZE: points */
    char text[256];      /* LA_TITLE, LA_APP (decoded UTF-8), LA_CURSOR, LA_WANTS */
    const char *image;   /* LA_CURSOR "image": its pixels, in the line given (la_pointer); LA_LINK */
} la_event;

/* An installed app (linux.apps line "ID TAB Name"): splits it, the name
 * converted for the Mac by the caller. Returns 0 on success. */
int la_parse_app(const char *line, char *id, size_t idcap, char *name, size_t namecap);

/* Parses one event line from encore-ws. LA_NONE for anything else. */
la_kind la_parse(const char *line, la_event *ev);

/* An app's own pointer, 16 x 16 as the Mac's are: LA_CURSOR with the text
 * "image", hot spot in x and y (host/windowserver/wscursor.h). */
typedef struct {
    unsigned short mask[16];         /* a bit for every pixel that is there, left first */
    unsigned short black[16];        /* the same for black and white: 1 is black */
    unsigned char pixel[256];        /* each pixel's place in colour[]; clear ones are 0 */
    unsigned char colour[257][3];    /* red, green, blue; [0] is white */
    int colours;
} la_pointer;
/* 0 on success, -1 for pixels that are no picture. */
int la_parse_pointer(const char *image, la_pointer *out);

/* Reverses the window server's percent-encoding into out. */
void la_decode(const char *in, char *out, size_t cap);

/* Clipboard text between the two sides (the conversions live in
 * os/wifi/core/wificore.c). Line breaks become the other side's (CR on
 * the Mac; LF, from LF or CR LF, on Linux), tabs stay, other control
 * characters are dropped, and characters Mac OS Roman lacks become '?'.
 * Both always NUL-terminate and return the length written. */
size_t la_clip_to_mac(const char *utf8, char *out, size_t cap);
size_t la_clip_to_linux(const char *mac, size_t len, char *out, size_t cap);

/* Styled text. A run is LA_RUN bytes, big-endian, as linux.clip_style has
 * them (bridge/schema.toml): the first four say where it starts. These
 * convert as the two above and move each run's start to the same place in
 * the converted text; runs with nothing in them are taken out. `utf8` is
 * changed and put back. Runs that are out of order or beyond the text:
 * *n becomes 0, plain text. */
#define LA_RUN      16
#define LA_RUNS_MAX 1600
size_t la_styled_to_mac(char *utf8, char *out, size_t cap, unsigned char *runs, size_t *n);
size_t la_styled_to_linux(const char *mac, size_t len, char *out, size_t cap, unsigned char *runs, size_t *n);
unsigned long la_get(const unsigned char *p, int bytes);
void la_put(unsigned char *p, int bytes, unsigned long v);

/* A notification as Mac OS shows it: "App: Summary" and the body on the
 * next line (CR), in Mac OS Roman, at most cap - 1 bytes (a Str255 needs
 * 256). Returns the length. */
size_t la_notice(const char *fields, char *mac, size_t cap);

/* Mac OS's "error of type N" for a Linux app's fatal signal: bus error 1
 * (segmentation fault: the closest), address error 2 (bus error), illegal
 * instruction 3, zero divide 4, and 10 (unimplemented trap, as Mac OS
 * called an abort-like stop) for an abort. */
int la_crash_type(int sig);

/* The Linux (evdev) key code for a Mac virtual key code, 0 for none. */
int la_linux_key(int mac);

/* The XKB layout ("fr", "ch:fr") matching a Mac OS keyboard layout
 * ('KCHR' resource ID, as the Keyboard control panel chose it), so Linux
 * apps type what the keys say; "us" for layouts without a match. */
const char *la_xkb_layout(long kchr);

/* Mac modifier bits (EventRecord.modifiers) and the Linux keys they
 * stand for: Command is the app's Control (docs/design/
 * seamless-linux-apps.md, keyboard), Option is Alt, Control is the right
 * Control so the two stay apart. */
enum { LA_MOD_CMD = 0x0100, LA_MOD_SHIFT = 0x0200, LA_MOD_OPTION = 0x0800, LA_MOD_CONTROL = 0x1000 };
/* For each modifier that changed from old to now, the key and its new
 * state; returns how many (at most 4). */
/* The first character of some UTF-8 text by number; 0 for none. */
long la_code_point(const char *utf8);
int la_mod_changes(unsigned old, unsigned now, int keys[4], int down[4]);

#endif
