/*
 * Firmament: the pages of the Pantheon window (pages.h).
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "renderint.h"
#include "pages.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W FW_PAGE_W
#define H FW_PAGE_H

static struct { int x, y, w, h, id; } gHot[96];
static int gNHot;
static const FwPages *gP;

static void hot(int x, int y, int w, int h, int id)
{
    if (gNHot < (int)(sizeof gHot / sizeof gHot[0])) gHot[gNHot].x = x, gHot[gNHot].y = y, gHot[gNHot].w = w, gHot[gNHot].h = h, gHot[gNHot++].id = id;
}

int fw_page_hit(int x, int y)
{
    for (int i = gNHot - 1; i >= 0; i--)
        if (x >= gHot[i].x && y >= gHot[i].y && x < gHot[i].x + gHot[i].w && y < gHot[i].y + gHot[i].h) return gHot[i].id;
    return 0;
}

#define INK 0x241c14
#define DIM 0x6a5c48
#define GOLD 0xffd878

/* a button; id 0 greys it */
static void push(const Canvas *c, int x, int y, int w, const char *s, int id)
{
    int dn = id && gP->down == id && gP->hover == id;
    button(c, x, y, w, 20, dn);
    tx_mid(c, 1, x + w / 2 + dn, y + 3 + dn, s, id ? 0x000000 : 0x8a8a8a);
    if (id && gP->hover == id && !dn)
        for (int xx = 2; xx < w - 2; xx++) blend(c, x + xx, y + 18, 0x3060c0, 200), blend(c, x + xx, y + 17, 0x3060c0, 90);
    if (id) hot(x, y, w, 20, id);
}

/* a choice that a click turns to its next value */
static void choice(const Canvas *c, int x, int y, int w, const char *label, const char *value, int id)
{
    int lw = tx_w(0, label), on = id && gP->hover == id;
    tx(c, 0, x, y + 3, label, DIM);
    well(c, x + lw + 6, y, w - lw - 6, 19, id ? (on ? 0xfffdf4 : 0xf4ecd8) : 0xd8d0c0);
    tx(c, 1, x + lw + 12, y + 3, value, id ? INK : DIM);
    if (id) {
        for (int k = 0; k < 4; k++) fill(c, x + w - 13 + k, y + 8 + k, 8 - 2 * k, 1, INK);
        hot(x, y, w, 19, id);
    }
}

/* the night sky over a small world, with the crack in it: behind the title */
static void sky(const Canvas *c, uint32_t frame, int horizon)
{
    for (int y = 0; y < H; y++) {
        uint32_t base = y < horizon ? mix(0x060818, 0x3a2a5c, y * 256 / horizon) : 0x080a10;
        for (int x = 0; x < W; x++) {
            uint32_t h = hash2(x, y, 0x57a2);
            uint32_t col = base;
            if (y < horizon && h % 420 == 0) {
                int tw = tri((int)(frame * 3 + (h >> 12))) / 2 + 100;
                col = mix(base, h & 0x100000 ? 0xffe8c0 : 0xd0e0ff, tw);
            }
            put(c, x, y, col);
        }
    }
    /* dawn along the edge */
    for (int y = horizon - 70; y < horizon; y++)
        for (int x = 0; x < W; x++) {
            int d = abs(x - W * 2 / 3) / 3 + (horizon - y);
            if (d < 200) glow(c, x, y, 0xe07840, (200 - d) / 3);
        }
    /* mountains, hills */
    for (int l = 0; l < 3; l++) {
        static const uint32_t col[3] = { 0x241c3a, 0x18182c, 0x0c1018 };
        for (int x = 0; x < W; x++) {
            float f = (float)x;
            int top = horizon - 34 + l * 16 - (int)(sinf(f * 0.013f + (float)l * 2) * (24 - l * 7) + sinf(f * 0.041f + (float)l * 5) * (13 - l * 3) +
                                                    (float)((hash2(x / (6 - l), l, 0x31) & 7)) * (l ? 0.4f : 1.0f));
            for (int y = top; y < H && y < horizon + 60; y++) put(c, x, y, shade(col[l], y == top && l < 2 ? 22 : 0));
        }
    }
    for (int y = horizon + 40; y < H; y++)
        for (int x = 0; x < W; x++) put(c, x, y, 0x0c1018);
}

static void parchment(const Canvas *c)
{
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int edge = x < y ? x : y, e2 = W - 1 - x < H - 1 - y ? W - 1 - x : H - 1 - y;
            uint32_t col = shade(0xe8dcc0, (int)(hash2(x / 2, y / 2, 0x9a9e) % 7) - 3 + (int)(hash2(x / 23, y / 17, 0x77) % 5));
            if (e2 < edge) edge = e2;
            if (edge < 14) col = mix(col, 0x8a6a40, (14 - edge) * 7);
            put(c, x, y, col);
        }
}

