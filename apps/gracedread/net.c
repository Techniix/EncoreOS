/*
 * Grace & Dread: network games, lockstep over TCP (net.h).
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#define _GNU_SOURCE
#include "sock.h"
#include "net.h"
#include "rooms.h"
#include "squeeze.h"

#ifndef _WIN32
#include <ifaddrs.h>
#include <net/if.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { M_HELLO = 1, M_WORLD, M_CMD, M_ALLOW, M_HASH, M_BYE, M_TABLE, M_WANT, M_CHAT, M_PAUSE, M_PING };

/* the first 16 bytes are the same for ever */
typedef struct { char magic[4]; uint32_t net, rules, build; uint64_t token; char name[24]; } Hello;
typedef struct { char magic[4]; uint32_t net, rules, build; int32_t seat; } Welcome;     /* seat 0: none left, -1: another version */
typedef struct { uint32_t tick; uint8_t busy, pad[3]; } Ping;
typedef struct { uint8_t deity, ready; } Want;
typedef struct { int16_t x, y; uint8_t from; char text[120]; } Talk;
typedef struct { char magic[4]; uint32_t version, id; char name[32]; uint8_t people, seats, mode, started; } Beacon;

/* every build says the same thing in the same bytes */
#define SAME(what, n) _Static_assert((what) == (n), #what)
SAME(sizeof(Hello), 48);
SAME(sizeof(Welcome), 20);
SAME(sizeof(Ping), 8);
SAME(sizeof(Want), 2);
SAME(sizeof(Talk), 126);
SAME(sizeof(Beacon), 48);
SAME(sizeof(FwTable), 268);

typedef struct {
    int fd;
    uint8_t *in;          /* what has arrived, not yet whole messages */
    size_t inlen, incap;
    uint8_t *out;         /* what is waiting to be sent */
    size_t outlen, outcap;
    int seat;             /* the host: which seat it has, 0 none yet */
    int joined;           /* the host: it has the world, and gets the commands */
    double since, heard;  /* when it came to the door; when it was last heard of */
    int busy;             /* it said it would be away for a moment */
    uint32_t tick;        /* the host: how far its world has come */
    uint32_t sent_tick;   /* the host: the world it was last given, and when */
    double sent_at;
} Peer;

struct FwNet {
    int host;
    int listen_fd;
    int player;                   /* this machine's player (and god): the host is 0 */
    Peer peer[FW_MAX_PEERS];      /* the host: the others; the others: [0] = host */
    uint32_t allowed;
    uint64_t hashes[16];          /* the host's, for ticks that are multiples of 64 */
    uint32_t hash_ticks[16];
    char status[160];
    char ended[120];
    char address[64];
    FwTable table;
    uint64_t token[FW_MAX_GODS];  /* the host: who has sat where */
    FwChatLine chat[FW_CHAT_LINES];
    int nchat;
    double away_at[FW_MAX_GODS];  /* the host: when a seat was left */
    uint16_t ncmds[FW_MAX_GODS];  /* the host: commands of this tick, by player */
    FwCommand *due;               /* the others: commands for ticks to come, in order */
    int ndue, capdue;
    int busy;
    double pinged_at;
    char waiting[64];
    int came, paused, beacon_fd;
    double beacon_at;
    FwRooms *rooms;               /* the host: the room for those from other networks */
    char code[8];
    uint32_t id;                  /* tells its beacon apart, whatever address it comes from */
};

static double wall(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void put(Peer *p, int type, const void *data, uint32_t len)
{
    uint8_t h[5];
    if (p->fd < 0)
        return;
    if (p->outlen + 5 + len > p->outcap) {
        size_t cap = (p->outlen + 5 + len) * 2;
        uint8_t *o = realloc(p->out, cap);
        if (!o)
            return;
        p->out = o;
        p->outcap = cap;
    }
    h[0] = (uint8_t)type;
    memcpy(h + 1, &len, 4);
    memcpy(p->out + p->outlen, h, 5);
    memcpy(p->out + p->outlen + 5, data, len);
    p->outlen += 5 + len;
}

static void drop(Peer *p)
{
    if (p->fd >= 0)
        sk_close(p->fd);
    p->fd = -1;
    p->inlen = p->outlen = 0;
    p->joined = 0;
    p->seat = 0;
}

static void flush(Peer *p)
{
    while (p->fd >= 0 && p->outlen) {
        long k = sk_send(p->fd, p->out, p->outlen);
        if (k < 0) {
            if (!sk_again())
                drop(p);
            return;
        }
        memmove(p->out, p->out + k, p->outlen - (size_t)k);
        p->outlen -= (size_t)k;
    }
}

static void setup_fd(int fd)
{
    sk_nonblock(fd);
    sk_set(fd, IPPROTO_TCP, TCP_NODELAY, 1);      /* a room's socket has no such thing */
}

/* the machine's address on the LAN, for the host's status line */
static void local_address(char *out, size_t cap)
{
#ifdef _WIN32
    /* the address a word to the outside would go from (nothing is sent) */
    struct sockaddr_in a;
    int s = sk_new(AF_INET, SOCK_DGRAM);
    socklen_t len = sizeof a;
    snprintf(out, cap, "this computer");
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(9);
    a.sin_addr.s_addr = htonl(0xc0000201u);             /* 192.0.2.1, nobody's */
    if (s >= 0 && connect(s, (struct sockaddr *)&a, sizeof a) == 0 && getsockname(s, (struct sockaddr *)&a, &len) == 0)
        inet_ntop(AF_INET, &a.sin_addr, out, (socklen_t)cap);
    if (s >= 0) sk_close(s);
#else
    struct ifaddrs *ifs, *i;
    snprintf(out, cap, "this computer");
    if (getifaddrs(&ifs) != 0)
        return;
    for (i = ifs; i; i = i->ifa_next)
        if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET &&
            !(i->ifa_flags & IFF_LOOPBACK)) {
            inet_ntop(AF_INET, &((struct sockaddr_in *)(void *)i->ifa_addr)->sin_addr, out, (socklen_t)cap);
            break;
        }
    freeifaddrs(ifs);
#endif
}

