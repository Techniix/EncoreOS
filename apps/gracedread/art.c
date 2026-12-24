/*
 * Grace & Dread: the pictures of things that stand on the land. See art.h.
 *
 * All of it is drawn by code: letter maps for creatures and buildings
 * (each letter a colour), and people put together from parts, so that a
 * person shows its people, age, kingdom, craft, gear and rank.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "art.h"

#include <stdlib.h>
#include <string.h>

static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int tri(int v) { v &= 511; return v < 256 ? v : 511 - v; }

static uint32_t mixc(uint32_t a, uint32_t b, int t)
{
    int r = (int)(a >> 16 & 255) + (((int)(b >> 16 & 255) - (int)(a >> 16 & 255)) * t >> 8);
    int g = (int)(a >> 8 & 255) + (((int)(b >> 8 & 255) - (int)(a >> 8 & 255)) * t >> 8);
    int bl = (int)(a & 255) + (((int)(b & 255) - (int)(a & 255)) * t >> 8);
    return (uint32_t)(r << 16 | g << 8 | bl);
}

static uint32_t sh(uint32_t c, int pct)          /* brightness: 100 unchanged */
{
    int r = clampi((int)(c >> 16 & 255) * pct / 100, 0, 255);
    int g = clampi((int)(c >> 8 & 255) * pct / 100, 0, 255);
    int b = clampi((int)(c & 255) * pct / 100, 0, 255);
    return (uint32_t)(r << 16 | g << 8 | b);
}

static uint32_t hashu(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

void art_clear(Stamp *s)
{
    if (s->x1 >= s->x0 && s->x1 < ST_W && s->y1 < ST_H && s->x0 >= 0 && s->y0 >= 0)
        for (int y = s->y0; y <= s->y1; y++) {
            memset(&s->a[y][s->x0], 0, (size_t)(s->x1 - s->x0 + 1));
            memset(&s->emit[y][s->x0], 0, (size_t)(s->x1 - s->x0 + 1));
        }
    s->fx = ST_W / 2;
    s->fy = ST_H - 4;
    s->x0 = ST_W;
    s->y0 = ST_H;
    s->x1 = -1;
    s->y1 = -1;
}

static void pt(Stamp *s, int x, int y, uint32_t col, int emit)
{
    if (x < 0 || y < 0 || x >= ST_W || y >= ST_H)
        return;
    s->col[y][x] = col;
    s->a[y][x] = 255;
    s->emit[y][x] = (uint8_t)emit;
    if (x < s->x0) s->x0 = x;
    if (y < s->y0) s->y0 = y;
    if (x > s->x1) s->x1 = x;
    if (y > s->y1) s->y1 = y;
}

/* relative to the foot */
static void P(Stamp *s, int dx, int dy, uint32_t col) { pt(s, s->fx + dx, s->fy + dy, col, 0); }
static void PE(Stamp *s, int dx, int dy, uint32_t col) { pt(s, s->fx + dx, s->fy + dy, col, 1); }
static void hline(Stamp *s, int x0, int x1, int y, uint32_t col)
{
    for (int x = x0; x <= x1; x++) P(s, x, y, col);
}
static void vline(Stamp *s, int x, int y0, int y1, uint32_t col)
{
    for (int y = y0; y <= y1; y++) P(s, x, y, col);
}

/* a dark line round the shape, so it reads against any ground */
void art_outline(Stamp *s, uint32_t colour)
{
    static _Thread_local uint8_t m[ST_H][ST_W];
    int x0 = s->x0 > 0 ? s->x0 - 1 : 0, x1 = s->x1 < ST_W - 1 ? s->x1 + 1 : ST_W - 1;
    int y0 = s->y0 > 0 ? s->y0 - 1 : 0, y1 = s->y1 < ST_H - 1 ? s->y1 + 1 : ST_H - 1;
    if (s->x1 < 0)
        return;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            m[y][x] = 0;
            if (s->a[y][x])
                continue;
            if ((x > 0 && s->a[y][x - 1] == 255) || (x < ST_W - 1 && s->a[y][x + 1] == 255) ||
                (y > 0 && s->a[y - 1][x] == 255) || (y < ST_H - 1 && s->a[y + 1][x] == 255))
                m[y][x] = 1;
        }
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            if (m[y][x]) {
                s->col[y][x] = colour;
                s->a[y][x] = 200;   /* outline: drawn, but casts no shadow of its own */
                s->emit[y][x] = 0;
            }
    s->x0 = x0, s->y0 = y0, s->x1 = x1, s->y1 = y1;
}

const uint32_t art_race_cloth[FW_RACES] = { 0x909090, 0xc83c32, 0x3caa50, 0xc8962a, 0x8246be, 0x962818, 0x64707e, 0x6ebee6, 0x1ea0a0 };
static const uint32_t kSkin[FW_RACES] = { 0xe0b090, 0xf0c8a0, 0xeef0d0, 0xdca47c, 0x7ebe46, 0x86904e, 0xa8a0aa, 0xd6e2f6, 0x5cc4be };
static const uint32_t kHair[FW_RACES] = { 0x5a3a20, 0x6a4020, 0xe8dc8c, 0xb04820, 0x1c1c20, 0x281c1a, 0x3c3232, 0xfafafa, 0x287882 };

uint32_t art_material(int mat)
{
    static const uint32_t m[MAT_COUNT] = { 0x8a5a2a, 0x8a8a80, 0xc88a40, 0xa8acb4, 0xdce4ec, 0x9adcff };
    return m[mat < MAT_COUNT ? mat : 0];
}

/* ---------------------------------------------------------------- people */

/* something held in the right hand at (hx, hy) */
static void held(Stamp *s, int type, uint32_t metal, int hx, int hy, int legend, uint32_t frame)
{
    const uint32_t wood = 0x7a4e26, dark = 0x3a2a1a;
    switch (type) {
    case WP_SPEAR:
        vline(s, hx + 1, hy - 9, hy + 3, wood);
        P(s, hx + 1, hy - 11, sh(metal, 120));
        P(s, hx + 1, hy - 10, metal);
        P(s, hx, hy - 9, sh(metal, 80));
        P(s, hx + 2, hy - 9, sh(metal, 80));
        break;
    case WP_SWORD:
        vline(s, hx + 1, hy - 7, hy - 2, metal);
        P(s, hx + 1, hy - 8, sh(metal, 125));
        hline(s, hx, hy + 2 - 3, hy - 1, dark);
        P(s, hx + 1, hy, dark);
        break;
    case WP_AXE:
        vline(s, hx + 1, hy - 6, hy + 1, wood);
        P(s, hx + 2, hy - 6, metal);
        P(s, hx + 2, hy - 5, metal);
        P(s, hx + 3, hy - 6, sh(metal, 80));
        P(s, hx + 3, hy - 5, sh(metal, 80));
        P(s, hx + 3, hy - 4, sh(metal, 70));
        P(s, hx + 3, hy - 7, sh(metal, 110));
        break;
    case WP_HAMMER:
        vline(s, hx + 1, hy - 5, hy + 1, wood);
        hline(s, hx, hx + 2, hy - 6, metal);
        hline(s, hx, hx + 2, hy - 5, sh(metal, 80));
        break;
    case WP_CLUB:
        vline(s, hx + 1, hy - 4, hy + 1, wood);
        P(s, hx + 1, hy - 6, sh(wood, 90));
        P(s, hx + 1, hy - 5, sh(wood, 90));
        P(s, hx + 2, hy - 6, sh(wood, 70));
        P(s, hx + 2, hy - 5, sh(wood, 70));
        break;
    case WP_BOW:
        for (int y = -6; y <= 2; y++) {
            int bow = y == -6 || y == 2 ? 1 : y == -5 || y == 1 ? 2 : 3;
            P(s, hx + bow, hy + y, wood);
            if (y > -6 && y < 2) P(s, hx + 1, hy + y, 0xd8d0b8);   /* the string */
        }
        break;
    case WP_STAFF:
        vline(s, hx + 1, hy - 10, hy + 4, wood);
        PE(s, hx + 1, hy - 11, metal);
        break;
    }
    if (legend && type != WP_NONE && (frame / 3) % 6 == 0)
        PE(s, hx + 1, hy - (type == WP_SPEAR ? 10 : 6), 0xffffff);
}