static void heading(const Canvas *c, const char *s, const char *sub)
{
    tx(c, 2, 20, 12, s, 0x4a2410);
    if (sub) tx(c, 0, 24 + tx_w(2, s), 19, sub, DIM);
    fill(c, 20, 36, W - 40, 1, 0xa08058);
    fill(c, 20, 37, W - 40, 1, 0xf8f0dc);
}

/* ---------------------------------------------------------------- title */

static void title(const Canvas *c, uint32_t frame)
{
    static const struct { const char *name, *what; int id; } m[] = {
        { "First World", "Shown the way by the hand. Ten minutes.", PB_GUIDE },
        { "Free Play", "Every power, nothing locked, no one winning. One god or all of them.", PB_FREE },
        { "The Long Night", "Ten nights, each worse. Bring a town through to dawn, alone or together.", PB_NIGHT },
        { "Pantheon", "A match between gods, people or the computer's, for the most Glory.", PB_MATCH },
        { "Trials", "Twelve set challenges.", PB_TRIALS },
        { "Join a Game", "One that someone else is hosting.", PB_JOIN },
    };
    sky(c, frame, 330);
    /* the moon that belongs to the rifts: ashen, cracked, always the same face */
    disc(c, W - 122, 92, 92, 0x9068d0, 60, 1);
    for (int yy = -46; yy <= 46; yy++)
        for (int xx = -46; xx <= 46; xx++) {
            int d2 = xx * xx + yy * yy, s2;
            uint32_t h;
            if (d2 > 46 * 46)
                continue;
            s2 = 150 - (xx + yy) / 1 - (d2 > 43 * 43 ? 40 : 0);
            h = hash2(xx / 9 + 40, yy / 7 + 40, 0x3007);
            if (((xx % 9) * (xx % 9) + (yy % 7) * (yy % 7)) < 14 && h % 3 == 0) s2 -= 26;
            put(c, W - 122 + xx, 92 + yy, rgb(s2 + 14, s2, s2 + 26));
        }
    for (int k = 0, x = W - 140, y = 48; k < 13; k++) {
        int x2 = x + (int)(hash2(k, 0, 0x3008) % 13) - 4, y2 = y + 7;
        line(c, x, y, x2, y2, 0x181024, 256, 0);
        line(c, x + 1, y, x2 + 1, y2, 0x181024, 256, 0);
        if (k % 3 == 1) line(c, x2, y2, x2 + (k & 1 ? 13 : -12), y2 + 8, 0x281a38, 256, 0);
        line(c, x, y, x2, y2, 0x9050e0, 90 + tri((int)frame * 4 + k * 40) / 3, 1);
        x = x2, y = y2;
    }
    pv_title_scar(c, W - 126, 330, 24, frame);
    tx(c, 3, 33, 27, "Firmament", 0x000000);
    tx(c, 3, 30, 24, "Firmament", GOLD);
    tx(c, 2, 34, 74, "Classic", 0xe8c890);
    for (int i = 0; i < 6; i++) {
        int y = 118 + i * 40, on = gP->hover == m[i].id;
        for (int yy = 0; yy < 35; yy++)
            for (int xx = 0; xx < 390; xx++)
                blend(c, 26 + xx, y + yy, on ? 0x6a4a9a : 0x181430, (on ? 170 : 130) * (390 - xx * 2 / 3) / 390);
        fill(c, 26, y, on ? 4 : 2, 35, on ? GOLD : 0x8a70b0);
        tx(c, 2, 38, y + 1, m[i].name, on ? 0xffffff : 0xf0e4c8);
        tx(c, 0, 39, y + 20, m[i].what, on ? 0xffe8b0 : 0xb4a8c4);
        hot(26, y, 390, 35, m[i].id);
    }
    {
        int x = W - 224, y = 166;
        if (gP->can_continue) push(c, x, y, 200, "Back to the world", PB_CONTINUE);
        push(c, x, y + 26, 200, "Open a saved world...", PB_OPEN);
        push(c, x, y + 52, 98, "Deeds", PB_DEEDS);
        push(c, x + 102, y + 52, 98, "How to Play", PB_HELP);
    }
    /* the eight, along the foot */
    for (int d = D_MAREN; d < D_ALL; d++) {
        int x = 40 + (d - 1) * 74, y = 386;
        spr_draw(c, fw_spritef("god", d), x + 6, y, 1, 1, 0, 0, NULL, 235);
        for (int k = 0; k < 48; k++) put(c, x + 6 + k, y, 0x000000), put(c, x + 6 + k, y + 47, 0x000000), put(c, x + 6, y + k, 0x000000), put(c, x + 53, y + k, 0x000000);
        tx_mid(c, 0, x + 30, y + 51, fw_deities[d].name, 0xc8bcd8);
    }
}