FwNet *fwn_host(int port, const FwTable *t, char *err, int errcap)
{
    FwNet *n = calloc(1, sizeof *n);
    struct sockaddr_in a;
    if (!n)
        return NULL;
    sk_start();
    n->host = 1;
    n->table = *t;
    n->id = (uint32_t)fw_mix((uint64_t)(wall() * 1e6) ^ ((uint64_t)getpid() << 40));
    n->beacon_fd = sk_new(AF_INET, SOCK_DGRAM);
    if (n->beacon_fd >= 0) sk_nonblock(n->beacon_fd), sk_set(n->beacon_fd, SOL_SOCKET, SO_BROADCAST, 1);
    for (int i = 0; i < FW_MAX_PEERS; i++)
        n->peer[i].fd = -1;
    n->listen_fd = sk_new(AF_INET, SOCK_STREAM);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
#ifdef _WIN32
    sk_set(n->listen_fd, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, 1);
#else
    sk_set(n->listen_fd, SOL_SOCKET, SO_REUSEADDR, 1);
#endif
    if (n->listen_fd < 0 || bind(n->listen_fd, (struct sockaddr *)&a, sizeof a) < 0 ||
        listen(n->listen_fd, 4) < 0) {
        snprintf(err, (size_t)errcap, "Port %d could not be opened (%s).", port, sk_why());
        if (n->listen_fd >= 0)
            sk_close(n->listen_fd);
        if (n->beacon_fd >= 0)
            sk_close(n->beacon_fd);
        free(n);
        return NULL;
    }
    sk_nonblock(n->listen_fd);
    local_address(n->address, sizeof n->address);
    return n;
}

/* read until a whole message of the given type is in; blocking, with a
   time limit (joining only) */
/* 1: it is there; 0: something else came; -1: nothing in time; -2: the line was cut */
static int wait_message(Peer *p, int want, uint8_t **payload, uint32_t *len, int ms)
{
    for (;;) {
        SkPoll pf = { .fd = p->fd, .events = POLLIN };
        if (p->inlen >= 5) {
            uint32_t l;
            memcpy(&l, p->in + 1, 4);
            if (p->inlen >= 5 + (size_t)l) {
                if (p->in[0] != want)
                    return 0;
                *payload = p->in + 5;
                *len = l;
                return 1;
            }
        }
        if (p->inlen + 65536 > p->incap) {
            size_t cap = p->incap ? p->incap * 2 : 1 << 20;
            uint8_t *q = realloc(p->in, cap);
            if (!q)
                return 0;
            p->in = q;
            p->incap = cap;
        }
        if (sk_poll(&pf, 1, ms) <= 0)
            return -1;
        {
            long k = sk_recv(p->fd, p->in + p->inlen, p->incap - p->inlen);
            if (k <= 0)
                return -2;
            p->inlen += (size_t)k;
        }
    }
}

static void greeting(char *magic, uint32_t *net, uint32_t *rules, uint32_t *build)
{
    memcpy(magic, "FWHI", 4);
    *net = FW_NET_VERSION, *rules = FW_RULES, *build = FW_BUILD;
}

static void consume(Peer *p, uint32_t len)
{
    memmove(p->in, p->in + 5 + len, p->inlen - 5 - len);
    p->inlen -= 5 + (size_t)len;
}

/* what comes from outside is held to what a table can be */
static void table_sane(FwTable *t)
{
    for (int g = 0; g < FW_MAX_GODS; g++) {
        FwSeat *s = &t->seat[g];
        if (s->kind > SEAT_AWAY) s->kind = SEAT_CLOSED;
        if (s->deity > D_ALL) s->deity = 0;
        if (s->level > 3) s->level = 3;
        s->name[sizeof s->name - 1] = 0;
        for (char *p = s->name; *p; p++)
            if ((unsigned char)*p < 32 || (unsigned char)*p > 126) *p = '?';
    }
    if (t->mode > FW_TRIAL) t->mode = FW_SANDBOX;
    if (t->size >= SZ_COUNT) t->size = SZ_SMALL;
    if (t->rifts >= RS_COUNT) t->rifts = RS_OFF;
    t->game[sizeof t->game - 1] = 0;
}