/* tools of a craft */
static void tool(Stamp *s, int job, int hx, int hy, uint32_t frame)
{
    const uint32_t wood = 0x7a4e26, iron = 0xa0a4ac;
    switch (job) {
    case JOB_FARMER:
        vline(s, hx + 1, hy - 7, hy + 2, wood);
        hline(s, hx - 1, hx + 1, hy - 8, iron);
        break;
    case JOB_WOODCUTTER:
        held(s, WP_AXE, iron, hx, hy, 0, frame);
        break;
    case JOB_MINER:
        vline(s, hx + 1, hy - 5, hy + 1, wood);
        hline(s, hx - 1, hx + 3, hy - 6, iron);
        P(s, hx - 2, hy - 5, iron);
        P(s, hx + 4, hy - 5, iron);
        break;
    case JOB_BUILDER: case JOB_SMITH:
        held(s, WP_HAMMER, iron, hx, hy, 0, frame);
        break;
    case JOB_FISHER:
        for (int i = 0; i < 8; i++) P(s, hx + 1 + i / 2, hy - i, 0x8a6a3a);
        if ((frame / 6) & 1) P(s, hx + 5, hy - 6, 0xe8e8e8);
        break;
    case JOB_SCHOLAR:
        hline(s, hx - 1, hx + 1, hy - 1, 0x2a3a8a);
        hline(s, hx - 1, hx + 1, hy, 0x3a4aaa);
        P(s, hx, hy - 1, 0xe8e0c8);
        break;
    case JOB_TRADER:
        hline(s, hx, hx + 1, hy, 0xd8b040);
        break;
    }
}

void art_person(Stamp *s, const FwCreature *c, const ArtLook *look, uint32_t frame, int detail)
{
    int race = c->kind >= K_FOLK && c->kind <= K_MER ? c->kind : 1;
    int child = c->age < 6, stout = race == K_STOUT;
    int walk = (c->step >> 1) & 1;
    int moving = c->tx != c->x || c->ty != c->y;
    uint32_t skin = kSkin[race], hair = kHair[race];
    uint32_t cloth = look->cloth, trousers = 0x4a3626, belt = 0x3a2614, shoe = 0x2a1c14;
    uint32_t metal = c->armor ? art_material(c->armor - 1) : 0;
    int robe = 0, hood = 0, legs, torso, head = 5, tw, top, hx, hy;
    int ruler = c->flags & CF_RULER, outlaw = c->flags & CF_OUTLAW;

    art_clear(s);
    if (!moving) walk = 0;
    if (race == K_SYLVAN) trousers = 0x3a4a2a;
    if (race == K_GRIM) trousers = 0x3a2a3a;
    /* clothes of a craft or a station */
    if (outlaw) cloth = 0x5a4632, trousers = 0x3a2e22, hood = 1;
    else if (c->flags & CF_PROPHET) cloth = 0xf4eee0, robe = 1;
    else if (c->job == JOB_PRIEST) cloth = 0xe8e0d0, robe = 1;
    else if (c->job == JOB_SCHOLAR) cloth = 0x3a4a8a, robe = 1;
    else if (c->job == JOB_HUNTER) cloth = mixc(cloth, 0x3a5a2a, 180), hood = 1;
    if (c->traits & TR_MAD) skin = mixc(skin, 0xb090c0, 80);

    if (!detail) {
        /* the small figure, for middling zoom */
        legs = child ? 1 : 2;
        P(s, -1, 0, shoe);
        P(s, 1, 0, shoe);
        for (int y = 1; y <= legs; y++) {
            P(s, -1 + (walk && y == 1), -y, trousers);
            P(s, 1 - (walk && y == 1), -y, trousers);
        }
        torso = child ? 2 : 3;
        for (int y = 0; y < torso; y++)
            hline(s, -1 - (stout && y < 2), 1 + (stout && y < 2), -legs - 1 - y, y == 0 ? sh(cloth, 80) : cloth);
        top = -legs - torso - 1;
        hline(s, -1, 1, top, skin);
        hline(s, -1, 1, top - 1, skin);
        hline(s, -1, 1, top - 2, hood ? sh(cloth, 80) : metal ? metal : hair);
        if (ruler) hline(s, -1, 1, top - 3, 0xffd040);
        if (c->job == JOB_SOLDIER || (c->flags & CF_CAPTAIN)) vline(s, 2, top - 2, -1, metal ? metal : 0x9a9aa0);
        art_outline(s, 0x18141c);
        return;
    }

    legs = child ? 2 : stout ? 3 : 4;
    torso = child ? 3 : 4;
    if (child) head = 4;
    tw = stout ? 3 : child ? 1 : 2;               /* half the torso's width */
    top = -legs - torso - head;                   /* the top of the head */

    /* a cape behind: rulers and heroes */
    if ((ruler || (c->flags & CF_HERO)) && !child) {
        uint32_t cape = ruler ? look->cloth2 : 0x8a2020;
        for (int y = -legs - torso; y <= -1; y++)
            hline(s, -tw - 1, tw + 1, y, y & 1 ? cape : sh(cape, 85));
    }
    /* legs and feet, the stride of a walk */
    for (int y = 1; y <= legs; y++) {
        int l = -1 - (stout ? 1 : 0), r = 1 + (stout ? 1 : 0);
        if (child) l = -1, r = 1;
        if (walk && y <= 2) l -= 1, r -= 0;
        P(s, l, -y, robe ? cloth : trousers);
        P(s, r, -y, robe ? sh(cloth, 85) : sh(trousers, 80));
        if (robe) hline(s, l, r, -y, y & 1 ? cloth : sh(cloth, 92));
    }
    {
        int l = -1 - (stout ? 1 : 0) - (walk ? 1 : 0), r = 1 + (stout ? 1 : 0);
        if (child) l = -1 - walk, r = 1;
        P(s, l, 0, shoe);
        P(s, r, 0, shoe);
    }
    /* the body: lit from the left */
    for (int y = 0; y < torso; y++) {
        int yy = -legs - 1 - y;
        for (int x = -tw; x <= tw; x++) {
            uint32_t col = cloth;
            if (x == -tw) col = sh(cloth, 118);
            else if (x == tw) col = sh(cloth, 78);
            if (metal && y >= 1) col = mixc(col, metal, x == -tw ? 200 : 160);
            if (c->job == JOB_SMITH && y < 2) col = x == tw ? 0x3a2414 : 0x5a3a24;
            if (c->job == JOB_WOODCUTTER && ((x + y) & 1)) col = sh(col, 75);
            if (robe && (c->flags & CF_PROPHET || c->job == JOB_PRIEST) && x == 0 && look->god) col = look->god;
            P(s, x, yy, col);
        }
        if (y == 1 && !robe) hline(s, -tw, tw, yy, (c->flags & CF_HERO) ? 0xd8b030 : belt);
    }
    /* arms swing as it walks */
    {
        int ay = -legs - torso, swing = walk ? 1 : 0;
        uint32_t sleeve = metal ? mixc(cloth, metal, 200) : sh(cloth, 95);
        for (int i = 0; i < torso - 1; i++) {
            P(s, -tw - 1, ay + i + swing, sleeve);
            P(s, tw + 1, ay + i - swing + (swing ? 1 : 0), sh(sleeve, 85));
        }
        P(s, -tw - 1, ay + torso - 1 + swing, skin);
        hx = tw + 1;
        hy = ay + torso - 1;
        P(s, hx, hy, sh(skin, 90));
        /* a trader's pack, a shield */
        if (c->job == JOB_TRADER && !child) {
            vline(s, -tw - 2, ay, ay + 2, 0x7a5228);
            vline(s, -tw - 3, ay + 1, ay + 2, 0x5a3a1c);
        }
        if ((c->job == JOB_SOLDIER || (c->flags & CF_CAPTAIN)) && c->weapon &&
            FW_WEAPON_TYPE(c->weapon) != WP_BOW) {
            int sx = -tw - 2;
            for (int y = 0; y < 4; y++) {
                P(s, sx, ay + y, y == 0 || y == 3 ? sh(look->cloth2, 80) : look->cloth2);
                P(s, sx - 1, ay + y, sh(look->cloth2, 70));
            }
            P(s, sx, ay + 1, metal ? metal : 0xa0a0a0);
        }
    }
    /* the head */
    {
        int hy0 = top;
        for (int y = 0; y < head; y++)
            for (int x = -2; x <= 2; x++)
                P(s, x, hy0 + y, x == 2 ? sh(skin, 85) : x == -2 && y > 0 ? sh(skin, 105) : skin);
        /* eyes, looking the way it walks (the picture is flipped to face left) */
        P(s, 0, hy0 + 2, race == K_GRIM ? 0xd02010 : (c->traits & TR_MAD) ? 0xc020e0 : 0x18141c);
        P(s, 2, hy0 + 2, race == K_GRIM ? 0xd02010 : (c->traits & TR_MAD) ? 0xc020e0 : 0x18141c);
        if (head >= 5) P(s, 1, hy0 + 4, sh(skin, 80));
        /* hair by people */
        hline(s, -2, 2, hy0 - 1, hair);
        P(s, -2, hy0, hair);
        P(s, -1, hy0, hair);
        if (race == K_SYLVAN) {
            vline(s, -3, hy0, hy0 + 4, hair);           /* long fair hair */
            vline(s, -2, hy0 + 1, hy0 + 3, hair);
            P(s, 3, hy0 + 1, skin);                    /* a pointed ear */
            P(s, 4, hy0, sh(skin, 90));
        } else if (race == K_STOUT && !child) {
            for (int y = 3; y <= 6; y++)                /* the beard */
                hline(s, -2 + (y > 5), 2 - (y > 5), hy0 + y, y == 3 ? sh(hair, 115) : hair);
            P(s, 0, hy0 + 2, 0x18141c);
        } else if (race == K_GRIM) {
            hline(s, -1, 1, hy0 - 2, hair);             /* a crest */
            P(s, -1, hy0 + 4, 0xf0f0e0);                /* tusks */
            P(s, 2, hy0 + 4, 0xf0f0e0);
            P(s, 3, hy0 + 1, skin);
        } else {
            P(s, -2, hy0 + 1, hair);
        }
        /* hats, hoods and helmets */
        if (hood) {
            hline(s, -3, 3, hy0 - 1, sh(cloth, 80));
            vline(s, -3, hy0, hy0 + 3, sh(cloth, 70));
            hline(s, -2, 2, hy0 - 2, sh(cloth, 90));
            if (outlaw) hline(s, -1, 2, hy0 + 3, 0x2a2420);   /* a mask */
        } else if (metal) {
            hline(s, -3, 3, hy0, sh(metal, 80));
            hline(s, -2, 2, hy0 - 1, metal);
            hline(s, -1, 1, hy0 - 2, sh(metal, 120));
            if (c->flags & CF_CAPTAIN) {
                P(s, 0, hy0 - 3, 0xd03020);
                P(s, -1, hy0 - 4, 0xd03020);
                P(s, -2, hy0 - 4, 0xb02018);
            }
        } else if (c->job == JOB_FARMER && !child) {
            hline(s, -4, 4, hy0, 0xd8b850);
            hline(s, -2, 2, hy0 - 1, 0xe8c860);
            hline(s, -1, 1, hy0 - 2, 0xd0b048);
        } else if (c->job == JOB_MINER) {
            hline(s, -2, 2, hy0 - 1, 0x8a6a30);
            hline(s, -2, 3, hy0, 0x7a5a28);
            PE(s, 2, hy0 - 1, 0xffe890);
        } else if (c->job == JOB_FISHER) {
            hline(s, -3, 3, hy0, 0x3a5a8a);
            hline(s, -2, 2, hy0 - 1, 0x4a6a9a);
        }
        if (ruler) {
            hline(s, -2, 2, hy0 - 2, 0xe8b830);
            PE(s, -2, hy0 - 3, 0xffd848);
            PE(s, 0, hy0 - 3, 0xffd848);
            PE(s, 2, hy0 - 3, 0xffd848);
            P(s, 0, hy0 - 2, 0xd02030);
        } else if (c->flags & CF_PROPHET) {
            hline(s, -2, 2, hy0 - 1, 0xffe080);
        }
    }
    /* what it carries */
    if (child) {
        /* nothing */
    } else if (c->weapon && (c->job == JOB_SOLDIER || c->job == JOB_HUNTER || (c->flags & (CF_CAPTAIN | CF_OUTLAW | CF_HERO)) ||
                             c->item)) {
        held(s, FW_WEAPON_TYPE(c->weapon), art_material(FW_WEAPON_MAT(c->weapon)), hx, hy, c->item != 0, frame);
    } else if (robe && (c->flags & CF_PROPHET || c->job == JOB_PRIEST)) {
        held(s, WP_STAFF, look->god ? look->god : 0xffe080, hx, hy, 0, frame);
    } else {
        tool(s, c->job, hx, hy, frame);
    }
    art_outline(s, 0x18141c);
}

