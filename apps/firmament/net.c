/*
 * Firmament: network games, lockstep over TCP (net.h).
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#define _GNU_SOURCE
#include "net.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

enum { M_HELLO = 1, M_WORLD, M_CMD, M_ALLOW, M_HASH, M_BYE, M_TABLE, M_WANT, M_CHAT, M_PAUSE };

typedef struct { uint32_t version, pad; uint64_t token; char name[24]; } Hello;
typedef struct { uint8_t deity, ready; } Want;
typedef struct { int16_t x, y; uint8_t from; char text[120]; } Talk;
typedef struct { char magic[4]; uint32_t version, id; char name[32]; uint8_t people, seats, mode, started; } Beacon;

typedef struct {
    int fd;
    uint8_t *in;          /* what has arrived, not yet whole messages */
    size_t inlen, incap;
    uint8_t *out;         /* what is waiting to be sent */
    size_t outlen, outcap;
    int seat;             /* the host: which seat it has, 0 none yet */
    int joined;           /* the host: it has the world, and gets the commands */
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
    int came, paused, beacon_fd;
    double beacon_at;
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
        close(p->fd);
    p->fd = -1;
    p->inlen = p->outlen = 0;
    p->joined = 0;
    p->seat = 0;
}

static void flush(Peer *p)
{
    while (p->fd >= 0 && p->outlen) {
        ssize_t k = send(p->fd, p->out, p->outlen, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (k < 0) {
            if (errno != EAGAIN && errno != EINTR)
                drop(p);
            return;
        }
        memmove(p->out, p->out + k, p->outlen - (size_t)k);
        p->outlen -= (size_t)k;
    }
}

static void setup_fd(int fd)
{
    int one = 1;
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
}

/* the machine's address on the LAN, for the host's status line */
static void local_address(char *out, size_t cap)
{
    struct ifaddrs *ifs, *i;
    snprintf(out, cap, "this computer");
    if (getifaddrs(&ifs) != 0)
        return;
    for (i = ifs; i; i = i->ifa_next)
        if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET &&
            strcmp(i->ifa_name, "lo") != 0) {
            inet_ntop(AF_INET, &((struct sockaddr_in *)(void *)i->ifa_addr)->sin_addr, out, (socklen_t)cap);
            break;
        }
    freeifaddrs(ifs);
}

