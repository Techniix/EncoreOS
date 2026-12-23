/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * alert: a Mac OS 9 Platinum alert on the PC's display, for the moments
 * when the EncoreOS session cannot start Mac OS (no installed Mac OS and
 * no disc, a damaged disc...). Drawn on the classic grey start-up screen
 * so it follows the grey Happy Mac splash without a flash of anything
 * else: grey bevelled box with a black frame and shadow, an original
 * caution icon, the message in bold, the explanation in the regular face
 * (wrapped), and the default button with its thick ring. Text uses the
 * EncoreOS firmware's UI font (guest/firmware/font_sys.c).
 *
 *   alert [-b BUTTON] [-c CANCEL] MESSAGE [EXPLANATION]
 *   alert -l [-b BUTTON] [-c CANCEL] MESSAGE [EXPLANATION]
 *   alert -p
 *
 * With -l, a list to choose from, one item to a line of standard input (at
 * most 8 are taken): arrow keys or a click choose, Return or the default
 * button takes it. The exit status is 10 for the first item, 11 for the
 * second...
 *
 * With -p, a box without buttons and with a progress bar, for work that
 * must not be interrupted: standard input has a line for each change, a
 * number (per cent) or a new message. Nothing is drawn before the first
 * message. It ends with the input.
 *
 * With -c, a second button to the left of the default one: Esc or a click
 * on it exits 3.
 *
 * Waits for Return or Enter (the default button) or a click on the
 * button (with a mouse, a tablet or a touchscreen; the button darkens
 * while held and only counts when released on it, as on a Mac), then
 * exits 0; exit 1 when there is no display. All drawing is original.
 */
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "font_sys.h"
#include "../../iso/drmfb/drmfb.h"

#define GREY 0x888888u      /* the classic start-up grey (iso/splash) */
#define PLAT 0xDDDDDDu
#define LIGHT 0xFFFFFFu
#define DARK 0x888888u
#define BLACK 0x000000u
#define YELLOW 0xFFCC00u

static void rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t c)
{
    for (uint32_t j = y; j < y + h && j < H; j++)
        for (uint32_t i = x; i < x + w && i < W; i++) fb[j * pitch_px + i] = c;
}

static void frame(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t c)
{
    rect(x, y, w, 1, c); rect(x, y + h - 1, w, 1, c);
    rect(x, y, 1, h, c); rect(x + w - 1, y, 1, h, c);
}

static void bevel(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    rect(x, y, w, 1, LIGHT); rect(x, y, 1, h, LIGHT);
    rect(x, y + h - 1, w, 1, DARK); rect(x + w - 1, y, 1, h, DARK);
}

static uint32_t blend(uint32_t a, uint32_t b, int k)   /* k/3 of b over a */
{
    uint32_t r = ((a >> 16 & 255) * (3 - k) + (b >> 16 & 255) * k) / 3;
    uint32_t g = ((a >> 8 & 255) * (3 - k) + (b >> 8 & 255) * k) / 3;
    uint32_t bl = ((a & 255) * (3 - k) + (b & 255) * k) / 3;
    return r << 16 | g << 8 | bl;
}

static unsigned glyph(unsigned char c) { return (c < 32 || c > 126 ? '?' : c) - 32; }

static uint32_t width_of(const char *s, size_t n, const struct sys_font *f)
{
    uint32_t w = 0;
    for (size_t i = 0; i < n && s[i]; i++) w += f->g[glyph((unsigned char)s[i])].width;
    return w;
}

static void text(uint32_t x, uint32_t y, const char *s, size_t n, const struct sys_font *f)
{
    for (size_t i = 0; i < n && s[i]; i++) {
        const struct sys_glyph *g = &f->g[glyph((unsigned char)s[i])];
        for (int r = 0; r < f->height; r++)
            for (int b = 0; b < g->width; b++) {
                int k = g->rows[r] >> (2 * b) & 3;
                if (k && y + r < H && x + b < W) {
                    uint32_t *p = &fb[(y + r) * pitch_px + x + b];
                    *p = blend(*p, BLACK, k);
                }
            }
        x += g->width;
    }
}

/* word-wrap s into lines of at most maxw pixels; draw them if draw is set;
 * return the number of lines */
static int wrap(uint32_t x, uint32_t y, const char *s, const struct sys_font *f, uint32_t maxw,
                int draw)
{
    int lines = 0;
    while (*s) {
        size_t fit = 0, brk = 0;
        while (s[fit] && s[fit] != '\n' && width_of(s, fit + 1, f) <= maxw) {
            fit++;
            if (s[fit] == ' ' || s[fit] == '\n' || !s[fit]) brk = fit;
        }
        if (!brk) brk = fit ? fit : 1;
        if (draw) text(x, y + lines * f->height, s, brk, f);
        lines++;
        s += brk;
        while (*s == ' ') s++;
        if (*s == '\n') s++;
    }
    return lines;
}