FwNet *fwn_join(const char *host, int port, const char *name, uint64_t token, char *err, int errcap)
{
    FwNet *n = calloc(1, sizeof *n);
    struct addrinfo hints, *res = NULL;
    char ps[16], where[64], code[8], *colon;
    uint8_t *pl;
    uint32_t len;
    Hello hello;
    Peer *p;
    int got;
    if (!n)
        return NULL;
    sk_start();
    for (int i = 0; i < FW_MAX_PEERS; i++)
        n->peer[i].fd = -1;
    n->listen_fd = n->beacon_fd = -1;
    p = &n->peer[0];
    if (rm_code(host, code)) {
        if (!rm_address()) {
            snprintf(err, (size_t)errcap, "This version cannot join by code yet.");
            fwn_close(n);
            return NULL;
        }
        p->fd = rm_join(rm_address(), code, err, errcap);
        if (p->fd < 0) {
            fwn_close(n);
            return NULL;
        }
        snprintf(where, sizeof where, "%.3s-%.3s", code, code + 3);
        goto connected;
    }
    /* "address" or "address:port" */
    snprintf(where, sizeof where, "%s", host);
    if ((colon = strchr(where, ':')) && !strchr(colon + 1, ':') && atoi(colon + 1) > 0) {
        port = atoi(colon + 1);
        *colon = 0;
    }
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(ps, sizeof ps, "%d", port);
    if (getaddrinfo(where, ps, &hints, &res) != 0 || !res) {
        snprintf(err, (size_t)errcap, "The address \"%s\" was not found.", where);
        fwn_close(n);
        return NULL;
    }
    p->fd = sk_new(res->ai_family, SOCK_STREAM);
    /* a machine that is not there should not hold the program up for minutes */
    if (p->fd >= 0) sk_patience(p->fd, 6);
    if (p->fd < 0 || connect(p->fd, res->ai_addr, (socklen_t)res->ai_addrlen) < 0) {
        snprintf(err, (size_t)errcap, "No game answered at %s (%s).", where, sk_why());
        freeaddrinfo(res);
        fwn_close(n);
        return NULL;
    }
    freeaddrinfo(res);
connected:
    memset(&hello, 0, sizeof hello);
    greeting(hello.magic, &hello.net, &hello.rules, &hello.build);
    hello.token = token;
    snprintf(hello.name, sizeof hello.name, "%s", name);
    put(p, M_HELLO, &hello, sizeof hello);
    flush(p);
    /* the host's hello: its version and which seat this is */
    got = wait_message(p, M_HELLO, &pl, &len, 8000);
    if (got <= 0) {
        snprintf(err, (size_t)errcap, got == -1 ? "%s does not answer. Its host may be busy with a menu or a dialog: try again in a moment." :
                 got == -2 ? "%s hung up. Its table may be full, or its version of the game an older one." : "What answers at %s is not Grace & Dread.", where);
        fwn_close(n);
        return NULL;
    }
    if (len < 16 || memcmp(pl, "FWHI", 4) != 0) {
        snprintf(err, (size_t)errcap, "The game at %s is an older version than yours: both need the same one.", where);
        fwn_close(n);
        return NULL;
    }
    {
        uint32_t v[3];
        memcpy(v, pl + 4, 12);
        if (v[0] != FW_NET_VERSION || v[1] != FW_RULES || len < sizeof(Welcome)) {
            int newer = v[2] != FW_BUILD ? v[2] > FW_BUILD : v[0] != FW_NET_VERSION ? v[0] > FW_NET_VERSION : v[1] > FW_RULES;
            snprintf(err, (size_t)errcap, "The game at %s is %s version than yours (%u.%u.%u; yours is %u.%u.%u): both need the same one.", where,
                     newer ? "a newer" : "an older", v[2] / 100 % 100, v[2] / 10 % 10, v[2] % 10, FW_BUILD / 100, FW_BUILD / 10 % 10, FW_BUILD % 10);
            fwn_close(n);
            return NULL;
        }
    }
    {
        Welcome wl;
        memcpy(&wl, pl, sizeof wl);
        n->player = wl.seat;
    }
    consume(p, len);
    if (n->player < 1 || n->player >= FW_MAX_GODS) {
        snprintf(err, (size_t)errcap, "The game at %s has no seat left.", where);
        fwn_close(n);
        return NULL;
    }
    if (wait_message(p, M_TABLE, &pl, &len, 8000) != 1 || len != sizeof n->table) {
        snprintf(err, (size_t)errcap, "The table did not arrive from %s.", where);
        fwn_close(n);
        return NULL;
    }
    memcpy(&n->table, pl, sizeof n->table);
    consume(p, len);
    table_sane(&n->table);
    setup_fd(p->fd);
    p->heard = p->since = wall();
    snprintf(n->address, sizeof n->address, "%s", where);
    return n;
}

void fwn_close(FwNet *n)
{
    if (!n)
        return;
    for (int i = 0; i < FW_MAX_PEERS; i++) {
        Peer *p = &n->peer[i];
        if (p->fd >= 0) {
            put(p, M_BYE, "", 0);
            flush(p);
        }
        drop(p);
        free(p->in);
        free(p->out);
    }
    rm_close(n->rooms);
    if (n->listen_fd >= 0)
        sk_close(n->listen_fd);
    if (n->beacon_fd >= 0)
        sk_close(n->beacon_fd);
    free(n->due);
    free(n);
}

void fwn_open_room(FwNet *n)
{
    if (n->host && !n->rooms && rm_address()) n->rooms = rm_host(rm_address());
}

const char *fwn_code(FwNet *n)
{
    const char *c = n->rooms ? rm_its_code(n->rooms) : "";
    n->code[0] = 0;
    if (c[0]) snprintf(n->code, sizeof n->code, "%.3s-%.3s", c, c + 3);
    return n->code;
}