/* ----------------------------------------------------------- letter art */

typedef struct {
    const char *rows[18];
    uint32_t pal[10];            /* '1'..'9' */
} Art;

static void letters(Stamp *s, const Art *a, int lift, int frame, int legs, uint32_t (*extra)(char, const void *),
                    const void *ctx)
{
    int h = 0, w = 0;
    while (h < 18 && a->rows[h]) {
        int l = (int)strlen(a->rows[h]);
        if (l > w) w = l;
        h++;
    }
    for (int r = 0; r < h; r++) {
        const char *row = a->rows[r];
        int len = (int)strlen(row), shift = 0;
        /* walking: the bottom rows (legs) step back and forth */
        if (frame && r >= h - legs) shift = ((r - (h - legs)) & 1) ? 1 : -1;
        for (int i = 0; i < len; i++) {
            char k = row[i];
            int x = s->fx - w / 2 + i + shift, y = s->fy - (h - 1) + r - lift;
            if (k == '.')
                continue;
            if (k >= '1' && k <= '9')
                pt(s, x, y, a->pal[k - '1'], 0);
            else if (k == '*')
                pt(s, x, y, a->pal[9], 1);     /* glows */
            else if (extra) {
                uint32_t c = extra(k, ctx);
                pt(s, x, y, c & 0xffffff, (c >> 24) != 0);
            }
        }
    }
}

/* the older creatures, in the letters of the first pictures */
static const Art kOld[] = {
#define SHEEP 0
    { { "........", "..11111.", ".1111112", ".1111113", "..11111.", "..3..3..", NULL },
      { 0xf4f4ec, 0xe0d8c8, 0x2a2420, 0, 0, 0, 0, 0, 0, 0 } },
#define DEER 1
    { { "......4.", ".....44.", "......11", ".1111113", "1111112.", ".11111..", ".1...1..", ".1...1..", NULL },
      { 0xa86a38, 0xc08a58, 0x2a1c14, 0x9a8060, 0, 0, 0, 0, 0, 0 } },
#define WOLF 2
    { { "......11", ".....113", "11111114", ".111111.", ".22222..", ".2...2..", ".2...2..", NULL },
      { 0x8a8a92, 0x6a6a72, 0x18141c, 0xe8e8e8, 0, 0, 0, 0, 0, 0 } },
#define BEAR 3
    { { ".....11.", "....1111", ".1111113", "11111111", "1111112.", ".22..22.", ".22..22.", NULL },
      { 0x6a4428, 0x4a2e1a, 0x18141c, 0, 0, 0, 0, 0, 0, 0 } },
#define SKELETON 4
    { { "..111..", ".13131.", "..111..", "...1...", ".11111.", "1.111.1", "..1.1..", ".1...1.", NULL },
      { 0xe8e4d0, 0xc8c4b0, 0x18141c, 0, 0, 0, 0, 0, 0, 0 } },
#define ZOMBIE 5
    { { "..444..", ".11111.", ".1315*.", "..111..", "11222..", "..22211", "..6.6..", ".66.6..", NULL },
      { 0x8aa070, 0x506a40, 0x18141c, 0x3a3020, 0x6a8a58, 0x3c2a1e, 0, 0, 0, 0xd03020 } },
#define DEMON 6
    { { "4.....4", ".4.1.4.", "..111..", ".1*1*1.", "1111111", "1.111.1", "..1.1..", ".33.33.", NULL },
      { 0xc0201c, 0x901410, 0x302020, 0x302020, 0, 0, 0, 0, 0, 0xffe040 } },
#define RIME 7
    { { "..1.1..", ".11111.", ".1*1*1.", "1111111", "1.111.1", "1.222.1", "..2.2..", ".22.22.", NULL },
      { 0xa0d8f0, 0x70b0d8, 0, 0, 0, 0, 0, 0, 0, 0xffffff } },
#define DRAGON 8
    { { "44......44..", ".444..444...", "..444444....", "...111111.11", "..11111111*3", ".11111111...", "1..1..1.....", NULL },
      { 0x3a8a3a, 0x2a6a2a, 0x18141c, 0x8a2020, 0, 0, 0, 0, 0, 0xf8e040 } },
#define VISITOR 9
    { { "....1111....", "...122221...", ".3333333333.", "33*33*33*333", ".4444444444.", NULL },
      { 0x80e0ff, 0xe8f8ff, 0xa8b0b8, 0x707880, 0, 0, 0, 0, 0, 0x60ff90 } },
#define TITAN 10
    { { "..111..", ".1***1.", ".11111.", "1111111", "1.111.1", "1.222.1", "..2.2..", ".22.22.", NULL },
      { 0x8a8a90, 0x6a6a70, 0, 0, 0, 0, 0, 0, 0, 0xffd040 } },
#define BOAT 11
    { { "...3....", "...33...", "...333..", "...4....", "11111111", ".222222.", NULL },
      { 0x7a4a24, 0x5a3418, 0xf0ece0, 0x5a3a20, 0, 0, 0, 0, 0, 0 } },
};

