/*
 * Firmament: the pantheon on the map: wards and rifts, the marks of the
 * world's events, thunderheads, the ward about to be placed; the panel of
 * tasks and standings; the guide of the first world; and the Pantheon tab
 * of the palette. The pages (title, choosing a god, trials ...) are in
 * pages.c.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "renderint.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------- letters */

static const FwSprite *gGlyph[4][95];
static int gGlyphOk;

static void letters(void)
{
    if (gGlyphOk)
        return;
    gGlyphOk = 1;
    fw_sheets_init();
    for (int f = 0; f < 4; f++)
        for (int ch = 0; ch < 95; ch++) {
            char nm[16];
            snprintf(nm, sizeof nm, "f%d_%d", f, ch + 32);
            gGlyph[f][ch] = fw_sprite(nm);
        }
}

static const FwSprite *glyph(int f, int ch)
{
    letters();
    return gGlyph[f][ch < 32 || ch > 126 ? '?' - 32 : ch - 32];
}

int tx_h(int f) { const FwSprite *g = glyph(f, 'x'); return g ? g->h : 9; }

int tx_w(int f, const char *s)
{
    int w = 0;
    for (; *s; s++) {
        const FwSprite *g = glyph(f, (unsigned char)*s);
        w += g ? g->w : 6;
    }
    return w;
}

void tx(const Canvas *c, int f, int x, int y, const char *s, uint32_t col)
{
    for (; *s; s++) {
        const FwSprite *g = glyph(f, (unsigned char)*s);
        if (!g)
            continue;
        for (int yy = 0; yy < g->h; yy++)
            for (int xx = 0; xx < g->w; xx++) {
                int a = (int)(g->px[(size_t)yy * (size_t)g->stride + xx] >> 24);
                if (a) blend(c, x + xx, y + yy, col, a + (a >> 7));
            }
        x += g->w;
    }
}

void tx_mid(const Canvas *c, int f, int x, int y, const char *s, uint32_t col) { tx(c, f, x - tx_w(f, s) / 2, y, s, col); }

int tx_wrap(const Canvas *c, int f, int x, int y, int w, const char *s, uint32_t col)
{
    int y0 = y, h = tx_h(f);
    while (*s) {
        char ln[256];
        int n = 0, last = 0;
        while (s[n] && s[n] != '\n' && n < 255) {
            ln[n] = s[n];
            ln[n + 1] = 0;
            if (tx_w(f, ln) > w)
                break;
            n++;
            if (!s[n] || s[n] == ' ' || s[n] == '\n') last = n;
        }
        if (!last) last = n ? n : 1;
        memcpy(ln, s, (size_t)last);
        ln[last] = 0;
        tx(c, f, x, y, ln, col);
        y += h;
        s += last;
        if (*s == '\n') s++;
        else while (*s == ' ') s++;
    }
    return y - y0;
}

static void tx_sh(const Canvas *c, int f, int x, int y, const char *s, uint32_t col)
{
    tx(c, f, x + 1, y + 1, s, 0x000000);
    tx(c, f, x, y, s, col);
}

/* --------------------------------------------------------------- sprites */

/* a sheet pixel with its special colours resolved */
static uint32_t resolve(uint32_t p, uint32_t team, uint32_t god, int *emit)
{
    int r = (int)(p >> 16 & 255), g = (int)(p >> 8 & 255), b = (int)(p & 255), v = 0;
    uint32_t base = 0;
    *emit = (p >> 24) == 254;
    if (r == 255 && b == 255) base = team, v = g * 256 / 200;
    else if (r == 1 && b == 1) base = god, v = g * 256 / 220, *emit = 1;
    else if (r == 2 && g == 2 && b == 2) return 0x3a4a5e;
    else return p & 0xffffff;
    r = clampi((int)(base >> 16 & 255) * v >> 8, 0, 255);
    g = clampi((int)(base >> 8 & 255) * v >> 8, 0, 255);
    b = clampi((int)(base & 255) * v >> 8, 0, 255);
    if (v > 256) r += (255 - r) * (v - 256) / 128, g += (255 - g) * (v - 256) / 128, b += (255 - b) * (v - 256) / 128;
    return rgb(r, g, b);
}

void spr_draw(const Canvas *c, const FwSprite *sp, int x, int y, int num, int den, uint32_t team, uint32_t god, const int *L,
              int alpha)
{
    int dw, dh;
    if (!sp || num < 1 || den < 1)
        return;
    dw = (sp->w * num + den - 1) / den;
    dh = (sp->h * num + den - 1) / den;
    for (int yy = 0; yy < dh; yy++) {
        int sy0 = yy * den / num, sy1 = (yy + 1) * den / num;
        if (y + yy < c->y0 || y + yy >= c->y1)
            continue;
        if (sy1 <= sy0) sy1 = sy0 + 1;
        if (sy1 > sp->h) sy1 = sp->h;
        for (int xx = 0; xx < dw; xx++) {
            int sx0 = xx * den / num, sx1 = (xx + 1) * den / num, r = 0, g = 0, b = 0, n = 0, all = 0;
            if (x + xx < c->x0 || x + xx >= c->x1)
                continue;
            if (sx1 <= sx0) sx1 = sx0 + 1;
            if (sx1 > sp->w) sx1 = sp->w;
            for (int v = sy0; v < sy1; v++)
                for (int u = sx0; u < sx1; u++) {
                    uint32_t p = sp->px[(size_t)v * (size_t)sp->stride + u], col;
                    int emit;
                    all++;
                    if ((p >> 24) < 128)
                        continue;
                    col = resolve(p, team, god, &emit);
                    if (L && !emit) col = litc(col, L);
                    r += (int)(col >> 16 & 255);
                    g += (int)(col >> 8 & 255);
                    b += (int)(col & 255);
                    n++;
                }
            if (n) blend(c, x + xx, y + yy, rgb(r / n, g / n, b / n), (n * 256 / all) * alpha / 255);
        }
    }
}

