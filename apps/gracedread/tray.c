/*
 * Grace & Dread: the tray along the bottom of the world (instead of the palette
 * at its left): the pace and the views, the powers under tabs with
 * pictures, one's faith, the age; and, while a town is chosen, that town's
 * own page. Dark stone in a frame of brass. Also the card that opens over
 * the map for the town under the mouse.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "renderint.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define H FW_TRAY_H
#define LEFT 112                 /* where the middle begins */
#define TAB_W 38
#define TAB_HT 28

static const uint32_t kBrass = 0xb48c44, kGold = 0xe8c870, kUmber = 0x5a4220, kCream = 0xeee4c8, kDim = 0xa89c84;

/* ------------------------------------------------------- stone and brass */

static uint32_t stone(int x, int y, int d)
{
    int row = y / 16, off = (row & 1) * 17, bx = (x + off) % 34, by = y % 16;
    int n = (int)(hash2(x / 2, y / 2, 3) % 9) - 4 + (int)(hash2((x + off) / 34, row, 5) % 11) - 5;
    uint32_t c = shade(0x38353d, n + d);
    if (bx == 0 || by == 0) return shade(c, -13);
    if (bx == 1 || by == 1) return shade(c, 7);
    return c;
}

static void slab(const Canvas *c, int x, int y, int w, int h, int d)
{
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++) put(c, xx, yy, stone(xx, yy, d));
}

static void frame_of(const Canvas *c, int x, int y, int w, int h)
{
    fill(c, x, y, w, 1, kUmber), fill(c, x, y + h - 1, w, 1, kUmber), fill(c, x, y, 1, h, kUmber), fill(c, x + w - 1, y, 1, h, kUmber);
    fill(c, x + 1, y + 1, w - 2, 1, kGold), fill(c, x + 1, y + 1, 1, h - 2, kBrass);
    fill(c, x + 1, y + h - 2, w - 2, 1, 0x86642e), fill(c, x + w - 2, y + 1, 1, h - 2, 0x86642e);
    for (int k = 0; k < 4; k++) {                      /* a rivet at each corner */
        int rx = k & 1 ? x + w - 4 : x + 1, ry = k & 2 ? y + h - 4 : y + 1;
        fill(c, rx, ry, 3, 3, kBrass), put(c, rx, ry, kCream), put(c, rx + 2, ry + 2, kUmber);
    }
}

/* a place to press: raised stone, or sunk and lit when it is the one in use */
static void slot(const Canvas *c, int x, int y, int w, int h, int on, int hover)
{
    for (int yy = 0; yy < h; yy++)
        for (int xx = 0; xx < w; xx++) {
            uint32_t col = on ? mix(0x6e5424, 0x3c2e18, yy * 256 / h) : mix(0x57525e, 0x3b3742, yy * 256 / h);
            if (xx == 0 || yy == 0 || xx == w - 1 || yy == h - 1) col = on ? kGold : hover ? kBrass : 0x1a181d;
            else if (xx == 1 || yy == 1) col = on ? 0x2a2012 : 0x7c7684;
            else if (xx == w - 2 || yy == h - 2) col = on ? 0x94743a : 0x2b2830;
            if ((xx == 0 || xx == w - 1) && (yy == 0 || yy == h - 1)) continue;
            put(c, x + xx, y + yy, col);
        }
}

static void sunk(const Canvas *c, int x, int y, int w, int h, uint32_t face)
{
    fill(c, x, y, w, h, 0x141216);
    fill(c, x + 1, y + 1, w - 2, h - 2, face);
    fill(c, x + 1, y + h - 1, w - 1, 1, 0x6a6472), fill(c, x + w - 1, y + 1, 1, h - 1, 0x6a6472);
}

static void gauge(const Canvas *c, int x, int y, int w, int h, int val, int max, uint32_t col)
{
    int f = max > 0 ? clampi(val * (w - 2) / max, 0, w - 2) : 0;
    sunk(c, x, y, w, h, 0x232027);
    for (int yy = 1; yy < h - 1; yy++)
        for (int xx = 1; xx <= f; xx++) put(c, x + xx, y + yy, shade(col, yy == 1 ? 40 : yy == h - 2 ? -30 : 0));
}

static void pressing(const Canvas *c, int x, int y, int w, int h, const char *s, int glowing, uint32_t gc, uint32_t frame)
{
    slot(c, x, y, w, h, 0, 0);
    if (glowing)
        for (int yy = 2; yy < h - 2; yy++)
            for (int xx = 2; xx < w - 2; xx++) glow(c, x + xx, y + yy, gc, 50 + tri((int)frame * 10) / 4);
    text_sh(c, x + (w - fw_text_width(s)) / 2, y + (h - 7) / 2, s, kCream);
}

