/*
 * Grace & Dread: how a town is laid out (simint.h).
 *
 * Every town is built to a plan, which follows from its people and from
 * where it lies, so that nothing of it needs to be stored:
 *
 *   - a square before the hall, with the well and the monument on it, and
 *     the market, the tavern, the temple and the library round it;
 *   - streets, and lots along them: a house stands behind its street and
 *     its door opens onto it. The Folk build along straight streets, the
 *     Stoutkin in close blocks, the Grimlings along crooked lanes and the
 *     Skyborn in terraces between two avenues; Sylvans, Orcs, Ogres and
 *     Merfolk live in rings round their fire;
 *   - a workshop quarter on one side: smithy, granary, barracks;
 *   - fields in strips on the side with the best land, with the mill and
 *     the barn among them;
 *   - a path from every door to the square, by way of the streets there
 *     are, and over a river by a bridge.
 *
 * Where the land does not allow it (a coast, a narrow valley), a building
 * goes beside a road, and only then wherever there is room.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "simint.h"

#include <string.h>

#define PR 13                     /* a plan reaches this many tiles from the middle */
#define PN (2 * PR + 1)
#define BIG (1 << 28)

enum { PL_STREETS, PL_BLOCKS, PL_LANES, PL_TERRACES, PL_RINGS, PL_WIDE_RINGS, PL_STYLES };
enum { LT_NONE, LT_LOT, LT_GARDEN, LT_STREET, LT_SQUARE };       /* GARDEN: a lot left green for as long as it can be */
#define VARIANTS 8

static const uint8_t kStyle[FW_RACES] = { PL_STREETS, PL_STREETS, PL_RINGS, PL_BLOCKS, PL_LANES, PL_RINGS, PL_WIDE_RINGS, PL_TERRACES, PL_RINGS };

/* sines, 32 to the turn, 256 is one */
static const int16_t kSin[32] = { 0, 50, 98, 142, 181, 213, 237, 251, 256, 251, 237, 213, 181, 142, 98, 50,
                                  0, -50, -98, -142, -181, -213, -237, -251, -256, -251, -237, -213, -181, -142, -98, -50 };

typedef struct {
    uint8_t made, at[PN * PN];
} Plan;

static Plan gPlan[PL_STYLES][VARIANTS];
#define AT(p, dx, dy) ((p)->at[((dy) + PR) * PN + (dx) + PR])

static int sin256(int a) /* a: 1024 to the turn */
{
    int i = a >> 5 & 31, f = a & 31;
    return kSin[i] + (kSin[(i + 1) & 31] - kSin[i]) * f / 32;
}

static void lot(Plan *p, int dx, int dy, int garden)
{
    if (dx < -PR + 2 || dx > PR - 2 || dy < -PR + 2 || dy > PR - 2 || AT(p, dx, dy) != LT_NONE || AT(p, dx - 1, dy) == LT_STREET ||
        AT(p, dx + 1, dy) == LT_STREET || room_clash(dx, dy, BL_HOUSE, 0, 0, BL_KEEP))
        return;
    for (int y = -4; y <= 4; y++)
        for (int x = -4; x <= 4; x++)
            if (dx + x >= -PR && dx + x <= PR && dy + y >= -PR && dy + y <= PR && (AT(p, dx + x, dy + y) == LT_LOT || AT(p, dx + x, dy + y) == LT_GARDEN) &&
                room_clash(dx, dy, BL_HOUSE, dx + x, dy + y, BL_HOUSE))
                return;
    AT(p, dx, dy) = garden ? LT_GARDEN : LT_LOT;
}

static void street(Plan *p, int dx, int dy)
{
    /* never under the hall */
    if (dx < -PR || dx > PR || dy < -PR || dy > PR || (iabs(dx) <= 2 && dy <= 0 && dy >= -2) || AT(p, dx, dy) == LT_SQUARE)
        return;
    AT(p, dx, dy) = LT_STREET;
}