const char *fwn_room_trouble(FwNet *n) { return n->rooms ? rm_trouble(n->rooms) : NULL; }

int fwn_is_host(const FwNet *n) { return n->host; }
uint32_t fwn_allowed(const FwNet *n) { return n->allowed; }
const char *fwn_ended(const FwNet *n) { return n->ended[0] ? n->ended : NULL; }

static int players(const FwNet *n)
{
    int k = 1;
    for (int i = 0; i < FW_MAX_PEERS; i++)
        k += n->peer[i].fd >= 0 && n->peer[i].seat;
    return k;
}

const char *fwn_status(const FwNet *n)
{
    FwNet *m = (FwNet *)n;
    if (n->host && fwn_code(m)[0])
        snprintf(m->status, sizeof m->status, "Hosting, code %s: %d player%s", n->code, players(n), players(n) == 1 ? "" : "s");
    else if (n->host)
        snprintf(m->status, sizeof m->status, "Hosting at %s: %d player%s", n->address, players(n), players(n) == 1 ? "" : "s");
    else if (fwn_waiting(n))
        snprintf(m->status, sizeof m->status, "Waiting for %s...", fwn_waiting(n));
    else
        snprintf(m->status, sizeof m->status, "In %s%s", n->table.game[0] ? n->table.game : n->address,
                 n->paused ? ", paused by the host" : "");
    return m->status;
}

/* the host: send c, with its tick, to everyone, and keep it */
static void broadcast_command(FwNet *n, FwWorld *w, FwCommand c, int player)
{
    /* no one needs more in a tenth of a second, and there is room for no more */
    if (n->ncmds[player & 7] >= 40)
        return;
    n->ncmds[player & 7]++;
    c.tick = w->tick;            /* the host's next tick */
    c.player = (uint8_t)player;
    for (int i = 0; i < FW_MAX_PEERS; i++)
        if (n->peer[i].joined)
            put(&n->peer[i], M_CMD, &c, sizeof c);
    fw_command(w, &c);
}

void fwn_command(FwNet *n, FwWorld *w, const FwCommand *c)
{
    if (n->host)
        broadcast_command(n, w, *c, 0);
    else
        put(&n->peer[0], M_CMD, c, sizeof *c);
}

/* ------------------------------------------------------------ the table */

FwTable *fwn_table(FwNet *n) { return &n->table; }
int fwn_paused(const FwNet *n) { return n->paused; }
int fwn_world_came(FwNet *n) { int c = n->came; n->came = 0; return c; }

const FwChatLine *fwn_chat(const FwNet *n, int *count)
{
    *count = n->nchat;
    return n->chat;
}

static void chat_line(FwNet *n, int from, int x, int y, const char *text)
{
    FwChatLine *l = &n->chat[n->nchat++ % FW_CHAT_LINES];
    l->from = (uint8_t)from;
    l->x = (int16_t)x;
    l->y = (int16_t)y;
    l->when = wall();
    snprintf(l->text, sizeof l->text, "%s", text);
    for (char *p = l->text; *p; p++)
        if ((unsigned char)*p < 32 || (unsigned char)*p > 126) *p = '?';
}

/* the host: to everyone who has a seat, but one (-1: all) */
static void to_all(FwNet *n, int type, const void *data, uint32_t len, int but)
{
    for (int i = 0; i < FW_MAX_PEERS; i++)
        if (n->peer[i].fd >= 0 && n->peer[i].seat && i != but) put(&n->peer[i], type, data, len);
}

void fwn_table_changed(FwNet *n)
{
    if (n->host) to_all(n, M_TABLE, &n->table, sizeof n->table, -1);
}

void fwn_want(FwNet *n, int deity, int ready)
{
    Want w = { (uint8_t)deity, (uint8_t)(ready != 0) };
    if (!n->host) put(&n->peer[0], M_WANT, &w, sizeof w);
}

void fwn_say(FwNet *n, const char *text, int x, int y)
{
    Talk t;
    memset(&t, 0, sizeof t);
    t.x = (int16_t)x;
    t.y = (int16_t)y;
    snprintf(t.text, sizeof t.text, "%s", text);
    if (n->host) {
        chat_line(n, 0, x, y, text);
        to_all(n, M_CHAT, &t, sizeof t, -1);
    } else {
        put(&n->peer[0], M_CHAT, &t, sizeof t);
    }
}

/* a line from the game itself */
static void announce(FwNet *n, const char *text)
{
    Talk t;
    memset(&t, 0, sizeof t);
    t.x = t.y = -1;
    t.from = 255;
    snprintf(t.text, sizeof t.text, "%s", text);
    chat_line(n, 255, -1, -1, text);
    to_all(n, M_CHAT, &t, sizeof t, -1);
}

void fwn_pause(FwNet *n, int paused)
{
    uint8_t b = paused != 0;
    if (!n->host || n->paused == paused)
        return;
    n->paused = paused;
    to_all(n, M_PAUSE, &b, 1, -1);
}