FwNet *fwn_host(int port, const FwTable *t, char *err, int errcap)
{
    FwNet *n = calloc(1, sizeof *n);
    struct sockaddr_in a;
    int one = 1;
    if (!n)
        return NULL;
    n->host = 1;
    n->table = *t;
    n->id = (uint32_t)fw_mix((uint64_t)(wall() * 1e6) ^ ((uint64_t)getpid() << 40));
    n->beacon_fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (n->beacon_fd >= 0) setsockopt(n->beacon_fd, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
    for (int i = 0; i < FW_MAX_PEERS; i++)
        n->peer[i].fd = -1;
    n->listen_fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    setsockopt(n->listen_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (n->listen_fd < 0 || bind(n->listen_fd, (struct sockaddr *)&a, sizeof a) < 0 ||
        listen(n->listen_fd, 4) < 0) {
        snprintf(err, (size_t)errcap, "Port %d could not be opened (%s).", port, strerror(errno));
        if (n->listen_fd >= 0)
            close(n->listen_fd);
        if (n->beacon_fd >= 0)
            close(n->beacon_fd);
        free(n);
        return NULL;
    }
    fcntl(n->listen_fd, F_SETFL, fcntl(n->listen_fd, F_GETFL) | O_NONBLOCK);
    local_address(n->address, sizeof n->address);
    return n;
}

/* read until a whole message of the given type is in; blocking, with a
   time limit (joining only) */
static int wait_message(Peer *p, int want, uint8_t **payload, uint32_t *len, int ms)
{
    for (;;) {
        struct pollfd pf = { p->fd, POLLIN, 0 };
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
        if (poll(&pf, 1, ms) <= 0)
            return 0;
        {
            ssize_t k = recv(p->fd, p->in + p->inlen, p->incap - p->inlen, 0);
            if (k <= 0)
                return 0;
            p->inlen += (size_t)k;
        }
    }
}

static void consume(Peer *p, uint32_t len)
{
    memmove(p->in, p->in + 5 + len, p->inlen - 5 - len);
    p->inlen -= 5 + (size_t)len;
}

FwNet *fwn_join(const char *host, int port, const char *name, uint64_t token, char *err, int errcap)
{
    FwNet *n = calloc(1, sizeof *n);
    struct addrinfo hints, *res = NULL;
    char ps[16], where[64], *colon;
    uint8_t *pl;
    uint32_t len;
    Hello hello;
    Peer *p;
    if (!n)
        return NULL;
    for (int i = 0; i < FW_MAX_PEERS; i++)
        n->peer[i].fd = -1;
    n->listen_fd = n->beacon_fd = -1;
    p = &n->peer[0];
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
    p->fd = socket(res->ai_family, SOCK_STREAM | SOCK_CLOEXEC, 0);
    {
        /* a machine that is not there should not hold the program up for minutes */
        struct timeval tv = { 6, 0 };
        if (p->fd >= 0) setsockopt(p->fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    }
    if (p->fd < 0 || connect(p->fd, res->ai_addr, res->ai_addrlen) < 0) {
        snprintf(err, (size_t)errcap, "No Firmament game answered at %s (%s).", where,
                 errno == EINPROGRESS || errno == EAGAIN ? "no reply" : strerror(errno));
        freeaddrinfo(res);
        fwn_close(n);
        return NULL;
    }
    freeaddrinfo(res);
    memset(&hello, 0, sizeof hello);
    hello.version = FW_NET_VERSION;
    hello.token = token;
    snprintf(hello.name, sizeof hello.name, "%s", name);
    put(p, M_HELLO, &hello, sizeof hello);
    flush(p);
    /* the host's hello: its version and which seat this is */
    if (!wait_message(p, M_HELLO, &pl, &len, 5000) || len < 8 || memcmp(pl, &hello.version, 4) != 0) {
        snprintf(err, (size_t)errcap, "The game at %s is another version of Firmament.", where);
        fwn_close(n);
        return NULL;
    }
    n->player = pl[4];
    consume(p, len);
    if (n->player < 1 || n->player >= FW_MAX_GODS) {
        snprintf(err, (size_t)errcap, "The game at %s has no seat left.", where);
        fwn_close(n);
        return NULL;
    }
    if (!wait_message(p, M_TABLE, &pl, &len, 5000) || len != sizeof n->table) {
        snprintf(err, (size_t)errcap, "The table did not arrive from %s.", where);
        fwn_close(n);
        return NULL;
    }
    memcpy(&n->table, pl, sizeof n->table);
    consume(p, len);
    setup_fd(p->fd);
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
    if (n->listen_fd >= 0)
        close(n->listen_fd);
    if (n->beacon_fd >= 0)
        close(n->beacon_fd);
    free(n);
}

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
    if (n->host)
        snprintf(m->status, sizeof m->status, "Hosting at %s: %d player%s", n->address, players(n), players(n) == 1 ? "" : "s");
    else
        snprintf(m->status, sizeof m->status, "In %s's world%s", n->table.game[0] ? n->table.game : n->address,
                 n->paused ? ", paused by the host" : "");
    return m->status;
}

/* the host: send c, with its tick, to everyone, and keep it */
static void broadcast_command(FwNet *n, FwWorld *w, FwCommand c, int player)
{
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

static void send_world(Peer *p, FwWorld *w)
{
    static uint8_t *snap;
    size_t len;
    if (!snap)
        snap = malloc(fw_save_bound());
    len = snap ? fw_save(w, snap, fw_save_bound()) : 0;
    if (!len) {
        drop(p);
        return;
    }
    put(p, M_WORLD, snap, (uint32_t)len);
    for (int k = 0; k < w->ncmd; k++)
        put(p, M_CMD, &w->cmd[k], sizeof w->cmd[k]);
    p->joined = 1;
}

void fwn_start(FwNet *n, FwWorld *w)
{
    if (!n->host)
        return;
    n->table.started = 1;
    n->paused = 0;
    fwn_table_changed(n);
    for (int i = 0; i < FW_MAX_PEERS; i++)
        if (n->peer[i].fd >= 0 && n->peer[i].seat) send_world(&n->peer[i], w);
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
    uint32_t reply[2] = { FW_NET_VERSION, 0 };
    char t[96];
    if (len >= 4) memcpy(&h.version, pl, 4);
    if (len != sizeof h || h.version != FW_NET_VERSION) {
        put(p, M_HELLO, reply, 8);
        flush(p);
        drop(p);
        return;
    }
    memcpy(&h, pl, sizeof h);
    h.name[sizeof h.name - 1] = 0;
    for (int g = 1; g < FW_MAX_GODS && !seat; g++)
        if (h.token && n->token[g] == h.token && n->table.seat[g].kind == SEAT_AWAY) seat = g, back = 1;
    for (int g = 1; g < FW_MAX_GODS && !seat; g++)
        if (n->table.seat[g].kind == SEAT_OPEN) seat = g;
    /* a match under way: a seat the computer has had from the start can be taken over */
    for (int g = 1; g < FW_MAX_GODS && !seat && n->table.started; g++)
        if (n->table.seat[g].kind == SEAT_COMPUTER) seat = g, back = 1;
    reply[1] = (uint32_t)seat;
    put(p, M_HELLO, reply, 8);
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
        snprintf(t, sizeof t, "%s %s.", s->name, back ? "takes a seat again" : "sits down");
    }
    n->token[seat] = h.token;
    p->seat = seat;
    put(p, M_TABLE, &n->table, sizeof n->table);
    announce(n, t);
    fwn_table_changed(n);
    if (n->table.started) {
        send_world(p, w);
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
            if (c.op != C_LAW && c.op != C_RIFTS && c.op != C_AI)
                broadcast_command(n, w, c, p->seat);
        } else if (type == M_HASH && len == 12 && p->joined) {
            uint32_t t;
            uint64_t h;
            memcpy(&t, pl, 4);
            memcpy(&h, pl + 4, 8);
            for (int k = 0; k < 16; k++)
                if (n->hash_ticks[k] == t && n->hashes[k] != h) {
                    /* out of step: it gets the world as it is */
                    send_world(p, w);
                    break;
                }
        }
        return;
    }
    if (type == M_CMD && len == sizeof(FwCommand)) {
        FwCommand c;
        memcpy(&c, pl, sizeof c);
        fw_command(w, &c);
    } else if (type == M_ALLOW && len == 4) {
        memcpy(&n->allowed, pl, 4);
    } else if (type == M_WORLD) {
        if (fw_load(w, pl, len)) {
            n->allowed = w->tick;
            n->came = 1;
        } else {
            snprintf(n->ended, sizeof n->ended, "The world did not arrive whole.");
        }
    } else if (type == M_TABLE && len == sizeof n->table) {
        memcpy(&n->table, pl, sizeof n->table);
        for (int g = 0; g < FW_MAX_GODS; g++) n->table.seat[g].name[sizeof n->table.seat[g].name - 1] = 0;
        n->table.game[sizeof n->table.game - 1] = 0;
    } else if (type == M_CHAT && len == sizeof(Talk)) {
        Talk t;
        memcpy(&t, pl, sizeof t);
        t.text[sizeof t.text - 1] = 0;
        chat_line(n, t.from, t.x, t.y, t.text);
    } else if (type == M_PAUSE && len == 1) {
        n->paused = pl[0];
    }
}

/* the host: this table is here */
static void beacon(FwNet *n)
{
    Beacon b;
    struct ifaddrs *ifs, *i;
    double t = wall();
    if (n->beacon_fd < 0 || t - n->beacon_at < 1.0)
        return;
    n->beacon_at = t;
    memset(&b, 0, sizeof b);
    memcpy(b.magic, "FWLN", 4);
    b.version = FW_NET_VERSION;
    b.id = n->id;
    snprintf(b.name, sizeof b.name, "%s", n->table.game);
    for (int g = 0; g < FW_MAX_GODS; g++) {
        b.people += n->table.seat[g].kind == SEAT_PERSON;
        b.seats += n->table.seat[g].kind != SEAT_CLOSED;
    }
    b.mode = n->table.mode;
    b.started = n->table.started;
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
        sendto(n->beacon_fd, &b, sizeof b, MSG_DONTWAIT, (struct sockaddr *)&a, sizeof a);
    }
    freeifaddrs(ifs);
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
        int one = 1;
        nf = 0;
        gLook = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        memset(&a, 0, sizeof a);
        a.sin_family = AF_INET;
        a.sin_port = htons(FW_LOOK_PORT);
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        if (gLook >= 0) {
            setsockopt(gLook, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
            if (bind(gLook, (struct sockaddr *)&a, sizeof a) < 0) {
                close(gLook);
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
        ssize_t got = gLook < 0 ? -1 : recvfrom(gLook, &b, sizeof b, MSG_DONTWAIT, (struct sockaddr *)&from, &fl);
        if (got < 0)
            break;
        if (got != sizeof b || memcmp(b.magic, "FWLN", 4) != 0 || b.version != FW_NET_VERSION)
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
    if (gLook >= 0) close(gLook);
    gLook = -1;
}

void fwn_poll(FwNet *n, FwWorld *w)
{
    if (n->host) {
        int fd;
        beacon(n);
        while ((fd = accept4(n->listen_fd, NULL, NULL, SOCK_CLOEXEC)) >= 0) {
            int placed = 0;
            for (int i = 0; i < FW_MAX_PEERS && !placed; i++)
                if (n->peer[i].fd < 0) {
                    setup_fd(fd);
                    n->peer[i].fd = fd;
                    n->peer[i].inlen = n->peer[i].outlen = 0;
                    n->peer[i].joined = 0;
                    n->peer[i].seat = 0;
                    placed = 1;
                }
            if (!placed)
                close(fd);
        }
    }
    for (int i = 0; i < FW_MAX_PEERS; i++) {
        Peer *p = &n->peer[i];
        int seat, over = 0;
        if (p->fd < 0)
            continue;
        for (;;) {
            ssize_t k;
            if (p->inlen + 65536 > p->incap) {
                size_t cap = p->incap ? p->incap * 2 : 1 << 16;
                uint8_t *q = realloc(p->in, cap);
                if (!q)
                    break;
                p->in = q;
                p->incap = cap;
            }
            k = recv(p->fd, p->in + p->inlen, p->incap - p->inlen, MSG_DONTWAIT);
            if (k == 0 || (k < 0 && errno != EAGAIN && errno != EINTR)) {
                over = 1;                /* what arrived before it still counts */
                break;
            }
            if (k < 0)
                break;
            p->inlen += (size_t)k;
        }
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
}

void fwn_ticked(FwNet *n, FwWorld *w)
{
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