/* small signs for the buttons at the left, 9 by 9 */
enum { SG_PAUSE, SG_SLOW, SG_NORMAL, SG_FAST, SG_FASTEST, SG_NEAR, SG_AWAY, SG_KINGDOMS, SG_FAITH, SG_PLAGUE, SG_BOOK, SG_CROWN, SG_GRAPH, SG_LAW, SG_CLOSE, SG_PLAY };
static const char *const kSign[][9] = {
    [SG_PAUSE] = { ".........", ".##...##.", ".##...##.", ".##...##.", ".##...##.", ".##...##.", ".##...##.", ".##...##.", "........." },
    [SG_PLAY] = { ".#.......", ".###.....", ".#####...", ".#######.", ".########", ".#######.", ".#####...", ".###.....", ".#......." },
    [SG_SLOW] = { ".........", "...#.....", "...##....", "...###...", "...####..", "...###...", "...##....", "...#.....", "........." },
    [SG_NORMAL] = { ".........", ".#...#...", ".##..##..", ".###.###.", ".########", ".###.###.", ".##..##..", ".#...#...", "........." },
    [SG_FAST] = { ".........", "#..#..#..", "##.##.##.", "#########", "#########", "#########", "##.##.##.", "#..#..#..", "........." },
    [SG_FASTEST] = { "....##...", "...##....", "..##.....", ".#######.", "....##...", "...##....", "..##.....", ".##......", ".#......." },
    [SG_NEAR] = { ".####....", "#....#...", "#.##.#...", "#.##.#...", "#....#...", ".#####...", "....###..", ".....###.", "......##." },
    [SG_AWAY] = { ".####....", "#....#...", "#....#...", "#.##.#...", "#....#...", ".#####...", "....###..", ".....###.", "......##." },
    [SG_KINGDOMS] = { "##.......", "#######..", "########.", "#######..", "########.", "#######..", "##.......", "##.......", "##......." },
    [SG_FAITH] = { "....#....", ".#..#..#.", "..#.#.#..", "...###...", "####.####", "...###...", "..#.#.#..", ".#..#..#.", "....#...." },
    [SG_PLAGUE] = { "..#####..", ".#######.", "##.###.##", "##.###.##", ".#######.", "..##.##..", "..#####..", "..#.#.#..", "........." },
    [SG_BOOK] = { "........." , "####.####", "#..###..#", "#.#.#.#.#", "#..#.#..#", "#.#.#.#.#", "#..###..#", "####.####", "........." },
    [SG_CROWN] = { ".........", "#...#...#", "##.###.##", "#########", "#########", ".#######.", ".........", ".#######.", "........." },
    [SG_GRAPH] = { "#........", "#......#.", "#.....#..", "#..#.#...", "#.#.#....", "##.......", "#........", "#########", "........." },
    [SG_LAW] = { "....#....", ".#######.", ".#..#..#.", "###.#.###", "###.#.###", ".#..#..#.", "....#....", "...###...", ".#######." },
    [SG_CLOSE] = { "##.....##", "###...###", ".###.###.", "..#####..", "...###...", "..#####..", ".###.###.", "###...###", "##.....##" },
};

static void sign(const Canvas *c, int x, int y, int s, uint32_t col)
{
    for (int pass = 0; pass < 2; pass++)
        for (int yy = 0; yy < 9; yy++)
            for (int xx = 0; xx < 9; xx++)
                if (kSign[s][yy][xx] == '#') put(c, x + xx + !pass, y + yy + !pass, pass ? col : 0x141216);
}

/* ------------------------------------------------------------- the parts */

typedef struct {
    int x, y, w, h, what, arg, sign;
} Place;