/* again: the world has not changed since the last call */
static void send_world(Peer *p, FwWorld *w, int again)
{
    static uint8_t *snap, *small;
    static size_t smalllen;
    size_t len;
    if (!again) {
        free(small);
        small = NULL;
    }
    if (p->outlen > (64u << 20)) {
        drop(p);                     /* it takes nothing any more */
        return;
    }
    if (!snap)
        snap = malloc(fw_save_bound());
    if (!small) {
        len = snap ? fw_save(w, snap, fw_save_bound()) : 0;
        if (len) small = fw_squeeze(snap, len, &smalllen);
    }
    if (!small) {
        drop(p);
        return;
    }
    put(p, M_WORLD, small, (uint32_t)smalllen);
    for (int k = 0; k < w->ncmd; k++)
        put(p, M_CMD, &w->cmd[k], sizeof w->cmd[k]);
    p->joined = 1;
    p->tick = p->sent_tick = w->tick;
    p->sent_at = wall();
}

void fwn_start(FwNet *n, FwWorld *w)
{
    if (!n->host)
        return;
    n->table.started = 1;
    n->paused = 0;
    fwn_table_changed(n);
    for (int i = 0, sent = 0; i < FW_MAX_PEERS; i++)
        if (n->peer[i].fd >= 0 && n->peer[i].seat) send_world(&n->peer[i], w, sent++);
}

/* the host: a player is gone. Before the start the seat opens again; once
   it is under way the computer minds it until they come back */
static void left(FwNet *n, FwWorld *w, int seat)
{
    FwSeat *s = &n->table.seat[seat];
    char t[80];
    if (seat < 1 || s->kind != SEAT_PERSON)
        return;
    snprintf(t, sizeof t, "%s has left.", s->name);
    if (n->table.started) {
        s->kind = SEAT_AWAY;
        n->away_at[seat] = wall();
        if (w->mode >= FW_ASCENSION) {
            FwCommand c = { 0, 0, 0, 0, C_AI, (int16_t)seat, 2, 0, 0 };
            broadcast_command(n, w, c, 0);
            snprintf(t, sizeof t, "%s has left. The computer minds the seat.", s->name);
        }
    } else {
        memset(s, 0, sizeof *s);
        n->token[seat] = 0;
    }
    announce(n, t);
    fwn_table_changed(n);
}

static int god_free(const FwTable *t, int seat, int d)
{
    if (d <= D_NONE || d > D_ALL || (d == D_ALL && t->mode >= FW_ASCENSION))
        return 0;
    for (int g = 0; g < FW_MAX_GODS && t->mode == FW_ASCENSION; g++)
        if (g != seat && t->seat[g].deity == d && (t->seat[g].kind == SEAT_PERSON || t->seat[g].kind == SEAT_COMPUTER || t->seat[g].kind == SEAT_AWAY))
            return 0;
    return 1;
}

/* the host: someone at the door */
static void seat_them(FwNet *n, FwWorld *w, int i, const uint8_t *pl, uint32_t len)
{
    Peer *p = &n->peer[i];
    Hello h;
    int seat = 0, back = 0;
    Welcome reply;
    char t[96];
    memset(&reply, 0, sizeof reply);
    greeting(reply.magic, &reply.net, &reply.rules, &reply.build);
    memset(&h, 0, sizeof h);
    if (len >= 16) memcpy(&h, pl, 16);
    if (len != sizeof h || memcmp(h.magic, "FWHI", 4) != 0 || h.net != FW_NET_VERSION || h.rules != FW_RULES) {
        reply.seat = -1;
        put(p, M_HELLO, &reply, sizeof reply);
        flush(p);
        drop(p);
        return;
    }
    memcpy(&h, pl, sizeof h);
    h.name[sizeof h.name - 1] = 0;
    for (int g = 1; g < FW_MAX_GODS && !seat; g++)
        if (h.token && n->token[g] == h.token && (n->table.seat[g].kind == SEAT_AWAY || n->table.seat[g].kind == SEAT_PERSON)) {
            /* theirs, even if we had not noticed yet that they were gone */
            for (int k = 0; k < FW_MAX_PEERS; k++)
                if (k != i && n->peer[k].fd >= 0 && n->peer[k].seat == g) drop(&n->peer[k]);
            seat = g, back = 1;
        }
    for (int g = 1; g < FW_MAX_GODS && !seat; g++)
        if (n->table.seat[g].kind == SEAT_OPEN) seat = g;
    /* a match under way: a seat the computer has had from the start can be taken over */
    for (int g = 1; g < FW_MAX_GODS && !seat && n->table.started; g++)
        if (n->table.seat[g].kind == SEAT_COMPUTER) seat = g;
    /* or that of one who went home and has not been seen for a while */
    for (int g = 1; g < FW_MAX_GODS && !seat && n->table.started; g++)
        if (n->table.seat[g].kind == SEAT_AWAY && (!n->token[g] || wall() - n->away_at[g] > 120)) seat = g;
    reply.seat = seat;
    put(p, M_HELLO, &reply, sizeof reply);
    if (!seat) {
        flush(p);
        drop(p);
        return;
    }
    {
        FwSeat *s = &n->table.seat[seat];
        s->kind = SEAT_PERSON;
        s->ready = 0;
        snprintf(s->name, sizeof s->name, "%s", h.name[0] ? h.name : "A player");
        for (char *q = s->name; *q; q++)
            if ((unsigned char)*q < 32 || (unsigned char)*q > 126) *q = '?';
        if (!s->deity)
            for (int d = D_MAREN; d < D_ALL && !s->deity; d++)
                if (god_free(&n->table, seat, d)) s->deity = (uint8_t)d;
        snprintf(t, sizeof t, "%s %s.", s->name, back ? "is back" : "sits down");
    }
    n->token[seat] = h.token;
    p->seat = seat;
    put(p, M_TABLE, &n->table, sizeof n->table);
    announce(n, t);
    fwn_table_changed(n);
    if (n->table.started) {
        send_world(p, w, 0);
        if (n->paused) {
            uint8_t b = 1;
            put(p, M_PAUSE, &b, 1);
        }
        if (w->pan.god[seat].joined) {
            FwCommand c = { 0, 0, 0, 0, C_AI, (int16_t)seat, 0, 0, 0 };
            broadcast_command(n, w, c, 0);
        } else {
            FwCommand c = { 0, 0, n->table.seat[seat].deity, 0, C_GOD, 0, 0, 0, 0 };
            broadcast_command(n, w, c, seat);
        }
    }
}

