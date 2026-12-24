/*
 * Grace & Dread: one match between two computers that may run different
 * systems, through a game room (relay/). One hosts, one joins; both play
 * 600 ticks, give commands, and print the state of their worlds as they go.
 * The two outputs must be the same.
 *
 *   crosstest host CODE        opens a room under this code (GRACE_ROOM does it)
 *   crosstest join CODE        waits for it, up to ten minutes
 *
 * SPDX-License-Identifier: MIT
 */
#include "../net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define TICKS 600
static FwWorld w;

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void told(void)
{
    if (w.tick % 50 == 0) printf("%u %016llx\n", w.tick, (unsigned long long)fw_hash(&w)), fflush(stdout);
}

int main(int argc, char **argv)
{
    char err[200] = "";
    FwNet *n = NULL;
    double begun = now();
    int hosting = argc > 2 && !strcmp(argv[1], "host"), worlds = 0;
    if (argc < 3) return 2;
    if (hosting) {
        FwTable t;
        double last = 0;
        char room[64];
        memset(&t, 0, sizeof t);
        t.mode = FW_ASCENSION;
        t.seat[0].kind = SEAT_PERSON, t.seat[0].deity = D_BRANNOC;
        t.seat[2].kind = SEAT_COMPUTER, t.seat[2].deity = D_PIM, t.seat[2].level = 3;
        for (int g = 3; g < 8; g++) t.seat[g].kind = SEAT_CLOSED;
        snprintf(room, sizeof room, "GRACE_ROOM=%s", argv[2]);
        putenv(room);
        if (!(n = fwn_host(FW_PORT + 9, &t, err, sizeof err))) goto bad;
        fwn_open_room(n);
        while (fwn_table(n)->seat[1].kind != SEAT_PERSON) {
            fwn_poll(n, &w);
            usleep(5000);
            if (now() - begun > 900) { snprintf(err, sizeof err, "nobody came (%s)", fwn_room_trouble(n) ? fwn_room_trouble(n) : fwn_code(n)); goto bad; }
        }
        {
            uint8_t deity[8] = { D_BRANNOC, fwn_table(n)->seat[1].deity, D_PIM }, ai[8] = { 0, 0, 3 };
            fw_generate(&w, 4711, SZ_SMALL);
            fw_match_begin(&w, FW_ASCENSION, RS_NIGHTLY, 6000, deity, ai);
        }
        fwn_start(n, &w);
        told();
        while (w.tick < TICKS) {
            fwn_poll(n, &w);
            if (fwn_table(n)->seat[1].kind != SEAT_PERSON) { snprintf(err, sizeof err, "the other went away"); goto bad; }
            if (now() - last < 0.05 || fwn_hold(n, &w)) { usleep(2000); continue; }
            last = now();
            if (w.tick % 97 == 5) {
                FwCommand c = { 0, 0, P_RAIN, 2, C_POWER, w.vil[0].cx, w.vil[0].cy, 0, 0 };
                fwn_command(n, &w, &c);
            }
            fw_tick(&w, 2);
            w.nfx = 0;
            fwn_ticked(n, &w);
            told();
        }
        /* the other may still be on its way there */
        for (begun = now(); now() - begun < 20 && fwn_table(n)->seat[1].kind == SEAT_PERSON;) fwn_poll(n, &w), usleep(5000);
    } else {
        while (!(n = fwn_join(argv[2], FW_PORT, "Guest", 99, err, sizeof err))) {
            if (now() - begun > 900) goto bad;
            fprintf(stderr, "%s\n", err);
            sleep(5);
        }
        while (!worlds || w.tick < TICKS) {
            fwn_poll(n, &w);
            if (fwn_ended(n)) { snprintf(err, sizeof err, "%s", fwn_ended(n)); goto bad; }
            if (now() - begun > 1500) { snprintf(err, sizeof err, "it takes too long (tick %u)", w.tick); goto bad; }
            if (fwn_world_came(n) && worlds++ == 0) told();
            while (worlds && w.tick < TICKS && w.tick < fwn_allowed(n)) {
                if (w.tick % 83 == 7) {
                    FwCommand c = { 0, 0, P_BLESS, 1, C_POWER, w.vil[1].cx, w.vil[1].cy, 0, 0 };
                    fwn_command(n, &w, &c);
                }
                fw_tick(&w, 3);
                w.nfx = 0;
                fwn_ticked(n, &w);
                told();
            }
            usleep(2000);
        }
        /* sent the world anew: they were not in step */
        if (worlds != 1) { snprintf(err, sizeof err, "out of step: the world was sent %d times", worlds); goto bad; }
        for (begun = now(); now() - begun < 2;) fwn_poll(n, &w), usleep(5000);
    }
    fwn_close(n);
    usleep(500000);
    return 0;
bad:
    fprintf(stderr, "FAILED: %s\n", err);
    return 1;
}
