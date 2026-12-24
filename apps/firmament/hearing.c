/*
 * What is heard of a world. Things that happen are heard from where they
 * happen: louder near the middle of the view, from the side they are on, and
 * small things only from close by. News that everyone gets is heard from
 * anywhere. Between them the view is listened to: a smithy at work, a sheep,
 * somebody chopping; and the background follows what lies in view (woods,
 * water, towns, wind on the heights and in the cold), by day and by night.
 *
 * Nothing here belongs to the rules; two players hear different things.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "hearing.h"
#include "pantheon.h"
#include "sounds.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* how loud something at a place is (0 to 230), and from which side */
static int loud(const FwView *v, int x, int y, int *pan)
{
    int cx = v->cam_x + v->w / v->zoom / 2, cy = v->cam_y + v->h / v->zoom / 2;
    int rx = v->w / v->zoom / 2 + 1, ry = v->h / v->zoom / 2 + 1;
    int px = (x - cx) * 100 / rx, dx = abs(px), dy = abs(y - cy) * 100 / ry, d = dx > dy ? dx : dy;
    *pan = px < -100 ? -85 : px > 100 ? 85 : px * 85 / 100;
    return d <= 100 ? 230 - d / 2 : d < 260 ? 180 - (d - 100) : 0;
}

/* small sounds carry less the higher one is, and only so many at once */
static double gSmall;

static void small(const FwView *v, int which, int x, int y, int share, double t)
{
    int pan, l = loud(v, x, y, &pan);
    if (v->zoom < 6 || t < gSmall || l < 100) return;
    l = l * share / 100 * (v->zoom >= 24 ? 100 : v->zoom >= 12 ? 78 : 50) / 100;
    sound_play(which, l, pan, t);
    gSmall = t + 0.16;
}

static void happens(const FwView *v, const FwFx *f, double t)
{
    int pan = 0, l = f->x >= 0 ? loud(v, f->x, f->y, &pan) : 0;
    switch (f->type) {
    case FX_BOOM: case FX_QUAKE: sound_play(SN_BOOM, f->size < 3 ? l * 2 / 3 : l, pan, t); break;
    case FX_SUNFALL: sound_play(SN_BOOM, 230, pan, t); break;
    case FX_BOLT: sound_play(SN_THUNDER, l, pan, t); break;
    case FX_SPLASH: if (f->size >= 5) sound_play(SN_WAVE, l, pan, t); else small(v, SN_SPLASH, f->x, f->y, 90, t); break;
    case FX_HEAL: case FX_FAITH: if (f->size >= 2) sound_play(SN_KIND, l * 3 / 4, pan, t); break;
    case FX_MAGIC: case FX_BEAM: if (f->size >= 2) sound_play(SN_MAGIC, l * 3 / 4, pan, t); break;
    case FX_EVOLVE: sound_play(SN_EVOLVE, l * 3 / 4, pan, t); break;
    case FX_BREATH: sound_play(SN_ROAR, l, pan, t); break;
    case FX_CLASH: case FX_BLOW: small(v, rand() % 3 ? SN_BLADE : SN_HIT, f->x, f->y, 80, t); break;
    case FX_FALL: small(v, FW_IS_PERSON(f->size) ? SN_FALL : SN_BEASTFALL, f->x, f->y, FW_IS_ANIMAL(f->size) ? 0 : 85, t); break;
    case FX_PRAYER: small(v, SN_PRAYER, f->x, f->y, 90, t); break;
    case FX_BUILD: small(v, SN_HAMMER, f->x, f->y, 90, t); break;
    }
}