/* pace, views and windows, three rows of buttons at the left */
static const Place kLeft[] = {
    { 8, 8, 30, 26, TR_PAUSE, 0, SG_PAUSE }, { 40, 8, 16, 26, TR_SPEED, 0, SG_SLOW }, { 57, 8, 16, 26, TR_SPEED, 1, SG_NORMAL },
    { 74, 8, 16, 26, TR_SPEED, 2, SG_FAST }, { 91, 8, 16, 26, TR_SPEED, 3, SG_FASTEST },
    { 8, 38, 19, 20, TR_ZOOM, 1, SG_NEAR }, { 28, 38, 19, 20, TR_ZOOM, -1, SG_AWAY },
    { 49, 38, 19, 20, TR_OVERLAY, OV_KINGDOMS, SG_KINGDOMS }, { 69, 38, 19, 20, TR_OVERLAY, OV_FAITH, SG_FAITH }, { 89, 38, 19, 20, TR_OVERLAY, OV_PLAGUE, SG_PLAGUE },
    { 8, 62, 24, 20, TR_WINDOW, 0, SG_BOOK }, { 33, 62, 24, 20, TR_WINDOW, 1, SG_CROWN }, { 58, 62, 24, 20, TR_WINDOW, 2, SG_GRAPH }, { 83, 62, 24, 20, TR_WINDOW, 3, SG_LAW },
};
#define NLEFT ((int)(sizeof kLeft / sizeof kLeft[0]))
static const char *const kWindows[4] = { "Chronicle: all that has happened", "Kingdoms: who rules, who is at war", "History: the world in graphs", "World Laws: what is allowed here" };

typedef struct {
    int wide;                    /* the age has a panel of its own */
    int faith_x, faith_w, age_x, brush_x, grid_w, cols, step;
} Plan;

static Plan plan_for(int W, int n)
{
    Plan p;
    p.wide = W >= 860;
    p.age_x = W - 8 - 116;
    p.faith_w = 138;
    p.faith_x = (p.wide ? p.age_x : W - 4) - p.faith_w - 6;
    p.brush_x = p.faith_x - 58;
    p.grid_w = p.brush_x - LEFT - 8;
    p.step = 34;
    p.cols = p.grid_w / p.step;
    if (p.cols < 1) p.cols = 1;
    if (n > p.cols * 2) p.step = 26, p.cols = p.grid_w / p.step > 0 ? p.grid_w / p.step : 1;
    return p;
}

static int list_powers(const FwWorld *w, int god, const FwPalette *pal, int *list)
{
    return pal->tab == TAB_PANTHEON ? pv_tab(w, god, pal->deity, list) : fwr_tab_powers(pal->tab, list);
}

static void place_power(const Plan *p, int i, int *x, int *y, int *size)
{
    *size = p->step - 2;
    *x = LEFT + 4 + (i % p->cols) * p->step;
    *y = 37 + (i / p->cols) * p->step;
}

static void tab_icon(const FwWorld *w, const FwView *v, uint32_t *px, int stride, const Canvas *c, int t, int x, int y, uint32_t frame)
{
    static const int face[TAB_COUNT] = { P_FOREST, P_RAIN, P_BLESS, P_FOLK, P_WOLF, P_SKELETON, P_MAGNET, 0 };
    if (t != TAB_PANTHEON) fw_draw_icon(px, stride, x, y, face[t]);
    else if (w->pan.god[v->god].deity && w->pan.god[v->god].deity < D_ALL) fwr_emblem(c, x + 9, y + 9, w, v->god, 1);
    else pv_icon(w, v, px, stride, x, y, PP_WARD + 1, frame);
}

static int town_of(const FwWorld *w, int town) { return town >= 0 && town < FW_MAX_VILLAGES && w->vil[town].alive; }

/* the one who speaks for a town: its king, or its chief, or its eldest */
static const FwCreature *head_of(const FwWorld *w, int town)
{
    const FwCreature *best = NULL;
    int bs = -1;
    for (int i = 0; i < w->ncr; i++) {
        const FwCreature *k = &w->cr[i];
        int s;
        if (!k->kind || !FW_IS_PERSON(k->kind) || k->village != town + 1) continue;
        s = (k->flags & CF_RULER ? 100000 : 0) + (k->flags & CF_CHIEF ? 50000 : 0) + (k->flags & CF_CAPTAIN ? 20000 : 0) + k->age;
        if (s > bs) bs = s, best = k;
    }
    return best;
}

/* the buttons of a town's page */
static const char *const kTownBtn[3] = { "Go there", "Kingdom...", "More..." };
static void town_button(const Plan *p, int i, int *x, int *y) { *x = p->brush_x + 52 - (3 - i) * 74, *y = H - 26; }

static void number(const Canvas *c, int x, int y, const char *label, int val, uint32_t col)
{
    char s[24];
    snprintf(s, sizeof s, "%d", val);
    text_c(c, x, y, label, kDim);
    text_c(c, x + 53, y, s, col);
}