static const Plan *plan_of(const FwVillage *V)
{
    int style = kStyle[V->race % FW_RACES], k = (int)(fw_mix((uint64_t)(uint16_t)V->cx << 16 | (uint16_t)V->cy) % VARIANTS);
    Plan *p = &gPlan[style][k];
    if (p->made)
        return p;
    memset(p, 0, sizeof *p);
    for (int y = 1; y <= 3; y++)
        for (int x = -4; x <= 4; x++) AT(p, x, y) = LT_SQUARE;
    if (style == PL_RINGS || style == PL_WIDE_RINGS) {
        int step = style == PL_RINGS ? 4 : 5, turn = k * 37;
        /* the lanes first, then the houses outside each */
        for (int R = 4; R <= PR; R += step)
            for (int a = 0; a < 1024; a += 4) street(p, (sin256(a + 256) * R * 5 / 4 + (1 << 14)) / 256 - 64, 1 + (sin256(a) * R + (1 << 14)) / 256 - 64);
        for (int y = 4; y <= PR; y++) street(p, 0, y);
        for (int R = 4; R <= PR; R += step) {
            int n = R * 5 / 2;
            for (int j = 0; j < n * 4; j++) {
                int a = 256 + turn / 8 + j * 1024 / (n * 4), s = sin256(a), c = sin256(a + 256), out = R + 2;
                int x = (c * out * 5 / 4 + (1 << 14)) / 256 - 64, y = 1 + (s * out + (1 << 14)) / 256 - 64;
                lot(p, x, s > 90 ? y + 1 : y, (int)(fw_mix((uint64_t)(k * 977 + R * 31 + j)) % (style == PL_WIDE_RINGS ? 5 : 9)) == 0);
            }
        }
    } else {
        int step = style == PL_BLOCKS ? 3 : 4, av = style == PL_TERRACES ? 7 : 0;
        for (int row = -4; row <= 4; row++) {
            int y0 = 2 + row * step;
            for (int x = -PR; x <= PR; x++) {
                int bend = style == PL_LANES ? (int)(fw_mix((uint64_t)(k * 64 + row * 8 + 999 + (x + PR) / 6)) & 1) : 0;
                int next = style == PL_LANES ? (int)(fw_mix((uint64_t)(k * 64 + row * 8 + 999 + (x + PR + 1) / 6)) & 1) : 0;
                if (row == 0 && iabs(x) <= 6) bend = next = 0;
                street(p, x, y0 + bend);
                if (bend != next) street(p, x, y0 + next);
            }
        }
        for (int y = -PR; y <= PR; y++) {
            if (av) street(p, av, y), street(p, -av, y);
            else street(p, 0, y);
        }
        for (int row = -4; row <= 4; row++)
            for (int side = -1; side <= 1; side += 2) {
                /* a row's lots start one tile in or not, so that no lattice shows */
                int shift = style == PL_BLOCKS ? 0 : (int)(fw_mix((uint64_t)(k * 512 + row * 16 + side + 77)) & 1);
                for (int x = (av ? 0 : 2) + shift; x <= PR - 2; x++) {
                    int dx = x * side, dy;
                    /* behind the street wherever it runs here */
                    for (dy = 2 + row * step - 1; dy <= 2 + row * step; dy++)
                        if (dy + 1 <= PR && dy + 1 >= -PR && (AT(p, dx, dy + 1) == LT_STREET || (row == 0 && iabs(dx) > 4))) break;
                    if (dy > 2 + row * step) continue;
                    lot(p, dx, dy, style != PL_BLOCKS && fw_mix((uint64_t)(k * 4096 + (row + 5) * 64 + dx + 20)) % 10 == 0);
                }
            }
    }
    p->made = 1;
    return p;
}

/* ---------------------------------------------------------------- the land */

/* which side of the town works, and which side is ploughed: 0 east, 1 west,
   2 south, 3 north */
static const int8_t kSide[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };

static int side_of(int dx, int dy)
{
    return iabs(dx) >= iabs(dy) ? (dx > 0 ? 0 : 1) : dy > 0 ? 2 : 3;
}

