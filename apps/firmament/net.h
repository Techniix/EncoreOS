/*
 * Firmament: network games (docs/design/firmament.md, "Built for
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
 * compares it with its own and says so if they differ.
 *
 * Messages: type (1 byte), length (4, little-endian), payload. The world
 * itself is sent as it is in memory: every player is an x86-64 EncoreOS
 * machine running the same Firmament.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_NET_H
#define FW_NET_H

#include "sim.h"

#define FW_PORT 47250
#define FW_NET_VERSION 2      /* 2: worlds travel as fw_save snapshots; faith and plagues */
#define FW_MAX_PEERS (FW_MAX_GODS - 1)   /* the host and seven others: a god each */

typedef struct FwNet FwNet;

/* host a game of w on port; NULL and a reason in err on failure */
FwNet *fwn_host(int port, char *err, int errcap);
/* join the game at host:port; on success w holds the host's world */
FwNet *fwn_join(const char *host, int port, FwWorld *w, char *err, int errcap);
void fwn_close(FwNet *n);

int fwn_is_host(const FwNet *n);
/* this machine's player number, which is its god (fw_god_of_player); the host is 0 */
int fwn_player(const FwNet *n);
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

#endif