static void town_page(const FwWorld *w, const Canvas *c, const Plan *p, int town, uint32_t frame)
{
    const FwVillage *V = &w->vil[town];
    const FwKingdom *K = V->kingdom ? &w->kin[V->kingdom - 1] : NULL;
    const FwCreature *head = head_of(w, town);
    int x = LEFT + 6, right = p->brush_x + 52, guards = 0, sick = 0, glad = 0, n = 0, lx;
    char s[96], nm[64];
    slab(c, LEFT, 7, right - LEFT, H - 14, -10);
    for (int i = 0; i < w->ncr; i++)
        if (w->cr[i].kind && FW_IS_PERSON(w->cr[i].kind) && w->cr[i].village == town + 1) guards += w->cr[i].job == JOB_SOLDIER, sick += !!w->cr[i].strain, glad += w->cr[i].mood, n++;
    /* its ruler, before the kingdom's cloth */
    sunk(c, x, 12, 74, 88, K ? mix(fwr_kingdom_colour(K), 0x201c24, 150) : 0x3a3640);
    for (int yy = 13; yy < 99; yy++)
        for (int xx = 1; xx < 73; xx++) {
            int fx = (xx + yy) % 24, d = fx < 12 ? 6 : -4;
            put(c, x + xx, yy, shade(c->px[(size_t)yy * (size_t)c->stride + (x + xx)], d - yy / 8 + 6));
        }
    if (head) {
        Canvas in = { c->px, c->stride, x + 1, 13, x + 73, 99 };
        fwr_person(&in, x + 37, 96, w, head, head->kind == K_OGRE ? 3 : 4, frame);
    }
    if (head) {
        fw_creature_name(w, head, nm, sizeof nm);
        while (fw_text_width(nm) > 84 && strrchr(nm, ' ')) *strrchr(nm, ' ') = 0;
        text_sh(c, x + 37 - fw_text_width(nm) / 2, 104, nm, kGold);
    }
    /* its name and whose it is */
    lx = x + 84;
    if (V->patron && w->pan.god[V->patron - 1].joined) fwr_emblem(c, lx + 3, 16, w, V->patron - 1, 1), lx += 18;
    tx(c, 2, lx, 10, V->name, kCream);
    if (K) {
        fwr_banner(c, x + 84, 32, 18, 12, K, frame);
        snprintf(s, sizeof s, "%s %s", V->capital ? "Capital of" : "In the realm of", K->name);
        text_c(c, x + 107, 34, s, kCream);
    }
    lx = x + 84;
    number(c, lx, 50, fw_race_plural[V->race % FW_RACES], V->pop, kCream);
    number(c, lx, 61, "Homes", V->houses, kCream);
    number(c, lx, 72, "Soldiers", guards, kCream);
    number(c, lx, 83, "Sick", sick, sick ? 0x9ae050 : kCream);
    {
        static const uint32_t rc[4] = { 0xf0c850, 0xc08a50, 0xb8b8c0, 0xe8a040 };
        static const uint8_t rk[4] = { RES_FOOD, RES_WOOD, RES_STONE, RES_GOLD };
        static const char *const rn[4] = { "Food", "Wood", "Stone", "Gold" };
        for (int k = 0; k < 4; k++) number(c, lx + 84, 50 + k * 11, rn[k], V->res[rk[k]], rc[k]);
    }
    lx += 166;
    if (lx + 80 < right) {
        int gw = right - lx - 8 > 150 ? 100 : right - lx - 50;
        text_c(c, lx, 50, "Mood", kDim), gauge(c, lx + 38, 50, gw, 8, n ? glad / n : 50, 100, 0x70b850);
        text_c(c, lx, 61, "Unrest", kDim), gauge(c, lx + 38, 61, gw, 8, V->unrest, 100, 0xd05040);
        if (V->patron) text_c(c, lx, 72, "Faith", kDim), gauge(c, lx + 38, 72, gw, 8, V->faith, 100, fw_god_colour[(V->patron - 1) % FW_MAX_GODS]);
        if (V->prayer) snprintf(s, sizeof s, "Prays for %s", fw_prayer_names[V->prayer]), text_c(c, lx, 84, s, kGold);
    }
    /* friends and enemies, by their banners */
    if (K) {
        int k0 = V->kingdom - 1, ax = x + 84, any = 0;
        for (int pass = 1; pass <= 2; pass++) {
            int shown = 0;
            for (int k = 0; k < FW_MAX_KINGDOMS && shown < 5; k++)
                if (k != k0 && w->kin[k].alive && w->rel[k0][k] == pass) {
                    if (!shown) text_c(c, ax, 101, pass == 1 ? "At war with" : "Friends with", pass == 1 ? 0xf08070 : 0x90d080), ax += fw_text_width(pass == 1 ? "At war with" : "Friends with") + 6;
                    if (ax + 20 > right - 232) break;
                    fwr_banner(c, ax, 98, 18, 12, &w->kin[k], frame), ax += 22, shown++, any = 1;
                }
            if (shown) ax += 8;
        }
        if (!any) text_c(c, ax, 101, "At peace with everyone", kDim);
    }
    for (int i = 0; i < 3; i++) {
        int bx, by;
        town_button(p, i, &bx, &by);
        if (i != 1 || K) pressing(c, bx, by, 70, 18, kTownBtn[i], 0, 0, frame);
    }
    slot(c, right - 20, 11, 17, 17, 0, 0);
    sign(c, right - 16, 15, SG_CLOSE, kCream);
}