/* ------------------------------------------------------------ the table */

static void god_card(const Canvas *c, int x, int y, int w, int d)
{
    const FwDeity *D = &fw_deities[d];
    char s[96];
    uint32_t dc = (uint32_t)(D->r << 16 | D->g << 8 | D->b);
    int yy;
    well(c, x, y, w, 262, 0xf4ecd8);
    fill(c, x + 1, y + 1, w - 2, 52, mix(dc, 0x201820, 150));
    spr_draw(c, fw_spritef("god", d), x + 4, y + 3, 1, 1, 0, 0xffffff, NULL, 255);
    tx(c, 2, x + 60, y + 5, D->name, 0xffffff);
    tx(c, 0, x + 60, y + 26, D->title, 0xf4e4c0);
    if (D->people) {
        snprintf(s, sizeof s, "loved by the %s", fw_race_plural[D->people]);
        tx(c, 0, x + 60, y + 38, s, 0xd8ccb8);
    }
    yy = y + 57;
    yy += tx_wrap(c, 0, x + 8, yy, w - 16, D->story, DIM) + 5;
    snprintf(s, sizeof s, "%s (always)", D->gift);
    tx(c, 1, x + 8, yy, s, 0x7a3a10);
    yy += 13;
    yy += tx_wrap(c, 0, x + 8, yy, w - 16, D->gift_text, INK) + 4;
    snprintf(s, sizeof s, "%s (signature)", D->sign);
    tx(c, 1, x + 8, yy, s, 0x7a3a10);
    yy += 13;
    yy += tx_wrap(c, 0, x + 8, yy, w - 16, D->sign_text, INK) + 4;
    if (d < D_ALL) {
        static const char *const wn[WD_COUNT] = { NULL, "ward_tide_pool", "ward_maelstrom", "ward_coral", "ward_spire", "ward_wind_gate",
            "ward_conduit", "ward_stones", "ward_bulwark", "ward_drum", "ward_thorns", "ward_elder", "ward_spores", "ward_forge",
            "ward_sentinel", "ward_bellows", "ward_lantern", "ward_veil", "ward_well", "ward_mirror", "ward_flame", "ward_halo",
            "ward_dice", "ward_pool", "ward_piper" };
        for (int k = 0; k < 3; k++) {
            const FwSprite *sp = fw_sprite(wn[(d - 1) * 3 + 1 + k]);
            int cx = x + w / 6 + k * (w / 3);
            if (sp) spr_draw(c, sp, cx - sp->w / 2, y + 244 - sp->h, 1, 1, 0, mix(dc, 0xffffff, 60), NULL, 255);
            tx_mid(c, 0, cx, y + 246, fw_wards[(d - 1) * 3 + 1 + k].name, INK);
        }
    }
}