static void handle(FwNet *n, FwWorld *w, int i, int type, uint8_t *pl, uint32_t len)
{
    Peer *p = &n->peer[i];
    if (type == M_BYE) {
        int seat = p->seat;
        if (!n->host)
            snprintf(n->ended, sizeof n->ended, "The host ended the game.");
        drop(p);
        if (n->host) left(n, w, seat);
        return;
    }
    if (n->host) {
        if (type == M_HELLO && !p->seat) {
            seat_them(n, w, i, pl, len);
        } else if (!p->seat) {
            drop(p);
        } else if (type == M_WANT && len == sizeof(Want)) {
            Want q;
            FwSeat *s = &n->table.seat[p->seat];
            memcpy(&q, pl, sizeof q);
            if (n->table.started)
                return;
            if (god_free(&n->table, p->seat, q.deity)) s->deity = q.deity;
            s->ready = q.ready && s->deity;
            fwn_table_changed(n);
        } else if (type == M_CHAT && len == sizeof(Talk)) {
            Talk t;
            memcpy(&t, pl, sizeof t);
            t.text[sizeof t.text - 1] = 0;
            t.from = (uint8_t)p->seat;
            chat_line(n, t.from, t.x, t.y, t.text);
            to_all(n, M_CHAT, &t, sizeof t, -1);
        } else if (type == M_CMD && len == sizeof(FwCommand) && p->joined) {
            FwCommand c;
            memcpy(&c, pl, sizeof c);
            /* the world's terms are the host's */
            if (c.op != C_LAW && c.op != C_RIFTS && c.op != C_AI && c.op != C_KEEP_ON)
                broadcast_command(n, w, c, p->seat);
        } else if (type == M_PING && len == sizeof(Ping)) {
            Ping q;
            memcpy(&q, pl, sizeof q);
            p->busy = q.busy;
            if (q.tick > p->tick) p->tick = q.tick;
        } else if (type == M_HASH && len == 12 && p->joined) {
            uint32_t t;
            uint64_t h;
            memcpy(&t, pl, 4);
            memcpy(&h, pl + 4, 8);
            /* what it says of a time before the world it was sent says nothing */
            if (t <= p->sent_tick || wall() - p->sent_at < 0.3)
                return;
            for (int k = 0; k < 16; k++)
                if (n->hash_ticks[k] == t && n->hashes[k] != h) {
                    /* out of step: it gets the world as it is */
                    send_world(p, w, 0);
                    break;
                }
        }
        return;
    }
    if (type == M_CMD && len == sizeof(FwCommand)) {
        FwCommand c;
        memcpy(&c, pl, sizeof c);
        if (n->ndue == n->capdue) {
            int cap = n->capdue ? n->capdue * 2 : 256;
            FwCommand *q = realloc(n->due, sizeof *q * (size_t)cap);
            if (!q) return;
            n->due = q, n->capdue = cap;
        }
        n->due[n->ndue++] = c;
    } else if (type == M_ALLOW && len == 4) {
        memcpy(&n->allowed, pl, 4);
    } else if (type == M_WORLD) {
        static uint8_t *raw;
        size_t rawlen;
        if (!raw) raw = malloc(fw_save_bound());
        rawlen = raw ? fw_unsqueeze(raw, fw_save_bound(), pl, len) : 0;
        n->ndue = 0;                 /* what is still to come follows it */
        if (rawlen && fw_load(w, raw, rawlen)) {
            n->allowed = w->tick;
            n->came = 1;
        } else {
            snprintf(n->ended, sizeof n->ended, "The world did not arrive whole.");
        }
    } else if (type == M_TABLE && len == sizeof n->table) {
        memcpy(&n->table, pl, sizeof n->table);
        table_sane(&n->table);
    } else if (type == M_CHAT && len == sizeof(Talk)) {
        Talk t;
        memcpy(&t, pl, sizeof t);
        t.text[sizeof t.text - 1] = 0;
        chat_line(n, t.from, t.x, t.y, t.text);
    } else if (type == M_PAUSE && len == 1) {
        n->paused = pl[0];
    } else if (type == M_PING && len == sizeof(Ping)) {
        Ping q;
        memcpy(&q, pl, sizeof q);
        p->busy = q.busy;
    }
}

/* the others: the commands whose tick has come go into the world */
static void feed(FwNet *n, FwWorld *w)
{
    int k = 0, kept = 0;
    if (n->host) return;
    for (; k < n->ndue; k++) {
        if (n->due[k].tick <= w->tick) fw_command(w, &n->due[k]);
        else n->due[kept++] = n->due[k];
    }
    n->ndue = kept;
}

