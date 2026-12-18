/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Platinum renderer (see platinum.h). */
#include "platinum.h"

#include <string.h>

const struct sys_font *const pt_regular = &font_regular, *const pt_bold = &font_bold;

static void put(pt_canvas *c, int x, int y, uint32_t rgb)
{
    if (x >= 0 && y >= 0 && x < c->w && y < c->h) c->px[y * c->pitch + x] = rgb;
}

void pt_fill(pt_canvas *c, pt_rect r, uint32_t rgb)
{
    for (int y = r.y; y < r.y + r.h; y++)
        for (int x = r.x; x < r.x + r.w; x++) put(c, x, y, rgb);
}

static void hline(pt_canvas *c, int x, int y, int w, uint32_t rgb)
{
    pt_fill(c, (pt_rect){ x, y, w, 1 }, rgb);
}
static void vline(pt_canvas *c, int x, int y, int h, uint32_t rgb)
{
    pt_fill(c, (pt_rect){ x, y, 1, h }, rgb);
}

void pt_frame(pt_canvas *c, pt_rect r, uint32_t rgb)
{
    hline(c, r.x, r.y, r.w, rgb);
    hline(c, r.x, r.y + r.h - 1, r.w, rgb);
    vline(c, r.x, r.y, r.h, rgb);
    vline(c, r.x + r.w - 1, r.y, r.h, rgb);
}

void pt_bevel(pt_canvas *c, pt_rect r, int raised)
{
    uint32_t tl = raised ? PT_LIGHT : PT_SHADOW, br = raised ? PT_SHADOW : PT_LIGHT;
    hline(c, r.x, r.y, r.w - 1, tl);
    vline(c, r.x, r.y, r.h - 1, tl);
    hline(c, r.x + 1, r.y + r.h - 1, r.w - 1, br);
    vline(c, r.x + r.w - 1, r.y + 1, r.h - 1, br);
}

static uint32_t blend(uint32_t a, uint32_t b, int k)   /* k/3 of b over a */
{
    uint32_t r = ((a >> 16 & 255) * (3 - k) + (b >> 16 & 255) * k) / 3;
    uint32_t g = ((a >> 8 & 255) * (3 - k) + (b >> 8 & 255) * k) / 3;
    uint32_t bl = ((a & 255) * (3 - k) + (b & 255) * k) / 3;
    return r << 16 | g << 8 | bl;
}

static const struct sys_glyph *glyph(const struct sys_font *f, unsigned char ch)
{
    unsigned c = ch;
    if (c < 32 || c > 126) c = '?';
    return &f->g[c - 32];
}

int pt_text_width(const char *s, const struct sys_font *f)
{
    int w = 0;
    for (; *s; s++) w += glyph(f, (unsigned char)*s)->width;
    return w;
}

int pt_text(pt_canvas *c, int x, int y, const char *s, const struct sys_font *f, uint32_t rgb)
{
    for (; *s; s++) {
        const struct sys_glyph *g = glyph(f, (unsigned char)*s);
        for (int r = 0; r < f->height; r++)
            for (int b = 0; b < g->width; b++) {
                int k = g->rows[r] >> (2 * b) & 3;
                int px = x + b, py = y + r;
                if (k && px >= 0 && py >= 0 && px < c->w && py < c->h) {
                    uint32_t *p = &c->px[py * c->pitch + px];
                    *p = blend(*p, rgb, k);
                }
            }
        x += g->width;
    }
    return x;
}

int pt_paragraph(pt_canvas *c, int x, int y, int w, const char *s, const struct sys_font *f,
                 uint32_t rgb)
{
    char line[256];
    int top = y;
    while (*s) {
        /* take words while they fit */
        int n = 0, last_space = -1, width = 0;
        const char *p = s;
        while (*p && *p != '\n' && n < (int)sizeof line - 1) {
            int gw = glyph(f, (unsigned char)*p)->width;
            if (width + gw > w && last_space >= 0) break;
            if (*p == ' ') last_space = n;
            line[n++] = *p++;
            width += gw;
        }
        if (*p && *p != '\n' && last_space >= 0) {
            n = last_space;
            p = s + last_space + 1;
        } else if (*p == '\n') {
            p++;
        }
        line[n] = 0;
        pt_text(c, x, y, line, f, rgb);
        y += f->height;
        s = p;
    }
    return y - top;
}

pt_rect pt_close_box(pt_rect frame)
{
    return (pt_rect){ frame.x + 8, frame.y + 5, 13, 13 };
}

