/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The Toolbox side shared by EncoreOS Wi-Fi's Control Strip module and
 * its control panel: the Encore Bridge connection, the network glyphs as
 * icon suites, and the join dialog (network name and password).
 */
#ifndef ENCOREOS_WIFIMAC_H
#define ENCOREOS_WIFIMAC_H

#include <Multiverse.h>
#include "wificore.h"
#include "../../../guest/bridge/eb_methods.h"

/* --- the Encore Bridge, with a rest after failures ------------------------ */

typedef struct {
    short ref;                /* .EncoreBridge, 0 = not open */
    Boolean tried;
    uint8_t *buf;
    size_t cap;
    eb_conn conn;             /* one for the program's life: ids keep rising */
    Boolean ready;
    unsigned long retryAt;    /* after a failure, when to try again */
    unsigned long backoff;
} wm_bridge;

/* Set up with a message buffer the caller owns (system heap for the
 * module, the application heap for the panel). */
void wm_bridge_init(wm_bridge *b, uint8_t *buf, size_t cap);
/* The connection, or NULL when there is no Bridge or it is resting after
 * a failure (30 s, doubling to 5 min; a call that is answered resets it:
 * a host that does not answer holds the Toolbox for the driver's 10 s). */
eb_conn *wm_conn(wm_bridge *b);
/* Report a call's result; returns it. */
int wm_done(wm_bridge *b, int r);

/* --- glyphs ---------------------------------------------------------------- */

enum { WM_GLYPH_OFF, WM_GLYPH_SEARCH, WM_GLYPH_BARS1, WM_GLYPH_COUNT = WM_GLYPH_BARS1 + 4 };

typedef struct { Handle suite[2][WM_GLYPH_COUNT]; Boolean sys; } wm_glyphs;

/* An icon suite for a kind and padlock, made on first use (in the system
 * heap when sys is set: the Control Strip outlives applications). */
Handle wm_glyph(wm_glyphs *g, int kind, int lock);
/* The kind for a network's signal (0-100). */
int wm_kind_for_signal(unsigned signal);
void wm_glyphs_dispose(wm_glyphs *g);

/* --- the join dialog -------------------------------------------------------- */

/* How the dialog's modal loop runs: ModalDialog in an application,
 * SBModalDialogInContext in a Control Strip module. */
typedef void (*wm_modal_fn)(ModalFilterUPP filter, short *item);

/* Ask for a network's password, or with macName NULL ("Other Network")
 * for a name and password. Returns true for Join; the name and password
 * come back as UTF-8. icon may be NULL. */
Boolean wm_ask_join(wm_modal_fn modal, Handle icon, const char *macName,
                    char *nameOut, size_t nameSize, char *pwOut, size_t pwSize);

/* The same for a company or school network (security "Enterprise"): user
 * name, password, and whether the network must prove itself with a
 * certificate the PC trusts (on unless the person switches it off). */
Boolean wm_ask_enterprise(wm_modal_fn modal, Handle icon, const char *macName,
                          char *userOut, size_t userSize, char *pwOut, size_t pwSize, Boolean *verify);

/* A caution alert that works inside the Control Strip too (StandardAlert
 * drew no text there); cancel may be NULL. True for OK. */
Boolean wm_alert(wm_modal_fn modal, const char *message, const char *explain, const char *ok, const char *cancel);

/* Dialogs built in memory: append an item (type 4 button, 5 checkbox,
 * 6 radio, 8|128 static text, 16 edit text) to an item list handle whose
 * first short is the count minus one. */
void wm_add_item(Handle h, short t, short l, short b, short r, unsigned char type, const char *text);

/* A password field: what was typed, while the field shows bullets. Put a
 * pointer to one in the dialog's refCon and use wm_password_filter as its
 * modal filter (Return = item 1, Esc/Command-. = item 2). */
typedef struct { char typed[96]; short len; short item; Boolean shown; } wm_typed;
pascal Boolean wm_password_filter(DialogPtr d, EventRecord *e, short *item);

/* Open a web address in the browser chosen in the Internet control
 * panel (Internet Config). Returns noErr or Internet Config's error.
 * In core/wifiurl.c: add it and link InternetConfigLib to use this. */
OSStatus wm_open_url(const char *url);
/* The type and creator Internet Config has for a file name's ending; false for
 * none. */
Boolean wm_kind_for(ConstStr255Param name, OSType *type, OSType *creator);

/* A C string as a Pascal string (cut at 255). */
void wm_pstr(Str255 out, const char *s);

#endif
