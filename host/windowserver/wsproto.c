/*
 * wsproto — see wsproto.h.
 *
 * Copyright (c) 2026 Techniix. MIT licence (see LICENSE).
 */
#include "wsproto.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Strict number readers: the whole token must be a number. */
static bool rd_int(const char **p, int *v, long lo, long hi) {
	char *end;
	while (**p == ' ')
		(*p)++;
	if (!**p)
		return false;
	long n = strtol(*p, &end, 10);
	if (end == *p || (*end && *end != ' ') || n < lo || n > hi)
		return false;
	*v = (int)n;
	*p = end;
	return true;
}

static bool rd_num(const char **p, double *v, double lo, double hi) {
	char *end;
	while (**p == ' ')
		(*p)++;
	if (!**p)
		return false;
	double n = strtod(*p, &end);
	if (end == *p || (*end && *end != ' ') || !isfinite(n) || n < lo || n > hi)
		return false;
	*v = n;
	*p = end;
	return true;
}

static bool at_end(const char *p) {
	while (*p == ' ')
		p++;
	return *p == 0;
}

#define BIG 1000000

/* an address of the web or mail, which launch takes besides files */
static bool address(const char *p) {
	static const char *const known[] = { "http://", "https://", "ftp://", "mailto:" };
	for (size_t i = 0; i < sizeof known / sizeof known[0]; i++)
		if (!strncmp(p, known[i], strlen(known[i])))
			return true;
	return false;
}

/* documents: absolute paths, percent-encoded, a space between */
static bool paths(const char *p, bool addresses) {
	for (bool start = true; *p; p++) {
		if (start && *p != '/' && !(addresses && address(p)))
			return false;
		start = *p == ' ';
		if (*p != ' ' && ((unsigned char)*p < ' ' || *p == 127 ||
				(*p == '%' && (!p[1] || !p[2]))))
			return false;
	}
	return true;
}

/* one token of percent-encoded text (spaces and line breaks are encoded) */
static bool text(const char *p) {
	size_t dec = 0;
	for (; *p; p++, dec++) {
		if ((unsigned char)*p <= ' ')
			return false;
		if (*p == '%') {
			if (!p[1] || !p[2])
				return false;
			p += 2;
		}
	}
	return dec <= WS_CLIP_MAX;
}

