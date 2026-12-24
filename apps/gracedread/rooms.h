/*
 * Grace & Dread: games between homes, without touching anybody's router. Host
 * and guests each open a connection outward, to a small server that keeps
 * game rooms (relay/); the host's room has a short code, and whoever types
 * the code comes in.
 *
 * To the network game (net.c) none of this shows: each guest is a socket
 * like one that came in at the port, and the host's side of a guest's game
 * a socket like one that was connected to. A thread carries what goes
 * through them to the room and back, over a WebSocket and TLS.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_ROOMS_H
#define FW_ROOMS_H

typedef struct FwRooms FwRooms;

/* the server's address, "wss://host" or "ws://host:port": GRACE_ROOMS
   in the environment, or the one built in; NULL: this build has none */
const char *rm_address(void);

/* 1 if text is a room's code, as people type one ("bcd-fgh"); it is put into
   code (7 bytes) as the server knows it */
int rm_code(const char *text, char *code);
/* the link for a code, to send to a friend: a page that opens the game. An
   invitation or a link pasted where a code is asked for does as well as the
   code. 0: this build has no rooms */
int rm_link(const char *code, char *link, int cap);

/* open a room. Returns at once; the code comes when the server has answered.
   If the line breaks the room is opened again, under the same code */
FwRooms *rm_host(const char *address);
/* the code, or "" */
const char *rm_its_code(FwRooms *r);
/* why there is no code, or NULL while all is well */
const char *rm_trouble(FwRooms *r);
/* a guest who has come in, as a socket, or -1 */
int rm_accept(FwRooms *r);

/* come into a room: a socket to its host, or -1 and the reason in err. Takes
   as long as the server takes to answer, ten seconds at most */
int rm_join(const char *address, const char *code, char *err, int errcap);

/* the host: what is still on its way goes out, then the room is closed. The
   sockets are the caller's to close, before this */
void rm_close(FwRooms *r);

#endif
