/* SPDX-License-Identifier: GPL-2.0-or-later */
/* See wificore.h. Portable C99. */
#include "wificore.h"

#include <stdlib.h>
#include <string.h>

static const char *field(const char *p, char *out, size_t size)
{
    size_t n = 0;
    while (*p && *p != '\t') {
        if (n + 1 < size) out[n++] = *p;
        p++;
    }
    if (size) out[n] = 0;
    return *p == '\t' ? p + 1 : NULL;
}

int wc_parse_net(const char *line, wc_net *o)
{
    char num[16], cur[4], sav[4];
    const char *p = line;
    memset(o, 0, sizeof *o);
    if (!(p = field(p, o->ssid, sizeof o->ssid)) || !o->ssid[0]) return -1;
    if (!(p = field(p, num, sizeof num))) return -1;
    if (!(p = field(p, o->security, sizeof o->security))) return -1;
    if (!(p = field(p, o->band, sizeof o->band))) return -1;
    if (!(p = field(p, cur, sizeof cur))) return -1;
    field(p, sav, sizeof sav);
    o->signal = (unsigned)strtoul(num, NULL, 10);
    if (o->signal > 100) o->signal = 100;
    o->current = cur[0] == '1';
    o->saved = sav[0] == '1';
    return 0;
}

int wc_bars(unsigned s)
{
    return s >= 70 ? 4 : s >= 50 ? 3 : s >= 30 ? 2 : 1;
}

int wc_needs_password(const char *sec)
{
    return sec[0] && strcmp(sec, "Enhanced Open") != 0;
}

/* Unicode for Mac OS Roman 0x80-0xFF (Apple's published mapping, with
 * the euro sign at 0xDB as in Mac OS 8.5 and later). */
static const uint16_t kRoman[128] = {
    0x00C4, 0x00C5, 0x00C7, 0x00C9, 0x00D1, 0x00D6, 0x00DC, 0x00E1, 0x00E0, 0x00E2, 0x00E4, 0x00E3, 0x00E5, 0x00E7, 0x00E9, 0x00E8,
    0x00EA, 0x00EB, 0x00ED, 0x00EC, 0x00EE, 0x00EF, 0x00F1, 0x00F3, 0x00F2, 0x00F4, 0x00F6, 0x00F5, 0x00FA, 0x00F9, 0x00FB, 0x00FC,
    0x2020, 0x00B0, 0x00A2, 0x00A3, 0x00A7, 0x2022, 0x00B6, 0x00DF, 0x00AE, 0x00A9, 0x2122, 0x00B4, 0x00A8, 0x2260, 0x00C6, 0x00D8,
    0x221E, 0x00B1, 0x2264, 0x2265, 0x00A5, 0x00B5, 0x2202, 0x2211, 0x220F, 0x03C0, 0x222B, 0x00AA, 0x00BA, 0x03A9, 0x00E6, 0x00F8,
    0x00BF, 0x00A1, 0x00AC, 0x221A, 0x0192, 0x2248, 0x2206, 0x00AB, 0x00BB, 0x2026, 0x00A0, 0x00C0, 0x00C3, 0x00D5, 0x0152, 0x0153,
    0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0x00F7, 0x25CA, 0x00FF, 0x0178, 0x2044, 0x20AC, 0x2039, 0x203A, 0xFB01, 0xFB02,
    0x2021, 0x00B7, 0x201A, 0x201E, 0x2030, 0x00C2, 0x00CA, 0x00C1, 0x00CB, 0x00C8, 0x00CD, 0x00CE, 0x00CF, 0x00CC, 0x00D3, 0x00D4,
    0xF8FF, 0x00D2, 0x00DA, 0x00DB, 0x00D9, 0x0131, 0x02C6, 0x02DC, 0x00AF, 0x02D8, 0x02D9, 0x02DA, 0x00B8, 0x02DD, 0x02DB, 0x02C7,
};

static uint32_t next_utf8(const unsigned char **pp)
{
    const unsigned char *p = *pp;
    uint32_t c = *p++;
    int more = 0;
    if (c >= 0xF0 && c < 0xF8) { c &= 7; more = 3; }
    else if (c >= 0xE0) { c &= 15; more = 2; }
    else if (c >= 0xC0) { c &= 31; more = 1; }
    else if (c >= 0x80) c = 0xFFFD;          /* a stray continuation byte */
    while (more-- > 0) {
        if ((*p & 0xC0) != 0x80) { c = 0xFFFD; break; }
        c = (c << 6) | (*p++ & 0x3F);
    }
    *pp = p;
    return c;
}

