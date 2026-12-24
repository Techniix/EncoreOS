/*
 * Grace & Dread: a network game from the table to the end, over loopback, all
 * in this process: a table is found on the network, two players sit down,
 * choose gods and talk; the host begins; commands from everyone; one is
 * put out of step on purpose and gets the world anew; one goes away, the
 * computer minds the seat, and coming back gets the same seat; the worlds
 * are the same at the end.
 *
 * With a rooms server's address (relay/) as its argument, all but the first
 * guest come in by the table's code.
 *
 * SPDX-License-Identifier: MIT
 */
#include "../net.h"
#include "../rooms.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef _WIN32
#define setenv(n, v, o) _putenv_s((n), (v))
#endif

#define PORT (FW_PORT + 7)
static FwWorld host_w, w[2];
static FwNet *host, *cli[2];
static char err[200];
static int fails, rooms;
static char code[8];

#define CHECK(x, ...) do { if (!(x)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static void *join_main(void *arg)
{
    int i = (int)(intptr_t)arg;
    cli[i] = fwn_join(rooms && i ? code : "127.0.0.1", PORT, i ? "Beta" : "Alpha", 1000 + (uint64_t)i, err, sizeof err);
    return NULL;
}

/* joining blocks, so it runs beside while the host goes on */
static void join(int i)
{
    pthread_t t;
    cli[i] = NULL;
    err[0] = 0;
    pthread_create(&t, NULL, join_main, (void *)(intptr_t)i);
    for (int k = 0; k < 3000 && !cli[i] && !err[0]; k++) {
        fwn_poll(host, &host_w);
        usleep(1000);
    }
    pthread_join(t, NULL);
    CHECK(cli[i], "join %d: %s", i, err);
}

static void polls(int n)
{
    for (int k = 0; k < n; k++) {
        fwn_poll(host, &host_w);
        for (int i = 0; i < 2; i++)
            if (cli[i]) fwn_poll(cli[i], &w[i]);
        usleep(500);
    }
}

static void run(int ticks)
{
    for (int t = 0; t < ticks; t++) {
        fwn_poll(host, &host_w);
        fw_tick(&host_w, 2);
        host_w.nfx = 0;
        fwn_ticked(host, &host_w);
        fwn_poll(host, &host_w);
        for (int i = 0; i < 2; i++)
            if (cli[i]) {
                fwn_poll(cli[i], &w[i]);
                fwn_world_came(cli[i]);
                while (w[i].magic == FW_MAGIC && w[i].tick < fwn_allowed(cli[i])) {
                    fw_tick(&w[i], 1 + i * 2);
                    w[i].nfx = 0;
                    fwn_ticked(cli[i], &w[i]);
                }
                fwn_poll(cli[i], &w[i]);
            }
    }
    /* let the last messages through */
    for (int k = 0; k < (rooms ? 4000 : 200); k++) {
        polls(1);
        for (int i = 0; i < 2; i++)
            while (cli[i] && w[i].tick < fwn_allowed(cli[i])) {
                fw_tick(&w[i], 2);
                w[i].nfx = 0;
                fwn_ticked(cli[i], &w[i]);
            }
        if ((!cli[0] || w[0].tick == host_w.tick) && (!cli[1] || w[1].tick == host_w.tick)) break;
    }
}

static void same(const char *when)
{
    for (int i = 0; i < 2; i++)
        if (cli[i]) CHECK(w[i].tick == host_w.tick && fw_hash(&w[i]) == fw_hash(&host_w), "%s: player %d differs (ticks %u and %u)", when, i + 1, w[i].tick, host_w.tick);
}