void hear_tick(const FwWorld *w, const FwView *v, double t)
{
    static uint32_t heard;
    for (int i = 0; i < w->nfx; i++) happens(v, &w->fx[i], t);
    if (heard > w->nchron || w->nchron - heard > 40) heard = w->nchron;      /* another world */
    for (; heard < w->nchron; heard++) {
        const FwEvent *e = &w->chron[heard % FW_CHRONICLE];
        int pan = 0, near = e->x > 0 || e->y > 0 ? loud(v, e->x, e->y, &pan) : 150, far = near < 110 ? 110 : near;
        switch (e->type) {
        case EV_RIFT: sound_play(SN_RIFT, far, pan, t); break;
        case EV_OMEN: sound_play(SN_OMEN, far, pan, t); break;
        case EV_RIFT_SEALED: sound_play(SN_SEALED, far, pan, t); break;
        case EV_RIFT_SHUT: case EV_NIGHT_END: sound_play(SN_DAWN, 200, 0, t); break;
        case EV_NIGHTFALL: sound_play(SN_DUSK, 190, 0, t); break;
        case EV_TAKEN: sound_play(SN_TAKEN, far, pan, t); break;
        case EV_SEAL: case EV_REMEMBER: sound_play(SN_OLD, far, pan, t); break;
        case EV_GIANT_LIES: sound_play(SN_GIANT, far, pan, t); break;
        case EV_SAINT: sound_play(SN_SAINT, far, pan, t); break;
        case EV_JOINT: sound_play(SN_JOINT, 230, 0, t); break;
        case EV_ERA: case EV_LAST_ACT: case EV_ASCENDING: sound_play(SN_ERA, 200, 0, t); break;
        case EV_MONSTER: sound_play(SN_ROAR, near, pan, t); break;
        case EV_ITEM: case EV_GODS_GIFT: sound_play(SN_COIN, near, pan, t); break;
        case EV_WONDER: sound_play(e->b == 1 ? SN_WON : e->b == 2 ? SN_LOST : SN_HORN, e->b ? 200 : 120, pan, t); break;
        case EV_WAR: case EV_SIEGE: sound_play(SN_HORN, near < 60 ? 60 : near, pan, t); break;
        case EV_MATCH_END: case EV_WORLD_WON: sound_play(w->pan.over == 2 ? SN_LOST : SN_WON, 230, 0, t); break;
        }
    }
}

/* one thing in view that has a sound of its own, now and then */
static void life(const FwWorld *w, const FwView *v, double t)
{
    static double next;
    int tw = v->w / v->zoom, th = v->h / v->zoom, night = fw_is_night(w);
    if (t < next || v->zoom < 8) return;
    next = t + 0.5 + (rand() % 100) * 0.022;
    for (int k = 0; k < 60 && w->ncr; k++) {
        const FwCreature *c = &w->cr[rand() % w->ncr];
        int s = -1;
        if (c->x < v->cam_x || c->y < v->cam_y || c->x >= v->cam_x + tw || c->y >= v->cam_y + th || !c->hp) continue;
        switch (c->kind) {
        case K_SHEEP: case K_GOAT: s = SN_SHEEP; break;
        case K_BOAR: s = SN_PIG; break;
        case K_HORSE: s = SN_HORSE; break;
        case K_WOLF: case K_FOX: s = SN_HOUND; break;
        case K_CHICKEN: s = night ? -1 : SN_FOWL; break;
        default:
            if (FW_IS_PERSON(c->kind) && c->task == TASK_WORK) {
                static const int job[JOB_COUNT] = { [JOB_WOODCUTTER] = SN_AXE, [JOB_MINER] = SN_PICK, [JOB_BUILDER] = SN_HAMMER, [JOB_SMITH] = SN_ANVIL };
                s = c->job < JOB_COUNT && job[c->job] ? job[c->job] : -1;
                if (s == SN_HAMMER && rand() % 3 == 0) s = SN_SAW;
            }
        }
        if (s < 0 || (FW_IS_ANIMAL(c->kind) && rand() % 3)) continue;
        small(v, s, c->x, c->y, 75, t);
        return;
    }
    /* or a door in a town */
    if (!night && rand() % 4 == 0) {
        int x = v->cam_x + rand() % (tw + 1), y = v->cam_y + rand() % (th + 1);
        if (fw_in(w, x, y)) {
            int b = fw_ctile(w, x, y)->building;
            if (b == BL_SMITHY) small(v, SN_ANVIL, x, y, 75, t);
            else if (b == BL_HUT || b == BL_HOUSE || b == BL_TAVERN) small(v, SN_DOOR, x, y, 60, t);
        }
    }
}

