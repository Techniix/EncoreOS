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
	WS_MOTION, WS_BUTTON, WS_AXIS, WS_KEY, WS_LEAVE, WS_LAUNCH,
};

struct ws_cmd {
	enum ws_op op;
	unsigned id;   /* window, where the command names one */
	int a, b;      /* integers: sizes, positions, codes, states */
	double x, y;   /* motion position, scroll amounts */
	double f;      /* scale */
	char name[128]; /* launch: a desktop file ID (letters, digits, . _ -) */
};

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