#ifdef macintosh
/* On a Mac OS whose system script is not Roman (Japanese, Chinese,
 * Korean, Cyrillic, Central European...), the Text Encoding Converter
 * does the work (wifimac.c); (size_t)-1 means "Roman: convert here". */
size_t wm_script_from_utf8(const char *in, char *out, size_t size);
size_t wm_script_to_utf8(const char *in, size_t len, char *out, size_t size);
#endif

size_t wc_utf8_to_mac(const char *in, char *out, size_t size)
{
    const unsigned char *p = (const unsigned char *)in;
    size_t n = 0;
    if (!size) return 0;
#ifdef macintosh
    if ((n = wm_script_from_utf8(in, out, size)) != (size_t)-1) return n;
    n = 0;
#endif
    while (*p && n + 1 < size) {
        uint32_t c = next_utf8(&p);
        unsigned char m = '?';
        if (c < 0x80) m = (unsigned char)c;
        else
            for (int i = 0; i < 128; i++)
                if (kRoman[i] == c) { m = (unsigned char)(0x80 + i); break; }
        if (m < 0x20 || m == 0x7F) m = '?';
        out[n++] = (char)m;
    }
    out[n] = 0;
    return n;
}

size_t wc_mac_to_utf8(const char *in, size_t len, char *out, size_t size)
{
    size_t n = 0;
    if (!size) return 0;
#ifdef macintosh
    if ((n = wm_script_to_utf8(in, len, out, size)) != (size_t)-1) return n;
    n = 0;
#endif
    for (size_t i = 0; i < len; i++) {
        unsigned char m = (unsigned char)in[i];
        uint32_t c = m < 0x80 ? m : kRoman[m - 0x80];
        unsigned char b[3];
        size_t k;
        if (c < 0x80) { b[0] = (unsigned char)c; k = 1; }
        else if (c < 0x800) { b[0] = (unsigned char)(0xC0 | c >> 6); b[1] = (unsigned char)(0x80 | (c & 0x3F)); k = 2; }
        else { b[0] = (unsigned char)(0xE0 | c >> 12); b[1] = (unsigned char)(0x80 | ((c >> 6) & 0x3F));
               b[2] = (unsigned char)(0x80 | (c & 0x3F)); k = 3; }
        if (n + k + 1 > size) break;
        memcpy(out + n, b, k);
        n += k;
    }
    out[n] = 0;
    return n;
}

/* EncoreOS's own Wi-Fi glyph, drawn by hand at 16x16: a dot and three
 * arcs, each a 2-pixel stroke (digits: 1 dot, 2 inner arc, 3 middle,
 * 4 outer; a part is lit when the signal has that many bars). */
static const char *const kFan[16] = {
    "................",
    "....44444444....",
    "..444444444444..",
    ".444........444.",
    "44............44",
    ".....333333.....",
    "...3333333333...",
    "..333......333..",
    "......2222......",
    ".....222222.....",
    "....22....22....",
    "................",
    ".......11.......",
    "......1111......",
    "......1111......",
    ".......11.......",
};

/* The padlock for secured networks, over the bottom right (x 10-15,
 * y 8-15, cleared first so it stands apart from the fan). */
static const char *const kLock[8] = {
    "......",
    "..###.",
    ".#...#",
    ".#...#",
    ".#####",
    ".#####",
    ".#####",
    ".#####",
};

void wc_glyph(int bars, int lock, uint8_t px[16][16])
{
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            char c = kFan[y][x];
            int part = c == '.' ? 0 : c - '0';
            if (!part) { px[y][x] = 0; continue; }
            px[y][x] = bars != WC_GLYPH_OFF && (part == 1 ? bars >= 0 : bars >= part) ? 2 : 1;
        }
    if (lock)
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 6; x++) px[8 + y][10 + x] = kLock[y][x] == '#' ? 2 : 0;
}

void wc_ics1(const uint8_t px[16][16], uint8_t out[64])
{
    memset(out, 0, 64);
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++)
            if (px[y][x]) {
                out[y * 2 + x / 8] |= (uint8_t)(0x80 >> (x % 8));       /* icon: black */
                out[32 + y * 2 + x / 8] |= (uint8_t)(0x80 >> (x % 8));  /* mask */
            }
}

void wc_ics8(const uint8_t px[16][16], uint8_t out[256])
{
    /* Mac OS standard 8-bit palette: 0 white, 255 black, 248 #AAAAAA */
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++)
            out[y * 16 + x] = px[y][x] == 2 ? 255 : px[y][x] == 1 ? 248 : 0;
}