static const char *const kWardSprite[WD_COUNT] = {
    NULL, "ward_tide_pool", "ward_maelstrom", "ward_coral", "ward_spire", "ward_wind_gate", "ward_conduit", "ward_stones",
    "ward_bulwark", "ward_drum", "ward_thorns", "ward_elder", "ward_spores", "ward_forge", "ward_sentinel", "ward_bellows",
    "ward_lantern", "ward_veil", "ward_well", "ward_mirror", "ward_flame", "ward_halo", "ward_dice", "ward_pool", "ward_piper",
};
static const uint32_t kRiftColour[RF_COUNT] = { 0xc8e0b0, 0xff7020, 0x80d8ff, 0xc060ff };

/* ---------------------------------------------------------------- wards */

/* very close up the glow would cover half the screen */
static int glows(const FwView *v) { return v->zoom <= 32; }

static void ward_at(const FwView *v, const Canvas *c, int kind, int sx, int sy, uint32_t god, const int *L, int alpha)
{
    const FwSprite *sp = fw_sprite(kWardSprite[kind]);
    int z = v->zoom;
    if (!sp)
        return;
    if (z < 6) {
        /* from afar: a bright diamond in its god's colour */
        int r = z < 3 ? 2 : 3;
        for (int yy = -r - 1; yy <= r + 1; yy++)
            for (int xx = -r - 1; xx <= r + 1; xx++) {
                int d = abs(xx) + abs(yy);
                if (d <= r + 1) blend(c, sx + xx, sy - r + yy, d == r + 1 ? 0x101010 : d < 2 ? 0xffffff : god, alpha);
            }
        return;
    }
    spr_draw(c, sp, sx - sp->fx * z / 16, sy - sp->fy * z / 16, z, 16, 0xc03030, god, L, alpha);
}

void pv_ward(const FwWorld *w, const FwView *v, const Canvas *c, int i, int sx, int sy, const int *L, uint32_t frame)
{
    const FwWard *W = &w->pan.ward[i];
    uint32_t god = fw_god_colour[W->god % FW_MAX_GODS];
    int z = v->zoom, full = fw_wards[W->kind].hp * W->level;
    if (z >= 6 && glows(v)) {
        /* its light on the ground, breathing */
        int r = z + z / 3;
        disc(c, sx, sy - z / 4, r, god, 26 + tri((int)frame * 4 + i * 60) / 10, 1);
    }
    ward_at(v, c, W->kind, sx, sy, god, L, 255);
    if (z >= 8) {
        /* levels: gold studs; hurt: a bar */
        for (int k = 1; k < W->level; k++) disc(c, sx - z / 2 + k * (z / 5 + 2), sy + z / 8, z / 12 + 1, 0xffd040, 255, 0);
        if (W->hp < full) {
            int bw = z * 3 / 2, f = W->hp * bw / (full ? full : 1);
            fill(c, sx - bw / 2 - 1, sy + z / 4, bw + 2, 4, 0x101010);
            fill(c, sx - bw / 2, sy + z / 4 + 1, f, 2, f * 3 > bw * 2 ? 0x50d050 : f * 3 > bw ? 0xe0c040 : 0xe04030);
        }
    }
}

/* ----------------------------------------------------------------- rifts */

void pv_rift(const FwWorld *w, const FwView *v, const Canvas *c, int i, int sx, int sy, uint32_t frame)
{
    const FwRift *R = &w->pan.rift[i];
    const FwSprite *sp = fw_spritef("rift", (int)(frame / 6 % 4));
    uint32_t col = kRiftColour[R->flavour % RF_COUNT];
    int z = v->zoom, age = (int)(w->tick - R->opened), grow = age < 40 ? age * 256 / 40 : 256;
    int left = R->need ? 256 - R->seal * 200 / R->need : 256, num, h;
    if (!sp)
        return;
    num = (z < 4 ? 8 : z * 2) * (grow * left >> 8) / 256;
    if (num < 1) num = 1;
    h = sp->h * num / 16;
    disc(c, sx, sy - h / 2, h * 3 / 4 + z, col, 70 + tri((int)frame * 9) / 5, 1);
    for (int yy = -z / 3; yy <= z / 3; yy++)
        for (int xx = -z * 2; xx <= z * 2; xx++)
            if (xx * xx + yy * yy * 36 < z * z * 4) blend(c, sx + xx, sy + yy, 0x180820, 90);
    spr_draw(c, sp, sx - sp->fx * num / 16, sy - sp->fy * num / 16, num, 16, 0, col, NULL, 255);
    /* light falls out of it */
    for (int k = 0; k < 5; k++) {
        int a = (int)(hash2(k, (int)(frame / 9), 0x71f) % 628), len = z * 2 + (int)(hash2(k, 3, 0x72) % 20);
        line(c, sx, sy - h / 2, sx + (int)(cosf((float)a / 100) * (float)len), sy - h / 2 + (int)(sinf((float)a / 100) * (float)len), col, 60, 1);
    }
    /* how far it has been pushed shut */
    if (R->seal) {
        int bw = z * 3 < 36 ? 36 : z * 3;
        fill(c, sx - bw / 2 - 1, sy + 6, bw + 2, 6, 0x101010);
        fill(c, sx - bw / 2, sy + 7, R->seal * bw / (R->need ? R->need : 1), 4, 0xfff0b0);
    }
}


/* ------------------------------------------------------- over the ground */

static void range_ring(const Canvas *c, const FwView *v, int tx, int ty, int range, uint32_t col, int ox, int oy)
{
    /* the rules measure in squares: so does the outline, its corners cut */
    int x0, y0, x1, y1;
    to_screen(v, (float)(tx - range), (float)(ty - range), ox, oy, &x0, &y0);
    to_screen(v, (float)(tx + range + 1), (float)(ty + range + 1), ox, oy, &x1, &y1);
    for (int x = x0; x <= x1; x++)
        if ((x / 4) & 1) blend(c, x, y0, col, 210), blend(c, x, y1, col, 210);
    for (int y = y0; y <= y1; y++)
        if ((y / 4) & 1) blend(c, x0, y, col, 210), blend(c, x1, y, col, 210);
    for (int y = clampi(y0, c->y0, c->y1); y < clampi(y1, c->y0, c->y1); y++)
        for (int x = clampi(x0, c->x0, c->x1); x < clampi(x1, c->x0, c->x1); x++) blend(c, x, y, col, 26);
}