/* an original caution icon: yellow triangle, black outline, "!" */
static void caution(uint32_t x, uint32_t y)
{
    for (int r = 0; r < 30; r++) {
        int half = r / 2 + 1;
        for (int c = -half; c <= half; c++)
            rect(x + 16 + c, y + r, 1, 1, (c == -half || c == half || r == 29) ? BLACK : YELLOW);
    }
    rect(x + 15, y + 9, 3, 11, BLACK);
    rect(x + 15, y + 23, 3, 3, BLACK);
}

/* the button, drawn normal or pressed (dark, white text) */
struct button { uint32_t x, y, w, h; const char *label; int down; };

static void draw_button(const struct button *b)
{
    const struct sys_font *R = &font_regular;
    rect(b->x, b->y, b->w, b->h, b->down ? 0x444444u : PLAT);
    frame(b->x, b->y, b->w, b->h, BLACK);
    if (!b->down) bevel(b->x + 1, b->y + 1, b->w - 2, b->h - 2);
    uint32_t tx = b->x + (b->w - width_of(b->label, strlen(b->label), R)) / 2;
    uint32_t ty = b->y + (b->h - R->height) / 2;
    if (b->down) {                               /* white text on dark */
        for (size_t i = 0, x = tx; b->label[i]; i++) {
            const struct sys_glyph *g = &R->g[glyph((unsigned char)b->label[i])];
            for (int r = 0; r < R->height; r++)
                for (int c = 0; c < g->width; c++)
                    if (g->rows[r] >> (2 * c) & 3) fb[(ty + r) * pitch_px + x + c] = LIGHT;
            x += g->width;
        }
    } else {
        text(tx, ty, b->label, strlen(b->label), R);
    }
}

/* Mac behaviour: the button darkens when pressed inside it, and the click
 * counts only when released inside it */
static int button_hit1(struct button *b, int x, int y, int down)
{
    int inside = (uint32_t)x >= b->x && (uint32_t)x < b->x + b->w &&
                 (uint32_t)y >= b->y && (uint32_t)y < b->y + b->h;
    int was = b->down;
    b->down = down && inside;
    if (b->down != was) draw_button(b);
    return !down && inside && was;
}

/* the list of -l */
#define MAX_ITEMS 8
#define ROW 18
struct list { uint32_t x, y, w; char item[MAX_ITEMS][100]; int n, sel; };

static void draw_list(const struct list *l)
{
    rect(l->x, l->y, l->w, l->n * ROW + 2, LIGHT);
    frame(l->x, l->y, l->w, l->n * ROW + 2, BLACK);
    for (int i = 0; i < l->n; i++) {
        uint32_t y = l->y + 1 + i * ROW;
        if (i == l->sel) rect(l->x + 1, y, l->w - 2, ROW, 0xCCCCFFu);
        text(l->x + 8, y + (ROW - font_regular.height) / 2, l->item[i], sizeof l->item[i], &font_regular);
    }
}

/* the default button and, with -c, the cancel button */
struct buttons { struct button b[2]; int n, which; struct list *list; };

static int button_hit(int x, int y, int down, void *arg)
{
    struct buttons *bs = arg;
    struct list *l = bs->list;
    if (l && down && (uint32_t)x >= l->x && (uint32_t)x < l->x + l->w && (uint32_t)y > l->y &&
        (uint32_t)y <= l->y + l->n * ROW) {
        l->sel = (y - (int)l->y - 1) / ROW;
        draw_list(l);
    }
    for (int i = 0; i < bs->n; i++)
        if (button_hit1(&bs->b[i], x, y, down)) { bs->which = i; flush_display(); return 1; }
    flush_display();
    return 0;
}

static void draw_box(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    rect(x + 3, y + 3, w, h, BLACK);                  /* shadow */
    rect(x, y, w, h, PLAT);
    frame(x, y, w, h, BLACK);
    bevel(x + 1, y + 1, w - 2, h - 2);
}

