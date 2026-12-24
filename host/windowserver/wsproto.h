/*
 * wsproto — the encore-ws control protocol's command parser and text
 * encoding. Shared by the server and its tests; the Mac side has its own
 * copy in C89 for Retro68 (os/linuxapps).
 *
 * Copyright (c) 2026 Techniix. MIT licence (see LICENSE).
 */
#ifndef WSPROTO_H
#define WSPROTO_H

#include <stdbool.h>
#include <stddef.h>

enum ws_op {
	WS_SCREEN, WS_SCALE, WS_PLACE, WS_CONFIGURE, WS_FOCUS, WS_CLOSE,
	WS_MOTION, WS_BUTTON, WS_AXIS, WS_KEY, WS_LEAVE, WS_LAUNCH, WS_CLIP, WS_STYLED, WS_PICTURE, WS_HELLO, WS_KEYMAP, WS_REPEAT, WS_CHAR, WS_DROP, WS_KILL,
};

struct ws_cmd {
	enum ws_op op;
	unsigned id;   /* window, where the command names one */
	int a, b;      /* integers: sizes, positions, codes, states */
	double x, y;   /* motion position, scroll amounts */
	double f;      /* scale */
	char name[128]; /* launch: a desktop file ID (letters, digits, . _ -);
	                 * keymap: an XKB layout, ":variant" after it (a-z 0-9 _ -) */
	const char *files; /* launch, drop: documents to open (launch: or web addresses), encoded absolute paths
	                   * with a space between, pointing into the line; or NULL */
	const char *text; /* clip, styled, drop: the encoded text, pointing into the line
	                   * (empty for an empty clipboard); at most
	                   * WS_CLIP_MAX bytes once decoded */
};

/* The most clipboard text that crosses between Mac OS and Linux, in
 * bytes of UTF-8. Mac OS 9's TextEdit holds 32 KB; this leaves room for
 * the same text in multi-byte UTF-8. */
#define WS_CLIP_MAX 65536

/* The most HTML read for a copied text's styling, in bytes. */
#define WS_HTML_MAX (1 << 20)

/* The largest picture that crosses, as a PNG file in bytes. */
#define WS_PICTURE_MAX (64 << 20)

/* Parses one command line (no newline). False for anything malformed,
 * out of range or unknown; the caller ignores such lines. */
bool ws_parse(const char *line, struct ws_cmd *out);

/* Percent-encodes text for an event's last field: '%', control
 * characters and spaces. Always NUL-terminates; truncates at a whole
 * character escape. Returns the length written. */
size_t ws_encode(const char *in, char *out, size_t cap);

/* Reverses ws_encode in place. */
void ws_decode(char *s);

#endif
