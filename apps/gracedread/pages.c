/*
 * Grace & Dread: the pages of the Pantheon window (pages.h).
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
            {
                /* the outer two stay inside the card */
                const char *nm = fw_wards[(d - 1) * 3 + 1 + k].name;
                int half = tx_w(0, nm) / 2 + 4;
                tx_mid(c, 0, clampi(cx, x + half, x + w - half), y + 246, nm, INK);
            }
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
    char s[200];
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
                     (T->seat[g].kind == SEAT_PERSON || (T->seat[g].kind == SEAT_COMPUTER && !host));       /* the computer gives way to the host */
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
        int coded = gP->code[0] || gP->code_note[0], cw = coded ? 176 : 0, cx = W - 20 - cw;
        well(c, 20, 344, W - 40 - (cw ? cw + 6 : 0), 62, 0xf4ecd8);
        if (coded) {
            /* what a friend types to come to this table */
            int on = gP->hover == PB_CODE && gP->code[0];
            well(c, cx, 344, cw, 62, on ? 0xfff6d8 : 0xf4ecd8);
            if (gP->code[0]) {
                tx(c, 0, cx + 8, 348, "Code for friends elsewhere", DIM);
                tx(c, 2, cx + (cw - tx_w(2, gP->code)) / 2, 363, gP->code, 0x5a2a90);
                tx(c, 0, cx + 8, 388, gP->code_note[0] ? gP->code_note : "click to copy it", on ? 0x3060c0 : DIM);
                hot(cx, 344, cw, 62, PB_CODE);
            } else {
                tx_wrap(c, 0, cx + 8, 348, cw - 14, gP->code_note, DIM);
            }
        }
        for (int k = 0; k < 4 && k < gP->nchat; k++) {
            const FwChatLine *L = &gP->chat[(gP->nchat - 1 - k) % FW_CHAT_LINES];
            snprintf(s, sizeof s, coded ? "%s: %.58s" : "%s: %.90s", L->from < FW_MAX_GODS ? T->seat[L->from].name : "Grace & Dread", L->text);
            tx(c, 0, 26, 390 - k * 14, s, INK);
        }
        if (!gP->nchat) tx(c, 0, 26, 348, gP->net, DIM);
        push(c, 20, 412, 90, "Say...", PB_CHAT);
        tx(c, 0, 118, 415, gP->nchat ? gP->net : "", DIM);
    } else {
        push(c, 20, 346, 150, "Open to others", PB_HOST);
        snprintf(s, sizeof s, "%s%s. ", T->mode == FW_SANDBOX ? "Others can then join as gods of their own, now or later" : "Others can then take the open seats",
                 gP->rooms ? ", from your network, or with a code from anywhere" : T->mode == FW_SANDBOX ? "" : ", from your network or over the internet");
        snprintf(s + strlen(s), sizeof s - strlen(s), "%s", T->mode == FW_SANDBOX ? "" : T->mode == FW_NIGHT ? "Seats nobody takes stay empty." :
                 "The computer plays what is still open when you begin.");
        tx_wrap(c, 0, 180, 346, W - 200, s, DIM);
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
    heading(c, "Join a Game", gP->rooms ? "on this network, or anywhere with a code" : "on this network");
    well(c, 20, 48, W - 40, 262, 0xf4ecd8);
    for (int i = 0; i < gP->nfound; i++) {
        const FwFound *F = &gP->found[i];
        char s[128];
        int y = 52 + i * 32, on = gP->hover == PB_FOUND + i;
        if (on) fill(c, 22, y, W - 44, 30, 0xd8e4f8);
        tx(c, 1, 32, y + 2, F->name, F->other ? DIM : INK);
        if (F->other) tx(c, 0, W - 40 - tx_w(0, "another version of the game"), y + 2, "another version of the game", 0xa04030);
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
        tx_wrap(c, 0, 32, 76, W - 64, !gP->rooms ? "Games opened on other EncoreOS computers on the same network appear here by themselves. "
                "For a game further away, ask its host for the address and use the button below. The host's router has to let "
                "TCP port 47250 through to that computer." : "Games opened on other EncoreOS computers on the same network appear here by themselves. "
                "For a game in another home, ask its host for the code on their table and type it with the button below.", DIM);
    }
    if (gP->net[0]) tx_wrap(c, 0, 20, 320, W - 40, gP->net, 0x902010);
    push(c, 20, 434, 90, "Back", PB_BACK);
    push(c, W - 180, 434, 160, gP->rooms ? "Join with a code..." : "Join by address...", PB_ADDRESS);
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
    {
        /* who one is, how long there is, and when it is lost */
        char s[160];
        int deity, minutes;
        fw_trial_terms(gP->trial, &deity, &minutes);
        if (minutes) snprintf(s, sizeof s, "You are %s. %d minutes. It is lost when your last town is.", deity == D_ALL ? "every god at once" : fw_deities[deity].name, minutes);
        else snprintf(s, sizeof s, "You are %s. No limit of time. It is lost when your last town is.", deity == D_ALL ? "every god at once" : fw_deities[deity].name);
        tx(c, 0, 34, 400, s, INK);
    }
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
        if (w->mode == FW_TRIAL && w->pan.trial) {
            /* how near it was, and the hint once more */
            int need, have = fw_trial_have(w, &need);
            const FwTrial *T = &fw_trials[w->pan.trial - 1];
            y = 122 + 4 * 24 + 14;
            snprintf(s, sizeof s, "%s  %d of %d", T->text, have, need);
            y += tx_wrap(c, 1, 30, y - 2, 290, s, 0xe8c890) + 4;
            if (w->pan.over != 1) y += tx_wrap(c, 0, 30, y, 290, T->teaches, 0xd8cce8) + 8;
            left = (404 - y) / 13;
        }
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
    if (gP->online && !gP->host) tx(c, 0, 20, 418, "Waiting for the host: once more?", 0xc8bcd8);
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
          "People who see kindness (Rain, Forest, Blessing, Healing Light, Harvest Bounty) turn to you and give Grace; a town thanks you once in "
          "ten seconds. People who see wrath give Dread. Grace pays for wards. Either pays for a great work or a stronger ward, and both for the evolution of your powers.",
          "Light standing over a town is a prayer, and it waits forty seconds. Rain answers hunger and fire, healing answers sickness, lightning "
          "answers monsters, a blessing answers war and everything but monsters. Missed, it costs faith.\n \n"
          "Folk and Merfolk love life and rain, Sylvans, Orcs and Skyborn the storm, Stoutkin and Ogres the earth, Grimlings fire." },
        { "Nights, rifts and wards",
          "The old scars in the ground are rifts asleep. At dusk the sky darkens over one, and you see what is coming and which town "
          "it will walk to; in the dark it opens. Any power used on it pushes it shut, by day too, though a sleeping one gives half as "
          "easily. Priests, soldiers and heroes go by themselves and hold it, but only a god closes it for good. The strong ones send "
          "theirs out in bands, and a herald at the head of the worst: while it stands, the others get up again.\n \n"
          "One left alone sleeps again at dawn, wider and stronger, and spoils the country round it.",
          "Wards stand near your towns and act by themselves. Each god has three. Within four tiles of each other they combine by what they "
          "are made of: storm beside water shocks a crowd, fire beside storm spreads, life beside earth mends itself, chance beside "
          "anything might do anything. A town whose wards work together through a night of open rifts thanks you at dawn. Point at a ward to read its combinations." },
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
          "Tasks give Glory, three at a time. So do answered prayers, sealed rifts, towns won over, great "
          "works, and every minute a town stays faithful: more, the longer it has held to you. Every few minutes something happens that every god wants a part in: a falling star, an oracle, a "
          "festival, a leviathan, an eclipse.",
          "The most Glory wins when time runs out; in the last tenth it counts double. From half time on, a god who holds six towns in ten (three in "
          "four, between two gods) for about three minutes wins at once. Those behind are given a little Grace every minute.\n \n"
          "Click a god in the standings to offer a pact: your wards and towns then leave each other be, and your wards combine. Breaking one costs "
          "20 Glory and a quarter of your Grace, and it is remembered on the last page." },
        { "Hands and keys",
          "Click with a power to use it; hold the button and draw with most of them.\n \nCommand-drag or the arrow keys move the map. "
          "+ and - zoom. 1 to 4 choose the brush. Tab goes to the next page of powers. Space pauses. I inspects.",
          "K, F and L show kingdoms, faith and plagues. M hides the small map, H the panel of tasks. T talks to the other gods, and "
          "Option-click puts a mark on the map that they all see. The round marks at the edge of the map lead to rifts, events and towns that pray: click one to go there." },
        { "Who made what",
          "Grace & Dread is by Techniix; its code is open source under the MIT licence. The music is by Techniix, made with Suno, and is not under the MIT licence.\n \n"
          "The letters of the title were drawn after Cinzel Decorative (SIL Open Font License).",
          "Sounds: \"Oculus Audio Pack 01\" by Oculus VR, LLC, from developers.meta.com/vr/downloads/package/oculus-audio-pack-1, licensed under CC BY 4.0 "
          "(creativecommons.org/licenses/by/4.0) and changed for this game: cut, slowed or quickened, laid together with others.\n \n"
          "More sounds by Kenney (kenney.nl, CC0). The sound decoder is stb_vorbis by Sean Barrett." },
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
    default: break;                                  /* the title is not a page of paper: title.c */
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