bool ws_parse(const char *line, struct ws_cmd *c) {
	static const struct { const char *word; enum ws_op op; } ops[] = {
		{ "screen", WS_SCREEN }, { "scale", WS_SCALE },
		{ "place", WS_PLACE }, { "configure", WS_CONFIGURE },
		{ "focus", WS_FOCUS }, { "close", WS_CLOSE },
		{ "motion", WS_MOTION }, { "button", WS_BUTTON },
		{ "axis", WS_AXIS }, { "key", WS_KEY }, { "leave", WS_LEAVE },
		{ "launch", WS_LAUNCH }, { "clip", WS_CLIP }, { "styled", WS_STYLED }, { "picture", WS_PICTURE }, { "char", WS_CHAR }, { "hello", WS_HELLO },
		{ "drop", WS_DROP }, { "kill", WS_KILL }, { "keymap", WS_KEYMAP }, { "repeat", WS_REPEAT },
	};
	memset(c, 0, sizeof *c);
	size_t wl = strcspn(line, " ");
	size_t i;
	for (i = 0; i < sizeof ops / sizeof ops[0]; i++)
		if (strlen(ops[i].word) == wl && !strncmp(line, ops[i].word, wl))
			break;
	if (i == sizeof ops / sizeof ops[0])
		return false;
	c->op = ops[i].op;
	const char *p = line + wl;
	int id;
	switch (c->op) {
	case WS_SCREEN:
		if (!rd_int(&p, &c->a, 1, BIG) || !rd_int(&p, &c->b, 1, BIG))
			return false;
		break;
	case WS_SCALE:
		if (!rd_num(&p, &c->f, 0.25, 8))
			return false;
		break;
	case WS_PLACE:
		if (!rd_int(&p, &id, 1, BIG) || !rd_int(&p, &c->a, -BIG, BIG) ||
				!rd_int(&p, &c->b, -BIG, BIG))
			return false;
		c->id = id;
		break;
	case WS_CONFIGURE:
		if (!rd_int(&p, &id, 1, BIG) || !rd_int(&p, &c->a, 1, 32767) ||
				!rd_int(&p, &c->b, 1, 32767))
			return false;
		c->id = id;
		break;
	case WS_FOCUS:
		if (!rd_int(&p, &id, 0, BIG))
			return false;
		c->id = id;
		break;
	case WS_CLOSE:
	case WS_KILL:
		if (!rd_int(&p, &id, 1, BIG))
			return false;
		c->id = id;
		break;
	case WS_MOTION:
		if (!rd_int(&p, &id, 1, BIG) || !rd_num(&p, &c->x, -BIG, BIG) ||
				!rd_num(&p, &c->y, -BIG, BIG))
			return false;
		c->id = id;
		break;
	case WS_BUTTON:
		/* Linux pointer buttons are 0x110 (BTN_LEFT) .. 0x117. */
		if (!rd_int(&p, &c->a, 0x110, 0x117) || !rd_int(&p, &c->b, 0, 1))
			return false;
		break;
	case WS_AXIS:
		if (!rd_num(&p, &c->x, -100, 100) || !rd_num(&p, &c->y, -100, 100))
			return false;
		break;
	case WS_KEY:
		if (!rd_int(&p, &c->a, 1, 767) || !rd_int(&p, &c->b, 0, 1))
			return false;
		break;
	case WS_CHAR:
		/* "char CODE": a character by its Unicode number, already
		 * composed by Mac OS */
		if (!rd_int(&p, &c->a, 0x20, 0x10ffff) || c->a == 0x7f ||
				(c->a >= 0xd800 && c->a < 0xe000))
			return false;
		break;
	case WS_REPEAT:
		/* "repeat RATE DELAY": keys a second (0: no repeat), ms first */
		if (!rd_int(&p, &c->a, 0, 100) || !rd_int(&p, &c->b, 0, 5000))
			return false;
		break;
	case WS_LEAVE:
	case WS_HELLO:
	case WS_PICTURE:
		break;
	case WS_CLIP:
	case WS_STYLED:
		/* "clip TEXT", or nothing for an empty clipboard */
		if (*p == ' ')
			p++;
		c->text = p;
		return text(p);
	case WS_DROP:
		/* "drop ID X Y files PATH ...", "drop ID X Y text TEXT" */
		if (!rd_int(&p, &id, 1, BIG) || !rd_num(&p, &c->x, -BIG, BIG) ||
				!rd_num(&p, &c->y, -BIG, BIG))
			return false;
		c->id = id;
		if (!strncmp(p, " files /", 8)) {
			c->files = p + 7;
			return paths(c->files, false);
		}
		if (!strncmp(p, " text ", 6) && p[6]) {
			c->text = p + 6;
			return text(c->text);
		}
		return false;
	case WS_LAUNCH: {
		/* a desktop file ID only: no paths, no arguments */
		size_t n = 0;
		while (*p == ' ')
			p++;
		while (*p && *p != ' ') {
			char ch = *p++;
			if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
					(ch >= '0' && ch <= '9') || ch == '.' || ch == '_' ||
					ch == '-') || n + 1 >= sizeof c->name)
				return false;
			c->name[n++] = ch;
		}
		c->name[n] = 0;
		if (!n || c->name[0] == '.')
			return false;
		while (*p == ' ')
			p++;
		if (!*p)
			break;
		c->files = p;
		return paths(p, true);
	}
	case WS_KEYMAP: {
		/* "keymap fr" or "keymap ch:fr": the keyboard layout Linux
		 * applications use, as Mac OS's Keyboard control panel has it */
		size_t n = 0;
		int colons = 0;
		while (*p == ' ')
			p++;
		while (*p && *p != ' ') {
			char ch = *p++;
			if (ch == ':')
				colons++;
			else if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
					ch == '_' || ch == '-'))
				return false;
			if (n + 1 >= 64)
				return false;
			c->name[n++] = ch;
		}
		c->name[n] = 0;
		if (!n || colons > 1 || c->name[0] == ':' || c->name[n - 1] == ':')
			return false;
		break;
	}
	}
	return at_end(p);
}

size_t ws_encode(const char *in, char *out, size_t cap) {
	size_t o = 0;
	if (!cap)
		return 0;
	for (; *in; in++) {
		unsigned char ch = (unsigned char)*in;
		bool esc = ch == '%' || ch <= ' ' || ch == 0x7f;
		size_t need = esc ? 3 : 1;
		if (o + need >= cap)
			break;
		if (esc)
			o += (size_t)sprintf(out + o, "%%%02X", ch);
		else
			out[o++] = (char)ch;
	}
	out[o] = 0;
	return o;
}

static int hex(char c) {
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

void ws_decode(char *s) {
	char *o = s;
	for (; *s; s++) {
		int h, l;
		if (*s == '%' && (h = hex(s[1])) >= 0 && (l = hex(s[2])) >= 0) {
			*o++ = (char)(h * 16 + l);
			s += 2;
		} else {
			*o++ = *s;
		}
	}
	*o = 0;
}