static void faith_panel(const FwWorld *w, const FwView *v, const Canvas *c, const Plan *p, uint32_t frame)
{
    int god = v->god % FW_MAX_GODS, x = p->faith_x + 6, wd = p->faith_w - 12, y = 12, ready = 0, d = w->pan.god[god].deity;
    const FwGod *g = &w->god[god];
    char s[64];
    slab(c, p->faith_x, 7, p->faith_w, H - 14, -10);
    if (d) {
        if (d < D_ALL) fwr_emblem(c, x + 3, y + 2, w, god, 1);
        tx(c, 1, x + (d < D_ALL ? 18 : 0), y - 2, fw_deities[d].name, kCream);
    } else {
        tx(c, 1, x, y - 2, w->mode == FW_COOP ? "The Pantheon" : "Your faith", kCream);
    }
    y += 18;
    snprintf(s, sizeof s, "Grace %d", g->grace), text_c(c, x, y, s, 0xf0cc58);
    gauge(c, x, y + 9, wd, 8, g->grace, 600, 0xf0c030);
    y += 21;
    snprintf(s, sizeof s, "Dread %d", g->dread), text_c(c, x, y, s, 0xf08070);
    gauge(c, x, y + 9, wd, 8, g->dread, 600, 0xd03830);
    y += 21;
    snprintf(s, sizeof s, "%u town%s worship%s", g->followers, g->followers == 1 ? "" : "s", g->followers == 1 ? "s" : ""), text_c(c, x, y, s, kCream);
    y += 11;
    if (w->mode == FW_ASCENSION && g->ascend) gauge(c, x, y, wd, 9, (int)g->ascend, FW_ASCEND_TICKS, fw_god_colour[god]), text_c(c, x + (wd - 60) / 2, y + 1, "Ascending", kCream);
    for (int f = 0; f < FAM_COUNT && !ready; f++)
        for (int b = 0; b < 2 && !ready; b++) ready = g->tier[f] < 3 && fw_can_evolve(w, god, f, g->tier[f] + 1, b) == EVO_OK;
    pressing(c, x, H - 30, wd, 19, "Evolution...", ready, fw_god_colour[god], frame);
}

static void age_panel(const FwWorld *w, const Canvas *c, const Plan *p)
{
    int x = p->age_x + 6, wd = 116 - 12, y = 12, hour = (int)(w->tick % FW_DAY), night = hour >= 700 && hour < 1100;
    const char *age = w->era < ERA_COUNT ? fw_era_names[w->era] : "";
    char s[64];
    FwStats st;
    fw_stats(w, &st);
    slab(c, p->age_x, 7, 116, H - 14, -10);
    snprintf(s, sizeof s, "Year %u", w->tick / 100);
    tx(c, 1, x, y - 2, s, kCream);
    /* the sun or the moon, and how far through its day it is */
    {
        int cx = p->age_x + 116 - 18, cy = 19;
        disc(c, cx, cy, 10, 0x141216, 255, 0);
        for (int k = 0; k < 40; k++) {
            float a = (float)k * 0.15708f - 1.5708f;
            put(c, cx + (int)lroundf(cosf(a) * 9), cy + (int)lroundf(sinf(a) * 9), k * FW_DAY / 40 <= hour ? kGold : 0x4a4452);
        }
        disc(c, cx, cy, 5, night ? 0xc8d4ec : 0xffd860, 255, 0);
        if (night) disc(c, cx + 2, cy - 2, 4, 0x141216, 255, 0);
    }
    snprintf(s, sizeof s, "%c%s", age[0] >= 'a' && age[0] <= 'z' ? age[0] - 32 : age[0], age[0] ? age + 1 : "");
    text_c(c, x, y + 16, fw_text_width(s) > wd && !strncmp(s, "The ", 4) ? s + 4 : s, kGold);
    gauge(c, x, y + 27, wd, 7, (int)(w->tick % 100), 100, 0x68a8d8);
    y += 42;
    {
        const struct { const char *l; int v; uint32_t c; } row[5] = { { "People", st.people, kCream }, { "Towns", st.villages, kCream }, { "Kingdoms", st.kingdoms, kCream },
            { "At war", st.wars, st.wars ? 0xf08070 : kDim }, { "Animals", st.animals, kDim } };
        for (int k = 0; k < 5; k++) {
            snprintf(s, sizeof s, "%d", row[k].v);
            text_c(c, x, y, row[k].l, kDim);
            text_c(c, x + wd - fw_text_width(s), y, s, row[k].c);
            y += 12;
        }
    }
}