/* which combinations would a ward of this kind make with that one? */
static int combos_of(int a, int b)
{
    static const uint8_t k[CB_COUNT][2] = { { TG_STORM, TG_WATER }, { TG_FIRE, TG_STORM }, { TG_FIRE, TG_WATER }, { TG_LIFE, TG_WATER },
                                            { TG_FIRE, TG_EARTH }, { TG_LIGHT, TG_SHADE }, { TG_LIFE, TG_EARTH }, { TG_LIFE, TG_SHADE },
                                            { TG_CHANCE, 255 } };
    int ta = fw_wards[a].tag, tb = fw_wards[b].tag, m = 0;
    for (int i = 0; i < CB_COUNT; i++)
        if (((ta & k[i][0]) && (tb & k[i][1])) || ((tb & k[i][0]) && (ta & k[i][1]))) m |= 1 << i;
    return m;
}

static void label(const FwView *v, const Canvas *c, int x, int y, int nl, char ln[][96])
{
    int wd = 0, h = tx_h(0), ht;
    for (int i = 0; i < nl; i++) {
        int k = tx_w(i ? 0 : 1, ln[i]);
        if (k > wd) wd = k;
    }
    wd += 12;
    ht = nl * h + 8;
    if (x + wd > v->x + v->w - 4) x = v->x + v->w - 4 - wd;
    if (y + ht > v->y + v->h - 4) y = v->y + v->h - 4 - ht;
    if (y < v->y + 4) y = v->y + 4;
    for (int yy = 0; yy < ht; yy++)
        for (int xx = 0; xx < wd; xx++) blend(c, x + xx, y + yy, xx == 0 || yy == 0 || xx == wd - 1 || yy == ht - 1 ? 0xf0e0b0 : 0x14121c, 225);
    for (int i = 0; i < nl; i++) tx(c, i ? 0 : 1, x + 6, y + 4 + i * h, ln[i], i ? 0xe8e4d8 : 0xffe08a);
}

void pv_over_map(const FwWorld *w, const FwView *v, const Canvas *c, int ox, int oy, uint32_t frame)
{
    int z = v->zoom, sx, sy;
    const FwWorldEvent *E = &w->pan.event;
    /* thunderheads: a dark cloud, its shadow under it */
    for (int g = 0; g < FW_MAX_GODS; g++) {
        const FwPanGod *P = &w->pan.god[g];
        int left;
        if (P->storm_until <= w->tick)
            continue;
        left = (int)(P->storm_until - w->tick);
        to_screen(v, P->storm_x + 0.5f, P->storm_y + 0.5f, ox, oy, &sx, &sy);
        for (int k = 0; k < 26; k++) {
            uint32_t h = hash2(k, g, 0xc10d);
            float a = (float)(h & 1023) / 163.0f + (float)frame * 0.004f * (float)(1 + (h >> 11) % 3);
            float r = (float)z * (1.0f + (float)(h >> 14 & 255) / 255.0f * 6.0f);
            int x = sx + (int)(cosf(a) * r), y = sy + (int)(sinf(a) * r * 0.6f), rad = z + (int)(h >> 22 & 7) * z / 6 + 2;
            disc(c, x, y, rad, 0x05060c, left < 40 ? left / 3 : 16, 0);
            disc(c, x, y - z * 6, rad, (h & 4) ? 0x4a4c62 : 0x34364a, left < 40 ? left * 2 : 84, 0);
        }
        if (hash2((int)frame / 3, g, 0xf1a) % 9 == 0) disc(c, sx, sy - z * 6, z * 5, 0xd0d8ff, 60, 1);
    }
    /* the place of an event */
    if (E->kind && E->kind != WE_ECLIPSE && E->kind != WE_FESTIVAL) {
        int bob = tri((int)frame * 6) / 50;
        to_screen(v, E->x + 0.5f, E->y + 0.5f, ox, oy, &sx, &sy);
        ring(c, sx, sy, z * 2 + 4 + (int)(frame % 30) / 3, 1, 0xffe890, 150);
        spr_draw(c, fw_spritef("mark", E->kind - 1), sx - 18, sy - 44 - z - bob, 3, 2, 0, 0xffffff, NULL, 255);
    }
    if (E->kind == WE_FESTIVAL && z >= 3)
        for (int i = 0; i < FW_MAX_VILLAGES; i++) {
            /* bunting and lanterns over the towns */
            static const uint32_t col[4] = { 0xe04050, 0xf0c040, 0x50a0e8, 0x60c060 };
            const FwVillage *V = &w->vil[i];
            if (!V->alive)
                continue;
            to_screen(v, V->cx + 0.5f, V->cy + 0.5f, ox, oy, &sx, &sy);
            for (int k = -3; k <= 3; k++) {
                int x = sx + k * z, y = sy - z * 3 + (9 - k * k) * z / 24 + tri((int)frame * 5 + k * 70) / 100;
                disc(c, x, y, z / 6 + 1, col[(k + 7 + i) & 3], 230, 0);
                disc(c, x, y, z / 2 + 2, col[(k + 7 + i) & 3], 50, 1);
            }
        }
    /* a ward about to be placed, or the one under the mouse */
    if (v->ghost && fw_in(w, v->gx, v->gy)) {
        int here = fw_ward_at(w, v->gx, v->gy);
        char ln[8][96];
        int nl = 0;
        if (v->ghost > WD_NONE && v->ghost < WD_COUNT && !here) {
            const FwWardKind *K = &fw_wards[v->ghost];
            int why = fw_may_ward(w, v->god, v->ghost, v->gx, v->gy), m = 0, help = 0;
            range_ring(c, v, v->gx, v->gy, K->range, why ? 0xf05040 : 0xa0ffb0, ox, oy);
            to_screen(v, v->gx + 0.5f, v->gy + 1.0f, ox, oy, &sx, &sy);
            for (int i = 0; i < FW_MAX_WARDS; i++) {
                const FwWard *W = &w->pan.ward[i];
                int x, y, cb;
                if (!W->alive || abs(W->x - v->gx) > FW_WARD_NEAR || abs(W->y - v->gy) > FW_WARD_NEAR || !fw_pact(w, W->god, v->god))
                    continue;
                cb = combos_of(v->ghost, W->kind);
                help |= v->ghost == WD_CONDUIT || v->ghost == WD_BELLOWS || W->kind == WD_CONDUIT || W->kind == WD_BELLOWS;
                m |= cb;
                to_screen(v, W->x + 0.5f, W->y + 0.5f, ox, oy, &x, &y);
                line(c, sx, sy - z / 2, x, y, cb ? 0xffe070 : 0x8090a0, cb ? 220 : 120, 1);
            }
            ward_at(v, c, v->ghost, sx, sy - 1, fw_god_colour[v->god % FW_MAX_GODS], NULL, why ? 120 : 200);
            snprintf(ln[nl++], 96, "%s%s%s", K->name, why ? ": " : "", why ? fw_ward_why[why] : "");
            if (w->mode >= FW_ASCENSION) snprintf(ln[nl++], 96, "%d Grace", K->cost);
            for (int i = 0; i < CB_COUNT && nl < 7; i++)
                if (m >> i & 1) snprintf(ln[nl++], 96, "Combines: %s", fw_combo_names[i]);
            if (help && nl < 8) snprintf(ln[nl++], 96, "Its neighbours strike harder");
            label(v, c, sx + z + 10, sy - 10, nl, ln);
        } else if (here) {
            const FwWard *W = &w->pan.ward[here - 1];
            const FwWardKind *K = &fw_wards[W->kind];
            range_ring(c, v, W->x, W->y, fw_ward_range(w, here - 1), 0xa0d0ff, ox, oy);
            to_screen(v, W->x + 0.5f, W->y + 1.0f, ox, oy, &sx, &sy);
            snprintf(ln[nl++], 96, "%s, level %d", K->name, W->level);
            snprintf(ln[nl++], 96, "%s", K->help);
            snprintf(ln[nl++], 96, "Of %s. %u of %d whole. %u felled", fw_deity_name(w, W->god), W->hp, K->hp * W->level, W->kills);
            for (int i = 0; i < CB_COUNT && nl < 7; i++)
                if (W->combos >> i & 1) snprintf(ln[nl++], 96, "%s: %s", fw_combo_names[i], strchr(fw_combo_help[i], ':') + 2);
            if (v->ghost == PP_UP && nl < 8) snprintf(ln[nl++], 96, W->level < 3 ? "Click to strengthen it" : "It is as strong as it gets");
            if (v->ghost == PP_SELL && nl < 8) snprintf(ln[nl++], 96, "Click to take it down");
            label(v, c, sx + z + 10, sy - 10, nl, ln);
        }
    }
    /* an eclipse darkens everything */
    if (E->kind == WE_ECLIPSE) {
        int in = (int)(w->tick - E->starts), out = (int)(E->ends > w->tick ? E->ends - w->tick : 0);
        int a = in < 60 ? in : out < 60 ? out : 60;
        for (int y = c->y0; y < c->y1; y++) {
            uint32_t *p = &c->px[(size_t)y * (size_t)c->stride + c->x0];
            for (int x = c->x0; x < c->x1; x++, p++) *p = mix(*p, 0x1a0a30, a * 2);
        }
    }
}