static void table(const Canvas *c, uint32_t frame)
{
    static const char *const sizes[SZ_COUNT] = { "Small", "Medium", "Large", "Huge" };
    static const char *const levels[4] = { "", "easy-going", "able", "relentless" };
    const FwTable *T = &gP->table;
    const FwSeat *me = &T->seat[gP->me];
    const char *head = T->mode == FW_SANDBOX ? "Free Play" : T->mode == FW_NIGHT ? "The Long Night" : "Pantheon";
    char s[128];
    int host = gP->host, all_ready = 1, show = me->deity;
    (void)frame;
    parchment(c);
    heading(c, head, T->mode == FW_SANDBOX ? "nothing locked, nothing costs, no one wins" :
                     T->mode == FW_NIGHT ? "rifts open every night; hold until the last dawn" : "the most Glory when time runs out");
    /* choose a god */
    for (int d = D_MAREN; d <= D_ALL; d++) {
        int x = 20 + (d - 1) % 3 * 54, y = 44 + (d - 1) / 3 * 54, taken = 0, id = PB_GOD + d;
        if (d == D_ALL && T->mode != FW_SANDBOX)
            continue;
        for (int g = 0; g < FW_MAX_GODS; g++)
            taken |= T->mode == FW_ASCENSION && g != gP->me && T->seat[g].deity == d &&
                     (T->seat[g].kind == SEAT_PERSON || T->seat[g].kind == SEAT_COMPUTER);
        if (gP->hover == id) show = d;
        fill(c, x - 1, y - 1, 52, 52, me->deity == d ? 0xe0a020 : gP->hover == id ? 0xfff0c0 : 0x5a4830);
        if (me->deity == d) fill(c, x, y, 50, 50, 0xffd860);
        spr_draw(c, fw_spritef("god", d), x + 1, y + 1, 1, 1, 0, 0xffffff, NULL, 255);
        if (taken)
            for (int yy = 0; yy < 48; yy++)
                for (int xx = 0; xx < 48; xx++) blend(c, x + 1 + xx, y + 1 + yy, 0x807868, 170);
        else
            hot(x, y, 50, 50, id);
    }
    god_card(c, 186, 43, 222, show > 0 && show < D_COUNT ? show : D_MAREN);
    /* the seats */
    {
        int x = 418, y = 43, w = W - 20 - 418;
        for (int g = 0; g < FW_MAX_GODS; g++) {
            const FwSeat *S = &T->seat[g];
            int yy = y + g * 33, canset = host && g != gP->me && S->kind != SEAT_PERSON;
            const char *what = S->kind == SEAT_OPEN ? "Open" : S->kind == SEAT_CLOSED ? "Closed" : S->kind == SEAT_COMPUTER ? "Computer" :
                               S->kind == SEAT_AWAY ? "Away" : S->name;
            if (T->mode == FW_SANDBOX && !gP->online && g != gP->me)
                continue;
            well(c, x, yy, w, 30, g == gP->me ? 0xfff6d8 : S->kind == SEAT_PERSON || S->kind == SEAT_COMPUTER ? 0xf0e6d0 : 0xd8ccb0);
            if (S->kind == SEAT_PERSON || S->kind == SEAT_COMPUTER || S->kind == SEAT_AWAY) {
                spr_draw(c, fw_spritef("god", S->deity ? S->deity : D_ALL), x + 3, yy + 2, 26, 48, 0, 0xffffff, NULL, S->deity ? 255 : 90);
                tx(c, 1, x + 34, yy + 2, what, INK);
                snprintf(s, sizeof s, "%s%s%s", S->deity ? fw_deities[S->deity].name : "choosing", S->kind == SEAT_COMPUTER ? ", " : "",
                         S->kind == SEAT_COMPUTER ? levels[S->level & 3] : "");
                tx(c, 0, x + 34, yy + 15, s, DIM);
                if (S->kind == SEAT_PERSON) {
                    all_ready &= g == 0 || S->ready;
                    if (g == 0) tx(c, 0, x + w - 6 - tx_w(0, "host"), yy + 9, gP->online ? "host" : "you", DIM);
                    else tx(c, 1, x + w - 6 - tx_w(1, S->ready ? "ready" : "..."), yy + 9, S->ready ? "ready" : "...", S->ready ? 0x208030 : DIM);
                }
            } else {
                tx(c, 0, x + 34, yy + 9, what, DIM);
            }
            if (canset) {
                hot(x, yy, w, 30, PB_SEAT + g);
                if (S->kind == SEAT_COMPUTER) {
                    hot(x + 3, yy + 2, 28, 26, PB_SEAT_GOD + g);
                    hot(x + 100, yy, w - 100, 30, PB_LEVEL + g);
                    tx(c, 0, x + w - 6 - tx_w(0, "change"), yy + 9, "change", gP->hover == PB_LEVEL + g ? 0x3060c0 : 0xa08858);
                }
                if (gP->hover == PB_SEAT + g || gP->hover == PB_LEVEL + g || gP->hover == PB_SEAT_GOD + g)
                    for (int xx = 0; xx < w; xx++) put(c, x + xx, yy, 0x3060c0), put(c, x + xx, yy + 29, 0x3060c0);
            }
        }
        if (T->mode == FW_SANDBOX && !gP->online) {
            int yy = y + 44;
            tx_wrap(c, 0, x, yy, w, "Free Play is yours alone unless you open it to others below. Rifts, disasters and wars can be turned on and "
                    "off at any time from the World Laws window. The computer's gods can join from the Gods menu.", DIM);
        }
    }
    /* the world's terms */
    {
        int y = 312, id = host;
        choice(c, 20, y, 150, "World", sizes[T->size & 3], id ? PB_SIZE : 0);
        if (T->mode == FW_NIGHT) {
            snprintf(s, sizeof s, "%d", T->minutes ? T->minutes / 2 : FW_NIGHTS);
            choice(c, 180, y, 110, "Nights", s, id ? PB_MINUTES : 0);
        } else {
            choice(c, 180, y, 130, "Rifts", fw_rift_settings[T->rifts % RS_COUNT], id ? PB_RIFTS : 0);
            if (T->mode == FW_ASCENSION) {
                if (T->minutes) snprintf(s, sizeof s, "%d minutes", T->minutes);
                else snprintf(s, sizeof s, "no end");
                choice(c, 320, y, 150, "Length", s, id ? PB_MINUTES : 0);
            } else {
                choice(c, 320, y, 190, "Evolutions", T->almighty ? "all free" : "earned by use", id ? PB_ALMIGHTY : 0);
            }
        }
        snprintf(s, sizeof s, "%u", T->seed);
        choice(c, 520, y, W - 20 - 520, "Seed", s, id ? PB_SEED : 0);
    }
    /* others: the network and the talk */
    fill(c, 20, 338, W - 40, 1, 0xa08058);
    if (gP->online) {
        well(c, 20, 344, W - 40, 62, 0xf4ecd8);
        for (int k = 0; k < 4 && k < gP->nchat; k++) {
            const FwChatLine *L = &gP->chat[(gP->nchat - 1 - k) % FW_CHAT_LINES];
            snprintf(s, sizeof s, "%s: %.90s", L->from < FW_MAX_GODS ? T->seat[L->from].name : "Firmament", L->text);
            tx(c, 0, 26, 390 - k * 14, s, INK);
        }
        if (!gP->nchat) tx(c, 0, 26, 348, gP->net, DIM);
        push(c, 20, 412, 90, "Say...", PB_CHAT);
        tx(c, 0, 118, 415, gP->nchat ? gP->net : "", DIM);
    } else {
        push(c, 20, 346, 150, "Open to others", PB_HOST);
        tx_wrap(c, 0, 180, 346, W - 200, T->mode == FW_SANDBOX ?
                "Others on your network can then join as gods of their own, now or later." :
                "Others on your network, or anywhere they can reach this address, can take the open seats. Seats still open when it "
                "begins are played by the computer.", DIM);
    }
    push(c, 20, 434, 90, gP->online && !host ? "Leave" : "Back", PB_BACK);
    snprintf(s, sizeof s, "You are \"%s\"", gP->name);
    tx(c, 0, 122, 437, s, gP->hover == PB_NAME ? 0x3060c0 : DIM);
    hot(118, 434, tx_w(0, s) + 8, 18, PB_NAME);
    if (host) push(c, W - 160, 434, 140, all_ready ? "Begin" : "Begin anyway", me->deity ? PB_BEGIN : 0);
    else push(c, W - 160, 434, 140, me->ready ? "Not ready after all" : "Ready", me->deity ? PB_READY : 0);
}