void fw_render_tray(const FwWorld *w, const FwView *v, const FwPalette *pal, const FwTray *t, uint32_t *px, int stride, int W, uint32_t frame)
{
    Canvas c = { px, stride, 0, 0, W, H };
    int list[P_COUNT], god = v->god % FW_MAX_GODS, n = list_powers(w, god, pal, list), town = town_of(w, t->town);
    Plan p = plan_for(W, n);
    fwr_colours(w);
    slab(&c, 0, 0, W, H, 0);
    frame_of(&c, 0, 0, W, H);
    /* pace and views */
    slab(&c, 6, 6, 103, H - 12, -12);
    for (int i = 0; i < NLEFT; i++) {
        const Place *q = &kLeft[i];
        int on = q->what == TR_PAUSE ? t->paused : q->what == TR_SPEED ? !t->paused && t->speed == q->arg : q->what == TR_OVERLAY ? v->overlay == q->arg : 0;
        slot(&c, q->x, q->y, q->w, q->h, on, t->hover_what == q->what && t->hover_arg == q->arg);
        sign(&c, q->x + (q->w - 9) / 2, q->y + (q->h - 9) / 2, q->what == TR_PAUSE && t->paused ? SG_PLAY : q->sign, on ? 0xfff0b8 : kCream);
    }
    {
        static const char *const pace[4] = { "Slow", "Normal", "Fast", "Very fast" };
        const char *s = t->paused ? "Paused" : pace[t->speed & 3];
        text_c(&c, 58 - fw_text_width(s) / 2, 89, s, t->paused ? kGold : kDim);
    }
    if (town) {
        town_page(w, &c, &p, t->town, frame);
    } else {
        int rows = 0;
        slab(&c, LEFT, 33, p.faith_x - LEFT - 6, H - 40, -12);
        for (int k = 0; k < TAB_COUNT; k++) {
            int tx0 = LEFT + k * TAB_W, on = k == pal->tab;
            if (tx0 + TAB_W > p.faith_x - 4) break;
            slot(&c, tx0, on ? 4 : 6, TAB_W - 2, on ? TAB_HT + 2 : TAB_HT, on, t->hover_what == TR_TAB && t->hover_arg == k);
            tab_icon(w, v, px, stride, &c, k, tx0 + (TAB_W - 26) / 2, on ? 7 : 9, frame);
            /* the guide of the first world points at the one it means */
            if (v->coach && !on && k == (v->coach == 1 ? TAB_CREATURES : v->coach == 3 || v->coach == 6 ? TAB_WEATHER : v->coach == 4 || v->coach == 5 || v->coach == 7 ? TAB_PANTHEON : -1)) {
                int g = 90 + tri((int)frame * 10) * 5 / 8;
                for (int q = 0; q < 2; q++) {
                    for (int xx = q; xx < TAB_W - 2 - q; xx++) blend(&c, tx0 + xx, 6 + q, 0xffe08a, g), blend(&c, tx0 + xx, 5 + TAB_HT - q, 0xffe08a, g);
                    for (int yy = q; yy < TAB_HT - q; yy++) blend(&c, tx0 + q, 6 + yy, 0xffe08a, g), blend(&c, tx0 + TAB_W - 3 - q, 6 + yy, 0xffe08a, g);
                }
            }
        }
        if (LEFT + TAB_COUNT * TAB_W + 60 < p.faith_x) {
            int k = t->hover_what == TR_TAB ? t->hover_arg : pal->tab;
            tx(&c, 2, LEFT + TAB_COUNT * TAB_W + 8, 10, fw_tab_names[k], kCream);
        }
        for (int i = 0; i < n; i++) {
            int bx, by, sz, q = list[i], on = q == pal->power || (q >= PP_DEITY && q - PP_DEITY == pal->deity), rest, total = 1, in;
            place_power(&p, i, &bx, &by, &sz);
            if (by + sz > H - 6) break;
            in = (sz - 24) / 2, rows = i / p.cols + 1;
            slot(&c, bx, by, sz, sz, on, q == pal->hover);
            if (q >= PP_FIRST) pv_icon(w, v, px, stride, bx + in, by + in, q, frame), rest = pv_rest(w, god, q, &total);
            else fw_draw_icon(px, stride, bx + in, by + in, q), rest = fw_power_ready(w, god, q), total = fw_cooldown[q < P_COUNT ? q : 0] + FW_BRUSH_WINDOW;
            if (rest > 0) {
                float done = 1.0f - (float)rest / (float)(total > 0 ? total : 1);
                for (int yy = 1; yy < sz - 1; yy++)
                    for (int xx = 1; xx < sz - 1; xx++) {
                        float a = atan2f((float)(xx - sz / 2), (float)(sz / 2 - yy));
                        if (a < 0) a += 6.2832f;
                        if (a / 6.2832f > done) blend(&c, bx + xx, by + yy, 0x18161c, 170);
                    }
            }
        }
        for (int b = 0; b < 4; b++) {
            int bx = p.brush_x + (b & 1) * 25, by = 37 + (b >> 1) * 25;
            slot(&c, bx, by, 24, 24, b == pal->brush, t->hover_what == TR_BRUSH && t->hover_arg == b);
            disc(&c, bx + 12, by + 12, 1 + b * 2, b == pal->brush ? 0xfff0b8 : kCream, 255, 0);
        }
        text_c(&c, p.brush_x + 24 - fw_text_width("Brush") / 2, 90, "Brush", kDim);
        /* what the power under the mouse (or chosen) does, in a line or two */
        {
            int q = pal->hover >= 0 ? pal->hover : pal->power, y = 37 + rows * p.step + 3, room = p.brush_x - LEFT - 12;
            char buf[420], *cut = buf;
            const char *nm0 = fw_pal_name(w, god, q);
            char nm[64];
            int listed = pal->hover >= 0;
            for (int i = 0; i < n && !listed; i++) listed = list[i] == q;
            snprintf(nm, sizeof nm, "%s%s", listed ? "" : "In hand: ", nm0);      /* chosen in another tab */
            int nw = fw_text_width(nm) + 10;
            if (q >= PP_FIRST) fw_pal_help(w, god, q, buf, sizeof buf);
            else if (fw_power_help[q]) snprintf(buf, sizeof buf, "%s", fw_power_help[q]);
            else snprintf(buf, sizeof buf, "Place %s. Click where they should live.", fw_power_names[q]);
            if (y + 8 < H - 5) text_bold(&c, LEFT + 5, y, nm, kGold);
            for (; y + 8 < H - 5 && *cut; y += 10) {
                /* words that fit, the first line beside the name */
                char ln[200];
                int len = 0, last = 0, end = (int)strlen(cut), x0 = cut == buf ? nw : 0;
                for (len = 0; len < end && len < 198; len++) {
                    ln[len] = cut[len], ln[len + 1] = 0;
                    if (fw_text_width(ln) > room - x0) break;
                    if (cut[len] == ' ') last = len;
                }
                if (len == end || !last) last = len;
                memcpy(ln, cut, (size_t)last), ln[last] = 0;
                text_c(&c, LEFT + 5 + x0, y, ln, 0xcfc4aa);
                cut += last;
                while (*cut == ' ') cut++;
            }
        }
    }
    faith_panel(w, v, &c, &p, frame);
    if (p.wide) age_panel(w, &c, &p);
}