void pv_minimap(const FwWorld *w, const Canvas *c, int x, int y, int mw, int mh, uint32_t frame)
{
    for (int i = 0; i < FW_MAX_WARDS; i++)
        if (w->pan.ward[i].alive)
            put(c, x + w->pan.ward[i].x * mw / w->w, y + w->pan.ward[i].y * mh / w->h, fw_god_colour[w->pan.ward[i].god % FW_MAX_GODS]);
    for (int i = 0; i < FW_MAX_RIFTS; i++)
        if (w->pan.rift[i].alive) {
            int px = x + w->pan.rift[i].x * mw / w->w, py = y + w->pan.rift[i].y * mh / w->h;
            disc(c, px, py, 2 + (int)(frame / 8 & 1), 0xff50ff, 255, 0);
            disc(c, px, py, 1, 0xffffff, 255, 0);
        }
    if (w->pan.event.kind && w->pan.event.kind != WE_ECLIPSE && w->pan.event.kind != WE_FESTIVAL)
        disc(c, x + w->pan.event.x * mw / w->w, y + w->pan.event.y * mh / w->h, 2, frame / 12 & 1 ? 0xffe060 : 0xffffff, 255, 0);
}

/* ------------------------------------------------------- the Pantheon tab */

int pv_tab(const FwWorld *w, int god, int deity, int *out)
{
    int n = 0, d = w->pan.god[god % FW_MAX_GODS].deity;
    if (!d)
        return 0;
    if (d == D_ALL) {
        for (int k = D_MAREN; k < D_ALL; k++) out[n++] = PP_DEITY + k;
        d = deity > D_NONE && deity < D_ALL ? deity : D_MAREN;
    }
    out[n++] = PP_SIGN + d;
    for (int k = 0; k < 3; k++) out[n++] = PP_WARD + (d - 1) * 3 + 1 + k;
    out[n++] = PP_UP;
    out[n++] = PP_SELL;
    if (w->mode < FW_ASCENSION) out[n++] = PP_CRACK;
    return n;
}