static void ping(FwNet *n, const FwWorld *w)
{
    Ping q = { w->tick, (uint8_t)n->busy, { 0 } };
    n->pinged_at = wall();
    for (int i = 0; i < FW_MAX_PEERS; i++)
        if (n->peer[i].fd >= 0 && (!n->host || n->peer[i].seat)) put(&n->peer[i], M_PING, &q, sizeof q);
}

void fwn_busy(FwNet *n, int busy)
{
    static FwWorld none;
    if (!n || n->busy == (busy != 0)) return;
    n->busy = busy != 0;
    ping(n, &none);
    for (int i = 0; i < FW_MAX_PEERS; i++) flush(&n->peer[i]);
}

const char *fwn_waiting(const FwNet *n)
{
    FwNet *m = (FwNet *)n;
    double t = wall();
    for (int i = 0; i < FW_MAX_PEERS; i++) {
        const Peer *p = &n->peer[i];
        if (p->fd < 0 || (n->host && !p->seat) || t - p->heard < 3) continue;
        snprintf(m->waiting, sizeof m->waiting, "%s%s", n->table.seat[n->host ? p->seat : 0].name, p->busy ? " (busy)" : "");
        return n->waiting;
    }
    return NULL;
}

int fwn_hold(const FwNet *n, const FwWorld *w)
{
    double t = wall();
    for (int i = 0; n->host && i < FW_MAX_PEERS; i++) {
        const Peer *p = &n->peer[i];
        /* only for those who are there and working on it */
        if (p->fd >= 0 && p->joined && t - p->heard < 3 && w->tick > p->tick + 40) return p->seat;
    }
    return 0;
}

uint64_t fwn_token(const FwNet *n, int seat) { return n->token[seat & 7]; }
void fwn_know(FwNet *n, int seat, uint64_t token) { n->token[seat & 7] = token; }

/* the host: this table is here */
static void beacon(FwNet *n)
{
    Beacon b;
#ifndef _WIN32
    struct ifaddrs *ifs, *i;
#endif
    double t = wall();
    if (n->beacon_fd < 0 || t - n->beacon_at < 1.0)
        return;
    n->beacon_at = t;
    memset(&b, 0, sizeof b);
    memcpy(b.magic, "FWLN", 4);
    b.version = FW_NET_VERSION * 1000 + FW_RULES;
    b.id = n->id;
    snprintf(b.name, sizeof b.name, "%s", n->table.game);
    for (int g = 0; g < FW_MAX_GODS; g++) {
        b.people += n->table.seat[g].kind == SEAT_PERSON;
        b.seats += n->table.seat[g].kind != SEAT_CLOSED;
    }
    b.mode = n->table.mode;
    b.started = n->table.started;
#ifdef _WIN32
    {
        static const uint32_t to[2] = { 0xffffffffu, 0x7f000001u };
        for (int k = 0; k < 2; k++) {
            struct sockaddr_in a;
            memset(&a, 0, sizeof a);
            a.sin_family = AF_INET;
            a.sin_port = htons(FW_LOOK_PORT);
            a.sin_addr.s_addr = htonl(to[k]);
            sendto(n->beacon_fd, (const char *)&b, sizeof b, 0, (struct sockaddr *)&a, sizeof a);
        }
    }
#else
    if (getifaddrs(&ifs) != 0)
        return;
    for (i = ifs; i; i = i->ifa_next) {
        struct sockaddr_in a;
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP))
            continue;
        if (i->ifa_flags & IFF_LOOPBACK) memcpy(&a, i->ifa_addr, sizeof a);
        else if ((i->ifa_flags & IFF_BROADCAST) && i->ifa_broadaddr) memcpy(&a, i->ifa_broadaddr, sizeof a);
        else continue;
        a.sin_port = htons(FW_LOOK_PORT);
        sendto(n->beacon_fd, &b, sizeof b, 0, (struct sockaddr *)&a, sizeof a);
    }
    freeifaddrs(ifs);
#endif
}

static int gLook = -1;