/* --------------------------------------------------------------- others */

static void joining(const Canvas *c, uint32_t frame)
{
    static const char *const modes[FW_MODES] = { "Free Play", "One pantheon", "Pantheon", "The Long Night", "A trial" };
    parchment(c);
    heading(c, "Join a Game", "on this network");
    well(c, 20, 48, W - 40, 262, 0xf4ecd8);
    for (int i = 0; i < gP->nfound; i++) {
        const FwFound *F = &gP->found[i];
        char s[128];
        int y = 52 + i * 32, on = gP->hover == PB_FOUND + i;
        if (on) fill(c, 22, y, W - 44, 30, 0xd8e4f8);
        tx(c, 1, 32, y + 2, F->name, INK);
        snprintf(s, sizeof s, "%s, %d %s%s   %s", modes[F->mode % FW_MODES], F->people, F->people == 1 ? "person" : "people",
                 F->started ? ", under way" : ", waiting", F->address);
        tx(c, 0, 32, y + 16, s, DIM);
        hot(22, y, W - 44, 30, PB_FOUND + i);
    }
    if (!gP->nfound) {
        int k = (int)(frame / 15 % 4);
        char s[40];
        snprintf(s, sizeof s, "Looking%.*s", k, "...");
        tx(c, 1, 32, 58, s, DIM);
        tx_wrap(c, 0, 32, 76, W - 64, "Games opened on other EncoreOS computers on the same network appear here by themselves. "
                "For a game further away, ask its host for the address and use the button below. The host's router has to let "
                "TCP port 47250 through to that computer.", DIM);
    }
    if (gP->net[0]) tx_wrap(c, 0, 20, 320, W - 40, gP->net, 0x902010);
    push(c, 20, 434, 90, "Back", PB_BACK);
    push(c, W - 180, 434, 160, "Join by address...", PB_ADDRESS);
}