int pv_rest(const FwWorld *w, int god, int power, int *total)
{
    const FwPanGod *P = &w->pan.god[god % FW_MAX_GODS];
    *total = 1;
    if (power > PP_SIGN && power < PP_SIGN + D_ALL) {
        *total = w->mode >= FW_ASCENSION ? 900 : 100;
        if (P->storm_until > w->tick && power == PP_SIGN + D_VORR)
            return 0;                       /* the cloud can be moved */
        return P->sign_ready > w->tick ? (int)(P->sign_ready - w->tick) : 0;
    }
    if (power > PP_WARD && power < PP_WARD + WD_COUNT && w->mode >= FW_ASCENSION) {
        int cost = fw_wards[power - PP_WARD].cost;
        if (P->relics >> RL_ANVIL & 1) cost = cost * 3 / 4;
        *total = cost;
        return w->god[god % FW_MAX_GODS].grace < cost ? cost - clampi(w->god[god % FW_MAX_GODS].grace, 0, cost) : 0;
    }
    return 0;
}

const char *fw_pal_name(const FwWorld *w, int god, int p)
{
    (void)w, (void)god;
    if (p < PP_FIRST) return p >= 0 && p < P_COUNT ? fw_power_names[p] : "";
    if (p > PP_SIGN && p < PP_SIGN + D_ALL) return fw_deities[p - PP_SIGN].sign;
    if (p > PP_WARD && p < PP_WARD + WD_COUNT) return fw_wards[p - PP_WARD].name;
    if (p == PP_UP) return "Strengthen";
    if (p == PP_SELL) return "Take Down";
    if (p == PP_CRACK) return "Crack the Sky";
    if (p > PP_DEITY && p <= PP_DEITY + D_ALL) return fw_deities[p - PP_DEITY].name;
    return "";
}

void fw_pal_help(const FwWorld *w, int god, int p, char *out, int cap)
{
    int limited = w->mode >= FW_ASCENSION, total, rest = pv_rest(w, god, p, &total);
    out[0] = 0;
    if (p > PP_SIGN && p < PP_SIGN + D_ALL)
        snprintf(out, (size_t)cap, "%s%s", fw_deities[p - PP_SIGN].sign_text, rest ? " (Resting.)" : "");
    else if (p > PP_WARD && p < PP_WARD + WD_COUNT) {
        if (limited) snprintf(out, (size_t)cap, "%s Costs %d Grace.", fw_wards[p - PP_WARD].help, total);
        else snprintf(out, (size_t)cap, "%s", fw_wards[p - PP_WARD].help);
    } else if (p == PP_UP) snprintf(out, (size_t)cap, "Makes a ward stronger, twice. %s", limited ? "It costs what the ward did, and then twice that." : "");
    else if (p == PP_SELL) snprintf(out, (size_t)cap, "Takes one of your wards down%s", limited ? ", for half its Grace." : ".");
    else if (p == PP_CRACK) snprintf(out, (size_t)cap, "Opens a rift where you click, whatever the hour. See what your wards make of it.");
    else if (p > PP_DEITY && p <= PP_DEITY + D_ALL) snprintf(out, (size_t)cap, "%s, %s. Her or his powers and wards.", fw_deities[p - PP_DEITY].name, fw_deities[p - PP_DEITY].title);
}

void pv_icon(const FwWorld *w, const FwView *v, uint32_t *px, int stride, int x, int y, int p, uint32_t frame)
{
    Canvas c = { px, stride, x, y, x + 24, y + 24 };
    uint32_t god = fw_god_colour[v->god % FW_MAX_GODS];
    (void)w;
    if (p > PP_DEITY && p <= PP_DEITY + D_ALL) {
        spr_draw(&c, fw_spritef("god", p - PP_DEITY), x, y, 1, 2, 0, god, NULL, 255);
    } else if (p > PP_SIGN && p < PP_SIGN + D_ALL) {
        /* the god's face in a turning sun */
        for (int k = 0; k < 8; k++) {
            float a = (float)k * 0.7854f + (float)frame * 0.02f;
            line(&c, x + 12, y + 12, x + 12 + (int)(cosf(a) * 13), y + 12 + (int)(sinf(a) * 13), 0xf0b020, 256, 0);
        }
        disc(&c, x + 12, y + 12, 10, 0x302010, 256, 0);
        {
            const FwSprite *sp = fw_spritef("god", p - PP_SIGN);
            Canvas in = c;
            for (int yy = 2; sp && yy < 22; yy++) {
                int half = (int)sqrtf((float)(81 - (yy - 12) * (yy - 12) < 0 ? 0 : 81 - (yy - 12) * (yy - 12)));
                in.x0 = x + 12 - half, in.x1 = x + 12 + half + 1, in.y0 = y + yy, in.y1 = y + yy + 1;
                spr_draw(&in, sp, x, y, 1, 2, 0, god, NULL, 255);
            }
        }
    } else if (p > PP_WARD && p < PP_WARD + WD_COUNT) {
        const FwSprite *sp = fw_sprite(kWardSprite[p - PP_WARD]);
        int big = sp ? (sp->w > sp->h ? sp->w : sp->h) : 1;
        if (sp) spr_draw(&c, sp, x + 12 - sp->w * 12 / big, y + 12 - sp->h * 12 / big, 24, big, 0, god, NULL, 255);
    } else if (p == PP_CRACK) {
        const FwSprite *sp = fw_spritef("rift", (int)(frame / 8 % 4));
        if (sp) spr_draw(&c, sp, x + 12 - sp->w * 12 / sp->h, y, 24, sp->h, 0, 0xc060ff, NULL, 255);
    } else if (p == PP_UP || p == PP_SELL) {
        uint32_t col = p == PP_UP ? 0x30a040 : 0xb03828;
        for (int k = 0; k < 9; k++) {
            int yy = p == PP_UP ? y + 3 + k : y + 20 - k;
            fill(&c, x + 12 - k, yy, 2 * k + 1, 1, col);
        }
        fill(&c, x + 9, p == PP_UP ? y + 12 : y + 4, 7, 8, col);
        for (int yy = 0; yy < 24; yy++)
            for (int xx = 0; xx < 12; xx++)
                if (c.px[(size_t)(y + yy) * (size_t)stride + x + xx] == col) put(&c, x + xx, y + yy, shade(col, 34));
    }
}