/* the creatures of the third stage */
static const Art kNew[] = {
#define RABBIT 0
    { { "..1.1..", "..1.1..", ".1111..", "113111.", ".111112", ".2...2.", NULL },
      { 0xc8b8a0, 0xa89880, 0x18141c, 0, 0, 0, 0, 0, 0, 0 } },
#define FOX 1
    { { "......1.", ".....111", "......13", "1.111114", ".1111111", ".2...2..", ".2...2..", NULL },
      { 0xd8742a, 0x3a2418, 0x18141c, 0xf0f0e8, 0, 0, 0, 0, 0, 0 } },
#define BOAR 2
    { { "........", ".1111.1.", "11111113", "11111114", ".111111.", ".2...2..", NULL },
      { 0x6a4a34, 0x3a2a1e, 0x18141c, 0xf0ece0, 0, 0, 0, 0, 0, 0 } },
#define COW 3
    { { "4.....4.", ".1122111", "1122111.", "1111221.", "1111111.", ".3...3..", ".3...3..", NULL },
      { 0xf0ece4, 0x2a2420, 0x6a5a4a, 0xd8d0b0, 0, 0, 0, 0, 0, 0 } },
#define CHICKEN 4
    { { "..4.", ".11.", "1135", ".111", "111.", ".6..", NULL },
      { 0xf4f0e8, 0xd8d0c0, 0x18141c, 0xd02010, 0xe8a020, 0xe8a020, 0, 0, 0, 0 } },
#define CAMEL 5
    { { "........1.", "..1....113", ".111..111.", "11111111..", "11111111..", ".1.1.1.1..", ".1.1.1.1..", NULL },
      { 0xc8a060, 0xa88048, 0x18141c, 0, 0, 0, 0, 0, 0, 0 } },
#define PENGUIN 6
    { { ".11.", "1314", "1221", "1221", ".55.", NULL },
      { 0x1c1c24, 0xf4f4f4, 0xf4f4f4, 0xe8a020, 0xe8a020, 0, 0, 0, 0, 0 } },
#define MONKEY 7
    { { ".11...", "1331..", ".111..", "11111.", "1.111.", "1.1.1.", "..1.1.", NULL },
      { 0x7a5230, 0x5a3820, 0xd8b088, 0, 0, 0, 0, 0, 0, 0 } },
#define CRAB 8
    { { "1....1", "11..11", ".1331.", "111111", "1.11.1", NULL },
      { 0xd84828, 0xa83018, 0x18141c, 0, 0, 0, 0, 0, 0, 0 } },
#define FISH 9
    { { "..11..1", ".1111311", "1111111.", "..2...1", NULL },
      { 0x70a8d8, 0xb0d0f0, 0x18141c, 0, 0, 0, 0, 0, 0, 0 } },
#define EAGLE 10
    { { "11....11", ".111111.", "..1441..", "...44...", "...23...", NULL },
      { 0x6a4a2a, 0x4a3420, 0xe8a020, 0xf0f0e8, 0, 0, 0, 0, 0, 0 } },
#define FROG 11
    { { ".3..3.", "111111", "121121", ".1..1.", NULL },
      { 0x4a9a3a, 0x3a7a2a, 0x18141c, 0, 0, 0, 0, 0, 0, 0 } },
#define TROLL 12
    { { "...111...", "..11311..", "..14141..", "...111...", ".1222221.", "11222221.", "1.22222.1", "..22222..", "..11.11..",
        "..11.11..", ".111.111.", NULL },
      { 0x6a8a6a, 0x4a6a4a, 0x18141c, 0xf0f0e0, 0, 0, 0, 0, 0, 0 } },
#define GOLEM 13
    { { "..1111..", "..1*1*..", "..1111..", "11122111", "12222221", "12122121", "11222211", ".12..21.", ".11..11.",
        "111..111", NULL },
      { 0x8a8478, 0x6a6458, 0, 0, 0, 0, 0, 0, 0, 0xff9030 } },
#define WRAITH 14
    { { "..111..", ".1*1*1.", ".11111.", "1111111", "1.111.1", ".11111.", ".1.1.1.", "1.1.1.1", NULL },
      { 0x5a5a7a, 0x3a3a5a, 0, 0, 0, 0, 0, 0, 0, 0x90e0ff } },
#define SLIME 15
    { { "..111..", ".12221.", "1232321", "1222221", ".11111.", NULL },
      { 0x48b848, 0x70d870, 0x18141c, 0, 0, 0, 0, 0, 0, 0 } },
#define TREANT 16
    { { "..3333...", ".333443..", "3334433..", ".33*3*3..", "..1111...", ".111111..", "1.1111.1.", "1.1111..1", "..1111...",
        "..11.11..", ".11...11.", NULL },
      { 0x6a4a2a, 0x4a321c, 0x3a7a30, 0x5a9a40, 0, 0, 0, 0, 0, 0xd0f060 } },
#define HARPY 17
    { { "3......3", "33.11.33", ".331133.", "..2222..", "...22...", "...4.4..", NULL },
      { 0xd8b090, 0x8a5a8a, 0x6a3a6a, 0xe8a020, 0, 0, 0, 0, 0, 0 } },
#define SANDWORM 18
    { { "...111..", "..12221.", ".1233321", ".12*3*21", "..12221.", "...111..", NULL },
      { 0xb08848, 0xd0a868, 0x3a1810, 0, 0, 0, 0, 0, 0, 0xff6040 } },
#define SERPENT 19
    { { "......111.", ".....11*13", "..11.111..", ".1221.....", "12..21....", NULL },
      { 0x2a6a6a, 0x3a8a7a, 0x18141c, 0, 0, 0, 0, 0, 0, 0xffe040 } },
#define PHOENIX 20
    { { "1.......1.", "11..2..11.", ".112*211..", "..12221...", "...222....", "...3.3....", "..3...3...", NULL },
      { 0xff6020, 0xffb030, 0xff4010, 0, 0, 0, 0, 0, 0, 0xffffc0 } },
#define FORSAKEN 21
    { { "...111...", "..12221..", "..2*2*2..", "...222...", ".1333331.", "1.33333.1", "1.33333.1", "..33333..", "..3...3..",
        ".33...33.", NULL },
      { 0x2a1a2a, 0x8a8a98, 0x3a2a3a, 0, 0, 0, 0, 0, 0, 0xc040ff } },
#define CARAVAN 22
    { { "....3333....", "...333333...", "..33333333..", "..11111111.5", "..11111111.5", "...2....2.55", "..4.4..4.4.5", NULL },
      { 0x8a5a2a, 0x3a2414, 0xe8dcc0, 0x3a2414, 0x7a5a3a, 0, 0, 0, 0, 0 } },
};

