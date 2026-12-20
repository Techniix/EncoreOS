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

/* Text is UTF-8 (file names, volume names). The UI font has ASCII only, so
 * each character is shown as the nearest ASCII letter: accented Latin
 * letters without their accent, curly quotes and dashes as plain ones,
 * anything else as '?', one glyph per character (not per byte). */
static const char latin1[] =   /* U+00C0..U+00FF */
    "AAAAAAACEEEEIIII" "DNOOOOOxOUUUUYPs" "aaaaaaaceeeeiiii" "dnooooo/ouuuuypy";

static unsigned decode(const char **sp)
{
    const unsigned char *s = (const unsigned char *)*sp;
    unsigned c = *s++, n = 0;
    if (c >= 0xf0) { c &= 7; n = 3; }
    else if (c >= 0xe0) { c &= 15; n = 2; }
    else if (c >= 0xc0) { c &= 31; n = 1; }
    else if (c >= 0x80) { *sp = (const char *)s; return '?'; }   /* stray byte */
    for (; n && (*s & 0xc0) == 0x80; n--) c = c << 6 | (*s++ & 63);
    *sp = (const char *)s;
    if (n) return '?';
    return c;
}

static unsigned char ascii(unsigned c)
{
    if (c < 128) return (unsigned char)c;
    if (c >= 0xc0 && c <= 0xff) return (unsigned char)latin1[c - 0xc0];
    switch (c) {
    case 0x2018: case 0x2019: return '\'';
    case 0x201c: case 0x201d: return '"';
    case 0x2013: case 0x2014: return '-';
    case 0xa0: return ' ';
    default: return '?';
    }
}

int pt_text_width(const char *s, const struct sys_font *f)
{
    int w = 0;
    while (*s) w += glyph(f, ascii(decode(&s)))->width;
    return w;
}

static int draw_glyph(pt_canvas *c, int x, int y, unsigned char ch, const struct sys_font *f,
                      uint32_t rgb)
{
    const struct sys_glyph *g = glyph(f, ch);
    for (int r = 0; r < f->height; r++)
        for (int b = 0; b < g->width; b++) {
            int k = g->rows[r] >> (2 * b) & 3;
            int px = x + b, py = y + r;
            if (k && px >= 0 && py >= 0 && px < c->w && py < c->h) {
                uint32_t *p = &c->px[py * c->pitch + px];
                *p = blend(*p, rgb, k);
            }
        }
    return x + g->width;
}

int pt_text(pt_canvas *c, int x, int y, const char *s, const struct sys_font *f, uint32_t rgb)
{
    while (*s) x = draw_glyph(c, x, y, ascii(decode(&s)), f, rgb);
    return x;
}

int pt_text_fit(pt_canvas *c, int x, int y, int maxw, const char *s, const struct sys_font *f,
                uint32_t rgb)
{
    if (pt_text_width(s, f) <= maxw) return pt_text(c, x, y, s, f, rgb);
    int dots = 3 * glyph(f, '.')->width, used = 0;
    while (*s) {
        const char *next = s;
        unsigned char ch = ascii(decode(&next));
        int gw = glyph(f, ch)->width;
        if (used + gw + dots > maxw) break;
        x = draw_glyph(c, x, y, ch, f, rgb);
        used += gw;
        s = next;
    }
    for (int i = 0; i < 3; i++) x = draw_glyph(c, x, y, '.', f, rgb);
    return x;
}