static uint8_t bed(float share, float most)
{
    float l = share * most;
    return (uint8_t)(l > 255 ? 255 : l < 6 ? 0 : l);
}

void hear_view(const FwWorld *w, const FwView *v, int beds, double t)
{
    static double next;
    uint8_t want[BED_COUNT] = { 0 };
    int n = 0, wood = 0, sea = 0, brook = 0, farm = 0, town = 0, cold = 0, high = 0, fire = 0, night = fw_is_night(w), open = 0, rain = 0;
    life(w, v, t);
    if (t >= next) {
        int tw = v->w / v->zoom, th = v->h / v->zoom;
        float near = v->zoom >= 24 ? 1 : v->zoom >= 12 ? .85f : v->zoom >= 6 ? .6f : .35f, far = v->zoom <= 4 ? 1 : v->zoom <= 8 ? .5f : 0, k;
        next = t + 0.5;
        if (beds) {
            for (int j = 0; j < 14; j++)
                for (int i = 0; i < 20; i++) {
                    int x = v->cam_x + (2 * i + 1) * tw / 40, y = v->cam_y + (2 * j + 1) * th / 28;
                    const FwTile *q;
                    if (!fw_in(w, x, y)) continue;
                    q = fw_ctile(w, x, y), n++;
                    wood += q->terrain == T_FOREST;
                    sea += q->terrain == T_SHALLOW || q->terrain == T_DEEP;
                    brook += (q->flags & TF_RIVER) != 0;
                    farm += q->terrain == T_FARM;
                    town += q->building > BL_NONE && q->building != BL_RUIN && q->building != BL_BURNT && q->building != BL_WALL;
                    cold += q->terrain == T_SNOW || q->terrain == T_ICE || q->biome == B_TUNDRA;
                    high += q->terrain == T_MOUNTAIN;
                    fire += q->fire != 0;
                }
            for (int i = 0; i < w->nfx; i++) rain |= w->fx[i].type == FX_RAIN;
            for (int i = 0; i < FW_MAX_RIFTS; i++) open += w->pan.rift[i].alive && w->pan.rift[i].state == RA_OPEN;
        }
        if (n) {
            k = 1.0f / (float)n;
            want[BED_NIGHT] = bed(night ? near * (1 - (float)(cold + sea) * k) : 0, 210);
            want[BED_WOODS] = bed(night ? 0 : near * sqrtf((float)wood * k), 330);
            want[BED_BIRDS] = bed(night ? 0 : near * (1 - (float)(sea + cold) * k), 120);
            want[BED_SEA] = bed((near + far * .5f) * sqrtf((float)sea * k), 260);
            want[BED_BROOK] = bed(near * sqrtf((float)brook * k), 520);
            want[BED_FARM] = bed(night ? 0 : near * sqrtf((float)farm * k), 330);
            want[BED_TOWN] = bed(near * sqrtf((float)town * k) * (night ? .45f : 1), 520);
            want[BED_WIND] = bed(far * .45f + near * sqrtf((float)(cold + high) * k) + (w->era == ERA_FROST ? .2f : 0), 230);
            want[BED_FIRE] = bed(near * sqrtf((float)fire * k), 1300);
            want[BED_RAIN] = bed(rain ? near : 0, 230);
            want[BED_BELOW] = bed(open ? .3f + .12f * (float)open : 0, 200);
        }
        beds_want(want);
    }
    beds_tick(t);
}