static void trials(const Canvas *c)
{
    const FwTrial *T = &fw_trials[gP->trial % FW_TRIALS];
    int n = 0;
    char s[64];
    parchment(c);
    for (int t = 0; t < FW_TRIALS; t++) n += gP->trials >> t & 1;
    snprintf(s, sizeof s, "%d of %d passed", n, FW_TRIALS);
    heading(c, "Trials", s);
    for (int t = 0; t < FW_TRIALS; t++) {
        int x = 20 + t % 2 * 312, y = 46 + t / 2 * 40, sel = t == gP->trial, on = gP->hover == PB_TRIAL + t;
        well(c, x, y, 306, 36, sel ? 0xfff2c0 : on ? 0xfdf8ea : 0xf0e6d0);
        snprintf(s, sizeof s, "%d", t + 1);
        disc(c, x + 18, y + 18, 12, gP->trials >> t & 1 ? 0x4a9a4a : 0xb09870, 255, 0);
        tx_mid(c, 1, x + 18, y + 11, s, 0xffffff);
        tx(c, 1, x + 38, y + 4, fw_trials[t].name, INK);
        {
            char cut[64];
            snprintf(cut, sizeof cut, "%s", fw_trials[t].text);
            while (tx_w(0, cut) > 260 && strlen(cut) > 4) strcpy(cut + strlen(cut) - 4, "...");
            tx(c, 0, x + 38, y + 18, cut, DIM);
        }
        hot(x, y, 306, 36, PB_TRIAL + t);
    }
    well(c, 20, 292, W - 40, 132, 0xf4ecd8);
    tx(c, 2, 34, 300, T->name, 0x4a2410);
    tx_wrap(c, 1, 34, 324, W - 68, T->text, INK);
    tx_wrap(c, 0, 34, 356, W - 68, T->teaches, DIM);
    push(c, 20, 434, 90, "Back", PB_BACK);
    push(c, W - 160, 434, 140, "Begin", PB_BEGIN);
}

static void closing(const Canvas *c, const FwWorld *w, uint32_t frame)
{
    int order[8], n = fw_standings(w, order), top = n ? w->pan.god[order[0]].glory : 1, na, first = n ? order[0] : 0;
    FwAward a[10];
    char s[128];
    const char *head, *sub;
    sky(c, frame, 300);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) blend(c, x, y, 0x0a0814, 90);
    if (w->mode == FW_NIGHT) {
        head = w->pan.over == 1 ? "Dawn" : "The night has won";
        snprintf(s, sizeof s, w->pan.over == 1 ? "%u nights, %u rifts sealed" : "on night %u, with %u rifts sealed", w->pan.night, w->pan.sealed);
    } else if (w->mode == FW_TRIAL) {
        head = w->pan.over == 1 ? "Trial passed" : "Not this time";
        snprintf(s, sizeof s, "%s", w->pan.trial ? fw_trials[w->pan.trial - 1].name : "");
    } else {
        head = w->winner ? fw_deity_name(w, w->winner - 1) : "The standings";
        snprintf(s, sizeof s, "%s", w->winner ? "stands first in the firmament" : "so far");
    }
    sub = s;
    if (n) {
        int d = w->pan.god[w->winner ? w->winner - 1 : first].deity;
        disc(c, 70, 66, 52, 0xffd070, 90 + tri((int)frame * 6) / 5, 1);
        spr_draw(c, fw_spritef("god", d ? d : D_ALL), 34, 30, 3, 2, 0, 0xffffff, NULL, 255);
    }
    tx(c, 3, 127, 27, head, 0x000000);
    tx(c, 3, 125, 25, head, GOLD);
    tx(c, 2, 127, 72, sub, 0xe8dcc8);
    for (int k = 0; k < n; k++) {
        int g = order[k], y = 122 + k * 24, f = top > 0 ? w->pan.god[g].glory * 250 / top : 0;
        fwr_colours(w);
        spr_draw(c, fw_spritef("god", w->pan.god[g].deity ? w->pan.god[g].deity : D_ALL), 30, y, 20, 48, 0, 0xffffff, NULL, 255);
        fill(c, 56, y + 2, 252, 16, 0x201a30);
        for (int yy = 0; yy < 14; yy++)
            for (int xx = 0; xx < f; xx++) put(c, 57 + xx, y + 3 + yy, shade(mix(fw_god_colour[g], 0x000000, 90), yy < 5 ? 22 : 0));
        tx(c, 1, 62, y + 3, fw_deity_name(w, g), 0xffffff);
        snprintf(s, sizeof s, "%d", w->pan.god[g].glory);
        tx(c, 1, 302 - tx_w(1, s), y + 3, s, GOLD);
    }
    na = fw_awards(w, a);
    for (int k = 0; k < na; k++) {
        int y = 122 + k * 27;
        tx(c, 1, 336, y, a[k].title, GOLD);
        snprintf(s, sizeof s, "%s %s (%u)", fw_deity_name(w, a[k].god), a[k].text, a[k].value);
        tx(c, 0, 336, y + 12, s, 0xe0d8e8);
    }
    /* what happened: the great lines of the chronicle */
    {
        int y = 122 + (n < 4 ? 4 : n) * 24 + 14, left = (404 - y) / 13;
        tx(c, 1, 30, y - 2, "As it will be told", 0xe8c890);
        y += 14;
        for (uint32_t i = w->nchron; i > 0 && w->nchron - i < FW_CHRONICLE - 1 && left > 1; i--) {
            const FwEvent *e = &w->chron[(i - 1) % FW_CHRONICLE];
            char t[200];
            if (e->type != EV_MATCH_END && e->type != EV_GODS_BREAK && e->type != EV_GODS_PACT && e->type != EV_WORLD_WON &&
                e->type != EV_RIFT_SEALED && e->type != EV_NIGHT_END && e->type != EV_FORSAKEN && e->type != EV_ASCEND)
                continue;
            fw_event_text(w, e, t, sizeof t);
            while (tx_w(0, t) > 290 && strlen(t) > 5) strcpy(t + strlen(t) - 5, "...");
            tx(c, 0, 30, y, t, 0xc8bcd8);
            y += 13;
            left--;
        }
    }
    push(c, 20, 434, 130, "Keep the world", PB_KEEP_PLAYING);
    if (!gP->online || gP->host) push(c, 156, 434, 110, "Once more", PB_AGAIN);
    push(c, W - 160, 434, 140, "Title", PB_BACK);
}