void art_creature(Stamp *s, const FwCreature *c, uint32_t frame)
{
    const Art *a = NULL;
    int walk = (c->step >> 1) & 1, legs = 2, lift = 0;
    art_clear(s);
    switch (c->kind) {
    case K_SHEEP: a = &kOld[SHEEP]; legs = 1; break;
    case K_DEER: a = &kOld[DEER]; break;
    case K_WOLF: a = &kOld[WOLF]; break;
    case K_BEAR: a = &kOld[BEAR]; break;
    case K_SKELETON: a = &kOld[SKELETON]; break;
    case K_ZOMBIE: a = &kOld[ZOMBIE]; break;
    case K_DEMON: a = &kOld[DEMON]; break;
    case K_RIME: a = &kOld[RIME]; break;
    case K_DRAGON: a = &kOld[DRAGON]; legs = 0; break;
    case K_VISITOR: a = &kOld[VISITOR]; legs = 0; break;
    case K_TITAN: a = &kOld[TITAN]; break;
    case K_BOAT: a = &kOld[BOAT]; legs = 0; break;
    case K_RABBIT: a = &kNew[RABBIT]; legs = 1; break;
    case K_FOX: a = &kNew[FOX]; break;
    case K_BOAR: a = &kNew[BOAR]; legs = 1; break;
    case K_COW: a = &kNew[COW]; break;
    case K_CHICKEN: a = &kNew[CHICKEN]; legs = 1; break;
    case K_CAMEL: a = &kNew[CAMEL]; break;
    case K_PENGUIN: a = &kNew[PENGUIN]; legs = 1; break;
    case K_MONKEY: a = &kNew[MONKEY]; break;
    case K_CRAB: a = &kNew[CRAB]; legs = 1; break;
    case K_FISH: a = &kNew[FISH]; legs = 0; break;
    case K_EAGLE: a = &kNew[EAGLE]; legs = 0; break;
    case K_FROG: a = &kNew[FROG]; legs = 1; break;
    case K_TROLL: a = &kNew[TROLL]; break;
    case K_GOLEM: a = &kNew[GOLEM]; break;
    case K_WRAITH: a = &kNew[WRAITH]; legs = 2; lift = 2 + tri((int)frame * 12 + (int)c->id * 30) / 128; break;
    case K_SLIME: a = &kNew[SLIME]; legs = 0; break;
    case K_TREANT: a = &kNew[TREANT]; break;
    case K_HARPY: a = &kNew[HARPY]; legs = 0; break;
    case K_SANDWORM: a = &kNew[SANDWORM]; legs = 0; break;
    case K_SERPENT: a = &kNew[SERPENT]; legs = 0; break;
    case K_PHOENIX: a = &kNew[PHOENIX]; legs = 0; break;
    case K_FORSAKEN: a = &kNew[FORSAKEN]; lift = 1 + tri((int)frame * 8) / 128; break;
    case K_CARAVAN: a = &kNew[CARAVAN]; legs = 1; break;
    }
    if (!a)
        return;
    letters(s, a, lift, walk, legs, NULL, NULL);
    /* a slime breathes; fish and serpents ripple */
    if (c->kind == K_SLIME && ((frame / 8) & 1))
        for (int x = s->x0; x <= s->x1; x++)
            if (s->a[s->y0][x]) s->col[s->y0][x] = 0x90f090;
    art_outline(s, 0x18141c);
}

/* ------------------------------------------------------------ buildings */

typedef struct {
    uint32_t roof, god, flag;
    uint32_t frame;
    int night;
} BCtx;

static uint32_t bcol(char k, const void *p)
{
    const BCtx *b = p;
    switch (k) {
    case 'R': return b->roof;
    case 'r': return sh(b->roof, 72);
    case 'W': return 0xe8dcc0;
    case 'w': return 0xc0b498;
    case 'D': return 0x4a2e18;
    case 'L': {   /* windows: dark glass by day, lamplight by night */
        uint32_t lamp = mixc(0xffd870, 0xffb040, tri((int)b->frame * 3) / 2);
        return b->night > 64 ? 0x1000000u | mixc(0x3a4a5a, lamp, b->night) : mixc(0x2e3a48, 0x5a7088, 60);
    }
    case 'S': return 0xb0aca4;
    case 's': return 0x84807a;
    case 'K': return 0x3a3430;
    case 'B': return 0x8a5a2e;
    case 'b': return 0x5e3c1e;
    case 'G': return 0x1000000u | mixc(b->god, 0xffffff, tri((int)b->frame * 10) / 3);
    case 'F': return 0x1000000u | ((b->frame / 3) & 1 ? 0xff9020 : 0xffd040);
    case 'P': return 0x9a3aa8;
    case 'p': return 0x6a2a7a;
    case 'M': return 0x1000000u | mixc(0xd060e0, 0xff90ff, tri((int)b->frame * 20));
    case 'Y': return 0xf0c040;
    case 'y': return 0xb08820;
    case 'T': return 0xd8b860;
    case 't': return 0xa88a40;
    case 'Q': return b->flag;
    case 'q': return sh(b->flag, 70);
    case 'C': return 0xf0e8d8;
    case 'g': return 0x5a8a3a;
    case 'A': return 0x6a6a72;   /* slate */
    }
    return 0;
}