int main(int argc, char **argv)
{
    FwTable t;
    FwFound found[4];
    int n = 0, chat;
    uint8_t deity[8] = { 0 }, ai[8] = { 0 };
    memset(&t, 0, sizeof t);
    t.mode = FW_ASCENSION;
    t.seat[0].kind = SEAT_PERSON;
    t.seat[0].deity = D_BRANNOC;
    snprintf(t.seat[0].name, sizeof t.seat[0].name, "Host");
    snprintf(t.game, sizeof t.game, "A test table");
    t.seat[3].kind = SEAT_COMPUTER;
    t.seat[3].deity = D_PIM;
    t.seat[3].level = 2;
    for (int g = 4; g < 8; g++) t.seat[g].kind = SEAT_CLOSED;
    if (argc > 1) setenv("GRACE_ROOMS", argv[1], 1), rooms = 1;
    fwn_look(found, 4);
    host = fwn_host(PORT, &t, err, sizeof err);
    if (!host) {
        printf("host: %s\n", err);
        return 1;
    }
    for (int k = 0; k < 60 && !n; k++) {
        fwn_poll(host, &host_w);
        n = fwn_look(found, 4);
        usleep(20000);
    }
    CHECK(n == 1 && !strcmp(found[0].name, "A test table"), "%d tables found on the network", n);
    fwn_look_end();
    if (rooms) {
        char none[7];
        fwn_open_room(host);
        for (int k = 0; k < 1000 && !fwn_code(host)[0]; k++) {
            fwn_poll(host, &host_w);
            usleep(10000);
        }
        CHECK(fwn_code(host)[0], "no code: %s", fwn_room_trouble(host) ? fwn_room_trouble(host) : "?");
        snprintf(code, sizeof code, "%s", fwn_code(host));
        printf("the code is %s\n", code);
        {
            char link[120], t[200], back[8];
            snprintf(t, sizeof t, "Join my game of Grace & Dread: %s (code BCD-FGH)", rm_link("BCDFGH", link, sizeof link) ? link : "?");
            CHECK(rm_code(t, back) && !strcmp(back, "BCDFGH"), "an invitation gives no code: %s", t);
            CHECK(rm_code("gracedread://join/bcd-fgh/", back) && !strcmp(back, "BCDFGH"), "the game's own link gives no code");
            CHECK(!rm_code("https://example.com/j/<script>alert(1)", back) && !rm_code("gracedread://join/", back), "a wrong link gives a code");
        }
        CHECK(rm_code(code, none) && !rm_code("192.168.1.5", none) && !rm_code("BCDFG", none), "codes are not told from addresses");
        CHECK(!fwn_join(!strcmp(code, "BBB-BBB") ? "ccc ccc" : "bbb bbb", PORT, "Nobody", 5, err, sizeof err), "came into a room that is not there");
        printf("%s\n", err);
    }
    join(0);
    join(1);
    if (!cli[0] || !cli[1])
        return 1;
    CHECK(fwn_player(cli[0]) == 1 && fwn_player(cli[1]) == 2, "seats %d and %d", fwn_player(cli[0]), fwn_player(cli[1]));
    fwn_want(cli[0], D_SOLENNE, 1);
    fwn_want(cli[1], D_BRANNOC, 1);          /* the host has it: refused, the one it was given stays */
    fwn_say(cli[1], "Hello, gods", 12, 34);
    polls(rooms ? 600 : 30);
    {
        const FwTable *a = fwn_table(cli[0]), *b = fwn_table(cli[1]);
        const FwChatLine *c = fwn_chat(cli[0], &chat);
        CHECK(a->seat[1].deity == D_SOLENNE && a->seat[1].ready, "the wish for a god was not granted");
        CHECK(b->seat[2].deity != D_BRANNOC && b->seat[2].deity, "two of one god");
        CHECK(!memcmp(a, fwn_table(host), sizeof *a) && !memcmp(b, fwn_table(host), sizeof *b), "the tables differ");
        CHECK(chat > 0 && !strcmp(c[(chat - 1) % FW_CHAT_LINES].text, "Hello, gods") && c[(chat - 1) % FW_CHAT_LINES].from == 2 &&
              c[(chat - 1) % FW_CHAT_LINES].x == 12, "the talk did not arrive");
    }
    fw_generate(&host_w, 99, SZ_SMALL);
    for (int g = 0; g < 8; g++) {
        const FwSeat *s = &fwn_table(host)->seat[g];
        if (s->kind == SEAT_PERSON || s->kind == SEAT_COMPUTER) deity[g] = s->deity, ai[g] = s->kind == SEAT_COMPUTER ? s->level : 0;
    }
    fw_match_begin(&host_w, FW_ASCENSION, RS_NIGHTLY, 6000, deity, ai);
    fwn_start(host, &host_w);
    run(100);
    CHECK(fwn_table(cli[0])->started, "the start was not told");
    same("after the start");
    {
        FwCommand c = { 0, 0, P_BLESS, 2, C_POWER, w[0].vil[0].cx, w[0].vil[0].cy, 0, 0 };
        FwCommand d = { 0, 0, 0, 0, C_PACT, 0, 0, 0, 0 };
        FwCommand e = { 0, 0, 0, 0, C_LAW, LAW_WAR, 0, 0, 0 };
        fwn_command(cli[0], &w[0], &c);
        fwn_command(cli[1], &w[1], &d);      /* player 2 offers the host a pact */
        fwn_command(cli[1], &w[1], &e);      /* not a guest's to decide */
    }
    run(400);
    CHECK(host_w.pan.pact[2][0], "the offer of a pact did not arrive");
    CHECK(fw_law(&host_w, LAW_WAR), "a guest changed the laws");
    same("after commands");
    fwn_pause(host, 1);
    polls(rooms ? 600 : 20);
    CHECK(fwn_paused(cli[0]), "the pause was not told");
    fwn_pause(host, 0);
    /* out of step on purpose: it is put right within a few seconds */
    w[1].god[0].grace += 5;
    run(200);
    same("after losing step");
    /* gone, minded, and back */
    fwn_close(cli[1]);
    cli[1] = NULL;
    run(200);
    CHECK(host_w.pan.god[2].ai == 2 && fwn_table(host)->seat[2].kind == SEAT_AWAY, "the computer does not mind the empty seat");
    join(1);
    CHECK(cli[1] && fwn_player(cli[1]) == 2, "back at another seat");
    run(300);
    CHECK(host_w.pan.god[2].ai == 0, "the computer still plays for one who is back");
    same("after coming back");
    printf("%s: %u ticks; %d lines of talk; %u towns between them\n", fails ? "FAILED" : "in step to the end", host_w.tick, chat,
           host_w.god[0].followers + host_w.god[1].followers + host_w.god[2].followers + host_w.god[3].followers);
    fwn_close(host);
    polls(0);
    for (int k = 0; k < 50; k++) {
        fwn_poll(cli[0], &w[0]);
        usleep(1000);
    }
    CHECK(fwn_ended(cli[0]), "the end was not told");
    return fails != 0;
}