static void sides(const FwWorld *w, const FwVillage *V, int v, int *farm, int *works)
{
    int good[4] = { 0 }, dry[4] = { 0 };
    for (int dy = -PR; dy <= PR; dy++)
        for (int dx = -PR; dx <= PR; dx++) {
            const FwTile *t;
            int s = side_of(dx, dy), d = iabs(dx) > iabs(dy) ? iabs(dx) : iabs(dy);
            if (d < 7 || !fw_in(w, V->cx + dx, V->cy + dy))
                continue;
            t = fw_ctile(w, V->cx + dx, V->cy + dy);
            if (t->village != v + 1) continue;
            good[s] += t->terrain == T_FARM ? 8 : t->terrain == T_GRASS;
            dry[s] += !is_water(t->terrain) && t->terrain != T_MOUNTAIN && t->terrain != T_LAVA;
        }
    *farm = 0;
    for (int s = 1; s < 4; s++)
        if (good[s] > good[*farm]) *farm = s;
    *works = *farm ^ 1;                              /* across the town from the fields */
    if (dry[*works] < 40) *works = *farm < 2 ? 2 : 0;
}

/* the terrace a tile lies on, near enough to how the picture cuts the land
   into steps (land_level in render.c), in whole numbers */
static int step_at(const FwWorld *w, int x, int y)
{
    static const int8_t k5[5] = { 1, 3, 4, 3, 1 };
    int sum = 0, n = 0;
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++)
            if (fw_in(w, x + dx, y + dy)) sum += k5[dy + 2] * k5[dx + 2] * fw_ctile(w, x + dx, y + dy)->height, n += k5[dy + 2] * k5[dx + 2];
    sum /= n;
    return sum < 116 ? 1 : 2 + (sum - 116) / 17 + (sum >= 150);
}