static const Art kBuildings[BL_COUNT] = {
    [BL_HUT] = { { ".......QQq", ".......Qq.", ".......B..", "....TTTB..", "..TTTTTTt.", ".TTtTTTttt", "TTTTTtTttt",
                   "tTTTTTTttt", ".WWWWwwww.", ".WWDDwwLw.", ".WWDDwwww.", NULL }, { 0 } },
    [BL_HOUSE] = { { ".....RR.....", "....RRRr....", "...RRRRrr...", "..RRRRRrrr..", ".RRRRRRrrrr.", "RRRRRRrrrrrr",
                     ".WWWWWWwwww.", ".WLLWWWwLLw.", ".WLLWWWwLLw.", ".WWWWDDwwww.", ".WWWWDDwwww.", NULL }, { 0 } },
    [BL_HALL] = { { "......QQq.......", "......B.........", ".....RRRRrr.....", "....RRRRRrrr....",
                    "...RRRRRRrrrr...", "..RRRRRRRrrrrr..", ".RRRRRRRRrrrrrr.", "RRRRRRRRrrrrrrrr",
                    ".SWWWWWWwwwwwws.", ".SWLLWWWwwwLLws.", ".SWLLWWDDwwLLws.", ".SWWWWWDDwwwwws.",
                    ".SSSSSSSSsssssss", NULL }, { 0 } },
    [BL_TOWER] = { { "S.S.F.s.", "SSSSssss", ".SSSsss.", ".SSLLss.", ".SSSsss.", ".SSSsss.", ".SSSsss.",
                     ".SSLLss.", ".SSSsss.", ".SSSsss.", ".SSSsss.", ".SSSsss.", ".SSDDss.", "SSSDDsss", NULL },
                   { 0 } },
    [BL_RUIN] = { { "..K......K..", "..KS....SK..", ".KSs...KSsK.", ".KSs.K.KSsK.", "KSSsKSKSSsKK",
                    "KSSssSSSSssK", NULL }, { 0 } },
    [BL_TUMOR] = { { "....pp......", "...pPPp..p..", "..pPMPPp.Pp.", ".pPPPMPPpPp.", "pPPMPPPPPPPp",
                     "pPPPPPMPPPp.", ".pPPPPPPpp..", NULL }, { 0 } },
    [BL_SHRINE] = { { "....GG....", "...GGGG...", "...GGGG...", "....GG....", "..SSSsss..", "..SWWwws..",
                      "..SWGGws..", "..SWGGws..", ".SSSSssss.", "SSSSSsssss", NULL }, { 0 } },
    [BL_TEMPLE] = { { ".......GG.......", "......GGGG......", ".......SS.......", "......SSSs......",
                      ".....SSSSss.....", "....SSSSSsss....", "...SSSSSSssss...", "..SSSSSSSsssss..",
                      ".SSSSSSSSssssss.", "..W.W.WGGw.w.w..", "..W.W.WGGw.w.w..", "..W.W.WGGw.w.w..",
                      "..W.W.WGGw.w.w..", ".SSSSSSSSsssssss", "SSSSSSSSssssssss", NULL }, { 0 } },
    [BL_CATHEDRAL] = { { "..Y..........Y..", "..S..........s..", ".SSs........Sss.", ".SSs........Sss.",
                         ".SLs...YY...SLs.", ".SSs..SSss..Sss.", ".SSs.SSSsss.Sss.", ".SSsSSSSssssSss.",
                         ".SSSSSSSsssssss.", ".SLsSSGGGGssSLs.", ".SSsSGGGGGGsSss.", ".SSsSSGGGGssSss.",
                         ".SLsSSSSssssSLs.", ".SSsSSSDDsssSss.", ".SSsSSDDDDssSss.", "SSSSSSDDDDssssss", NULL },
                       { 0 } },
    [BL_GRANARY] = { { "....RR....", "...RRrr...", "..RRRrrr..", ".RRRRrrrr.", ".BBBBbbbb.", ".BBBBbbbb.",
                       ".BBTTbbbb.", ".BBBBbbbb.", ".BBBDDbbb.", ".BBBDDbbb.", NULL }, { 0 } },
    [BL_MINE] = { { "....SSs.....", "..SSSSsss...", ".SSSSSssss..", "SSSbbbbbsss.", "SSSbKKKbsss.",
                    "SSSbKKKbssss", "SSSbKKKbsKK.", "ssssssssKSSK", NULL }, { 0 } },
    [BL_LUMBER] = { { ".......RRRr...", "......RRRRrr..", ".....RRRRRrrr.", ".....WWWwwwww.", "bbb..WWDwwLw..",
                      "BBBb.WWDwwww..", "bbbbbBBBbbBBb.", "BBBBbbbbBBbbbb", NULL }, { 0 } },
    [BL_SMITHY] = { { ".KK...........", ".KK...........", ".KKRRRRRrrr...", ".KRRRRRRrrrr..", "RRRRRRRrrrrrr.",
                      ".SWWWWWwwwws..", ".SWFFFWwDDws..", ".SWFFFWwDDws..", ".SSSSSSsssss..", "..KKK.........",
                      "...K..........", NULL }, { 0 } },
    [BL_BARRACKS] = { { "Q...............", "QQq.............", "B...............", "BRRRRRRRRrrrrrrr",
                        "RRRRRRRRrrrrrrrr", ".SSSSSSSssssssss", ".SLLSWWWwwwsLLs.", ".SSSSSDDDDssssss",
                        ".SSSSSDDDDssssss", NULL }, { 0 } },
    [BL_MARKET] = { { "CRCRCRCRRCRCRC", "CRCRCRCRRCRCRC", ".B....B.....B.", ".BYgY.B.YgY.B.", ".BBBBBB.BBBBB.",
                      ".B....B.....B.", NULL }, { 0 } },
    [BL_DOCK] = { { "..............", "BBBBBBBBBBBBBB", "bbbbbbbbbbbbbb", ".b...b...b...b", ".b...b...b...b", NULL },
                  { 0 } },
    [BL_LIBRARY] = { { "......YY......", ".....AAAa.....", "....AAAAaa....", "...AAAAAaaa...", "..SSSSSSsssss.",
                       "..SWLWLWwLwLs.", "..SWLWLWwLwLs.", "..SWWWWWwwwws.", "..SWWWDDwwwws.", ".SSSSSDDssssss",
                       NULL }, { 0 } },
    [BL_WALL] = { { "S.S.s.s.", "SSSSssss", "SSSSssss", "SsSSsSss", "SSSSssss", "SSSSssss", NULL }, { 0 } },
};

void art_building(Stamp *s, int building, uint32_t roof, uint32_t god, uint32_t flag, uint32_t frame, int night)
{
    BCtx b = { roof, god, flag, frame, night };
    art_clear(s);
    if (building <= 0 || building >= BL_COUNT || !kBuildings[building].rows[0])
        return;
    letters(s, &kBuildings[building], 0, 0, 0, bcol, &b);
    art_outline(s, 0x1c1814);
}

/* ---------------------------------------------------------------- trees */

void art_tree(Stamp *s, int biome, uint32_t seed, int sway, int burnt)
{
    uint32_t h = hashu(seed);
    int tall = 7 + (int)(h % 4), wide = 3 + (int)(h >> 4) % 2;
    uint32_t lite, mid, dark, trunk = 0x6a4a2a;
    int kind = 0;   /* 0 broadleaf, 1 pine, 2 palm, 3 acacia, 4 dead */
    art_clear(s);
    switch (biome) {
    case B_TUNDRA: kind = 1; lite = 0x5a8a6a, mid = 0x3a6a4a, dark = 0x24483a; break;
    case B_DESERT: kind = 2; lite = 0x8ab040, mid = 0x6a9030, dark = 0x4a6a22; break;
    case B_SAVANNA: kind = 3; lite = 0x9ab040, mid = 0x7a9030, dark = 0x566a22; break;
    case B_JUNGLE: lite = 0x40a040, mid = 0x2a7a2e, dark = 0x1a5220; tall += 2; wide++; break;
    case B_CORRUPT: kind = 4; lite = 0x8a5a9a, mid = 0x6a3a7a, dark = 0x4a2a5a; trunk = 0x3a2a3a; break;
    default:
        if (h % 5 == 0) { kind = 1; lite = 0x4a8a4a, mid = 0x2e6a34, dark = 0x1e4a26; }
        else { lite = 0x6ab84a, mid = 0x3e8e38, dark = 0x286a2a; }
    }
    if (burnt) kind = 4, lite = mid = dark = 0x2a2420, trunk = 0x2a2420;
    switch (kind) {
    case 1: /* a pine: tiers of branches, snow on the tundra */
        vline(s, 0, -2, 0, trunk);
        for (int y = 0; y < tall + 2; y++) {
            int r = (y % 3) + y / 3, yy = -2 - (tall + 2 - y) + 1;
            if (r > wide + 1) r = wide + 1;
            for (int x = -r; x <= r; x++)
                P(s, x + (y < 3 ? sway : 0), yy, x < 0 ? lite : x > 0 && x >= r - 1 ? dark : mid);
            if (biome == B_TUNDRA && (y % 3) == 0) hline(s, -r + 1, 0, yy, 0xf0f4f8);
        }
        break;
    case 2: /* a palm */
        for (int y = 1; y <= tall; y++) P(s, (y > tall / 2) ? 1 : 0, -y, y & 1 ? trunk : 0x8a6a3a);
        for (int i = -4; i <= 4; i++) {
            int yy = -tall - 1 + (i * i) / 6;
            P(s, 1 + i + sway, yy, i < 0 ? lite : mid);
            P(s, 1 + i + sway, yy + 1, dark);
        }
        P(s, 1, -tall - 2, lite);
        break;
    case 3: /* an acacia: a flat crown */
        vline(s, 0, -tall + 2, 0, trunk);
        P(s, -1, -tall + 2, trunk);
        P(s, 1, -tall + 3, trunk);
        for (int y = 0; y < 3; y++)
            hline(s, -wide - 2 + y / 2 + sway, wide + 2 - y / 2 + sway, -tall - 1 + y, y == 0 ? lite : y == 1 ? mid : dark);
        break;
    case 4: /* bare, twisted */
        vline(s, 0, -tall + 1, 0, trunk);
        P(s, -1, -tall + 3, trunk); P(s, -2, -tall + 2, trunk);
        P(s, 1, -tall + 4, trunk); P(s, 2, -tall + 3, trunk); P(s, 3, -tall + 3, trunk);
        if (!burnt) { P(s, -2, -tall + 1, lite); P(s, 3, -tall + 2, mid); P(s, 0, -tall, lite); }
        break;
    default: /* a broadleaf: a round crown lit from the north-west */
        vline(s, 0, -3, 0, trunk);
        P(s, 1, -1, sh(trunk, 80));
        for (int y = -wide - 1; y <= wide + 1; y++)
            for (int x = -wide - 1; x <= wide + 1; x++) {
                int d = x * x + y * y * 5 / 4, r = (wide + 1) * (wide + 1);
                uint32_t col;
                if (d > r) continue;
                col = (x + y < -wide) ? lite : (x + y > wide / 2) ? dark : mid;
                if (((x * 3 + y * 7 + (int)h) & 7) == 0) col = sh(col, 115);
                P(s, x + (y < 0 ? sway : 0), -3 - wide - 1 + y - (tall - 7) / 2, col);
            }
        if (biome == B_JUNGLE)
            for (int y = 0; y < 3; y++) P(s, -wide + (int)(h % 3), -3 - y, 0x2a6a2a);
        if (h % 7 == 0 && !burnt && biome == B_TEMPERATE) {
            P(s, -1, -5 - wide, 0xe04030);    /* fruit */
            P(s, 2, -3 - wide, 0xe04030);
        }
    }
    art_outline(s, 0x14201a);
}