pt_rect pt_window(pt_canvas *c, pt_rect fr, const char *title, int active)
{
    pt_fill(c, fr, PT_BODY);
    pt_frame(c, fr, PT_BLACK);
    pt_bevel(c, (pt_rect){ fr.x + 1, fr.y + 1, fr.w - 2, fr.h - 2 }, 1);
    /* title bar: pinstripes (alternating light and mid lines) */
    pt_rect bar = { fr.x + 1, fr.y + 1, fr.w - 2, PT_TITLE_H - 1 };
    if (active)
        for (int y = bar.y + 4; y < bar.y + bar.h - 3; y += 2) {
            hline(c, bar.x + 4, y, bar.w - 8, PT_LIGHT);
            hline(c, bar.x + 4, y + 1, bar.w - 8, PT_SHADOW);
        }
    hline(c, fr.x + 1, fr.y + PT_TITLE_H, fr.w - 2, PT_SHADOW);
    /* title in a clear band */
    int tw = pt_text_width(title, pt_bold);
    int tx = fr.x + (fr.w - tw) / 2;
    pt_fill(c, (pt_rect){ tx - 8, bar.y + 2, tw + 16, bar.h - 4 }, PT_BODY);
    pt_text(c, tx, fr.y + 3, title, pt_bold, active ? PT_BLACK : PT_DIM);
    if (active) {
        pt_rect cb = pt_close_box(fr);
        pt_fill(c, (pt_rect){ cb.x - 2, cb.y - 1, cb.w + 4, cb.h + 2 }, PT_BODY);
        pt_frame(c, cb, PT_BLACK);
        pt_bevel(c, (pt_rect){ cb.x + 1, cb.y + 1, cb.w - 2, cb.h - 2 }, 1);
    }
    return (pt_rect){ fr.x + 2, fr.y + PT_TITLE_H + 1, fr.w - 4, fr.h - PT_TITLE_H - 3 };
}

void pt_button(pt_canvas *c, pt_rect r, const char *label, int is_default, int pressed,
               int enabled)
{
    if (is_default) {
        /* the default ring: a thick rounded outline 3 pixels outside */
        pt_rect o = { r.x - 4, r.y - 4, r.w + 8, r.h + 8 };
        pt_fill(c, (pt_rect){ o.x + 2, o.y, o.w - 4, 3 }, PT_BLACK);
        pt_fill(c, (pt_rect){ o.x + 2, o.y + o.h - 3, o.w - 4, 3 }, PT_BLACK);
        pt_fill(c, (pt_rect){ o.x, o.y + 2, 3, o.h - 4 }, PT_BLACK);
        pt_fill(c, (pt_rect){ o.x + o.w - 3, o.y + 2, 3, o.h - 4 }, PT_BLACK);
        put(c, o.x + 1, o.y + 1, PT_BLACK); put(c, o.x + o.w - 2, o.y + 1, PT_BLACK);
        put(c, o.x + 1, o.y + o.h - 2, PT_BLACK); put(c, o.x + o.w - 2, o.y + o.h - 2, PT_BLACK);
    }
    pt_fill(c, (pt_rect){ r.x + 1, r.y + 1, r.w - 2, r.h - 2 }, pressed ? PT_SHADOW : PT_BODY);
    /* rounded black outline */
    uint32_t edge = enabled ? PT_BLACK : PT_DIM;
    hline(c, r.x + 2, r.y, r.w - 4, edge);
    hline(c, r.x + 2, r.y + r.h - 1, r.w - 4, edge);
    vline(c, r.x, r.y + 2, r.h - 4, edge);
    vline(c, r.x + r.w - 1, r.y + 2, r.h - 4, edge);
    put(c, r.x + 1, r.y + 1, edge); put(c, r.x + r.w - 2, r.y + 1, edge);
    put(c, r.x + 1, r.y + r.h - 2, edge); put(c, r.x + r.w - 2, r.y + r.h - 2, edge);
    if (!pressed) pt_bevel(c, (pt_rect){ r.x + 1, r.y + 1, r.w - 2, r.h - 2 }, 1);
    int tw = pt_text_width(label, pt_regular);
    pt_text(c, r.x + (r.w - tw) / 2, r.y + (r.h - pt_regular->height) / 2, label, pt_regular,
            !enabled ? PT_DIM : pressed ? PT_WHITE : PT_BLACK);
}

void pt_checkbox(pt_canvas *c, int x, int y, const char *label, int on, int enabled)
{
    pt_rect b = { x, y + 2, 12, 12 };
    pt_fill(c, b, PT_WHITE);
    pt_frame(c, b, enabled ? PT_BLACK : PT_DIM);
    pt_bevel(c, (pt_rect){ b.x + 1, b.y + 1, b.w - 2, b.h - 2 }, 0);
    if (on)   /* the Platinum check mark */
        for (int i = 0; i < 4; i++) {
            put(c, b.x + 2 + i, b.y + 5 + i, PT_BLACK); put(c, b.x + 3 + i, b.y + 5 + i, PT_BLACK);
            put(c, b.x + 6 + i, b.y + 7 - 2 * i, PT_BLACK); put(c, b.x + 6 + i, b.y + 8 - 2 * i, PT_BLACK);
            put(c, b.x + 7 + i, b.y + 7 - 2 * i, PT_BLACK);
        }
    pt_text(c, x + 18, y, label, pt_bold, enabled ? PT_BLACK : PT_DIM);
}