/* -------------------------------------------------- the evolution of powers */

#define EVO_X 118
#define EVO_Y 64
#define EVO_W 83
#define EVO_H 34
#define EVO_ROW 44

static void card_rect(int fam, int tier, int branch, int *x, int *y)
{
    *x = EVO_X + (tier - 1) * (2 * EVO_W + 9) + branch * (EVO_W + 3);
    *y = EVO_Y + fam * EVO_ROW;
}

int fw_evolution_hit(int x, int y, int *fam, int *tier, int *branch)
{
    for (int f = 0; f < FAM_COUNT; f++)
        for (int t = 1; t <= 3; t++)
            for (int b = 0; b < 2; b++) {
                int cx, cy;
                card_rect(f, t, b, &cx, &cy);
                if (x >= cx && y >= cy && x < cx + EVO_W && y < cy + EVO_H) {
                    *fam = f, *tier = t, *branch = b;
                    return 1;
                }
            }
    return 0;
}

static uint32_t coin(char kind) { return kind == 'g' ? 0xf0c030 : 0xd03830; }

void fw_render_evolution(const FwWorld *w, int god, int hf, int ht, int hb, uint32_t *px, int stride, uint32_t frame)
{
    static const uint8_t face[FAM_COUNT] = { P_EARTHQUAKE, P_RAIN, P_FIRE, P_METEOR, P_PLAGUE, P_HEAL, P_FOLK };
    static const char *const tiers[3] = { "First", "Second", "Third" };
    Canvas cv = { px, stride, 0, 0, FW_EVO_W, FW_EVO_H }, *c = &cv;
    int free_all = w->almighty && w->mode == FW_SANDBOX, best = -1;
    const FwGod *g = &w->god[god % FW_MAX_GODS];
    const FwPanGod *P = &w->pan.god[god % FW_MAX_GODS];
    uint32_t gc = P->deity ? (uint32_t)(fw_deities[P->deity].r << 16 | fw_deities[P->deity].g << 8 | fw_deities[P->deity].b) : fw_god_colour[god % FW_MAX_GODS];
    char s[160];
    god %= FW_MAX_GODS;
    if (P->deity && P->deity < D_ALL) best = fw_deities[P->deity].family;
    parchment(c);
    heading(c, "Evolution", free_all ? "almighty: every one is free, and can be changed" : "use a kind of power to master it; then choose one of two, for good");
    /* what there is to spend */
    snprintf(s, sizeof s, "%d Grace", g->grace);
    disc(c, W - 184, 25, 4, 0x3a2410, 255, 0), disc(c, W - 184, 25, 3, coin('g'), 255, 0);
    tx(c, 1, W - 176, 19, s, INK);
    snprintf(s, sizeof s, "%d Dread", g->dread);
    disc(c, W - 98, 25, 4, 0x3a2410, 255, 0), disc(c, W - 98, 25, 3, coin('d'), 255, 0);
    tx(c, 1, W - 90, 19, s, INK);
    for (int t = 0; t < 3; t++) tx(c, 0, EVO_X + t * (2 * EVO_W + 9), 47, tiers[t], DIM);
    for (int f = 0; f < FAM_COUNT; f++) {
        int y = EVO_Y + f * EVO_ROW, next = fw_mastery_needed[g->tier[f] < 3 ? g->tier[f] + 1 : 3], have = g->mastery[f] > (uint32_t)next ? next : (int)g->mastery[f];
        if (f) fill(c, 20, y - 5, W - 40, 1, 0xd2c2a0);
        well(c, 20, y + 3, 28, 28, 0x3a3640);
        fw_draw_icon(px, stride, 22, y + 5, face[f]);
        tx(c, 1, 54, y + 3, fw_family_names[f], f == best ? shade(gc, -40) : INK);
        fill(c, 54, y + 21, 58, 7, 0x4a3a28), fill(c, 55, y + 22, 56, 5, 0xc8b894);
        fill(c, 55, y + 22, next ? 56 * have / next : 56, 5, have >= next ? 0x58a040 : gc);
        for (int t = 1; t <= 3; t++)
            for (int b = 0; b < 2; b++) {
                int x, cy, chosen = fw_evolved(w, god, f, t, b), can = fw_can_evolve(w, god, f, t, b), on = f == hf && t == ht && b == hb, ready = can == EVO_OK && !chosen;
                char kind = fw_evolution_cost_kind[f][t - 1][b];
                card_rect(f, t, b, &x, &cy);
                for (int yy = 0; yy < EVO_H; yy++)
                    for (int xx = 0; xx < EVO_W; xx++) {
                        int rim = !xx || !yy || xx == EVO_W - 1 || yy == EVO_H - 1, corner = (xx == 0 || xx == EVO_W - 1) && (yy == 0 || yy == EVO_H - 1);
                        uint32_t col = chosen ? mix(shade(gc, 24), shade(gc, -34), yy * 256 / EVO_H) : ready ? mix(0xfffaea, 0xf0e2c0, yy * 256 / EVO_H) : 0xd8ccb0;
                        if (corner) continue;
                        if (rim) col = on ? 0x3060c0 : chosen ? 0x241a10 : ready ? 0xb48230 : 0xa89878;
                        else if (yy == 1) col = mix(col, 0xffffff, chosen ? 70 : 130);
                        else if (on && (xx == 1 || xx == EVO_W - 2 || yy == EVO_H - 2)) col = 0x3060c0;
                        put(c, x + xx, cy + yy, col);
                    }
                if (ready)                   /* it can be had: its rim is alight */
                    for (int xx = 0; xx < EVO_W; xx++) {
                        int a = tri((int)frame * 8 + xx * 5) * 3 / 4;
                        glow(c, x + xx, cy, 0xffd040, a), glow(c, x + xx, cy + EVO_H - 1, 0xffd040, a);
                    }
                tx_mid(c, 0, x + EVO_W / 2, cy + 4, fw_evolution_names[f][t - 1][b], chosen ? 0xffffff : ready ? INK : 0x7a6e58);
                if (chosen) tx_mid(c, 1, x + EVO_W / 2, cy + 18, "Yours", 0xffe8a0);
                else if (!free_all) {
                    snprintf(s, sizeof s, "%d", fw_evolution_cost[t]);
                    disc(c, x + EVO_W / 2 - 14, cy + 24, 4, 0x3a2410, ready ? 255 : 120, 0), disc(c, x + EVO_W / 2 - 14, cy + 24, 3, coin(kind), ready ? 255 : 150, 0);
                    tx(c, 1, x + EVO_W / 2 - 7, cy + 18, s, ready ? INK : 0x7a6e58);
                }
            }
    }
    /* what the card under the mouse does */
    well(c, 20, H - 78, W - 40, 62, 0xf4ecd8);
    if (hf >= 0 && hf < FAM_COUNT && ht >= 1 && ht <= 3 && hb >= 0 && hb <= 1) {
        static const char *const why[] = { "", "It takes more mastery: use these powers more.", "There is not enough yet.",
                                           "The one before it comes first.", "It is yours." };
        int can = fw_can_evolve(w, god, hf, ht, hb), mine = fw_evolved(w, god, hf, ht, hb);
        tx(c, 1, 30, H - 71, fw_evolution_names[hf][ht - 1][hb], INK);
        snprintf(s, sizeof s, "%d %s", free_all ? 0 : fw_evolution_cost[ht], fw_evolution_cost_kind[hf][ht - 1][hb] == 'g' ? "Grace" : "Dread");
        tx(c, 0, 38 + tx_w(1, fw_evolution_names[hf][ht - 1][hb]), H - 71, s, DIM);
        tx_wrap(c, 0, 30, H - 55, W - 60, fw_evolution_text[hf][ht - 1][hb], INK);
        if (mine || can != EVO_OK) snprintf(s, sizeof s, "%s", mine ? why[4] : why[can]);
        else snprintf(s, sizeof s, "Click to choose it. It gives %d Glory.", 5 * ht);
        tx(c, 1, W - 30 - tx_w(1, s), H - 71, s, mine || can == EVO_OK ? 0x2a6a20 : 0x902818);
    } else {
        tx_wrap(c, 0, 30, H - 71, W - 60,
                "Folk and Merfolk love life and rain, Sylvans, Orcs and Skyborn the storm, Stoutkin and Ogres the earth, Grimlings fire. "
                "Kindness that people see earns Grace; wrath earns Dread. Point at a card to read it.", INK);
    }
}