/* ---------------------------------------------------------------- peaks */

void art_peak(Stamp *s, uint32_t seed, int snow)
{
    uint32_t h = hashu(seed * 31 + 7);
    int hgt = 7 + (int)(h % 5), half = hgt * 4 / 5 + (int)(h >> 8) % 2;
    int cap = snow ? hgt / 2 + 1 : (h >> 12) % 3 == 0 ? 2 : 0;
    art_clear(s);
    for (int y = 0; y < hgt; y++) {
        int r = half * (y + 1) / hgt, yy = -hgt + 1 + y;
        for (int x = -r; x <= r; x++) {
            uint32_t col = x <= 0 ? 0xa496b4 : 0x5e5470;
            if (x == 0) col = 0x86789a;
            if (((x * 5 + y * 3 + (int)h) % 9) == 0) col = sh(col, 85);
            if (y < cap - (x > 0 ? 1 : 0) + ((x + (int)h) & 1)) col = x <= 0 ? 0xf8fafc : 0xc8d0dc;
            P(s, x, yy, col);
        }
    }
    art_outline(s, 0x2a2622);
}

/* ------------------------------------------------------------- portraits */

void art_person_colours(const FwCreature *c, uint32_t *skin_out, uint32_t *hair_out)
{
    int race = c->kind >= K_FOLK && c->kind <= K_MER ? c->kind : 1;
    uint32_t h = hashu(c->id * 2654435761u + 17), skin = kSkin[race], hair = kHair[race];
    skin = mixc(skin, (h & 1) ? 0xffffff : 0x6a4030, (int)(h >> 8 & (race == K_FOLK ? 95 : 31)));
    if (race == K_FOLK || race == K_STOUT) hair = mixc(hair, (h >> 4) & 1 ? 0x1a1410 : 0xb07a3a, (int)(h >> 12 & 127));
    if (c->age >= 45) hair = mixc(hair, 0xe8e8e8, clampi((c->age - 40) * 8, 0, 230));
    *skin_out = skin;
    *hair_out = hair;
}

/* a head-and-shoulders picture, 32x32, for the Inspector: its people,
   age, hair, beard, eyes, its kingdom's colours, its station */