static int progress(void)
{
    char line[300];
    int up = 0;
    uint32_t w = 0, h = 100, x = 0, y = 0;
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = 0;
        char *end;
        long pct = strtol(line, &end, 10);
        if (*line && !*end) {
            if (!up) continue;
            if (pct < 0) pct = 0;
            if (pct > 100) pct = 100;
            rect(x + 25, y + 63, (uint32_t)((w - 50) * pct / 100), 12, 0x9999CC);
        } else {
            if (!up) {
                if (open_display() < 0) { fprintf(stderr, "alert: no display\n"); return 1; }
                w = W > 560 ? 480 : W - 40;
                x = (W - w) / 2;
                y = (H - h) / 3;
                rect(0, 0, W, H, GREY);
                up = 1;
            }
            draw_box(x, y, w, h);
            wrap(x + 24, y + 24, line, &font_bold, w - 48, 1);
            frame(x + 24, y + 62, w - 48, 14, BLACK);
            rect(x + 25, y + 63, w - 50, 12, 0xCCCCCC);
        }
        flush_display();
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *button = "OK", *cancel = NULL;
    static struct list list;
    int a = 1;
    if (argc == 2 && !strcmp(argv[1], "-p")) return progress();
    if (argc > 2 && !strcmp(argv[1], "-l")) {
        a++;
        while (list.n < MAX_ITEMS && fgets(list.item[list.n], sizeof list.item[0], stdin)) {
            list.item[list.n][strcspn(list.item[list.n], "\n")] = 0;
            if (list.item[list.n][0]) list.n++;
        }
        if (!list.n) return 2;
    }
    while (argc - a > 2 && argv[a][0] == '-') {
        if (!strcmp(argv[a], "-b")) button = argv[a + 1];
        else if (!strcmp(argv[a], "-c")) cancel = argv[a + 1];
        else break;
        a += 2;
    }
    if (argc - a < 1 || argc - a > 2) {
        fprintf(stderr, "usage: alert [-l] [-b BUTTON] [-c CANCEL] MESSAGE [EXPLANATION]\n");
        return 2;
    }
    const char *msg = argv[a], *more = argc - a == 2 ? argv[a + 1] : "";
    if (open_display() < 0) { fprintf(stderr, "alert: no display\n"); return 1; }

    const struct sys_font *R = &font_regular, *B = &font_bold;
    uint32_t w = W > 560 ? 480 : W - 40, tx = 72, tw = w - tx - 24;
    int ml = wrap(0, 0, msg, B, tw, 0), el = *more ? wrap(0, 0, more, R, tw, 0) : 0;
    uint32_t bw = width_of(button, strlen(button), R) + 36, bh = 22;
    if (bw < 70) bw = 70;
    uint32_t above = 20 + ml * B->height + (el ? 12 + el * R->height : 0);
    uint32_t h = above + (list.n ? 14 + list.n * ROW + 2 : 0) + 24 + bh + 18;
    if (h < 110) h = 110;
    uint32_t x = (W - w) / 2, y = (H - h) / 3;

    rect(0, 0, W, H, GREY);
    draw_box(x, y, w, h);
    caution(x + 20, y + 20);
    wrap(x + tx, y + 20, msg, B, tw, 1);
    if (el) wrap(x + tx, y + 20 + ml * B->height + 12, more, R, tw, 1);

    if (list.n) {
        list.x = x + tx;
        list.y = y + above + 14;
        list.w = tw;
        draw_list(&list);
    }

    uint32_t bx = x + w - bw - 24, by = y + h - bh - 18;
    for (int i = 2; i <= 4; i++) frame(bx - i, by - i, bw + 2 * i, bh + 2 * i, BLACK);  /* default ring */
    rect(bx, by, bw, bh, PLAT);
    frame(bx, by, bw, bh, BLACK);
    bevel(bx + 1, by + 1, bw - 2, bh - 2);
    text(bx + (bw - width_of(button, strlen(button), R)) / 2, by + (bh - R->height) / 2,
         button, strlen(button), R);
    flush_display();

    struct buttons bs = { { { bx, by, bw, bh, button, 0 } }, 1, 0, list.n ? &list : NULL };
    if (cancel) {
        uint32_t cw = width_of(cancel, strlen(cancel), R) + 36;
        if (cw < 70) cw = 70;
        bs.b[1] = (struct button){ bx - 16 - cw, by, cw, bh, cancel, 0 };
        bs.n = 2;
        draw_button(&bs.b[1]);
        flush_display();
    }
    if (list.n) {
        static const int lkeys[] = { KEY_ENTER, KEY_KPENTER, KEY_UP, KEY_DOWN, KEY_ESC };
        for (;;) {
            int k = wait_input(lkeys, cancel ? 5 : 4, button_hit, &bs);
            if (k == KEY_ESC || (k == DRMFB_CLICK && bs.which == 1)) return 3;
            if (k != KEY_UP && k != KEY_DOWN) return 10 + list.sel;
            if (k == KEY_UP && list.sel > 0) list.sel--;
            if (k == KEY_DOWN && list.sel < list.n - 1) list.sel++;
            draw_list(&list);
            flush_display();
        }
    }
    static const int keys[] = { KEY_ENTER, KEY_KPENTER, KEY_ESC };
    int k = wait_input(keys, cancel ? 3 : 2, button_hit, &bs);
    if (k == KEY_ESC || (k == DRMFB_CLICK && bs.which == 1)) return 3;
    return 0;
}