static void deeds(const Canvas *c)
{
    int n = 0;
    char s[64];
    parchment(c);
    for (int k = 0; k < FW_DEEDS; k++) n += gP->deeds >> k & 1;
    snprintf(s, sizeof s, "%d of %d", n, FW_DEEDS);
    heading(c, "Deeds", s);
    for (int k = 0; k < FW_DEEDS; k++) {
        int x = 20 + k % 2 * 312, y = 46 + k / 2 * 42, got = gP->deeds >> k & 1;
        well(c, x, y, 306, 38, got ? 0xfff2c8 : 0xddd0b4);
        spr_draw(c, got ? fw_sprite("mark0") : fw_sprite("mark4"), x + 7, y + 7, 1, 1, 0, 0, NULL, got ? 255 : 70);
        tx(c, 1, x + 40, y + 5, fw_deed_names[k], got ? INK : DIM);
        tx(c, 0, x + 40, y + 19, fw_deed_help[k], DIM);
    }
    push(c, 20, 434, 90, "Back", PB_BACK);
}

static void help(const Canvas *c)
{
    static const char *const t[][3] = {
        { "The idea",
          "You are a god. You cannot give orders: you change the land, the weather and the odds, and the peoples decide what it means.\n \n"
          "People who see kindness turn to you and give Grace. People who see wrath give Dread. Grace pays for wards, and both pay for "
          "the evolution of your powers.",
          "Light standing over a town is a prayer. Rain answers hunger and fire, healing answers sickness, lightning answers "
          "monsters, a blessing answers war. An answered prayer is worth more than anything else you can do.\n \n"
          "Each people has its own taste. Folk love life and rain, Sylvans the storm, Stoutkin the earth, Grimlings fire." },
        { "Nights, rifts and wards",
          "The old scars in the ground are rifts asleep. At dusk the sky darkens over one, and you see what is coming and which town "
          "it will walk to; in the dark it opens. Any power used on it pushes it shut, by day too, though a sleeping one gives half as "
          "easily. Priests, soldiers and heroes go by themselves and hold it, but only a god closes it for good.\n \n"
          "One left alone sleeps again at dawn, wider and stronger, and spoils the country round it.",
          "Wards stand near your towns and act by themselves. Each god has three. Within four tiles of each other they combine by what they "
          "are made of: storm beside water shocks a crowd, fire beside storm spreads, life beside earth mends itself, chance beside "
          "anything might do anything. The page of each ward names its combinations when the mouse is on it." },
        { "What was here before",
          "Someone was here before the peoples, and left seals: rings of worn stones. When enough people linger about one it is lit, and "
          "a remembrance is given to their god. It waits in the Pantheon tab until it is called on, once: a hill gets up, a road comes "
          "out of the sea, the rifts are held, the dead stand with their towns, a cold land is warmed.\n \n"
          "Nobody knows who they were. Listen Beneath the Stone, in the World menu, and hear what they left running.",
          "A prophet or hero who dies among their own may be remembered as a saint, and a saint looks after the town: its sick, its "
          "harvest, its courage or its watch.\n \n"
          "Two gods with a pact who use their greatest powers on one place, within a few seconds, make a joint miracle that "
          "neither can make alone." },
        { "Glory",
          "Tasks give Glory, three at a time, fitted to the world as it is. So do answered prayers, sealed rifts, towns won over, great "
          "works, and each day a town stays faithful: more, the longer it has held to you. Every few minutes something happens that every god wants a part in: a falling star, an oracle, a "
          "festival, a leviathan, an eclipse.",
          "In a match the god with the most Glory wins when time runs out, and in the last act it counts double. Holding the faith of "
          "six towns in ten for long enough wins at once. The gods who are behind are given a little Grace each day. Gods may swear pacts: their wards and towns leave each other be, and their "
          "wards combine. Breaking one costs Glory and Grace, and it is remembered on the last page." },
        { "Hands and keys",
          "Click with a power to use it; hold the button and draw with most of them.\n \nCommand-drag or the arrow keys move the map. "
          "+ and - zoom. 1 to 4 choose the brush. Tab goes to the next page of powers. Space pauses. I inspects.",
          "K, F and L show kingdoms, faith and plagues. M hides the small map, H the panel of tasks. T talks to the other gods, and "
          "Option-click puts a mark on the map that they all see. The round marks at the edge of the map lead to rifts and events: click one to go there." },
    };
    int n = (int)(sizeof t / sizeof t[0]), i = gP->help % n, y = 56;
    char s[32];
    parchment(c);
    snprintf(s, sizeof s, "page %d of %d", i + 1, n);
    heading(c, "How to Play", s);
    tx(c, 2, 34, y, t[i][0], 0x4a2410);
    y += 34;
    y += tx_wrap(c, 0, 34, y, W - 68, t[i][1], INK) + 14;
    y += tx_wrap(c, 0, 34, y, W - 68, t[i][2], INK) + 20;
    if (i == 1) {
        static const char *const wn[8] = { "ward_spire", "ward_tide_pool", "ward_forge", "ward_wind_gate", "ward_thorns", "ward_stones", "ward_mirror", "ward_veil" };
        for (int k = 0; k < 8; k++) {
            const FwSprite *sp = fw_sprite(wn[k]);
            if (sp) spr_draw(c, sp, 60 + k * 72 - sp->w / 2 + (k & 1 ? -14 : 0), y + 90 - sp->h * 2, 2, 1, 0, 0x60a8f0, NULL, 255);
        }
    } else {
        for (int k = 0; k < 8; k++) {
            const FwSprite *sp = i == 2 ? fw_spritef("relic", k) : fw_spritef("god", k + 1);
            if (sp) spr_draw(c, sp, 48 + k * 72, y + (i == 2 ? 10 : 0), i == 2 ? 2 : 1, 1, 0, 0, NULL, 255);
        }
    }
    push(c, 20, 434, 90, "Back", PB_BACK);
    push(c, W - 160, 434, 140, "Next page", PB_HELP_NEXT);
}

