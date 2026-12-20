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
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

enum { M_HELLO = 1, M_WORLD, M_CMD, M_ALLOW, M_HASH, M_BYE };

typedef struct {
    int fd;
    uint8_t *in;          /* what has arrived, not yet whole messages */
    size_t inlen, incap;
    uint8_t *out;         /* what is waiting to be sent */
    size_t outlen, outcap;
    int joined;           /* the host: it has said hello and has the world */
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
    int desync;
};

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

FwNet *fwn_host(int port, char *err, int errcap)
{
    FwNet *n = calloc(1, sizeof *n);
    struct sockaddr_in a;
    int one = 1;
    if (!n)
        return NULL;
    n->host = 1;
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

FwNet *fwn_join(const char *host, int port, FwWorld *w, char *err, int errcap)
{
    FwNet *n = calloc(1, sizeof *n);
    struct addrinfo hints, *res = NULL;
    char ps[16];
    uint8_t *pl;
    uint32_t len, ver = FW_NET_VERSION;
    Peer *p;
    if (!n)
        return NULL;
    for (int i = 0; i < FW_MAX_PEERS; i++)
        n->peer[i].fd = -1;
    n->listen_fd = -1;
    p = &n->peer[0];
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(ps, sizeof ps, "%d", port);
    if (getaddrinfo(host, ps, &hints, &res) != 0 || !res) {
        snprintf(err, (size_t)errcap, "The address \"%s\" was not found.", host);
        free(n);
        return NULL;
    }
    p->fd = socket(res->ai_family, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (p->fd < 0 || connect(p->fd, res->ai_addr, res->ai_addrlen) < 0) {
        snprintf(err, (size_t)errcap, "No Firmament game answered at %s (%s).", host, strerror(errno));
        freeaddrinfo(res);
        fwn_close(n);
        return NULL;
    }
    freeaddrinfo(res);
    put(p, M_HELLO, &ver, 4);
    flush(p);
    /* the host's hello, then its world */
    if (!wait_message(p, M_HELLO, &pl, &len, 5000) || len < 4 || memcmp(pl, &ver, 4) != 0) {
        snprintf(err, (size_t)errcap, "The game at %s is another version of Firmament.", host);
        fwn_close(n);
        return NULL;
    }
    n->player = len >= 8 ? pl[4] : 1;
    consume(p, len);
    /* the world comes compact (fw_save), and is checked whole as it loads */
    if (!wait_message(p, M_WORLD, &pl, &len, 30000) || !fw_load(w, pl, len)) {
        snprintf(err, (size_t)errcap, "The world did not arrive from %s.", host);
        fwn_close(n);
        return NULL;
    }
    consume(p, len);
    n->allowed = w->tick;
    setup_fd(p->fd);
    snprintf(n->address, sizeof n->address, "%s", host);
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
    free(n);
}

int fwn_is_host(const FwNet *n) { return n->host; }
uint32_t fwn_allowed(const FwNet *n) { return n->allowed; }
const char *fwn_ended(const FwNet *n) { return n->ended[0] ? n->ended : NULL; }

static int players(const FwNet *n)
{
    int k = 1;
    for (int i = 0; i < FW_MAX_PEERS; i++)
        k += n->peer[i].fd >= 0;
    return k;
}

const char *fwn_status(const FwNet *n)
{
    FwNet *m = (FwNet *)n;
    if (n->host)
        snprintf(m->status, sizeof m->status, "Hosting at %s: %d player%s%s", n->address, players(n),
                 players(n) == 1 ? "" : "s", n->desync ? " - a player is out of step!" : "");
    else
        snprintf(m->status, sizeof m->status, "Playing on %s's world%s", n->address,
                 n->desync ? " - out of step with the host!" : "");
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

static void handle(FwNet *n, FwWorld *w, int i, int type, uint8_t *pl, uint32_t len)
{
    Peer *p = &n->peer[i];
    if (type == M_BYE) {
        if (!n->host)
            snprintf(n->ended, sizeof n->ended, "The host ended the game.");
        drop(p);
        return;
    }
    if (n->host) {
        if (type == M_HELLO) {
            uint32_t ver = FW_NET_VERSION;
            if (len < 4 || memcmp(pl, &ver, 4) != 0) {
                drop(p);
                return;
            }
            /* hello, the world as it stands, and the commands still waiting */
            {
                uint32_t hello[2] = { ver, (uint32_t)(i + 1) };   /* the version, and who you are */
                put(p, M_HELLO, hello, 8);
            }
            {
                static uint8_t *snap;
                size_t len_snap;
                if (!snap)
                    snap = malloc(fw_save_bound());
                len_snap = snap ? fw_save(w, snap, fw_save_bound()) : 0;
                if (!len_snap) {
                    drop(p);
                    return;
                }
                put(p, M_WORLD, snap, (uint32_t)len_snap);
            }
            for (int k = 0; k < w->ncmd; k++)
                put(p, M_CMD, &w->cmd[k], sizeof w->cmd[k]);
            p->joined = 1;
        } else if (type == M_CMD && len == sizeof(FwCommand) && p->joined) {
            FwCommand c;
            memcpy(&c, pl, sizeof c);
            if (c.op == C_EVOLVE ? c.power < FAM_COUNT : c.power < P_COUNT)
                broadcast_command(n, w, c, i + 1);
        } else if (type == M_HASH && len == 12) {
            uint32_t t;
            uint64_t h;
            memcpy(&t, pl, 4);
            memcpy(&h, pl + 4, 8);
            for (int k = 0; k < 16; k++)
                if (n->hash_ticks[k] == t && n->hashes[k] != h)
                    n->desync = 1;
        }
    } else {
        if (type == M_CMD && len == sizeof(FwCommand)) {
            FwCommand c;
            memcpy(&c, pl, sizeof c);
            fw_command(w, &c);
        } else if (type == M_ALLOW && len == 4) {
            memcpy(&n->allowed, pl, 4);
        }
    }
}

void fwn_poll(FwNet *n, FwWorld *w)
{
    if (n->host) {
        int fd;
        while ((fd = accept4(n->listen_fd, NULL, NULL, SOCK_CLOEXEC)) >= 0) {
            int placed = 0;
            for (int i = 0; i < FW_MAX_PEERS && !placed; i++)
                if (n->peer[i].fd < 0) {
                    setup_fd(fd);
                    n->peer[i].fd = fd;
                    n->peer[i].inlen = n->peer[i].outlen = 0;
                    n->peer[i].joined = 0;
                    placed = 1;
                }
            if (!placed)
                close(fd);
        }
    }
    for (int i = 0; i < FW_MAX_PEERS; i++) {
        Peer *p = &n->peer[i];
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
                if (!n->host)
                    snprintf(n->ended, sizeof n->ended, "The connection to the host was lost.");
                drop(p);
                break;
            }
            if (k < 0)
                break;
            p->inlen += (size_t)k;
        }
        while (p->fd >= 0 && p->inlen >= 5) {
            uint32_t len;
            memcpy(&len, p->in + 1, 4);
            if (len > (1u << 24)) {
                drop(p);
                break;
            }
            if (p->inlen < 5 + (size_t)len)
                break;
            handle(n, w, i, p->in[0], p->in + 5, len);
            if (p->fd >= 0)
                consume(p, len);
        }
        flush(p);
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