void art_portrait(uint32_t *px, const FwCreature *c, const ArtLook *look, uint32_t frame)
{
    int race = c->kind >= K_FOLK && c->kind <= K_MER ? c->kind : 1;
    uint32_t h = hashu(c->id * 2654435761u + 17);
    uint32_t skin = kSkin[race], hair = kHair[race], cloth = look->cloth;
    int old = c->age >= 45, child = c->age < 6, bearded, longhair, blink = (frame + (h & 63)) % 90 < 3;
    uint32_t eye = race == K_GRIM ? 0xd8b020 : race == K_ORC ? 0xc04020 : race == K_MER ? 0x102030 : race == K_SYLVAN ? 0x3a9a6a : (h >> 3) % 3 == 0 ? 0x3a6ab0 : 0x5a3a20;
    /* skin and hair vary within a people */
    art_person_colours(c, &skin, &hair);
    bearded = !child && (race == K_STOUT || (race == K_FOLK && (h >> 16) % 3 == 0) || (race == K_GRIM && (h >> 16) % 4 == 0));
    longhair = race == K_SYLVAN || (h >> 18) % 3 == 0;
    if (c->flags & CF_OUTLAW) cloth = 0x5a4632;
    if (c->job == JOB_PRIEST || (c->flags & CF_PROPHET)) cloth = 0xe8e0d0;
    if (c->job == JOB_SCHOLAR) cloth = 0x3a4a8a;
#define PX(x, y, col) do { if ((x) >= 0 && (y) >= 0 && (x) < 32 && (y) < 32) px[(y) * 32 + (x)] = (col); } while (0)
    /* the backdrop: its kingdom's colour, dark, lit from behind */
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++) {
            int d = (x - 16) * (x - 16) + (y - 12) * (y - 12);
            PX(x, y, mixc(sh(look->cloth2, 40), sh(look->cloth, 70), clampi(200 - d / 2, 0, 160)));
        }
    if (look->god && (c->flags & CF_PROPHET))
        for (int y = 0; y < 32; y++)
            for (int x = 0; x < 32; x++) {
                int d = (x - 16) * (x - 16) + (y - 11) * (y - 11);
                if (d < 150 && d > 100) PX(x, y, mixc(px[y * 32 + x], 0xfff0a0, 160));
            }
    /* long hair behind the shoulders */
    if (longhair)
        for (int y = 9; y < 26 - child * 4; y++)
            for (int x = 8; x <= 23; x++)
                if (abs(x - 16) >= 5 && abs(x - 16) <= 7 + (y > 16)) PX(x, y, sh(hair, 85));
    /* shoulders and clothes, with a collar */
    for (int y = 23; y < 32; y++)
        for (int x = 2; x < 30; x++) {
            int sx = abs(x - 16), edge = 13 - (y - 23 < 3 ? 3 - (y - 23) : 0) * 2;
            uint32_t col = cloth;
            if (child && sx > 10) continue;
            if (sx > edge) continue;
            if (x < 16) col = sh(cloth, 112); else col = sh(cloth, 86);
            if (c->armor) {
                uint32_t m = art_material(c->armor - 1);
                col = mixc(col, x < 16 ? sh(m, 115) : sh(m, 85), 200);
                if ((y - 23) % 3 == 0 && sx > 6) col = sh(col, 80);   /* plates */
            }
            if (sx < 3 && y < 26) col = sh(col, 70);                /* the collar */
            PX(x, y, col);
        }
    if ((c->flags & CF_RULER) || (c->flags & CF_HERO)) {
        for (int y = 24; y < 32; y++) { PX(4 + (y - 24) / 3, y, look->cloth2); PX(27 - (y - 24) / 3, y, look->cloth2); }
        PX(16, 26, 0xf0c040);                                     /* a brooch */
    }
    if ((c->job == JOB_PRIEST || (c->flags & CF_PROPHET)) && look->god)
        for (int y = 24; y < 32; y++) { PX(13, y, look->god); PX(19, y, look->god); }
    /* the neck and face: an oval, lit from the left */
    for (int y = 20; y < 25; y++)
        for (int x = 14; x <= 18; x++) PX(x, y, sh(skin, x > 16 ? 80 : 92));
    {
        int top = 6 + child * 3, bot = 22, cx = 16, rw = child ? 5 : race == K_STOUT || race == K_OGRE ? 7 : 6;
        for (int y = top; y <= bot; y++) {
            int dy = y - (top + bot) / 2, half = rw - (dy * dy * rw) / ((bot - top) * (bot - top) / 2 + 1);
            if (y > bot - 3) half -= (y - (bot - 3));
            for (int x = cx - half; x <= cx + half; x++) {
                uint32_t col = skin;
                if (x <= cx - half + 1) col = sh(skin, 92);
                else if (x >= cx + half - 1) col = sh(skin, 78);
                else if (x < cx - 1 && y < top + 6) col = sh(skin, 106);
                PX(x, y, col);
            }
        }
        /* ears; Sylvan ears are long and pointed */
        if (race == K_SYLVAN) {
            PX(cx - rw - 1, 13, skin); PX(cx - rw - 2, 12, skin); PX(cx - rw - 3, 11, sh(skin, 90));
            PX(cx + rw + 1, 13, sh(skin, 85)); PX(cx + rw + 2, 12, sh(skin, 85)); PX(cx + rw + 3, 11, sh(skin, 75));
        } else {
            PX(cx - rw - 1, 14, sh(skin, 90)); PX(cx - rw - 1, 15, sh(skin, 85));
            PX(cx + rw + 1, 14, sh(skin, 80)); PX(cx + rw + 1, 15, sh(skin, 75));
        }
        /* eyes, brows, nose, mouth */
        {
            int ey = top + 7 - child, ex1 = cx - 3, ex2 = cx + 2;
            if (blink) {
                PX(ex1, ey, sh(skin, 60)); PX(ex1 + 1, ey, sh(skin, 60));
                PX(ex2, ey, sh(skin, 60)); PX(ex2 + 1, ey, sh(skin, 60));
            } else {
                PX(ex1, ey, 0xf4f0e8); PX(ex1 + 1, ey, eye);
                PX(ex2, ey, 0xf4f0e8); PX(ex2 + 1, ey, eye);
            }
            PX(ex1, ey - 2, sh(hair, 80)); PX(ex1 + 1, ey - 2, sh(hair, 80));
            PX(ex2, ey - 2, sh(hair, 80)); PX(ex2 + 1, ey - 2, sh(hair, 80));
            if (c->traits & TR_MAD) { PX(ex1 + 1, ey, 0xc020e0); PX(ex2 + 1, ey, 0xc020e0); }
            PX(cx, ey + 2, sh(skin, 80)); PX(cx, ey + 3, sh(skin, 72)); PX(cx - 1, ey + 3, sh(skin, 95));
            {
                int my = ey + 5, happy = c->mood > 60, sad = c->mood < 30;
                PX(cx - 1, my, 0x8a3a30); PX(cx, my, 0x8a3a30); PX(cx + 1, my, 0x8a3a30);
                if (happy) { PX(cx - 2, my - 1, 0x8a3a30); PX(cx + 2, my - 1, 0x8a3a30); }
                if (sad) { PX(cx - 2, my + 1, 0x8a3a30); PX(cx + 2, my + 1, 0x8a3a30); }
            }
            if (old) {                                           /* lines of age */
                PX(ex1 - 1, ey + 1, sh(skin, 80)); PX(ex2 + 2, ey + 1, sh(skin, 75));
                PX(cx - 3, ey + 4, sh(skin, 85)); PX(cx + 3, ey + 4, sh(skin, 80));
            }
            if (race == K_GRIM) { PX(cx - 2, ey + 6, 0xf0f0e0); PX(cx + 2, ey + 6, 0xf0f0e0); PX(cx - 2, ey + 5, 0xf0f0e0); PX(cx + 2, ey + 5, 0xf0f0e0); }
            if (race == K_ORC || race == K_OGRE) {
                for (int d = -3; d <= 3; d += 6)
                    for (int y = ey + 3; y <= ey + 6; y++) PX(cx + d, y, 0xf4eede);
                for (int x = cx - 5; x <= cx + 5; x++) if (x != cx) PX(x, ey - 2, sh(skin, 72));      /* a heavy brow */
            }
            if (race == K_SKY)
                for (int k = 0; k < 6; k++) { PX(cx - 5 + k, top - 1 - k / 2, 0xffffff); PX(cx + k, top - 2 - k / 2, 0x90b8ea); PX(cx + 5 + k / 2, top + k, 0xe8f0fc); }
            if (race == K_MER) {
                for (int k = 0; k < 6; k++) { PX(cx - 3 + k, top - 1 - (k > 1 && k < 5) * 2, 0x6ae0cc); PX(cx - 3 + k, top - 2 - (k > 1 && k < 5) * 2, 0x3aa8a8); }
                for (int d = 0; d < 4; d++) { PX(cx - rw - 1 - d / 2, ey - 1 + d, 0x6ae0cc); PX(cx + rw + 1 + d / 2, ey - 1 + d, 0x6ae0cc); }
                PX(cx - 3, ey + 3, 0xa0f0e0); PX(cx + 3, ey + 4, 0xa0f0e0);
            }
            if (c->strain) { PX(cx - 4, ey + 3, 0x80b040); PX(cx + 3, ey + 2, 0x80b040); }
            if (c->kills > 3) { PX(cx + 3, ey - 1, 0xa04030); PX(cx + 4, ey, 0xa04030); PX(cx + 3, ey + 1, 0xa04030); }   /* a scar */
            /* a beard */
            if (bearded)
                for (int y = ey + 3; y <= bot + (race == K_STOUT ? 5 : 2); y++)
                    for (int x = cx - rw + 1; x <= cx + rw - 1; x++) {
                        int inner = y < ey + 6 && abs(x - cx) < 2;
                        if (y == ey + 5 && abs(x - cx) <= 1) continue;
                        if (inner) continue;
                        if (y > bot && abs(x - cx) > rw - (y - bot) * 2) continue;
                        PX(x, y, (x + y) & 1 ? hair : sh(hair, 85));
                    }
        }
        /* hair on top */
        if (race != K_OGRE && race != K_MER && race != K_SKY && !(old && (h >> 20) % 3 == 0 && race != K_SYLVAN))
            for (int y = top - 1; y < top + 4; y++)
                for (int x = cx - rw - 1; x <= cx + rw + 1; x++) {
                    int dy = y - top;
                    if (dy >= 2 && abs(x - cx) < rw - 1) continue;
                    if (dy == 3 && abs(x - cx) < rw) continue;
                    PX(x, y, (x + y) & 1 ? hair : sh(hair, 110));
                }
        if (race == K_GRIM)
            for (int y = top - 4; y < top; y++) { PX(cx, y, hair); PX(cx - 1, y + 1, hair); PX(cx + 1, y + 1, hair); }
        /* what it wears on its head */
        if (c->flags & CF_RULER) {
            for (int x = cx - 5; x <= cx + 5; x++) { PX(x, top - 1, 0xe8b830); PX(x, top - 2, 0xd8a020); }
            for (int x = cx - 5; x <= cx + 5; x += 5) { PX(x, top - 3, 0xffd848); PX(x, top - 4, 0xffd848); }
            PX(cx, top - 2, 0xd02030); PX(cx - 3, top - 2, 0x3060d0); PX(cx + 3, top - 2, 0x30a050);
        } else if (c->armor) {
            uint32_t m = art_material(c->armor - 1);
            for (int y = top - 3; y < top + 4; y++)
                for (int x = cx - rw - 1; x <= cx + rw + 1; x++) {
                    int dy = y - top + 3, half = dy < 3 ? 3 + dy * 2 : rw + 1;
                    if (abs(x - cx) > half) continue;
                    PX(x, y, x < cx ? sh(m, 118) : sh(m, 82));
                }
            PX(cx, top + 4, sh(m, 70)); PX(cx, top + 5, sh(m, 70));   /* the nasal */
            if (c->flags & CF_CAPTAIN)
                for (int y = top - 7; y < top - 2; y++) PX(cx + (top - 3 - y) / 2, y, 0xd03020);
        } else if (c->flags & CF_OUTLAW || c->job == JOB_HUNTER) {
            uint32_t hood = sh(cloth, 75);
            for (int y = top - 2; y <= bot - 2; y++)
                for (int x = cx - rw - 2; x <= cx + rw + 2; x++) {
                    int inside = y > top + 1 && abs(x - cx) <= rw - 1;
                    if (!inside && abs(x - cx) <= rw + 2 - (y < top ? (top - y) * 2 : 0)) PX(x, y, hood);
                }
            if (c->flags & CF_OUTLAW)
                for (int x = cx - rw + 1; x <= cx + rw - 1; x++) PX(x, top + 10, 0x2a2420);
        } else if (c->job == JOB_FARMER) {
            for (int x = cx - rw - 4; x <= cx + rw + 4; x++) PX(x, top + 1, 0xd8b850);
            for (int y = top - 3; y <= top; y++)
                for (int x = cx - rw + 1; x <= cx + rw - 1; x++) PX(x, y, (x + y) & 1 ? 0xe8c860 : 0xc8a840);
        } else if (c->job == JOB_MINER) {
            for (int y = top - 2; y <= top + 1; y++)
                for (int x = cx - rw - 1; x <= cx + rw + 1; x++) PX(x, y, 0x8a6a30);
            PX(cx, top - 1, 0xfff0a0); PX(cx + 1, top - 1, 0xffe080);
        } else if (c->flags & CF_PROPHET) {
            for (int x = cx - rw; x <= cx + rw; x++) PX(x, top, 0xffe080);
        }
    }
#undef PX
}