int fw_tray_hit(const FwWorld *w, int god, const FwPalette *pal, const FwTray *t, int W, int x, int y, int *arg)
{
    int list[P_COUNT], n = list_powers(w, god, pal, list);
    Plan p = plan_for(W, n);
#define IN(X, Y, WD, HT) (x >= (X) && y >= (Y) && x < (X) + (WD) && y < (Y) + (HT))
    if (y < 0 || y >= H || x < 0 || x >= W) return 0;
    for (int i = 0; i < NLEFT; i++)
        if (IN(kLeft[i].x, kLeft[i].y, kLeft[i].w, kLeft[i].h)) return *arg = kLeft[i].arg, kLeft[i].what;
    if (IN(p.faith_x + 6, H - 30, p.faith_w - 12, 19)) return TR_EVOLUTION;
    if (town_of(w, t->town)) {
        if (IN(p.brush_x + 32, 11, 17, 17)) return TR_CLOSE;
        for (int i = 0; i < 3; i++) {
            int bx, by;
            town_button(&p, i, &bx, &by);
            if (IN(bx, by, 70, 18)) return *arg = i, TR_TOWN;
        }
        return 0;
    }
    for (int k = 0; k < TAB_COUNT; k++)
        if (IN(LEFT + k * TAB_W, 4, TAB_W - 2, TAB_HT + 2) && LEFT + (k + 1) * TAB_W <= p.faith_x - 4) return *arg = k, TR_TAB;
    for (int i = 0; i < n; i++) {
        int bx, by, sz;
        place_power(&p, i, &bx, &by, &sz);
        if (by + sz <= H - 6 && IN(bx, by, sz, sz)) return *arg = list[i], TR_POWER;
    }
    for (int b = 0; b < 4; b++)
        if (IN(p.brush_x + (b & 1) * 25, 37 + (b >> 1) * 25, 24, 24)) return *arg = b, TR_BRUSH;
#undef IN
    return 0;
}