void fw_render_page(const FwWorld *w, const FwPages *p, uint32_t *px, int stride, uint32_t frame)
{
    Canvas c = { px, stride, 0, 0, W, H };
    gP = p;
    gNHot = 0;
    switch (p->page) {
    case PG_TABLE: table(&c, frame); break;
    case PG_JOIN: joining(&c, frame); break;
    case PG_TRIALS: trials(&c); break;
    case PG_CLOSING: closing(&c, w, frame); break;
    case PG_DEEDS: deeds(&c); break;
    case PG_HELP: help(&c); break;
    default: title(&c, frame);
    }
    if (p->typing) {
        int x = 90, y = H / 2 - 30, w2 = W - 180, tw;
        const char *s = p->typing;
        for (int yy = -4; yy < 64; yy++)
            for (int xx = -4; xx < w2 + 4; xx++) blend(&c, x + xx + 3, y + yy + 3, 0x000000, 90);
        fill(&c, x - 1, y - 1, w2 + 2, 62, 0x000000);
        fill(&c, x, y, w2, 60, 0xdddddd);
        tx(&c, 1, x + 12, y + 6, p->typing_for, 0x000000);
        tx(&c, 0, x + w2 - 12 - tx_w(0, "Return when done, Escape to leave it"), y + 6, "Return when done, Escape to leave it", 0x606060);
        well(&c, x + 10, y + 26, w2 - 20, 22, 0xffffff);
        while (tx_w(1, s) > w2 - 40 && *s) s++;
        tx(&c, 1, x + 16, y + 30, s, 0x000000);
        tw = tx_w(1, s);
        if (frame / 12 % 2 == 0) fill(&c, x + 17 + tw, y + 29, 1, 15, 0x000000);
    }
}