int fwn_look(FwFound *out, int max)
{
    static FwFound f[FW_MAX_FOUND];
    static uint32_t ids[FW_MAX_FOUND];
    static int nf;
    double t = wall();
    int k = 0;
    if (gLook < 0) {
        struct sockaddr_in a;
        nf = 0;
        sk_start();
        gLook = sk_new(AF_INET, SOCK_DGRAM);
        memset(&a, 0, sizeof a);
        a.sin_family = AF_INET;
        a.sin_port = htons(FW_LOOK_PORT);
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        if (gLook >= 0) {
            sk_nonblock(gLook);
            sk_set(gLook, SOL_SOCKET, SO_REUSEADDR, 1);
#ifdef __APPLE__
            sk_set(gLook, SOL_SOCKET, SO_REUSEPORT, 1);
#endif
            if (bind(gLook, (struct sockaddr *)&a, sizeof a) < 0) {
                sk_close(gLook);
                gLook = -1;
            }
        }
    }
    for (;;) {
        Beacon b;
        struct sockaddr_in from;
        socklen_t fl = sizeof from;
        char ad[48];
        int at = -1;
        long got = gLook < 0 ? -1 : (long)recvfrom(gLook, (void *)&b, sizeof b, 0, (struct sockaddr *)&from, &fl);
        if (got < 0)
            break;
        if (got != sizeof b || memcmp(b.magic, "FWLN", 4) != 0)
            continue;
        inet_ntop(AF_INET, &from.sin_addr, ad, sizeof ad);
        for (int i = 0; i < nf; i++)
            if (ids[i] == b.id) at = i;
        if (at < 0 && nf < FW_MAX_FOUND) at = nf++, ids[at] = 0;
        if (at < 0)
            continue;
        /* a machine with several addresses: keep the first, but not its loopback */
        if (ids[at] == b.id && f[at].address[0] && strncmp(f[at].address, "127.", 4) != 0)
            snprintf(ad, sizeof ad, "%s", f[at].address);
        ids[at] = b.id;
        b.name[sizeof b.name - 1] = 0;
        for (char *p = b.name; *p; p++)
            if ((unsigned char)*p < 32 || (unsigned char)*p > 126) *p = '?';
        memset(&f[at], 0, sizeof f[at]);
        snprintf(f[at].address, sizeof f[at].address, "%s", ad);
        snprintf(f[at].name, sizeof f[at].name, "%s", b.name[0] ? b.name : "A game");
        f[at].people = b.people;
        f[at].seats = b.seats;
        f[at].mode = b.mode;
        f[at].started = b.started;
        f[at].other = b.version != FW_NET_VERSION * 1000 + FW_RULES;
        f[at].seen = t;
    }
    /* gone quiet: gone */
    for (int i = 0; i < nf; i++)
        if (t - f[i].seen < 5) ids[k] = ids[i], f[k++] = f[i];
    nf = k;
    for (int i = 0; i < nf && i < max; i++) out[i] = f[i];
    return nf < max ? nf : max;
}

void fwn_look_end(void)
{
    if (gLook >= 0) sk_close(gLook);
    gLook = -1;
}

void fwn_poll(FwNet *n, FwWorld *w)
{
    double t = wall();
    if (t - n->pinged_at >= 1) ping(n, w);
    if (n->host) {
        int fd;
        beacon(n);
        while ((fd = sk_accept(n->listen_fd)) >= 0 || (n->rooms && (fd = rm_accept(n->rooms)) >= 0)) {
            int placed = 0;
            for (int i = 0; i < FW_MAX_PEERS && !placed; i++)
                if (n->peer[i].fd < 0) {
                    setup_fd(fd);
                    n->peer[i].fd = fd;
                    n->peer[i].inlen = n->peer[i].outlen = 0;
                    n->peer[i].joined = 0;
                    n->peer[i].seat = n->peer[i].busy = 0;
                    n->peer[i].since = n->peer[i].heard = t;
                    placed = 1;
                }
            if (!placed)
                sk_close(fd);
        }
    }
    for (int i = 0; i < FW_MAX_PEERS; i++) {
        Peer *p = &n->peer[i];
        int seat, over = 0;
        if (p->fd < 0)
            continue;
        for (;;) {
            long k;
            if (p->inlen + 65536 > p->incap) {
                size_t cap = p->incap ? p->incap * 2 : 1 << 16;
                uint8_t *q = realloc(p->in, cap);
                if (!q)
                    break;
                p->in = q;
                p->incap = cap;
            }
            k = sk_recv(p->fd, p->in + p->inlen, p->incap - p->inlen);
            if (k == 0 || (k < 0 && !sk_again())) {
                over = 1;                /* what arrived before it still counts */
                break;
            }
            if (k < 0)
                break;
            p->inlen += (size_t)k;
            p->heard = t;
        }
        /* gone without a word; or never said who it was */
        if (t - p->heard > (p->busy ? 600 : 60) || (n->host && !p->seat && t - p->since > 8)) over = 1;
        while (p->fd >= 0 && p->inlen >= 5) {
            uint32_t len;
            memcpy(&len, p->in + 1, 4);
            if (len > (1u << 26)) {
                over = 1;
                break;
            }
            if (p->inlen < 5 + (size_t)len)
                break;
            handle(n, w, i, p->in[0], p->in + 5, len);
            if (p->fd >= 0)
                consume(p, len);
        }
        seat = p->seat;
        if (over && p->fd >= 0) {
            if (!n->host && !n->ended[0])
                snprintf(n->ended, sizeof n->ended, "The connection to the host was lost.");
            drop(p);
        }
        flush(p);
        if (p->fd < 0 && seat && n->host) left(n, w, seat);
    }
    feed(n, w);
}

void fwn_ticked(FwNet *n, FwWorld *w)
{
    memset(n->ncmds, 0, sizeof n->ncmds);
    feed(n, w);
    if (!n->host && w->tick % 8 == 0) ping(n, w);
    if (n->host) {
        uint32_t t = w->tick;
        if (t % 64 == 0) {
            int k = (int)((t / 64) % 16);
            n->hash_ticks[k] = t;
            n->hashes[k] = fw_hash(w);
        }
        for (int i = 0; i < FW_MAX_PEERS; i++)
            if (n->peer[i].joined)
                put(&n->peer[i], M_ALLOW, &t, 4);
    } else if (w->tick % 64 == 0) {
        uint8_t m[12];
        uint64_t h = fw_hash(w);
        memcpy(m, &w->tick, 4);
        memcpy(m + 4, &h, 8);
        put(&n->peer[0], M_HASH, m, 12);
    }
}

int fwn_player(const FwNet *n)
{
    return n ? n->player : 0;
}