/* ------------------------------------------------ the panel over the map */

#define HUD_W 236

/* where the panel and its parts are; h 0: not shown */
static int hud_rows(const FwWorld *w, int g, char out[][100], uint32_t *col, int *head)
{
    const FwPanGod *P = &w->pan.god[g];
    int n = 0, need = 0;
    uint32_t left = fw_time_left(w);
    *head = 0;
    if (!P->joined)
        return 0;
    if (w->mode == FW_NIGHT)
        snprintf(out[n], 100, "The Long Night: night %u of %u", w->pan.night, w->pan.length / 1200);
    else if (w->mode == FW_TRIAL && w->pan.trial) {
        int have = fw_trial_have(w, &need);
        snprintf(out[n], 100, "%s: %d of %d", fw_trials[w->pan.trial - 1].name, have, need);
    } else if (w->mode == FW_ASCENSION)
        snprintf(out[n], 100, "%s%s%d Glory", fw_last_act(w) ? "The last act: " : "", "", P->glory);
    else
        snprintf(out[n], 100, "%d Glory", P->glory);
    col[n++] = 0xffe08a;
    *head = n;
    if (left && w->mode != FW_NIGHT) {
        snprintf(out[n], 100, "%u:%02u left", left / 600, left / 10 % 60);
        col[n++] = left < 600 ? 0xff9070 : 0xd8d4c8;
    }
    if (w->mode == FW_TRIAL && w->pan.trial) {
        snprintf(out[n], 100, "%s", fw_trials[w->pan.trial - 1].text);
        col[n++] = 0xe8e4d8;
    }
    for (int k = 0; k < FW_TASKS; k++) {
        char t[80];
        const FwTask *T = &P->task[k];
        int have;
        if (!T->kind)
            continue;
        fw_task_text(w, T, t, sizeof t);
        have = fw_task_have(w, g, T);
        if (T->need > 1) snprintf(out[n], 100, "%s (%d/%d)  +%u", t, clampi(have, 0, T->need), T->need, T->glory);
        else snprintf(out[n], 100, "%s  +%u", t, T->glory);
        col[n++] = 0xf4f0e4;
    }
    if (w->pan.event.kind) {
        snprintf(out[n], 100, "%s: %u of your hand in it", fw_wevent_names[w->pan.event.kind], w->pan.event.favour[g]);
        col[n++] = 0xffd070;
    }
    return n;
}

static const char *const kCoach[FW_COACH_STEPS][2] = {
    { "Make a people", "Open the Peoples tab at the left, choose the Folk, and click on grass. A handful of them will look for a good place and found a town." },
    { "Move about", "The arrow keys move the map, and so does dragging with Command held down. + and - zoom. Look at your people up close." },
    { "Let it rain", "Open the Sky tab, choose Rain and draw it over the town. Kindness that people see earns Grace, and their faith." },
    { "Raise a ward", "Open the Pantheon tab. The three wards of your god stand there; set one beside the town." },
    { "And another beside it", "Wards within four tiles of each other combine by what they are made of. Set a second, different one close by: a golden line shows a combination." },
    { "Watch the sky", "A rift is opening. Use any power on it to push it shut, again and again, while your wards deal with what comes out." },
    { "Your signature", "The face in the sun, in the Pantheon tab, is your god's own power. Use it wherever you like." },
    { "That is all there is to it", "Prayers show as light above a town: answer them. The Inspector tells you about anyone you click. The rest is yours to find." },
};

int fw_coach_done(const FwWorld *w, int god, int step)
{
    const uint32_t *n = w->pan.god[god].count;
    int towns = 0;
    for (int v = 0; v < FW_MAX_VILLAGES; v++) towns += w->vil[v].alive;
    switch (step) {
    case 0: return towns > 0;
    case 2: return n[CN_KIND] + n[CN_ANSWERS] > 0;
    case 3: return n[CN_WARDS] > 0;
    case 4: return n[CN_COMBOS] > 0 || n[CN_WARDS] > 3;
    case 5: return w->pan.sealed + w->pan.let_through > 0;
    case 6: return w->pan.god[god].sign_ready > 0;
    }
    return 0;                                /* the others go on by a click */
}

static int gSkipX, gSkipY, gSkipW, gSkipH, gEdgeN;
static struct { int x, y, tx, ty; } gEdge[FW_MAX_RIFTS + 1];
static int gHudX, gHudY, gHudH;
static struct { int x, y, w, h, id, god; } gBtn[16];
static int gNBtn;

static void hud_button(const Canvas *c, int x, int y, int w, const char *s, int id, int god)
{
    if (gNBtn == (int)(sizeof gBtn / sizeof gBtn[0]))
        return;
    if (s) {
        button(c, x, y, w, 17, 0);
        tx_mid(c, 0, x + w / 2, y + 2, s, 0x000000);
    }
    gBtn[gNBtn].x = x, gBtn[gNBtn].y = y, gBtn[gNBtn].w = w, gBtn[gNBtn].h = 17, gBtn[gNBtn].id = id, gBtn[gNBtn++].god = god;
}

/* an arrow at the edge of the view towards something out of sight */
static void edge_mark(const FwView *v, const Canvas *c, int tx, int ty, uint32_t col, const FwSprite *sp, uint32_t frame)
{
    float cx = (float)v->x + (float)v->w / 2, cy = (float)v->y + (float)v->h / 2;
    int sx, sy;
    float dx, dy, k;
    to_screen(v, tx + 0.5f, ty + 0.5f, 0, 0, &sx, &sy);
    if (sx >= v->x + 10 && sy >= v->y + 10 && sx < v->x + v->w - 10 && sy < v->y + v->h - 10)
        return;
    dx = (float)sx - cx, dy = (float)sy - cy;
    k = fminf(((float)v->w / 2 - 30) / (fabsf(dx) + 0.01f), ((float)v->h / 2 - 30) / (fabsf(dy) + 0.01f));
    sx = (int)(cx + dx * k), sy = (int)(cy + dy * k);
    disc(c, sx, sy, 17, 0x100818, 190, 0);
    ring(c, sx, sy, 16 + (int)(frame / 10 & 1), 1, col, 256);
    if (sp) spr_draw(c, sp, sx - sp->w * 24 / sp->h / 2, sy - 12, 24, sp->h, 0, col, NULL, 255);
    {
        float a = atan2f(dy, dx);
        for (int i = 0; i < 7; i++) disc(c, sx + (int)(cosf(a) * (float)(20 + i)), sy + (int)(sinf(a) * (float)(20 + i)), (7 - i) / 2, col, 255, 0);
    }
    if (gEdgeN < (int)(sizeof gEdge / sizeof gEdge[0])) gEdge[gEdgeN].x = sx, gEdge[gEdgeN].y = sy, gEdge[gEdgeN].tx = tx, gEdge[gEdgeN++].ty = ty;
}