void pt_progress(pt_canvas *c, pt_rect r, int permille)
{
    pt_frame(c, r, PT_BLACK);
    pt_rect in = { r.x + 1, r.y + 1, r.w - 2, r.h - 2 };
    pt_fill(c, in, PT_MID);
    pt_bevel(c, in, 0);
    if (permille < 0) permille = 0;
    if (permille > 1000) permille = 1000;
    int w = in.w * permille / 1000;
    if (w > 0) {
        pt_fill(c, (pt_rect){ in.x, in.y, w, in.h }, PT_BAR);
        hline(c, in.x, in.y + 1, w, PT_BAR_LIGHT);
        hline(c, in.x, in.y + 2, w, PT_BAR_LIGHT);
        vline(c, in.x + w - 1, in.y, in.h, PT_BLACK);
    }
}

pt_rect pt_list_frame(pt_canvas *c, pt_rect r)
{
    pt_bevel(c, (pt_rect){ r.x - 1, r.y - 1, r.w + 2, r.h + 2 }, 0);
    pt_frame(c, r, PT_BLACK);
    pt_rect in = { r.x + 1, r.y + 1, r.w - 2, r.h - 2 };
    pt_fill(c, in, PT_WHITE);
    return in;
}

void pt_list_row(pt_canvas *c, pt_rect in, int row, int row_h, const char *label, int icon,
                 int selected)
{
    int y = in.y + row * row_h;
    if (y + row_h > in.y + in.h) return;
    if (selected) pt_fill(c, (pt_rect){ in.x, y, in.w, row_h }, PT_HILITE);
    int x = in.x + 6;
    if (icon) { pt_icon(c, x, y + (row_h - 16) / 2, icon); x += 22; }
    pt_text(c, x, y + (row_h - pt_regular->height) / 2, label, pt_regular, PT_BLACK);
}

/* small 16x16 icons, original drawing */
void pt_icon(pt_canvas *c, int x, int y, int kind)
{
    switch (kind) {
    case PT_ICON_DISC:
        for (int j = 0; j < 16; j++)
            for (int i = 0; i < 16; i++) {
                int dx = 2 * i - 15, dy = 2 * j - 15, d = dx * dx + dy * dy;
                if (d <= 225 && d > 169) put(c, x + i, y + j, PT_BLACK);
                else if (d <= 169 && d > 16) put(c, x + i, y + j, d < 60 ? 0xaaaacc : 0xe8e8f0);
                else if (d <= 16 && d > 4) put(c, x + i, y + j, PT_BLACK);
            }
        break;
    case PT_ICON_DRIVE:
        pt_fill(c, (pt_rect){ x + 1, y + 5, 14, 8 }, PT_MID);
        pt_frame(c, (pt_rect){ x + 1, y + 5, 14, 8 }, PT_BLACK);
        hline(c, x + 2, y + 6, 12, PT_WHITE);
        put(c, x + 3, y + 10, 0x22aa22);
        hline(c, x + 8, y + 10, 5, PT_SHADOW);
        break;
    case PT_ICON_FOLDER:
        pt_fill(c, (pt_rect){ x + 1, y + 4, 14, 10 }, 0x9999ff);
        pt_fill(c, (pt_rect){ x + 1, y + 2, 6, 3 }, 0x9999ff);
        pt_frame(c, (pt_rect){ x + 1, y + 4, 14, 10 }, PT_BLACK);
        hline(c, x + 1, y + 2, 6, PT_BLACK);
        vline(c, x + 1, y + 2, 3, PT_BLACK); vline(c, x + 6, y + 2, 2, PT_BLACK);
        hline(c, x + 2, y + 5, 12, 0xccccff);
        break;
    case PT_ICON_FILE:
        pt_fill(c, (pt_rect){ x + 3, y + 1, 10, 14 }, PT_WHITE);
        pt_frame(c, (pt_rect){ x + 3, y + 1, 10, 14 }, PT_BLACK);
        for (int i = 0; i < 3; i++) put(c, x + 10 + i, y + 1 + i, PT_BODY);
        vline(c, x + 9, y + 1, 4, PT_BLACK); hline(c, x + 9, y + 4, 4, PT_BLACK);
        break;
    default:
        break;
    }
}

void pt_caution(pt_canvas *c, int x, int y)
{
    for (int r = 0; r < 30; r++) {
        int half = r / 2 + 1;
        for (int k = -half; k <= half; k++)
            put(c, x + 16 + k, y + r, (k == -half || k == half || r == 29) ? PT_BLACK : 0xffcc00);
    }
    pt_fill(c, (pt_rect){ x + 15, y + 9, 3, 11 }, PT_BLACK);
    pt_fill(c, (pt_rect){ x + 15, y + 23, 3, 3 }, PT_BLACK);
}

void pt_separator(pt_canvas *c, int x, int y, int w)
{
    hline(c, x, y, w, PT_SHADOW);
    hline(c, x, y + 1, w, PT_LIGHT);
}
