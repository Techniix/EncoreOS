/*
 * EncoreOS firmware: on-screen error console (piece 7).
 *
 * When the firmware cannot start Mac OS (no ROM file, a bad checksum, an
 * exception before the client takes over), it draws a Mac-style alert on
 * the boot framebuffer in the Mac OS 9 Platinum style (rule 8 in
 * PROJECT.md): a grey bevelled box with a caution icon, the title and the
 * last lines of the firmware log, so the reason is visible without a
 * serial log. Text uses font_sys.c, generated from Fira Sans (SIL OFL)
 * by tools/gen_font.py. All drawing is original.
 *
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include "fw.h"
#include "font_sys.h"

static uint32_t fb, width, height, depth, pitch;
static const char *mark;   /* the alert shows the log from here on */

/* start of the messages that concern the user (set when booting begins;
   earlier lines are hardware detail for the serial log) */
void console_mark(void) { mark = log_position(); }

void console_init(uint32_t addr, uint32_t w, uint32_t h, uint32_t d, uint32_t lb)
{
    fb = addr; width = w; height = h; depth = d; pitch = lb;
}

/* Platinum colours */
enum { C_WHITE, C_BLACK, C_GREY, C_PLAT, C_LIGHT, C_DARK, C_YELLOW, C_DESK };
static const uint32_t rgb[] = {
    0xffffff, 0x000000, 0x808080, 0xdddddd, 0xffffff, 0x888888, 0xffcc00, 0x666699
};
/* nearest entries of the Mac 8-bit default table (drivers.c loads it) */
static const uint8_t idx8[] = { 0, 255, 250, 247, 0, 251, 30, 136 };

static uint32_t blend(uint32_t a, uint32_t b, int k)   /* k/3 of b over a */
{
    uint32_t r = (((a >> 16) & 255) * (3 - k) + ((b >> 16) & 255) * k) / 3;
    uint32_t g = (((a >> 8) & 255) * (3 - k) + ((b >> 8) & 255) * k) / 3;
    uint32_t bl = ((a & 255) * (3 - k) + (b & 255) * k) / 3;
    return r << 16 | g << 8 | bl;
}

static void put_rgb(uint32_t x, uint32_t y, uint32_t c, int c8)
{
    if (x >= width || y >= height) return;
    uint8_t *row = (uint8_t *)(fb + y * pitch);
    if (depth == 8) row[x] = c8;
    else if (depth == 15)
        ((uint16_t *)row)[x] = ((c >> 9) & 0x7c00) | ((c >> 6) & 0x3e0) | ((c >> 3) & 0x1f);
    else if (depth == 16)
        ((uint16_t *)row)[x] = ((c >> 8) & 0xf800) | ((c >> 5) & 0x7e0) | ((c >> 3) & 0x1f);
    else ((uint32_t *)row)[x] = c;
}

static void pixel(uint32_t x, uint32_t y, int c) { put_rgb(x, y, rgb[c], idx8[c]); }

static void rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, int c)
{
    for (uint32_t j = 0; j < h; j++)
        for (uint32_t i = 0; i < w; i++) pixel(x + i, y + j, c);
}

static void frame(uint32_t x, uint32_t y, uint32_t w, uint32_t h, int c)
{
    rect(x, y, w, 1, c); rect(x, y + h - 1, w, 1, c);
    rect(x, y, 1, h, c); rect(x + w - 1, y, 1, h, c);
}

static void bevel(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    rect(x, y, w, 1, C_LIGHT); rect(x, y, 1, h, C_LIGHT);
    rect(x, y + h - 1, w, 1, C_DARK); rect(x + w - 1, y, 1, h, C_DARK);
}

/* text on the Platinum background, edges blended */
static uint32_t text(uint32_t x, uint32_t y, const char *s, int n, const struct sys_font *f,
                     uint32_t maxw)
{
    uint32_t x0 = x;
    for (int i = 0; (n < 0 || i < n) && s[i]; i++) {
        unsigned c = (unsigned char)s[i];
        if (c < 32 || c > 126) c = '?';
        const struct sys_glyph *g = &f->g[c - 32];
        if (x + g->width > x0 + maxw) break;
        for (int r = 0; r < f->height; r++) {
            uint32_t bits = g->rows[r];
            for (int b = 0; b < g->width; b++) {
                int k = (bits >> (2 * b)) & 3;
                if (k) put_rgb(x + b, y + r, blend(rgb[C_PLAT], 0, k), k >= 2 ? 255 : 247);
            }
        }
        x += g->width;
    }
    return x - x0;
}