/* how many steps of the land run through where a building would stand */
static int steps_under(const FwWorld *w, int x, int y)
{
    int lo = 99, hi = 0;
    for (int dy = -2; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (fw_in(w, x + dx, y + dy)) {
                int l = step_at(w, x + dx, y + dy);
                if (l < lo) lo = l;
                if (l > hi) hi = l;
            }
    return hi - lo;
}

/* a path from (x, y) to the town's square: along the streets there are,
   then along those planned, round every building; rivers are bridged. It
   keeps to its terrace for as long as it can, and climbs where others do */
void plan_path(FwWorld *w, int v, int x, int y)
{
    enum { N = 31, M = 15 };
    const FwVillage *V = &w->vil[v];
    const Plan *p = plan_of(V);
    int cost[N * N], dist[N * N], from[N * N], q[N * N], head = 0, tail = 0, n = 0, goal, at, diag = kStyle[V->race % FW_RACES] >= PL_RINGS;
    uint8_t in[N * N];
    int8_t step[N * N];
    x -= V->cx, y -= V->cy;
    if (x < -M || x > M || y < -M || y > M)
        return;
    for (int dy = -M; dy <= M; dy++)
        for (int dx = -M; dx <= M; dx++) {
            int i = (dy + M) * N + dx + M, c = 7, pt = iabs(dx) <= PR && iabs(dy) <= PR ? AT(p, dx, dy) : LT_NONE;
            const FwTile *t;
            dist[i] = BIG, from[i] = -1, in[i] = 0, cost[i] = 0, step[i] = 0;
            if (!fw_in(w, V->cx + dx, V->cy + dy))
                continue;
            t = fw_ctile(w, V->cx + dx, V->cy + dy);
            if (is_water(t->terrain) || t->terrain == T_LAVA || t->terrain == T_MOUNTAIN || t->terrain == T_ICE ||
                (t->building && !(t->flags & TF_ROAD) && !FW_IS_RUBBLE(t->building)))
                continue;
            if (pt == LT_STREET || pt == LT_SQUARE) c = 3;
            else if (pt == LT_LOT || pt == LT_GARDEN) c = 11;
            if (t->terrain == T_FOREST) c += 2;
            if (t->terrain == T_FARM) c += 6;
            if (t->flags & TF_RIVER) c += 12;
            if (t->flags & TF_ROAD) c = 1;
            else if (under_building(w, V->cx + dx, V->cy + dy)) c += 14;
            cost[i] = c, step[i] = (int8_t)step_at(w, V->cx + dx, V->cy + dy);
        }
    for (int i = 0; i < FW_MAX_WARDS; i++) {
        const FwWard *W = &w->pan.ward[i];
        if (W->alive && iabs(W->x - V->cx) <= M && iabs(W->y - V->cy) <= M) cost[(W->y - V->cy + M) * N + W->x - V->cx + M] = 0;
    }
    goal = (1 + M) * N + M;
    at = (y + M) * N + x + M;
    if (!cost[at] || !cost[goal])
        return;
    dist[at] = cost[at];
    q[tail++] = at, n = 1, in[at] = 1;
    while (n) {
        int i = q[head], ix = i % N, iy = i / N;
        head = (head + 1) % (N * N), n--, in[i] = 0;
        for (int d = 0; d < (diag ? 8 : 4); d++) {
            static const int8_t kx[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, ky[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
            int nx = ix + kx[d], ny = iy + ky[d], j = ny * N + nx, c;
            if (nx < 0 || ny < 0 || nx >= N || ny >= N || !cost[j])
                continue;
            c = dist[i] + (d < 4 ? cost[j] * 2 : cost[j] * 3);
            if (cost[i] != 1 || cost[j] != 1) c += iabs(step[i] - step[j]) * (d < 4 ? 14 : 22);      /* steps there are cost nothing */
            if (c >= dist[j])
                continue;
            dist[j] = c, from[j] = i;
            if (!in[j]) q[tail] = j, tail = (tail + 1) % (N * N), n++, in[j] = 1;
        }
    }
    if (dist[goal] >= BIG)
        return;
    for (int i = goal; i >= 0; i = i == at ? -1 : from[i]) {
        FwTile *t = fw_tile(w, V->cx + i % N - M, V->cy + i / N - M);
        t->flags |= TF_ROAD;
        if (t->terrain == T_FOREST || t->terrain == T_FARM) t->terrain = T_GRASS;
        if (t->building == BL_RUIN) t->building = BL_NONE;
    }
    /* a street that goes on beyond a river crosses it */
    for (int dy = -M; dy <= M; dy++)
        for (int dx = -M; dx <= M; dx++) {
            int tx = V->cx + dx, ty = V->cy + dy;
            FwTile *t;
            if (!fw_in(w, tx - 1, ty - 1) || !fw_in(w, tx + 1, ty + 1)) continue;
            t = fw_tile(w, tx, ty);
            if ((t->flags & (TF_RIVER | TF_ROAD)) != TF_RIVER || t->building) continue;
            if (((fw_ctile(w, tx - 1, ty)->flags & fw_ctile(w, tx + 1, ty)->flags) | (fw_ctile(w, tx, ty - 1)->flags & fw_ctile(w, tx, ty + 1)->flags)) & TF_ROAD) t->flags |= TF_ROAD;
        }
}

/* one more flagstone on the square of a town with a hall. 1: laid */
int plan_square(FwWorld *w, int v)
{
    const FwVillage *V = &w->vil[v];
    int wide = V->houses >= 24 ? 4 : 3;
    for (int k = 0; k < 3 * (2 * wide + 1); k++) {
        int dx = (k / 3 + 1) / 2 * (k / 3 & 1 ? 1 : -1), dy = 1 + k % 3;
        FwTile *t;
        if (!fw_in(w, V->cx + dx, V->cy + dy))
            continue;
        t = fw_tile(w, V->cx + dx, V->cy + dy);
        if ((t->flags & (TF_ROAD | TF_RIVER)) || is_water(t->terrain) || t->terrain == T_LAVA || t->terrain == T_MOUNTAIN || t->terrain == T_SNOW ||
            (t->building && t->building != BL_WELL && t->building != BL_MONUMENT))
            continue;
        t->flags |= TF_ROAD;
        t->height = fw_ctile(w, V->cx, V->cy)->height;             /* the square is level */
        if (t->terrain == T_FOREST || t->terrain == T_FARM) t->terrain = T_GRASS;
        return 1;
    }
    return 0;
}

/* ----------------------------------------------------------- the buildings */

/* the best free place in a town for a building, or NULL */
FwTile *site(FwWorld *w, int v, uint32_t r, int b, int (*ok)(const FwWorld *, int, int), int *ox, int *oy)
{
    const FwVillage *V = &w->vil[v];
    const Plan *p = plan_of(V);
    int home = b == BL_HUT, rad = home ? clampi(6 + V->houses / 3, 6, 11) : 11, best = BIG, bx = 0, by = 0, farm, works, px = 0, py = 2, away = 0;
    int stands = b == BL_TOWER || b == BL_WONDER || b == BL_ARENA || ok != NULL;        /* these need no street */
    if (ok) rad = PR;
    sides(w, V, v, &farm, &works);
    switch (b) {
    case BL_SMITHY: case BL_GRANARY: case BL_BARRACKS: px = kSide[works][0] * 8, py = 1 + kSide[works][1] * 8; break;
    case BL_MILL: case BL_BARN: px = kSide[farm][0] * 9, py = 1 + kSide[farm][1] * 9; break;
    case BL_ARENA: px = kSide[works ^ 1][0] * 8, py = 1 + kSide[works ^ 1][1] * 8; break;
    case BL_FISHERY: case BL_LIGHTHOUSE:
        for (int dy = -PR; dy <= PR; dy++)
            for (int dx = -PR; dx <= PR; dx++)
                if (fw_in(w, V->cx + dx, V->cy + dy) && fw_ctile(w, V->cx + dx, V->cy + dy)->building == BL_DOCK) px = dx, py = dy;
        break;
    case BL_TOWER: away = 1; break;
    }
    for (int dy = -rad; dy <= rad; dy++)
        for (int dx = -rad; dx <= rad; dx++) {
            int x = V->cx + dx, y = V->cy + dy, pt = AT(p, dx, dy), s, near = 0, d = iabs(dx) > iabs(dy - 1) ? iabs(dx) : iabs(dy - 1);
            const FwTile *t;
            if (!fw_in(w, x, y) || (!dx && !dy))
                continue;
            t = fw_ctile(w, x, y);
            if (t->village != v + 1 || (t->building && !FW_IS_RUBBLE(t->building)) || t->fire || (t->flags & TF_RIVER) || !ground_for(w, x, y, V->race) ||
                (ok && !ok(w, x, y)))
                continue;
            /* the Merfolk live in the water, but a mill or a barn wants dry ground */
            if (is_water(t->terrain) && !home && b != BL_SHRINE && b != BL_TEMPLE && b != BL_CATHEDRAL && b != BL_MONUMENT)
                continue;
            if ((b == BL_WELL || b == BL_MONUMENT) && dy == 2 && dx == (b == BL_WELL ? -3 : 3)) {
                s = -100;                            /* their own places on the square */
            } else if (pt == LT_SQUARE || (t->flags & TF_ROAD) || room_clash(x, y, b, V->cx, V->cy, BL_KEEP)) {
                continue;
            } else {
                s = away ? iabs(iabs(dx) - 10) * 6 + iabs(iabs(dy) - 10) * 6 : (iabs(dx - px) + iabs(dy - py)) * 4 + (iabs(dx - px) > iabs(dy - py) ? iabs(dx - px) : iabs(dy - py)) * 2;
                s += (int)(fw_mix(r + (uint32_t)(dy * PN + dx)) & 3) + (t->terrain == T_FARM ? 10 : 0) + (t->terrain == T_FOREST ? 3 : 0);
                if (!stands) {
                    int door = fw_in(w, x, y + 1) && (fw_ctile(w, x, y + 1)->flags & TF_ROAD);
                    if (b == BL_GARDEN) s += pt == LT_GARDEN ? -30 : 40;
                    else if (pt == LT_GARDEN) s += home ? 60 : 10;
                    else if (pt == LT_STREET) s += 150;
                    else if (pt != LT_LOT) s += door ? 70 : 130;
                } else if (pt == LT_STREET) {
                    s += 30;
                }
                if (home) {
                    if (pt == LT_LOT && iabs(dx) + iabs(dy - 2) <= 7) s += 34;            /* kept for the market, the tavern and the temple */
                    if (d > 7 && side_of(dx, dy) == farm) s += 40;
                    if (d > 5 && side_of(dx, dy) == works) s += 12;
                }
            }
            if (s >= best || !site_free(w, x, y, b))
                continue;
            /* on one terrace, not across the face between two */
            s += steps_under(w, x, y) * (stands ? 12 : 26);
            if (s >= best)
                continue;
            /* never two of a kind side by side, homes apart */
            if (!home)
                for (int ny = -7; ny <= 7 && !near; ny++)
                    for (int nx = -7; nx <= 7 && !near; nx++)
                        near = fw_in(w, x + nx, y + ny) && fw_ctile(w, x + nx, y + ny)->building == b;
            if (near)
                continue;
            best = s, bx = x, by = y;
        }
    if (best == BIG)
        return NULL;
    if (ox) *ox = bx;
    if (oy) *oy = by;
    return fw_tile(w, bx, by);
}

/* the next stone of a town's wall, or NULL. A side of the wall is begun only
   where the whole of it can stand (rivers and cliffs leave gaps), and is
   built from one end to the other, so that no stubs are left. Where a road
   goes through there is a gate; the corners are towers */
#define WR 12

static FwTile *on_wall(const FwWorld *w, const FwVillage *V, int s, int a, int *x, int *y)
{
    *x = V->cx + (s < 2 ? a : s == 2 ? -WR : WR), *y = V->cy + (s == 0 ? -WR : s == 1 ? WR : a);
    return fw_in(w, *x, *y) ? fw_tile((FwWorld *)w, *x, *y) : NULL;
}

static int is_wall(int b) { return b == BL_WALL || b == BL_GATE || b == BL_TOWER; }

FwTile *plan_wall(FwWorld *w, int v, int *what)
{
    const FwVillage *V = &w->vil[v];
    for (int s = 0; s < 4; s++) {
        FwTile *next = NULL;
        int gaps = 0, bad = 0, x, y, kind = BL_WALL, gate = 0;
        for (int a = -WR; a <= WR && !bad; a++) {
            FwTile *t = on_wall(w, V, s, a, &x, &y);
            if (!t || t->village != v + 1) {
                bad = 1;
                break;
            }
            if (is_wall(t->building)) {
                gate |= t->building == BL_GATE;
                continue;
            }
            if ((t->flags & TF_ROAD) && !(t->flags & TF_RIVER) && s < 2 && iabs(a) < WR - 1 && !gate && !t->building) {
                gate = 1;
                if (!next) next = t, kind = BL_GATE;
                continue;
            }
            if ((t->flags & (TF_ROAD | TF_RIVER)) || is_water(t->terrain) || t->terrain == T_MOUNTAIN || (t->building && !FW_IS_RUBBLE(t->building)) ||
                !ground_for(w, x, y, V->race) || !site_free(w, x, y, BL_WALL)) bad = ++gaps > 7;
            else if (!next) next = t, kind = iabs(a) == WR ? BL_TOWER : BL_WALL;
        }
        if (!bad && next) {
            *what = kind;
            return next;
        }
    }
    return NULL;
}

/* a moat before a finished wall, for a capital with a river or the sea at
   hand: one more tile of it. The roads cross it on bridges */
int plan_moat(FwWorld *w, int v)
{
    const FwVillage *V = &w->vil[v];
    int wet = 0, stones = 0, x, y;
    for (int s = 0; s < 4; s++)
        for (int a = -WR; a <= WR; a++) {
            const FwTile *t = on_wall(w, V, s, a, &x, &y);
            if (t) stones += is_wall(t->building), wet |= is_water(t->terrain) || (t->flags & TF_RIVER);
        }
    if (stones < 60 || !wet)
        return 0;
    for (int s = 0; s < 4; s++)
        for (int a = -WR - 1; a <= WR + 1; a++) {
            FwTile *t;
            x = V->cx + (s < 2 ? a : s == 2 ? -WR - 1 : WR + 1), y = V->cy + (s == 0 ? -WR - 1 : s == 1 ? WR + 1 : a);
            if (!fw_in(w, x, y))
                continue;
            t = fw_tile(w, x, y);
            if (t->village != v + 1 || t->building || (t->flags & TF_RIVER) || is_water(t->terrain) || t->terrain == T_MOUNTAIN || t->terrain == T_LAVA)
                continue;
            t->flags |= TF_RIVER;
            if (t->terrain == T_FOREST || t->terrain == T_FARM) t->terrain = T_GRASS;
            return 1;
        }
    return 0;
}

/* fields are strips four tiles long and three deep, a green balk between */
int plan_strip(const FwVillage *V, int x, int y)
{
    int dx = x - V->cx + 100, dy = y - V->cy + 100;
    return dx % 5 && dy % 4;
}

/* a new field: beside the ones there are, clear of every roof and road */
FwTile *field_site(FwWorld *w, int v, uint32_t r)
{
    const FwVillage *V = &w->vil[v];
    const Plan *p = plan_of(V);
    int best = -1000, farm, works;
    FwTile *f = NULL;
    sides(w, V, v, &farm, &works);
    for (int dy = -PR - 4; dy <= PR + 4; dy++)
        for (int dx = -PR - 4; dx <= PR + 4; dx++) {
            int x = V->cx + dx, y = V->cy + dy, d = iabs(dx) > iabs(dy) ? iabs(dx) : iabs(dy), pt = d <= PR ? AT(p, dx, dy) : LT_NONE, s;
            const FwTile *t;
            if (d < 5 || d == WR || d == WR + 1 || !fw_in(w, x, y) || !plan_strip(V, x, y))
                continue;
            t = fw_ctile(w, x, y);
            if (t->village != v + 1 || t->terrain != T_GRASS || t->building || t->fire || (t->flags & (TF_ROAD | TF_RIVER)))
                continue;
            s = (int)(fw_mix(r + (uint32_t)(dy * PN + dx)) & 1) - iabs(d - (V->houses >= 20 ? 15 : 9)) * 2;
            if (side_of(dx, dy) == farm) s += 14;
            else if (side_of(dx, dy) == works) s -= 10;
            if (d < 9 && pt != LT_NONE) s -= 6;
            /* a strip is worth ploughing when most of it can be */
            if (s > best - 24) {
                int fx0 = x - (x - V->cx + 100) % 5 + 1, fy0 = y - (y - V->cy + 100) % 4 + 1, can = 0;
                for (int j = 0; j < 12; j++)
                    if (fw_in(w, fx0 + j % 4, fy0 + j / 4)) {
                        const FwTile *o = fw_ctile(w, fx0 + j % 4, fy0 + j / 4);
                        can += o->village == v + 1 && (o->terrain == T_GRASS || o->terrain == T_FARM) && !o->building && !(o->flags & (TF_ROAD | TF_RIVER)) &&
                               !under_building(w, fx0 + j % 4, fy0 + j / 4);
                    }
                s += can >= 11 ? 6 : can >= 8 ? 0 : -24;
            }
            for (int ny = -1; ny <= 1; ny++)
                for (int nx = -1; nx <= 1; nx++)
                    if ((nx || ny) && fw_in(w, x + nx, y + ny) && fw_ctile(w, x + nx, y + ny)->terrain == T_FARM) s += nx && ny ? 2 : 5;
            if (s > best && !under_building(w, x, y)) best = s, f = fw_tile(w, x, y);
        }
    return f;
}
