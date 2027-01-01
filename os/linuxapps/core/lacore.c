/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "lacore.h"
#include "../../wifi/core/wificore.h"

#include <stdio.h>
#include <string.h>

static int hexv(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

void la_decode(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    if (!cap) return;
    while (*in && o + 1 < cap) {
        int h, l;
        if (in[0] == '%' && (h = hexv(in[1])) >= 0 && (l = hexv(in[2])) >= 0) {
            out[o++] = (char)(h * 16 + l);
            in += 3;
        } else {
            out[o++] = *in++;
        }
    }
    out[o] = 0;
}

/* The text after the first n space-separated fields. */
static const char *Rest(const char *line, int n)
{
    while (n-- > 0) {
        const char *sp = strchr(line, ' ');
        if (!sp) return "";
        line = sp + 1;
    }
    return line;
}

la_kind la_parse(const char *line, la_event *ev)
{
    char word[16], kind[16];
    int pw, ph;
    memset(ev, 0, sizeof *ev);
    if (sscanf(line, "%15s", word) != 1) return LA_NONE;
    if (!strcmp(word, "hello")) ev->kind = LA_HELLO;
    else if (!strcmp(word, "down")) ev->kind = LA_DOWN;
    else if (!strcmp(word, "apps")) ev->kind = LA_APPS;
    else if (!strcmp(word, "new") && sscanf(line, "new %u %15s", &ev->id, kind) == 2) {
        if (!strcmp(kind, "toplevel")) ev->kind = LA_NEW;
        else if (!strcmp(kind, "popup") &&
                 sscanf(line, "new %*u popup %u %d %d", &ev->parent, &ev->x, &ev->y) == 3) {
            ev->kind = LA_NEW;
            ev->popup = 1;
        }
    } else if ((!strcmp(word, "title") || !strcmp(word, "app")) && sscanf(line, "%*s %u", &ev->id) == 1) {
        ev->kind = word[0] == 't' ? LA_TITLE : LA_APP;
        la_decode(Rest(line, 2), ev->text, sizeof ev->text);
    } else if (!strcmp(word, "size") &&
               sscanf(line, "size %u %d %d %d %d", &ev->id, &ev->w, &ev->h, &pw, &ph) == 5 &&
               ev->w > 0 && ev->h > 0) {
        ev->kind = LA_SIZE;
    } else if ((!strcmp(word, "cursor") || !strcmp(word, "wants")) &&
               sscanf(line, "%*s %u %200s", &ev->id, ev->text) == 2) {
        ev->kind = word[0] == 'c' ? LA_CURSOR : LA_WANTS;
        if (word[0] == 'c' && !strcmp(ev->text, "image")) {
            if (sscanf(line, "%*s %*u %*s %d %d", &ev->x, &ev->y) != 2 ||
                ev->x < 0 || ev->x > 15 || ev->y < 0 || ev->y > 15) strcpy(ev->text, "default");
            else ev->image = Rest(line, 5);
        }
    } else if (!strcmp(word, "failed") && sscanf(line, "failed %200s", ev->text) == 1) {
        ev->kind = LA_FAILED;
    } else if (!strcmp(word, "gone") && sscanf(line, "gone %u", &ev->id) == 1) {
        ev->kind = LA_GONE;
    } else if (!strcmp(word, "dragging") && sscanf(line, "dragging %u", &ev->id) == 1) {
        ev->kind = LA_DRAGGING;
    } else if (!strcmp(word, "focused") && sscanf(line, "focused %u", &ev->id) == 1) {
        ev->kind = LA_FOCUSED;
    } else if (!strcmp(word, "refused") && sscanf(line, "refused %u", &ev->id) == 1) {
        ev->kind = LA_REFUSED;
    } else if (!strcmp(word, "clip") && sscanf(line, "clip %u", &ev->id) == 1) {
        ev->kind = LA_CLIP;
    } else if (!strcmp(word, "picture") && sscanf(line, "picture %u", &ev->id) == 1) {
        ev->kind = LA_PICTURE;
    } else if (!strcmp(word, "dialog") && sscanf(line, "dialog %u %u", &ev->id, &ev->parent) == 2) {
        ev->kind = LA_DIALOG;
    } else if (!strcmp(word, "crashed") &&
               sscanf(line, "crashed %200s %d", ev->text, &ev->x) == 2 && ev->x > 0) {
        ev->kind = LA_CRASHED;
    } else if (!strcmp(word, "ask") && sscanf(line, "ask %u", &ev->id) == 1) {
        ev->kind = LA_ASK;
        la_decode(Rest(line, 2), ev->text, sizeof ev->text);
    } else if (!strcmp(word, "inuse") && sscanf(line, "inuse %u", &ev->id) == 1) {
        ev->kind = LA_INUSE;
    } else if (!strcmp(word, "choose") && sscanf(line, "choose %u", &ev->id) == 1) {
        ev->kind = LA_CHOOSE;
    } else if (!strcmp(word, "notify") && strlen(line) > 7) {
        ev->kind = LA_NOTIFY;
        ev->image = line + 7;
    } else if (!strcmp(word, "opened") && sscanf(line, "opened %200s", ev->text) == 1) {
        ev->kind = LA_OPENED;
    } else if (!strcmp(word, "link") && strlen(line) > 5) {
        ev->kind = LA_LINK;
        ev->image = line + 5;
    } else if (!strcmp(word, "document") && strlen(line) > 9) {
        ev->kind = LA_DOCUMENT;
        ev->image = line + 9;
    } else if (!strcmp(word, "trash") && strlen(line) > 6) {
        ev->kind = LA_TRASH;
        ev->image = line + 6;
    } else if (!strcmp(word, "changed") && strlen(line) > 8) {
        ev->kind = LA_CHANGED;
        ev->image = line + 8;
    } else if (!strcmp(word, "menus") && sscanf(line, "menus %200s", ev->text) == 1) {
        ev->kind = LA_MENUS;
    }
    return ev->kind;
}

static int Hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

int la_parse_pointer(const char *s, la_pointer *p)
{
    int i, k;
    memset(p, 0, sizeof *p);
    p->colour[0][0] = p->colour[0][1] = p->colour[0][2] = 255;
    p->colours = 1;
    for (i = 0; i < 256; i++) {
        unsigned char c[3];
        unsigned short bit = (unsigned short)(0x8000 >> (i % 16));
        if (*s == '.') { s++; continue; }
        for (k = 0; k < 3; k++) {
            int v = Hex(s[k]);
            if (v < 0) return -1;
            c[k] = (unsigned char)(v * 17);
        }
        s += 3;
        p->mask[i / 16] |= bit;
        if (c[0] * 3 + c[1] * 6 + c[2] < 1280) p->black[i / 16] |= bit;
        for (k = 0; k < p->colours && memcmp(p->colour[k], c, 3); k++) {}
        if (k == p->colours) {
            if (k == 256) k = 1;        /* 256 different pixels and white: one too many for a table */
            else { memcpy(p->colour[k], c, 3); p->colours++; }
        }
        p->pixel[i] = (unsigned char)k;
    }
    return *s ? -1 : 0;
}

/* Mac virtual key codes (Inside Macintosh: Text, US layout positions) to
 * Linux input event codes (linux/input-event-codes.h). */
static const unsigned char kMacToLinux[128] = {
    /* 0x00 */ 30, 31, 32, 33, 35, 34, 44, 45, 46, 47, 86, 48, 16, 17, 18, 19,
    /* 0x10 */ 21, 20, 2, 3, 4, 5, 7, 6, 13, 10, 8, 12, 9, 11, 27, 24,
    /* 0x20 */ 22, 26, 23, 25, 28, 38, 36, 40, 37, 39, 43, 51, 53, 49, 50, 52,
    /* 0x30 */ 15, 57, 41, 14, 96, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    /* 0x40 */ 0, 83, 0, 55, 0, 78, 0, 69, 0, 0, 0, 98, 96, 0, 74, 0,
    /* 0x50 */ 0, 117, 82, 79, 80, 81, 75, 76, 77, 71, 0, 72, 73, 0, 0, 0,
    /* 0x60 */ 63, 64, 65, 61, 66, 67, 0, 87, 0, 183, 0, 184, 0, 68, 0, 88,
    /* 0x70 */ 0, 185, 110, 102, 104, 111, 62, 107, 60, 109, 59, 105, 106, 108, 103, 0,
};

int la_crash_type(int sig)
{
    switch (sig) {
    case 11: return 1;   /* SIGSEGV */
    case 7:  return 2;   /* SIGBUS */
    case 4:  return 3;   /* SIGILL */
    case 8:  return 4;   /* SIGFPE */
    default: return 10;  /* SIGABRT and the rest */
    }
}

size_t la_notice(const char *fields, char *mac, size_t cap)
{
    char app[96] = "", summary[256] = "", body[256] = "", utf[600];
    const char *t1 = strchr(fields, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
    size_t n;
    if (!cap) return 0;
    if (t1 && t2) {
        snprintf(app, sizeof app, "%.*s", (int)(t1 - fields), fields);
        snprintf(summary, sizeof summary, "%.*s", (int)(t2 - t1 - 1), t1 + 1);
        snprintf(body, sizeof body, "%s", t2 + 1);
    } else {
        snprintf(summary, sizeof summary, "%s", fields);
    }
    if (app[0] && summary[0]) snprintf(utf, sizeof utf, "%s: %s", app, summary);
    else snprintf(utf, sizeof utf, "%s", app[0] ? app : summary);
    if (body[0]) {
        n = strlen(utf);
        snprintf(utf + n, sizeof utf - n, "%s%s", utf[0] ? "\n" : "", body);
    }
    n = la_clip_to_mac(utf, mac, cap);   /* LF -> CR, Mac OS Roman, '?' for the rest */
    return n;
}

int la_linux_key(int mac)
{
    return mac >= 0 && mac < 128 ? kMacToLinux[mac] : 0;
}

/* Apple numbers the layouts of its localised systems as the regions
 * (Inside Macintosh: Text, region codes); Dvorak is 16300. */
const char *la_xkb_layout(long kchr)
{
    static const struct { long id; const char *xkb; } m[] = {
        { 0, "us" }, { 1, "fr" }, { 2, "gb" }, { 3, "de" }, { 4, "it" },
        { 5, "nl" }, { 6, "be" }, { 7, "se" }, { 8, "es" }, { 9, "dk" },
        { 10, "pt" }, { 11, "ca" }, { 12, "no" }, { 15, "us" }, { 17, "fi" },
        { 18, "ch:fr" }, { 19, "ch" }, { 21, "is" }, { 24, "tr" }, { 25, "hr" },
        { 50, "ie" }, { 16300, "us:dvorak" },
    };
    size_t i;
    for (i = 0; i < sizeof m / sizeof m[0]; i++)
        if (m[i].id == kchr) return m[i].xkb;
    return "us";
}

long la_code_point(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    long c = p[0];
    int more = c < 0x80 ? 0 : c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : -1;
    if (more < 0) return 0;
    if (more) c &= 0x3F >> more;
    while (more--) {
        if ((*++p & 0xC0) != 0x80) return 0;
        c = c << 6 | (*p & 0x3F);
    }
    return c;
}

int la_mod_changes(unsigned old, unsigned now, int keys[4], int down[4])
{
    static const struct { unsigned bit; int key; } m[4] = {
        { LA_MOD_SHIFT, 42 }, { LA_MOD_CMD, 29 }, { LA_MOD_OPTION, 56 }, { LA_MOD_CONTROL, 97 },
    };
    int n = 0, i;
    for (i = 0; i < 4; i++)
        if ((old ^ now) & m[i].bit) {
            keys[n] = m[i].key;
            down[n] = (now & m[i].bit) != 0;
            n++;
        }
    return n;
}

int la_parse_app(const char *line, char *id, size_t idcap, char *name, size_t namecap)
{
    const char *tab = strchr(line, '\t');
    size_t n;
    if (!tab || tab == line || !tab[1]) return -1;
    n = (size_t)(tab - line);
    if (n >= idcap) return -1;
    memcpy(id, line, n);
    id[n] = 0;
    snprintf(name, namecap, "%s", tab + 1);
    return 0;
}

/* --- the clipboard ---------------------------------------------------------- */

size_t la_clip_to_mac(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    if (!cap) return 0;
    out[0] = 0;
    while (*in && o + 1 < cap) {
        /* a run of printable text, converted as a whole */
        size_t n = 0;
        while (in[n] && ((unsigned char)in[n] >= 0x20 && in[n] != 0x7F)) n++;
        if (n) {
            char run[512];
            size_t take = n < sizeof run - 1 ? n : sizeof run - 1;
            /* never split a UTF-8 sequence */
            while (take < n && take > 0 && ((unsigned char)in[take] & 0xC0) == 0x80) take--;
            memcpy(run, in, take);
            run[take] = 0;
            o += wc_utf8_to_mac(run, out + o, cap - o);
            in += take;
            continue;
        }
        if (*in == '\r') {
            out[o++] = '\r';
            if (in[1] == '\n') in++;
        } else if (*in == '\n') {
            out[o++] = '\r';
        } else if (*in == '\t') {
            out[o++] = '\t';
        }
        in++;
    }
    out[o] = 0;
    return o;
}

size_t la_clip_to_linux(const char *in, size_t len, char *out, size_t cap)
{
    size_t o = 0, i = 0;
    if (!cap) return 0;
    out[0] = 0;
    while (i < len && o + 1 < cap) {
        size_t n = 0;
        while (i + n < len && (unsigned char)in[i + n] >= 0x20 && in[i + n] != 0x7F) n++;
        if (n) {
            size_t w = wc_mac_to_utf8(in + i, n, out + o, cap - o);
            o += w;
            if (o + 4 >= cap) break; /* full: no room for another character */
            i += n;
            continue;
        }
        if (in[i] == '\r' || in[i] == '\n') {
            out[o++] = '\n';
            if (in[i] == '\r' && i + 1 < len && in[i + 1] == '\n') i++;
        } else if (in[i] == '\t') {
            out[o++] = '\t';
        }
        i++;
    }
    out[o] = 0;
    return o;
}

/* --- styled text ------------------------------------------------------------- */

unsigned long la_get(const unsigned char *p, int bytes)
{
    unsigned long v = 0;
    while (bytes--) v = v << 8 | *p++;
    return v;
}

void la_put(unsigned char *p, int bytes, unsigned long v)
{
    while (bytes--) { p[bytes] = (unsigned char)(v & 0xFF); v >>= 8; }
}

/* Where each run starts makes sense for a text of this length. */
static int runs_fit(const unsigned char *runs, size_t n, size_t len)
{
    unsigned long last = 0;
    size_t i;
    if (!n || n > LA_RUNS_MAX || la_get(runs, 4)) return 0;
    for (i = 1; i < n; i++) {
        unsigned long at = la_get(runs + i * LA_RUN, 4);
        if (at < last || at > len) return 0;
        last = at;
    }
    return 1;
}

/* A piece of the text from..to has been written up to `end`: keep run i's
 * record, as number *kept, when there was something in it. */
static void keep_run(unsigned char *runs, size_t i, size_t *kept, size_t start, size_t end)
{
    if (end == start) return;
    memmove(runs + *kept * LA_RUN, runs + i * LA_RUN, LA_RUN);
    la_put(runs + *kept * LA_RUN, 4, start);
    ++*kept;
}

size_t la_styled_to_mac(char *in, char *out, size_t cap, unsigned char *runs, size_t *n)
{
    size_t len = strlen(in), o = 0, i, kept = 0, from = 0;
    if (!runs_fit(runs, *n, len)) { *n = 0; return la_clip_to_mac(in, out, cap); }
    for (i = 0; i < *n; i++) {
        size_t to = i + 1 < *n ? la_get(runs + (i + 1) * LA_RUN, 4) : len, start = o;
        char was;
        /* a line break of two characters stays whole */
        if (to < len && to > from && in[to] == '\n' && in[to - 1] == '\r') to++;
        if (to < from) to = from;
        was = in[to];
        in[to] = 0;
        o += la_clip_to_mac(in + from, out + o, cap - o);
        in[to] = was;
        keep_run(runs, i, &kept, start, o);
        from = to;
    }
    *n = kept;
    return o;
}

size_t la_styled_to_linux(const char *in, size_t len, char *out, size_t cap, unsigned char *runs, size_t *n)
{
    size_t o = 0, i, kept = 0, from = 0;
    if (!runs_fit(runs, *n, len)) { *n = 0; return la_clip_to_linux(in, len, out, cap); }
    for (i = 0; i < *n; i++) {
        size_t to = i + 1 < *n ? la_get(runs + (i + 1) * LA_RUN, 4) : len, start = o;
        if (to < len && to > from && in[to] == '\n' && in[to - 1] == '\r') to++;
        if (to < from) to = from;
        o += la_clip_to_linux(in + from, to - from, out + o, cap - o);
        keep_run(runs, i, &kept, start, o);
        from = to;
        if (o + 4 >= cap) break;        /* full, as la_clip_to_linux judges it */
    }
    *n = kept;
    return o;
}