const char *fw_tray_tip(int what, int arg)
{
    static const char *const pace[4] = { "Slow", "Normal speed", "Fast", "Very fast" };
    static const char *const over[OV_COUNT] = { "", "Show the kingdoms", "Show who believes in whom", "Show the sick" };
    switch (what) {
    case TR_PAUSE: return "Stop or start time";
    case TR_SPEED: return pace[arg & 3];
    case TR_ZOOM: return arg > 0 ? "Closer" : "Further away";
    case TR_OVERLAY: return over[arg % OV_COUNT];
    case TR_WINDOW: return kWindows[arg & 3];
    case TR_BRUSH: return "How wide a power reaches";
    case TR_EVOLUTION: return "Evolution: spend Grace and Dread on greater powers";
    }
    return "";
}

/* ------------------------------------------- the card of a town, on the map */

void tray_card(const FwWorld *w, const FwView *v, const Canvas *c, int town, int px, int py, uint32_t frame)
{
    const FwVillage *V;
    const FwKingdom *K;
    const FwCreature *head;
    int x = px + 14, y = py + 10, guards = 0, glad = 0, n = 0, wd = 158, ht = 84;
    char s[96], nm[64];
    if (!town_of(w, town)) return;
    V = &w->vil[town], K = V->kingdom ? &w->kin[V->kingdom - 1] : NULL, head = head_of(w, town);
    if (x + wd > v->x + v->w) x = px - wd - 8;
    if (y + ht > v->y + v->h) y = py - ht - 8;
    for (int i = 0; i < w->ncr; i++)
        if (w->cr[i].kind && FW_IS_PERSON(w->cr[i].kind) && w->cr[i].village == town + 1) guards += w->cr[i].job == JOB_SOLDIER, glad += w->cr[i].mood, n++;
    for (int yy = 0; yy < ht; yy++)
        for (int xx = 0; xx < wd; xx++) blend(c, x + xx, y + yy, stone(xx, yy, -8), 236);
    frame_of(c, x, y, wd, ht);
    if (K) fwr_banner(c, x + 7, y + 8, 18, 12, K, frame);
    text_bold(c, x + 31, y + 7, V->name, kCream);
    if (K) text_c(c, x + 31, y + 17, K->name, kDim);
    if (head) {
        fw_creature_name(w, head, nm, sizeof nm);
        snprintf(s, sizeof s, "%s", nm);
        while (fw_text_width(s) > wd - 16 && strrchr(s, ' ')) *strrchr(s, ' ') = 0;
        text_c(c, x + 8, y + 30, s, kGold);
    }
    snprintf(s, sizeof s, "%d %s in %d homes", V->pop, fw_race_plural[V->race % FW_RACES], V->houses), text_c(c, x + 8, y + 41, s, kCream);
    snprintf(s, sizeof s, "Food %d   Soldiers %d", (int)V->res[RES_FOOD], guards), text_c(c, x + 8, y + 52, s, V->res[RES_FOOD] < 20 ? 0xf08070 : kCream);
    glad = n ? glad / n : 50;
    text_c(c, x + 8, y + 65, glad > 66 ? "Glad" : glad > 40 ? "Content" : glad > 20 ? "Troubled" : "In despair", kDim);
    gauge(c, x + 60, y + 65, wd - 70, 8, glad, 100, glad > 40 ? 0x70b850 : 0xd08040);
}