int pt_paragraph(pt_canvas *c, int x, int y, int w, const char *s, const struct sys_font *f,
                 uint32_t rgb)
{
    char line[256];
    int top = y;
    while (*s) {
        /* take characters while they fit, breaking at the last space; a
           word wider than the line is broken where it stops fitting */
        int n = 0, last_space = -1, width = 0;
        const char *p = s, *after_space = NULL;
        while (*p && *p != '\n' && n < (int)sizeof line - 1) {
            const char *q = p;
            unsigned char ch = ascii(decode(&q));
            int gw = glyph(f, ch)->width;
            if (width + gw > w && n > 0) break;
            if (ch == ' ') { last_space = n; after_space = q; }
            line[n++] = (char)ch;
            width += gw;
            p = q;
        }
        if (*p && *p != '\n' && last_space >= 0) {
            n = last_space;
            p = after_space;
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

void pt_radio(pt_canvas *c, int x, int y, const char *label, int on, int enabled)
{
    /* a 12-pixel circle: white inside, black edge, the dot when on */
    static const char *ring[12] = {
        "....####....", "..##....##..", ".#........#.", ".#........#.",
        "#..........#", "#..........#", "#..........#", "#..........#",
        ".#........#.", ".#........#.", "..##....##..", "....####....",
    };
    uint32_t edge = enabled ? PT_BLACK : PT_DIM;
    for (int j = 0; j < 12; j++) {
        /* the edge, and white between its first and last pixel */
        int first = -1, last = -1;
        for (int i = 0; i < 12; i++)
            if (ring[j][i] == '#') {
                put(c, x + i, y + 2 + j, edge);
                if (first < 0) first = i;
                last = i;
            }
        for (int i = first + 1; i < last; i++)
            if (ring[j][i] != '#') put(c, x + i, y + 2 + j, PT_WHITE);
    }
    if (on)
        for (int j = 4; j < 8; j++)
            for (int i = 4; i < 8; i++)
                if (!((i == 4 || i == 7) && (j == 4 || j == 7))) put(c, x + i, y + 2 + j, edge);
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
    pt_list_row_ex(c, in, in.y + row * row_h, row_h, label, NULL, icon, selected, 0);
}

void pt_list_row_ex(pt_canvas *c, pt_rect in, int y, int row_h, const char *label,
                    const char *detail, int icon, int selected, int dim)
{
    if (y + row_h <= in.y || y >= in.y + in.h) return;
    /* draw into a canvas clipped to the list, so rows half scrolled out
       are cut at its edge */
    pt_canvas clip = *c;
    int top = y < in.y ? in.y : y, bottom = y + row_h > in.y + in.h ? in.y + in.h : y + row_h;
    clip.px = c->px + top * c->pitch;
    clip.h = bottom - top;
    int oy = y - top;
    if (selected) pt_fill(&clip, (pt_rect){ in.x, oy, in.w, row_h }, PT_HILITE);
    int x = in.x + 6, right = in.x + in.w - 6;
    if (icon) { pt_icon(&clip, x, oy + (row_h - 16) / 2, icon); x += 22; }
    uint32_t ink = dim ? PT_DIM : PT_BLACK;
    int ty = oy + (row_h - pt_regular->height) / 2;
    if (detail && *detail) {
        int dw = pt_text_width(detail, pt_regular);
        pt_text(&clip, right - dw, ty, detail, pt_regular, dim ? PT_DIM : PT_TEXT_GREY);
        right -= dw + 12;
    }
    pt_text_fit(&clip, x, ty, right - x, label, pt_regular, ink);
}

/* ---- scroll bar (Platinum: bevelled arrow boxes, a recessed track, a
 * lavender thumb with grip ridges) ---- */

static void arrow(pt_canvas *c, int cx, int cy, int up, uint32_t ink)
{
    for (int i = 0; i < 4; i++)
        hline(c, cx - i, up ? cy - 2 + i : cy + 1 - i, 2 * i + 1, ink);
}

static int thumb_size(int track, int page, int total)
{
    int t = total > 0 ? track * page / total : track;
    if (t < 16) t = 16;
    return t > track ? track : t;
}

pt_rect pt_scroll_thumb(pt_rect r, int pos, int page, int total)
{
    int track = r.h - 2 * PT_SCROLL_W;
    if (total <= page || track < 16) return (pt_rect){ 0, 0, 0, 0 };
    int t = thumb_size(track, page, total);
    int y = r.y + PT_SCROLL_W + (int)((long long)(track - t) * pos / (total - page));
    return (pt_rect){ r.x, y, r.w, t };
}

int pt_scroll_hit(pt_rect r, int pos, int page, int total, int x, int y)
{
    if (x < r.x || x >= r.x + r.w || y < r.y || y >= r.y + r.h || total <= page) return PT_SB_NONE;
    if (y < r.y + PT_SCROLL_W) return PT_SB_UP;
    if (y >= r.y + r.h - PT_SCROLL_W) return PT_SB_DOWN;
    pt_rect th = pt_scroll_thumb(r, pos, page, total);
    if (y < th.y) return PT_SB_PAGE_UP;
    if (y >= th.y + th.h) return PT_SB_PAGE_DOWN;
    return PT_SB_THUMB;
}

int pt_scroll_pos_for(pt_rect r, int page, int total, int thumb_top)
{
    int track = r.h - 2 * PT_SCROLL_W;
    int t = thumb_size(track, page, total);
    if (total <= page || track <= t) return 0;
    long long pos = (long long)(thumb_top - r.y - PT_SCROLL_W) * (total - page) / (track - t);
    if (pos < 0) pos = 0;
    if (pos > total - page) pos = total - page;
    return (int)pos;
}

void pt_scrollbar(pt_canvas *c, pt_rect r, int pos, int page, int total, int pressed)
{
    int active = total > page;
    pt_frame(c, r, PT_BLACK);
    pt_rect track = { r.x + 1, r.y + PT_SCROLL_W, r.w - 2, r.h - 2 * PT_SCROLL_W };
    pt_fill(c, track, active ? PT_MID : PT_BODY);
    if (active) {
        vline(c, track.x, track.y, track.h, PT_SHADOW);
        hline(c, track.x, track.y, track.w, PT_SHADOW);
    }
    for (int k = 0; k < 2; k++) {
        pt_rect b = { r.x + 1, k ? r.y + r.h - PT_SCROLL_W : r.y + 1, r.w - 2, PT_SCROLL_W - 1 };
        int down = pressed == (k ? PT_SB_DOWN : PT_SB_UP);
        pt_fill(c, b, down ? PT_SHADOW : PT_BODY);
        if (!down) pt_bevel(c, b, 1);
        hline(c, r.x, k ? b.y - 1 : b.y + b.h, r.w, PT_BLACK);
        arrow(c, b.x + b.w / 2, b.y + b.h / 2, !k, active ? (down ? PT_WHITE : PT_BLACK) : PT_DIM);
    }
    if (!active) return;
    pt_rect th = pt_scroll_thumb(r, pos, page, total);
    th.x += 1; th.w -= 2;
    pt_fill(c, th, pressed == PT_SB_THUMB ? 0x9999dd : 0xccccff);
    pt_frame(c, th, PT_BLACK);
    pt_bevel(c, (pt_rect){ th.x + 1, th.y + 1, th.w - 2, th.h - 2 }, 1);
    for (int i = -2; i <= 2; i += 2) {   /* grip ridges */
        int gy = th.y + th.h / 2 + i;
        hline(c, th.x + 4, gy, th.w - 8, 0x6666aa);
        hline(c, th.x + 4, gy + 1, th.w - 8, PT_WHITE);
    }
}

/* ---- pop-up button and menu ---- */

void pt_popup(pt_canvas *c, pt_rect r, const char *label, int icon, int pressed, int enabled)
{
    pt_fill(c, (pt_rect){ r.x + 1, r.y + 1, r.w - 2, r.h - 2 }, pressed ? PT_SHADOW : PT_BODY);
    uint32_t edge = enabled ? PT_BLACK : PT_DIM;
    pt_frame(c, r, edge);
    if (!pressed) pt_bevel(c, (pt_rect){ r.x + 1, r.y + 1, r.w - 2, r.h - 2 }, 1);
    /* the arrow box at the right, as on Mac OS 9 pop-up buttons */
    int ax = r.x + r.w - 20;
    vline(c, ax, r.y + 1, r.h - 2, PT_SHADOW);
    vline(c, ax + 1, r.y + 1, r.h - 2, PT_LIGHT);
    arrow(c, ax + 10, r.y + r.h / 2, 0, enabled ? (pressed ? PT_WHITE : PT_BLACK) : PT_DIM);
    int x = r.x + 6;
    if (icon) { pt_icon(c, x, r.y + (r.h - 16) / 2, icon); x += 22; }
    pt_text_fit(c, x, r.y + (r.h - pt_regular->height) / 2, ax - x - 6, label, pt_regular,
                !enabled ? PT_DIM : pressed ? PT_WHITE : PT_BLACK);
}

pt_rect pt_menu_rect(int x, int y, int w, int n)
{
    return (pt_rect){ x, y, w, n * PT_MENU_ROW + 6 };
}

int pt_menu_hit(pt_rect m, int n, int x, int y)
{
    if (x < m.x || x >= m.x + m.w || y < m.y + 3 || y >= m.y + 3 + n * PT_MENU_ROW) return -1;
    return (y - m.y - 3) / PT_MENU_ROW;
}

void pt_menu(pt_canvas *c, pt_rect m, const pt_menu_item *items, int n, int hilite)
{
    pt_fill(c, (pt_rect){ m.x + 2, m.y + 2, m.w, m.h }, 0x555555);   /* shadow */
    pt_fill(c, m, PT_BODY);
    pt_frame(c, m, PT_BLACK);
    pt_bevel(c, (pt_rect){ m.x + 1, m.y + 1, m.w - 2, m.h - 2 }, 1);
    for (int i = 0; i < n; i++) {
        int y = m.y + 3 + i * PT_MENU_ROW;
        if (!items[i].label) {   /* separator */
            hline(c, m.x + 1, y + PT_MENU_ROW / 2, m.w - 2, PT_SHADOW);
            hline(c, m.x + 1, y + PT_MENU_ROW / 2 + 1, m.w - 2, PT_LIGHT);
            continue;
        }
        int on = i == hilite && items[i].enabled;
        if (on) pt_fill(c, (pt_rect){ m.x + 1, y, m.w - 2, PT_MENU_ROW }, PT_BAR);
        int x = m.x + 18 + items[i].indent * 12;
        if (items[i].icon) { pt_icon(c, x, y + (PT_MENU_ROW - 16) / 2, items[i].icon); x += 22; }
        if (items[i].checked) {   /* the menu check mark */
            uint32_t ink = on ? PT_WHITE : PT_BLACK;
            int cx = m.x + 5, cy = y + PT_MENU_ROW / 2;
            for (int k = 0; k < 3; k++) { put(c, cx + k, cy + k - 1, ink); put(c, cx + k, cy + k, ink); }
            for (int k = 0; k < 5; k++) { put(c, cx + 3 + k, cy + 1 - k, ink); put(c, cx + 3 + k, cy + 2 - k, ink); }
        }
        pt_text_fit(c, x, y + (PT_MENU_ROW - pt_regular->height) / 2, m.x + m.w - 8 - x,
                    items[i].label, pt_regular,
                    !items[i].enabled ? PT_DIM : on ? PT_WHITE : PT_BLACK);
    }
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
