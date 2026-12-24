/*
 * Grace & Dread: the pages of the Pantheon window: the title, choosing a god,
 * the table where a match is made ready (alone or with others), trials,
 * the closing page, deeds and help. pages.c draws them into pixels and
 * notes where each button is; main.c owns the window and acts.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_PAGES_H
#define FW_PAGES_H

#include "render.h"

#define FW_PAGE_W 660
#define FW_PAGE_H 460

/* the table a game is made at: the host's, sent to everyone at it */
enum { SEAT_OPEN, SEAT_PERSON, SEAT_COMPUTER, SEAT_CLOSED, SEAT_AWAY };
typedef struct {
    uint8_t kind, deity, level, ready;     /* level: the computer's, 1 to 3 */
    char name[24];
} FwSeat;
typedef struct {
    FwSeat seat[FW_MAX_GODS];
    uint8_t mode;                          /* FW_SANDBOX, FW_ASCENSION, FW_NIGHT */
    uint8_t size, rifts, minutes;          /* minutes 0: no end */
    uint8_t started, almighty, pad[2];
    uint32_t seed;
    char game[32];                         /* whose game it is */
} FwTable;

#define FW_CHAT_LINES 40
typedef struct { uint8_t from; int16_t x, y; char text[120]; double when; } FwChatLine;   /* x -1: no place */

/* games found on the local network */
typedef struct { char address[48], name[32]; uint8_t people, seats, mode, started, other; double seen; } FwFound;    /* other: another version's */
#define FW_MAX_FOUND 8

enum { PG_TITLE, PG_TABLE, PG_JOIN, PG_TRIALS, PG_CLOSING, PG_DEEDS, PG_HELP };

/* what a click on a page means; those with a number have it added */
enum {
    PB_NONE,
    PB_GUIDE, PB_FREE, PB_NIGHT, PB_MATCH, PB_TRIALS, PB_JOIN, PB_OPEN, PB_DEEDS, PB_HELP, PB_BACK, PB_CONTINUE,
    PB_BEGIN, PB_READY, PB_SIZE, PB_RIFTS, PB_MINUTES, PB_ALMIGHTY, PB_SEED, PB_NEW_SEED, PB_HOST, PB_CHAT, PB_NAME,
    PB_ADDRESS, PB_AGAIN, PB_KEEP_PLAYING, PB_HELP_NEXT, PB_CODE,
    PB_GOD = 100,                          /* + D_* */
    PB_SEAT = 120,                         /* + the seat: what sits there */
    PB_LEVEL = 130, PB_SEAT_GOD = 140,
    PB_FOUND = 150, PB_TRIAL = 160,
};

typedef struct {
    int page, hover;                       /* PB_* under the mouse */
    int down;                              /* the button held down, PB_* */
    FwTable table;
    int me;                                /* this machine's seat */
    int host, online;                      /* it may change the table; others may come */
    int can_continue;                      /* there is a world to go back to */
    char net[96];                          /* a line about the network */
    char code[8];                          /* the table's code for friends elsewhere, "" none */
    char code_note[160];                   /* what there is to say instead of it, or of it */
    int rooms;                             /* this build knows of game rooms: codes can be typed */
    const FwChatLine *chat;
    int nchat;
    FwFound found[FW_MAX_FOUND];
    int nfound;
    int trial;                             /* the one chosen */
    uint16_t trials;                       /* bit t: passed */
    uint32_t deeds;                        /* bit DE_* */
    uint16_t gods;                         /* bit D_*: played as */
    int help;                              /* the page of help */
    char name[24];
    const char *typing, *typing_for;       /* a line being typed, and what it is; NULL */
} FwPages;

void fw_render_page(const FwWorld *w, const FwPages *p, uint32_t *px, int stride, uint32_t frame);
/* the button under a point of the page last drawn: PB_*, 0 none */
int fw_page_hit(int x, int y);

#endif