void pv_hud(const FwWorld *w, const FwView *v, const Canvas *c, uint32_t frame)
{
    static char row[12][100];
    uint32_t col[12];
    int g = v->god % FW_MAX_GODS, head, n = hud_rows(w, g, row, col, &head), h = tx_h(0), y, order[8], np;
    gEdgeN = 0;
    gNBtn = 0;
    gHudH = 0;
    gSkipW = 0;
    for (int i = 0; i < FW_MAX_RIFTS; i++)
        if (w->pan.rift[i].alive)
            edge_mark(v, c, w->pan.rift[i].x, w->pan.rift[i].y, kRiftColour[w->pan.rift[i].flavour % RF_COUNT], fw_spritef("rift", (int)(frame / 8 % 4)), frame);
    if (w->pan.event.kind && w->pan.event.kind != WE_FESTIVAL && w->pan.event.kind != WE_ECLIPSE)
        edge_mark(v, c, w->pan.event.x, w->pan.event.y, 0xffe070, fw_spritef("mark", w->pan.event.kind - 1), frame);
    if (n && v->w > 420) {
        const FwSprite *face = fw_spritef("god", w->pan.god[g].deity ? w->pan.god[g].deity : D_ALL);
        int ht = 44, lines[12];
        gHudX = v->x + 8, gHudY = v->y + 8;
        if (!v->no_hud) {
            ht = 34;
            for (int i = head; i < n; i++) {
                /* how many lines the row will take */
                int wd = tx_w(0, row[i]);
                lines[i] = (wd + HUD_W - 21) / (HUD_W - 20);
                if (lines[i] > 1) lines[i] += wd > (HUD_W - 40) * lines[i];
                ht += lines[i] * h + 3;
            }
            ht += 6;
            if (ht < 44) ht = 44;
        }
        for (int yy = 0; yy < ht; yy++)
            for (int xx = 0; xx < HUD_W; xx++) {
                int e = xx == 0 || yy == 0 || xx == HUD_W - 1 || yy == ht - 1;
                blend(c, gHudX + xx, gHudY + yy, e ? 0x000000 : 0x1a1622, e ? 200 : 176);
            }
        spr_draw(c, face, gHudX + 5, gHudY + 5, 34, 48, 0, 0xffffff, NULL, 255);
        tx_sh(c, 1, gHudX + 44, gHudY + 6, fw_deity_name(w, g), fw_god_colour[g]);
        tx_sh(c, 1, gHudX + 44, gHudY + 21, row[0], col[0]);
        /* relics, small, at the right */
        for (int r = 0, k = 0; r < RL_COUNT; r++)
            if (w->pan.god[g].relics >> r & 1) spr_draw(c, fw_spritef("relic", r), gHudX + HUD_W - 20 - 16 * k++, gHudY + 3, 1, 1, 0, 0, NULL, 255);
        if (!v->no_hud) {
            y = gHudY + 42;
            for (int i = head; i < n; i++) {
                disc(c, gHudX + 9, y + 6, 2, col[i], 255, 0);
                y += tx_wrap(c, 0, gHudX + 16, y, HUD_W - 22, row[i], col[i]) + 3;
            }
            ht = y - gHudY + 3 > ht ? y - gHudY + 3 : ht;
        }
        gHudH = ht;
        /* the others, in a match */
        np = fw_standings(w, order);
        if (np > 1 && !v->no_hud) {
            int x0 = v->x + v->w - 158, y0 = v->y + 8, hh = np * 17 + 6, top = w->pan.god[order[0]].glory;
            for (int yy = 0; yy < hh; yy++)
                for (int xx = 0; xx < 150; xx++) blend(c, x0 + xx, y0 + yy, 0x1a1622, 176);
            for (int k = 0; k < np; k++) {
                int o = order[k], yy = y0 + 3 + k * 17, f = top > 0 ? w->pan.god[o].glory * 148 / top : 0;
                char s[24];
                for (int q = 0; q < 14; q++)
                    for (int xx = 0; xx < f; xx++) blend(c, x0 + 1 + xx, yy + q, fw_god_colour[o], 60);
                spr_draw(c, fw_spritef("god", w->pan.god[o].deity), x0 + 3, yy, 14, 48, 0, 0xffffff, NULL, 255);
                tx(c, o == g ? 1 : 0, x0 + 21, yy, fw_deity_name(w, o), 0xf4f0e4);
                if (o != g && fw_pact(w, g, o)) tx(c, 0, x0 + 78, yy, "pact", 0x80e090);
                else if (o != g && w->pan.pact[o][g]) tx(c, 0, x0 + 78, yy, "offers", 0xffe070);
                snprintf(s, sizeof s, "%d", w->pan.god[o].glory);
                tx(c, 1, x0 + 145 - tx_w(1, s), yy, s, 0xffe08a);
                if (o != g) hud_button(c, x0, yy - 1, 150, NULL, 4, o);
            }
            /* the card of one of them: what there is between you */
            if (v->hud_god > 0 && v->hud_god <= FW_MAX_GODS && v->hud_god - 1 != g && w->pan.god[v->hud_god - 1].joined) {
                int o = v->hud_god - 1, yy = y0 + hh + 4, two = w->mode == FW_ASCENSION, lv = w->pan.god[o].ai, bx = x0;
                const FwPanGod *O = &w->pan.god[o];
                char s[64];
                int ch = 44 + (two ? 40 : 0) + (lv && v->host ? 20 : 0);
                static const char *const lvn[4] = { "", "easy-going", "able", "relentless" };
                for (int q = 0; q < ch; q++)
                    for (int xx = 0; xx < 150; xx++) blend(c, x0 + xx, yy + q, 0x1a1622, 200);
                snprintf(s, sizeof s, "%s, %s", fw_deities[O->deity].name, fw_deities[O->deity].title);
                tx(c, 1, x0 + 6, yy + 3, s, fw_god_colour[o]);
                snprintf(s, sizeof s, "%u towns; %s", w->god[o].followers, lv ? "the computer" : "a person");
                tx(c, 0, x0 + 6, yy + 16, s, 0xd8d4c8);
                yy += 32;
                if (two) {
                    int with = fw_pact(w, g, o), offered = w->pan.pact[o][g] != 0, mine = w->pan.pact[g][o] != 0;
                    if (with) hud_button(c, bx + 4, yy, 142, "Break the pact", HB_BREAK, o);
                    else if (mine) hud_button(c, bx + 4, yy, 142, "Take the offer back", HB_BREAK, o);
                    else hud_button(c, bx + 4, yy, 142, offered ? "Accept their pact" : "Offer a pact", HB_PACT, o);
                    hud_button(c, bx + 4, yy + 20, 142, "Give 50 Grace", HB_GIFT, o);
                    yy += 40;
                }
                if (lv && v->host) {
                    snprintf(s, sizeof s, "Plays: %s", lvn[lv & 3]);
                    hud_button(c, bx + 4, yy, 142, s, HB_LEVEL, o);
                    yy += 20;
                }
            }
        }
    }
    if (v->typing) {
        int wd = 440, x0 = v->x + (v->w - wd) / 2, y0 = v->y + v->h - 40;
        const char *s = v->typing;
        for (int yy = 0; yy < 24; yy++)
            for (int xx = 0; xx < wd; xx++) blend(c, x0 + xx, y0 + yy, yy == 0 || xx == 0 || yy == 23 || xx == wd - 1 ? 0xf0e0b0 : 0x14121c, 230);
        while (tx_w(0, s) > wd - 60 && *s) s++;
        tx(c, 1, x0 + 8, y0 + 5, "Say:", 0xffe08a);
        tx(c, 0, x0 + 40, y0 + 5, s, 0xffffff);
        if (frame / 12 % 2 == 0) fill(c, x0 + 41 + tx_w(0, s), y0 + 5, 1, 14, 0xffffff);
    }
    /* the guide */
    if (v->coach > 0 && v->coach <= FW_COACH_STEPS) {
        int st = v->coach - 1, wd = 380, x0 = v->x + (v->w - wd) / 2, y0 = v->y + v->h - 108;
        const char *b = st == 1 || st == FW_COACH_STEPS - 1 ? (st == 1 ? "Go on" : "Begin") : "Skip the guide";
        for (int yy = 0; yy < 92; yy++)
            for (int xx = 0; xx < wd; xx++) {
                int e = xx < 2 || yy < 2 || xx >= wd - 2 || yy >= 90;
                blend(c, x0 + xx, y0 + yy, e ? 0xc8a860 : 0x221c14, e ? 256 : 232);
            }
        tx(c, 2, x0 + 14, y0 + 7, kCoach[st][0], 0xffe08a);
        tx_wrap(c, 0, x0 + 14, y0 + 30, wd - 28, kCoach[st][1], 0xf4ecd8);
        for (int k = 0; k < FW_COACH_STEPS; k++) disc(c, x0 + 18 + k * 12, y0 + 80, 3, k <= st ? 0xffd050 : 0x605038, 255, 0);
        gSkipW = tx_w(1, b) + 18, gSkipH = 18, gSkipX = x0 + wd - gSkipW - 10, gSkipY = y0 + 69;
        button(c, gSkipX, gSkipY, gSkipW, gSkipH, 0);
        tx(c, 1, gSkipX + 9, gSkipY + 2, b, 0x000000);
    }
    /* how it ended */
    if (w->pan.over || w->winner) {
        char s[80];
        if (w->mode == FW_NIGHT) snprintf(s, sizeof s, w->pan.over == 1 ? "Dawn" : "The night has won");
        else if (w->mode == FW_TRIAL) snprintf(s, sizeof s, w->pan.over == 1 ? "Trial passed" : "Trial failed");
        else snprintf(s, sizeof s, "%s stands first", w->winner ? fw_deity_name(w, w->winner - 1) : "No one");
        tx_mid(c, 3, v->x + v->w / 2 + 2, v->y + 42, s, 0x000000);
        tx_mid(c, 3, v->x + v->w / 2, v->y + 40, s, 0xffe08a);
    }
}

int fw_hud_hit(const FwWorld *w, const FwView *v, int px, int py, int *tx_, int *ty_)
{
    (void)w, (void)v;
    if (gSkipW && px >= gSkipX && py >= gSkipY && px < gSkipX + gSkipW && py < gSkipY + gSkipH)
        return 3;
    for (int i = gNBtn - 1; i >= 0; i--)
        if (px >= gBtn[i].x && py >= gBtn[i].y && px < gBtn[i].x + gBtn[i].w && py < gBtn[i].y + gBtn[i].h) {
            *tx_ = gBtn[i].god;
            return gBtn[i].id;
        }
    if (gHudH && px >= gHudX && py >= gHudY && px < gHudX + HUD_W && py < gHudY + gHudH)
        return 2;
    for (int i = 0; i < gEdgeN; i++)
        if (abs(gEdge[i].x - px) < 18 && abs(gEdge[i].y - py) < 18) {
            *tx_ = gEdge[i].tx;
            *ty_ = gEdge[i].ty;
            return 1;
        }
    return 0;
}
