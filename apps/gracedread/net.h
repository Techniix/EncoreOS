/*
 * Grace & Dread: network games (docs/design/grace-and-dread.md, "Built for
 * multiplayer"). Lockstep over TCP: every machine runs the same world;
 * only commands travel.
 *
 * The host is the clock and the relay. Players send their commands to
 * the host; the host gives each the tick it will run on (its next one),
 * sends it to every machine and keeps it itself. After the host runs
 * tick T it allows tick T on the others (ALLOW T+1), so a command for a
 * tick always arrives before that tick may run anywhere. A joining
 * machine gets the world as it stands and the commands still waiting.
 * Every 64 ticks the others send a hash of their world; the host
 * compares it with its own and sends the world anew to one that differs.
 *
 * A game begins at a table (pages.h, FwTable): seats for eight gods, who
 * sits there, which god each is, whether they are ready, and the terms.
 * The host's table is sent to all whenever it changes; the others ask for
 * a god and say when they are ready. When the host begins, everyone gets
 * the world. A seat whose player goes away is kept: the computer plays it
 * until they come back, known by a token their machine made up.
 *
 * Between two homes the players meet in a room on a small server that both
 * can reach (rooms.h): a guest who comes that way is a socket like any
 * other here.
 *
 * Open tables make themselves known on the local network with a small UDP
 * broadcast each second (port 47251).
 *
 * Messages: type (1 byte), length (4, little-endian), payload. The world
 * itself is sent as it is in memory: its layout is the same for every
 * 64-bit little-endian machine that we know of (sim.h checks), so a build
 * for another system can sit at the same table if its rules are the same.
 * The first 16 bytes of a greeting never change: "FWHI", the version of
 * this protocol, that of the rules, and the program's.
 *
 * Both sides say something at least once a second. Three seconds of
 * silence and the others are told whom they wait for; after a minute it
 * counts as gone (ten minutes if it said that it would be busy).
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_NET_H
#define FW_NET_H

#include "pages.h"
#include "sim.h"

#define FW_PORT 47250
#define FW_LOOK_PORT 47251
#define FW_NET_VERSION 5      /* 5: the world travels compressed; 4: a greeting that every later version can read; pings */
#define FW_MAX_PEERS (FW_MAX_GODS - 1)   /* the host and seven others: a god each */

typedef struct FwNet FwNet;

/* open a table on port, with t as it stands (seat 0 is the host's); NULL
   and a reason in err on failure */
FwNet *fwn_host(int port, const FwTable *t, char *err, int errcap);
/* let others in from other networks too: a room with a code (rooms.h).
   NULL-safe where this build knows no rooms: then there is no code */
void fwn_open_room(FwNet *n);
/* the host: "BCD-FGH", or "" while there is none; why there is none, or NULL */
const char *fwn_code(FwNet *n);
const char *fwn_room_trouble(FwNet *n);
/* sit down at the table at host:port, or in the room whose code host is. token: this machine's own number, by
   which it is known when it comes back */
FwNet *fwn_join(const char *host, int port, const char *name, uint64_t token, char *err, int errcap);
void fwn_close(FwNet *n);

int fwn_is_host(const FwNet *n);
/* this machine's player number, its seat and its god (fw_god_of_player); the host is 0 */
int fwn_player(const FwNet *n);

/* the table: the host may change it, and then calls fwn_table_changed */
FwTable *fwn_table(FwNet *n);
void fwn_table_changed(FwNet *n);
/* the others: which god, ready or not */
void fwn_want(FwNet *n, int deity, int ready);
/* the host: begin with this world */
void fwn_start(FwNet *n, FwWorld *w);
/* 1, once, when a world has come from the host (at the start, or anew) */
int fwn_world_came(FwNet *n);

/* talk, with a place on the map (x -1: none) */
void fwn_say(FwNet *n, const char *text, int x, int y);
const FwChatLine *fwn_chat(const FwNet *n, int *count);   /* ring of FW_CHAT_LINES; count ever */
/* the host's pause, as the others see it */
void fwn_pause(FwNet *n, int paused);
int fwn_paused(const FwNet *n);

/* this machine will not be heard of for a while (a menu, a dialog): 1; it is back: 0 */
void fwn_busy(FwNet *n, int busy);
/* whom the game waits for, or NULL */
const char *fwn_waiting(const FwNet *n);
/* the host: 1 while someone's machine is so far behind that the world should stand still */
int fwn_hold(const FwNet *n, const FwWorld *w);
/* the host: who sits in a seat, to be kept with the world, and told again when it is opened anew */
uint64_t fwn_token(const FwNet *n, int seat);
void fwn_know(FwNet *n, int seat, uint64_t token);

/* read and write what is waiting; on the host also take new players */
void fwn_poll(FwNet *n, FwWorld *w);
/* a command of this player: the host gives it its tick and sends it to all */
void fwn_command(FwNet *n, FwWorld *w, const FwCommand *c);
/* the others: ticks below this may run */
uint32_t fwn_allowed(const FwNet *n);
/* after every tick */
void fwn_ticked(FwNet *n, FwWorld *w);
/* the line for the status bar, e.g. "Hosting at 192.168.1.5: 3 players" */
const char *fwn_status(const FwNet *n);
/* 0 while the game goes on; else why it ended (the host left) */
const char *fwn_ended(const FwNet *n);

/* tables open on the local network: call often; how many are in out */
int fwn_look(FwFound *out, int max);
void fwn_look_end(void);

#endif