static uint32_t text_width(const char *s, int n, const struct sys_font *f)
{
    uint32_t w = 0;
    for (int i = 0; (n < 0 || i < n) && s[i]; i++) {
        unsigned c = (unsigned char)s[i];
        w += f->g[(c < 32 || c > 126 ? '?' : c) - 32].width;
    }
    return w;
}

/* an original caution icon: yellow triangle, black outline, "!" */
static void caution_icon(uint32_t x, uint32_t y)
{
    for (int r = 0; r < 30; r++) {
        int half = r / 2 + 1;
        for (int c = -half; c <= half; c++)
            pixel(x + 16 + c, y + r, (c == -half || c == half || r == 29) ? C_BLACK : C_YELLOW);
    }
    rect(x + 15, y + 9, 3, 11, C_BLACK);
    rect(x + 15, y + 23, 3, 3, C_BLACK);
}

/*
 * The alert: a Platinum movable-modal style box (grey body, black frame,
 * bevel, drop shadow) with the caution icon, the title in bold, the last
 * log lines in the regular face (wrapped), and a default OK-style ring
 * drawn around a "Restart" label (Ctrl-Alt-Del / reset restarts).
 */
void console_alert(const char *title)
{
    if (!fb) return;
    const struct sys_font *R = &font_regular, *B = &font_bold;
    uint32_t w = width > 700 ? 600 : width - 40, lh = R->height;
    uint32_t textx = 72, textw = w - textx - 24;
    uint32_t rows = 12;
    /* collect the last log lines that fit, wrapping on width */
    const char *log = mark ? mark : (const char *)LOG_ADDR, *end = log;
    while (*end && end < (const char *)LOG_ADDR + LOG_SIZE) end++;
    const char *starts[64]; int lens[64]; int nl = 0;
    const char *p = end;
    if (p > log && p[-1] == '\n') p--;
    /* walk back over whole lines, then lay them out forwards */
    const char *ls = p;
    int lines_back = 0;
    while (ls > log && lines_back < 12) { ls--; if (*ls == '\n') lines_back++; }
    if (*ls == '\n') ls++;
    while (ls < end && nl < 64) {
        const char *e = ls;
        while (e < end && *e != '\n') e++;
        const char *q = ls;
        do {
            int n = 0;
            while (q + n < e && text_width(q, n + 1, R) <= textw) n++;
            if (n == 0 && q < e) n = 1;
            if (nl < 64) { starts[nl] = q; lens[nl] = n; nl++; }
            q += n;
        } while (q < e);
        ls = e < end ? e + 1 : e;
    }
    if (nl < (int)rows) rows = nl < 2 ? 2 : nl;
    uint32_t h = 24 + B->height + 10 + rows * lh + 56;
    if (h > height - 20) { rows = (height - 20 - 90 - B->height) / lh; h = 24 + B->height + 10 + rows * lh + 56; }
    uint32_t x = (width - w) / 2, y = (height - h) / 3;
    rect(x + 3, y + 3, w, h, C_BLACK);            /* shadow */
    rect(x, y, w, h, C_PLAT);
    frame(x, y, w, h, C_BLACK);
    bevel(x + 1, y + 1, w - 2, h - 2);
    caution_icon(x + 20, y + 20);
    text(x + textx, y + 20, title, -1, B, textw);
    int first = nl > (int)rows ? nl - (int)rows : 0;
    for (int i = first; i < nl; i++)
        text(x + textx, y + 24 + B->height + 10 + (i - first) * lh, starts[i], lens[i], R, textw);

    /* default button ring with "Restart" */
    const char *bl = "Restart";
    uint32_t bw = text_width(bl, -1, R) + 32, bh = 22;
    uint32_t bx = x + w - bw - 24, by = y + h - bh - 16;
    frame(bx - 4, by - 4, bw + 8, bh + 8, C_BLACK);
    frame(bx - 3, by - 3, bw + 6, bh + 6, C_BLACK);
    frame(bx, by, bw, bh, C_BLACK);
    bevel(bx + 1, by + 1, bw - 2, bh - 2);
    text(bx + 16, by + 2, bl, -1, R, bw);
}
