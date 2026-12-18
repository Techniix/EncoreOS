/*
 * EncoreOS firmware: on-screen error console (piece 7).
 *
 * When the firmware cannot start Mac OS (no ROM file, a bad checksum, an
 * exception before the client takes over), it draws a Mac-style alert on
 * the boot framebuffer: a white box with the classic double border, a
 * title and the last lines of the firmware log, so the reason is visible
 * without a serial log. Text uses the public-domain 8x8 font
 * (font8x8.h, from github.com/dhepper/font8x8), drawn at twice its size.
 *
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include "fw.h"
#include "font8x8.h"

static uint32_t fb, width, height, depth, pitch;

void console_init(uint32_t addr, uint32_t w, uint32_t h, uint32_t d, uint32_t lb)
{
    fb = addr; width = w; height = h; depth = d; pitch = lb;
}

/* colours: 0 white, 1 black, 2 grey (Mac 8-bit table indices 0, 255, 43) */
static void pixel(uint32_t x, uint32_t y, int c)
{
    if (x >= width || y >= height) return;
    uint8_t *row = (uint8_t *)(fb + y * pitch);
    if (depth == 8) {
        row[x] = c == 0 ? 0 : c == 1 ? 255 : 43;
    } else if (depth == 15 || depth == 16) {
        uint16_t v = c == 0 ? 0x7fff : c == 1 ? 0 : 0x4210;
        if (depth == 16 && c == 0) v = 0xffff;
        ((uint16_t *)row)[x] = v;
    } else {
        ((uint32_t *)row)[x] = c == 0 ? 0x00ffffff : c == 1 ? 0 : 0x00808080;
    }
}

static void rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, int c)
{
    for (uint32_t j = 0; j < h; j++)
        for (uint32_t i = 0; i < w; i++) pixel(x + i, y + j, c);
}

static void frame(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t t, int c)
{
    rect(x, y, w, t, c); rect(x, y + h - t, w, t, c);
    rect(x, y, t, h, c); rect(x + w - t, y, t, h, c);
}

#define SCALE 2
#define CW (8 * SCALE)
#define CH (10 * SCALE)

static void glyph(uint32_t x, uint32_t y, char ch)
{
    const unsigned char *g = font8x8_basic[(unsigned char)ch & 0x7f];
    for (int r = 0; r < 8; r++)
        for (int b = 0; b < 8; b++)
            if (g[r] & (1 << b)) rect(x + b * SCALE, y + r * SCALE, SCALE, SCALE, 1);
}

static void text(uint32_t x, uint32_t y, const char *s, int n)
{
    for (int i = 0; i < n && s[i]; i++) glyph(x + i * CW, y, s[i]);
}

/* the alert: title, then the last log lines that fit */
void console_alert(const char *title)
{
    if (!fb) return;
    uint32_t cols = (width - 80) / CW, rows = 14;
    if (cols > 70) cols = 70;
    uint32_t w = cols * CW + 48, h = (rows + 3) * CH + 32;
    if (h > height - 20) { rows = (height - 20 - 32) / CH - 3; h = (rows + 3) * CH + 32; }
    uint32_t x = (width - w) / 2, y = (height - h) / 3;
    rect(x + 4, y + 4, w, h, 1);                 /* shadow */
    rect(x, y, w, h, 0);
    frame(x, y, w, h, 1, 1);                     /* outer line */
    frame(x + 3, y + 3, w - 6, h - 6, 2, 1);     /* inner double border */
    text(x + 24, y + 16, title, cols);
    rect(x + 24, y + 16 + CH, cols * CW, 2, 2);

    /* the last log lines that fit, long lines wrapped: count the screen
       rows each log line needs, from the end backwards */
    const char *log = (const char *)LOG_ADDR, *end = log;
    while (*end && end < log + LOG_SIZE) end++;
    const char *p = end;
    if (p > log && p[-1] == '\n') p--;
    uint32_t used = 0;
    while (p > log) {
        const char *s0 = p;
        while (s0 > log && s0[-1] != '\n') s0--;
        uint32_t need = (uint32_t)(p - s0) / cols + 1;
        if (used + need > rows) break;
        used += need;
        p = s0 > log ? s0 - 1 : s0;
        if (s0 == log) { p = log; break; }
    }
    if (p > log && *p == '\n') p++;
    uint32_t line = 0;
    while (p < end && line < rows) {
        const char *e = p;
        while (e < end && *e != '\n') e++;
        for (const char *q = p; line < rows && (q < e || q == p); q += cols) {
            int n = (int)(e - q) < (int)cols ? (int)(e - q) : (int)cols;
            text(x + 24, y + 16 + (line + 2) * CH, q, n);
            line++;
            if (n < (int)cols) break;
        }
        p = e < end ? e + 1 : e;
    }
}
