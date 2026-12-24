/*
 * Grace & Dread: the way to a game room and back (rooms.h; the server's side
 * and what is said on the line: relay/README.md).
 *
 * One thread for each line. It holds a WebSocket, over TLS (Mbed TLS) or
 * bare, and one end of a pair of sockets for each player at the other end;
 * the game holds the other ends and reads and writes them as it would a
 * connection. What the game writes within a short while goes out as one
 * message: the server counts messages, not bytes.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#define _GNU_SOURCE
#include "sock.h"
#include "rooms.h"
#include "roots.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include <mbedtls/base64.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/sha1.h>
#include <mbedtls/ssl.h>
#include <psa/crypto.h>

#ifdef _WIN32
#include <wincrypt.h>
#endif

#define GUESTS 7
#define WINDOW (4u << 20)      /* sent to one guest and not taken by them yet */
#define ONCE (512u << 10)      /* one message at most */
#define ACK_EVERY (256u << 10)
#define GATHER 0.040           /* seconds between two messages */
#define STILL 25.0             /* a word to the server, so that it knows we are here */
#define DEAD 70.0              /* no answer for so long: the line is broken */
#define TRY_FOR 600.0          /* a broken line is opened again for so long: the server keeps the code */

typedef struct { uint8_t *p; size_t len, cap, at; } Buf;      /* at: how far it has been taken */

typedef struct {
    int fd;
    int ssl_on;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt roots;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context rnd;
    Buf in, out;
    Buf whole;                 /* a message that comes in pieces */
    int whole_op;
    int want_write;
    int over;
} Line;

typedef struct {
    int fd;                    /* our end; -1: nobody */
    Buf to;                    /* what came for the game and has not fitted yet */
    uint64_t sent, taken;      /* to the other end, and what it says it has had */
    uint64_t got, told;        /* from the other end into the game, and what we said of it */
    int shut;                  /* the game closed its end */
} End;

struct FwRooms {
    pthread_t thread;
    pthread_mutex_t lock;
    int refs;                  /* the game's and the thread's */
    int hosting, closing;
    int wake[2];
    char address[128], code[8], key[40];
    char shown[8], trouble[160], told[160];
    int door[GUESTS * 4], ndoor;
    Line *line;
    End end[GUESTS];
};

static double wall(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

/* ------------------------------------------------------------- buffers */

static int room_for(Buf *b, size_t n)
{
    if (b->at && b->at == b->len) b->at = b->len = 0;
    if (b->at > (1u << 16) && b->at > b->len / 2) {
        memmove(b->p, b->p + b->at, b->len - b->at);
        b->len -= b->at;
        b->at = 0;
    }
    if (b->len + n > b->cap) {
        size_t cap = (b->len + n) * 2;
        uint8_t *p = realloc(b->p, cap);
        if (!p) return 0;
        b->p = p, b->cap = cap;
    }
    return 1;
}

static int add(Buf *b, const void *d, size_t n)
{
    if (!room_for(b, n)) return 0;
    if (n) memcpy(b->p + b->len, d, n);
    b->len += n;
    return 1;
}

static size_t left_in(const Buf *b) { return b->len - b->at; }

/* ---------------------------------------------------------------- line */

static int bio_send(void *ctx, const unsigned char *d, size_t n)
{
    Line *l = ctx;
    long k = sk_send(l->fd, d, n);
    if (k >= 0) return (int)k;
    return sk_again() ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_NET_SEND_FAILED;
}

static int bio_recv(void *ctx, unsigned char *d, size_t n)
{
    Line *l = ctx;
    long k = sk_recv(l->fd, d, n);
    if (k >= 0) return (int)k;
    return sk_again() ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_NET_RECV_FAILED;
}

/* 1: something went or came or there was nothing to do; 0: it has to wait; -1: over */
static int line_write(Line *l)
{
    l->want_write = 0;
    while (left_in(&l->out)) {
        size_t n = left_in(&l->out);
        int k;
        if (n > 16384) n = 16384;
        k = l->ssl_on ? mbedtls_ssl_write(&l->ssl, l->out.p + l->out.at, n) : bio_send(l, l->out.p + l->out.at, n);
        if (k == MBEDTLS_ERR_SSL_WANT_WRITE || k == MBEDTLS_ERR_SSL_WANT_READ) {
            l->want_write = 1;
            return 0;
        }
        if (k <= 0) {
            l->over = 1;
            return -1;
        }
        l->out.at += (size_t)k;
    }
    return 1;
}

static int line_read(Line *l)
{
    int any = 0;
    /* what one turn takes is bounded, so that the others have theirs */
    for (int turn = 0; turn < 64; turn++) {
        int k;
        if (!room_for(&l->in, 16384)) {
            l->over = 1;
            return -1;
        }
        k = l->ssl_on ? mbedtls_ssl_read(&l->ssl, l->in.p + l->in.len, 16384) : bio_recv(l, l->in.p + l->in.len, 16384);
        if (k == MBEDTLS_ERR_SSL_WANT_READ || k == MBEDTLS_ERR_SSL_WANT_WRITE) return any;
#ifdef MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
        if (k == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) continue;
#endif
        if (k <= 0) {
            l->over = 1;
            return any ? any : -1;
        }
        l->in.len += (size_t)k;
        any = 1;
    }
    return any;
}

static void line_free(Line *l)
{
    if (!l) return;
    if (l->fd >= 0) sk_close(l->fd);
    if (l->ssl_on) {
        mbedtls_ssl_free(&l->ssl);
        mbedtls_ssl_config_free(&l->conf);
        mbedtls_x509_crt_free(&l->roots);
    }
    mbedtls_ctr_drbg_free(&l->rnd);
    mbedtls_entropy_free(&l->entropy);
    free(l->in.p);
    free(l->out.p);
    free(l->whole.p);
    free(l);
}

/* one frame of the WebSocket, masked as a client's have to be */
static int frame(Line *l, int op, const void *data, size_t n)
{
    uint8_t h[14], mask[4];
    size_t k = 2, at;
    h[0] = (uint8_t)(0x80 | op);
    if (n < 126) {
        h[1] = (uint8_t)(0x80 | n);
    } else if (n < 65536) {
        h[1] = 0x80 | 126, h[2] = (uint8_t)(n >> 8), h[3] = (uint8_t)n, k = 4;
    } else {
        h[1] = 0x80 | 127;
        for (int i = 0; i < 8; i++) h[2 + i] = (uint8_t)((uint64_t)n >> (56 - 8 * i));
        k = 10;
    }
    if (mbedtls_ctr_drbg_random(&l->rnd, mask, 4) != 0) return 0;
    memcpy(h + k, mask, 4);
    k += 4;
    if (!add(&l->out, h, k)) return 0;
    at = l->out.len;
    if (!add(&l->out, data, n)) return 0;
    for (size_t i = 0; i < n; i++) l->out.p[at + i] ^= mask[i & 3];
    return 1;
}

static void words(Line *l, const char *fmt, ...)
{
    char s[80];
    va_list a;
    va_start(a, fmt);
    vsnprintf(s, sizeof s, fmt, a);
    va_end(a);
    frame(l, 1, s, strlen(s));
}

/* the next whole message: its kind (1 text, 2 bytes, 8 over), in *d and *n until the next call; 0: none yet */
static int message(Line *l, uint8_t **d, size_t *n)
{
    for (;;) {
        uint8_t *p = l->in.p + l->in.at;
        size_t have = left_in(&l->in), k = 2;
        uint64_t len;
        int op, fin;
        if (have < 2) return 0;
        fin = p[0] >> 7, op = p[0] & 15, len = p[1] & 127;
        if ((p[1] & 0x80) || (p[0] & 0x70)) goto bad;           /* a server does not mask, and we agreed on nothing special */
        if (len == 126) {
            if (have < 4) return 0;
            len = (uint64_t)p[2] << 8 | p[3], k = 4;
        } else if (len == 127) {
            if (have < 10) return 0;
            len = 0;
            for (int i = 0; i < 8; i++) len = len << 8 | p[2 + i];
            k = 10;
        }
        if (len > (32u << 20)) goto bad;
        if (have < k + len) return 0;
        l->in.at += k + (size_t)len;
        p += k;
        if (op == 9) {                                           /* are you there? */
            frame(l, 10, p, (size_t)len);
        } else if (op == 10) {
            ;
        } else if (op == 8) {
            *d = p, *n = (size_t)len;
            return 8;
        } else if (op == 1 || op == 2 || op == 0) {
            if (op && fin && !l->whole_op) {
                *d = p, *n = (size_t)len;
                return op;
            }
            if (op) {
                if (l->whole_op) goto bad;
                l->whole_op = op, l->whole.len = l->whole.at = 0;
            } else if (!l->whole_op) goto bad;
            if (l->whole.len + len > (32u << 20) || !add(&l->whole, p, (size_t)len)) goto bad;
            if (fin) {
                op = l->whole_op;
                l->whole_op = 0;
                *d = l->whole.p, *n = l->whole.len;
                return op;
            }
        } else goto bad;
    }
bad:
    l->over = 1;
    return 0;
}

/* wait for the line until t; 0: it is too late */
static int wait_line(Line *l, short what, double t)
{
    SkPoll p = { .fd = l->fd, .events = what };
    double left;
    int k;
    while ((left = t - wall()) > 0) {
        if ((k = sk_poll(&p, 1, (int)(left * 1000) + 1)) > 0) return 1;
        if (k < 0 && !sk_again()) return 0;
    }
    return 0;
}

/* the certificates this system trusts, and those that the rooms' server has
   been signed with: Windows fetches its own only when it first needs them */
static int trust(mbedtls_x509_crt *c)
{
    int own_ones = mbedtls_x509_crt_parse(c, (const unsigned char *)kRoots, sizeof kRoots) == 0;
#ifdef _WIN32
    HCERTSTORE s = CertOpenSystemStoreA(0, "ROOT");
    for (PCCERT_CONTEXT k = NULL; s && (k = CertEnumCertificatesInStore(s, k)) != NULL;)
        mbedtls_x509_crt_parse_der(c, k->pbCertEncoded, k->cbCertEncoded);
    if (s) CertCloseStore(s, 0);
    return own_ones;
#else
    static const char *const places[] = { "/etc/ssl/certs/ca-certificates.crt", "/etc/ssl/cert.pem", "/etc/pki/tls/certs/ca-bundle.crt",
                                          "/etc/ssl/ca-bundle.pem" };
    const char *own = getenv("SSL_CERT_FILE");
    if (own && mbedtls_x509_crt_parse_file(c, own) >= 0) return 1;
    for (size_t i = 0; i < sizeof places / sizeof *places; i++)
        if (mbedtls_x509_crt_parse_file(c, places[i]) >= 0) return 1;
    return own_ones;
#endif
}

static int prefixed(const char *s, const char *head) { return strncasecmp(s, head, strlen(head)) == 0; }

/* the answer to our request, and what it says in a header */
static int header(const char *h, const char *name, char *out, size_t cap)
{
    size_t k = strlen(name);
    for (const char *p = strstr(h, "\r\n"); p && p[2]; p = strstr(p + 2, "\r\n"))
        if (strncasecmp(p + 2, name, k) == 0 && p[2 + k] == ':') {
            const char *v = p + 3 + k, *e = strstr(v, "\r\n");
            while (*v == ' ') v++;
            snprintf(out, cap, "%.*s", e && e > v ? (int)(e - v) : 0, v);
            return 1;
        }
    return 0;
}

static Line *line_open(const char *address, const char *path, int *status, char *err, size_t errcap)
{
    Line *l = calloc(1, sizeof *l);
    struct addrinfo hints, *res = NULL;
    char host[100], port[8], *colon, req[512], key[32], want[40], got[64];
    const char *a = address;
    int tls;
    double late = wall() + 10;
    *status = 0;
    if (!l) return NULL;
    l->fd = -1;
    mbedtls_entropy_init(&l->entropy);
    mbedtls_ctr_drbg_init(&l->rnd);
    if (prefixed(a, "wss://")) tls = 1, a += 6;
    else if (prefixed(a, "ws://")) tls = 0, a += 5;
    else tls = 1;
    snprintf(host, sizeof host, "%s", a);
    host[strcspn(host, "/")] = 0;
    snprintf(port, sizeof port, "%s", tls ? "443" : "80");
    if ((colon = strrchr(host, ':')) != NULL) {
        snprintf(port, sizeof port, "%s", colon + 1);
        *colon = 0;
    }
    if (psa_crypto_init() != PSA_SUCCESS || mbedtls_ctr_drbg_seed(&l->rnd, mbedtls_entropy_func, &l->entropy, (const unsigned char *)"rooms", 5) != 0) {
        snprintf(err, errcap, "This computer gave no random numbers.");
        goto fail;
    }
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, port, &hints, &res) != 0 || !res) {
        snprintf(err, errcap, "The game rooms were not found. Is this computer on the internet?");
        goto fail;
    }
    for (struct addrinfo *r = res; r && l->fd < 0; r = r->ai_next) {
        int e = 0;
        socklen_t el = sizeof e;
        double t = wall() + 4;
        l->fd = sk_new(r->ai_family, SOCK_STREAM);
        if (l->fd < 0) continue;
        sk_nonblock(l->fd);
        sk_set(l->fd, IPPROTO_TCP, TCP_NODELAY, 1);
        if (connect(l->fd, r->ai_addr, (socklen_t)r->ai_addrlen) == 0) break;
        if (sk_begun() && wait_line(l, POLLOUT, t < late ? t : late) &&
            getsockopt(l->fd, SOL_SOCKET, SO_ERROR, (void *)&e, &el) == 0 && e == 0) break;
        sk_close(l->fd);
        l->fd = -1;
    }
    freeaddrinfo(res);
    if (l->fd < 0) {
        snprintf(err, errcap, "The game rooms do not answer. Is this computer on the internet?");
        goto fail;
    }
    if (tls) {
        int k;
        mbedtls_ssl_init(&l->ssl);
        mbedtls_ssl_config_init(&l->conf);
        mbedtls_x509_crt_init(&l->roots);
        l->ssl_on = 1;
        if (!trust(&l->roots)) {
            snprintf(err, errcap, "This computer's list of trusted certificates was not found.");
            goto fail;
        }
        if (mbedtls_ssl_config_defaults(&l->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT) != 0) goto odd;
        mbedtls_ssl_conf_authmode(&l->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
        mbedtls_ssl_conf_ca_chain(&l->conf, &l->roots, NULL);
        mbedtls_ssl_conf_rng(&l->conf, mbedtls_ctr_drbg_random, &l->rnd);
        if (mbedtls_ssl_setup(&l->ssl, &l->conf) != 0 || mbedtls_ssl_set_hostname(&l->ssl, host) != 0) goto odd;
        mbedtls_ssl_set_bio(&l->ssl, l, bio_send, bio_recv, NULL);
        while ((k = mbedtls_ssl_handshake(&l->ssl)) != 0) {
            if (k == MBEDTLS_ERR_SSL_WANT_READ || k == MBEDTLS_ERR_SSL_WANT_WRITE) {
                if (wait_line(l, k == MBEDTLS_ERR_SSL_WANT_READ ? POLLIN : POLLOUT, late)) continue;
                snprintf(err, errcap, "The game rooms do not answer.");
            } else if (k == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED && mbedtls_ssl_get_verify_result(&l->ssl) & (MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE)) {
                snprintf(err, errcap, "The game rooms' certificate is not valid today. Are this computer's date and time right?");
            } else {
                snprintf(err, errcap, "No safe connection to the game rooms could be made (-0x%x).", (unsigned)-k);
            }
            goto fail;
        }
    }
    {
        static const char guid[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
        unsigned char raw[20], sum[20];
        char both[80];
        size_t n;
        if (mbedtls_ctr_drbg_random(&l->rnd, raw, 16) != 0) goto odd;
        mbedtls_base64_encode((unsigned char *)key, sizeof key, &n, raw, 16);
        snprintf(both, sizeof both, "%s%s", key, guid);
        mbedtls_sha1((const unsigned char *)both, strlen(both), sum);
        mbedtls_base64_encode((unsigned char *)want, sizeof want, &n, sum, 20);
    }
    snprintf(req, sizeof req, "GET %s HTTP/1.1\r\nHost: %s%s%s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\n"
             "Sec-WebSocket-Version: 13\r\n\r\n", path, host, colon ? ":" : "", colon ? port : "", key);
    add(&l->out, req, strlen(req));
    for (;;) {
        char *end;
        if (line_write(l) == 0) {
            if (wait_line(l, POLLOUT, late)) continue;
        } else {
            line_read(l);
        }
        if (!room_for(&l->in, 1)) goto odd;
        l->in.p[l->in.len] = 0;
        end = strstr((char *)l->in.p, "\r\n\r\n");
        if (end) {
            char *h = (char *)l->in.p;
            if (sscanf(h, "HTTP/1.%*d %d", status) != 1) goto odd;
            end[2] = 0;
            if (*status != 101) {
                snprintf(err, errcap, *status == 429 ? "Too many tries: wait a minute." : "The game rooms answered with an error (%d).", *status);
                goto fail;
            }
            if (!header(h, "Sec-WebSocket-Accept", got, sizeof got) || strcmp(got, want) != 0) goto odd;
            l->in.at = (size_t)(end + 4 - h);
            return l;
        }
        if (l->in.len > 16384) goto odd;
        if (l->over || !wait_line(l, POLLIN, late)) {
            snprintf(err, errcap, "The game rooms do not answer.");
            goto fail;
        }
    }
odd:
    snprintf(err, errcap, "What answers at the game rooms' address is something else.");
fail:
    line_free(l);
    return NULL;
}

/* -------------------------------------------------------------- the ends */

static int pair(int s[2])
{
    if (!sk_pair(s)) return 0;
    for (int i = 0; i < 2; i++) sk_set(s[i], SOL_SOCKET, SO_SNDBUF, 1 << 20);
    sk_nonblock(s[0]);
    return 1;
}

static void end_close(End *e)
{
    if (e->fd >= 0) sk_close(e->fd);
    free(e->to.p);
    memset(e, 0, sizeof *e);
    e->fd = -1;
}

/* what came for the game goes into its socket, as far as it fits */
static void end_give(FwRooms *r, int i)
{
    End *e = &r->end[i];
    while (e->fd >= 0 && left_in(&e->to)) {
        long k = sk_send(e->fd, e->to.p + e->to.at, left_in(&e->to));
        if (k < 0) {
            if (!sk_again()) e->shut = 1, e->to.at = e->to.len;
            break;
        }
        e->to.at += (size_t)k;
        e->got += (uint64_t)k;
    }
    if (!r->hosting && e->got - e->told >= ACK_EVERY) {
        e->told = e->got;
        words(r->line, "ack %llu", (unsigned long long)e->told);
    }
}

static void trouble(FwRooms *r, const char *why)
{
    pthread_mutex_lock(&r->lock);
    snprintf(r->trouble, sizeof r->trouble, "%s", why ? why : "");
    pthread_mutex_unlock(&r->lock);
}

/* the server speaks to the host */
static void told(FwRooms *r, char *s)
{
    char code[8], key[40];
    unsigned long long k;
    int n;
    if (sscanf(s, "code %7s %39s", code, key) == 2) {
        pthread_mutex_lock(&r->lock);
        snprintf(r->code, sizeof r->code, "%s", code);
        snprintf(r->key, sizeof r->key, "%s", key);
        r->trouble[0] = 0;
        pthread_mutex_unlock(&r->lock);
    } else if (sscanf(s, "in %d", &n) == 1 && n >= 0 && n < GUESTS) {
        int p[2], ok = 0;
        end_close(&r->end[n]);
        if (pair(p)) {
            pthread_mutex_lock(&r->lock);
            if (!r->closing && r->ndoor < (int)(sizeof r->door / sizeof *r->door)) r->door[r->ndoor++] = p[1], ok = 1;
            pthread_mutex_unlock(&r->lock);
            if (ok) r->end[n].fd = p[0];
            else sk_close(p[0]), sk_close(p[1]);
        }
        if (!ok) words(r->line, "out %d", n);
    } else if (sscanf(s, "out %d", &n) == 1 && n >= 0 && n < GUESTS) {
        end_close(&r->end[n]);
    } else if (sscanf(s, "ack %d %llu", &n, &k) == 2 && n >= 0 && n < GUESTS) {
        if (k > r->end[n].taken && k <= r->end[n].sent) r->end[n].taken = k;
    }
}

static void heard(FwRooms *r, int op, uint8_t *d, size_t n)
{
    if (op == 1 && r->hosting) {
        char s[96];
        snprintf(s, sizeof s, "%.*s", n < 90 ? (int)n : 90, (char *)d);
        told(r, s);
    } else if (op == 2 && r->hosting) {
        while (n >= 5) {
            uint32_t len = (uint32_t)d[1] | (uint32_t)d[2] << 8 | (uint32_t)d[3] << 16 | (uint32_t)d[4] << 24;
            int g = d[0];
            if (len > n - 5 || g >= GUESTS) break;
            if (r->end[g].fd >= 0 && !r->end[g].shut) add(&r->end[g].to, d + 5, len);
            d += 5 + len, n -= 5 + (size_t)len;
        }
    } else if (op == 2) {
        add(&r->end[0].to, d, n);
    }
}

/* what the game has written goes out as one message. 1: there was something */
static int gather(FwRooms *r, uint8_t *buf)
{
    size_t n = 0;
    for (int i = 0; i < (r->hosting ? GUESTS : 1); i++) {
        End *e = &r->end[i];
        size_t head = r->hosting ? 5 : 0, room;
        long k;
        if (e->fd < 0 || e->shut || e->sent - e->taken >= WINDOW) continue;
        room = ONCE - n;
        if (room < head + 1024) break;
        room -= head;
        /* nobody has all of it */
        if (r->hosting && room > ONCE / 4) room = ONCE / 4;
        k = sk_recv(e->fd, buf + n + head, room);
        if (k == 0 || (k < 0 && !sk_again())) e->shut = 1;
        if (k <= 0) continue;
        if (r->hosting) {
            uint32_t len = (uint32_t)k;
            buf[n] = (uint8_t)i;
            for (int b = 0; b < 4; b++) buf[n + 1 + (size_t)b] = (uint8_t)(len >> 8 * b);
            e->sent += (uint64_t)k;
        }
        n += head + (size_t)k;
    }
    if (n) frame(r->line, 2, buf, n);
    return n > 0;
}

/* carry, until the line or the game ends it */
static void carry(FwRooms *r, uint8_t *buf)
{
    Line *l = r->line;
    double next = 0, last_in = wall(), last_out = wall(), bye = 0;
    int first = 1;
    for (;;) {
        SkPoll p[2 + GUESTS];
        double t = wall(), until = t + 5;
        int k = 2, closing, full = 0, eager = left_in(&l->out) < ONCE && t >= next, more;
        uint8_t *d;
        size_t n;
        pthread_mutex_lock(&r->lock);
        closing = r->closing;
        pthread_mutex_unlock(&r->lock);
        for (int i = 0; i < GUESTS; i++) full |= left_in(&r->end[i].to) > (8u << 20);
        p[0] = (SkPoll){ .fd = l->fd, .events = (short)((full ? 0 : POLLIN) | (left_in(&l->out) ? POLLOUT : 0)) };
        p[1] = (SkPoll){ .fd = r->wake[0], .events = POLLIN };
        for (int i = 0; i < GUESTS; i++) {
            End *e = &r->end[i];
            short w = 0;
            if (e->fd < 0) continue;
            if (left_in(&e->to)) w |= POLLOUT;
            if (eager && !e->shut && e->sent - e->taken < WINDOW) w |= POLLIN;
            if (w) p[k++] = (SkPoll){ .fd = e->fd, .events = w };
        }
        if (next > t && next < until) until = next;
        if (last_out + STILL < until) until = last_out + STILL;
        if (closing) until = t + 0.02;
        /* the first word may have come with the answer to our request: nothing more need arrive for it */
        more = first || (l->ssl_on && mbedtls_ssl_get_bytes_avail(&l->ssl) > 0);
        first = 0;
        sk_poll(p, k, more ? 0 : until > t ? (int)((until - t) * 1000) + 1 : 0);
        if (p[1].revents) {
            char junk[16];
            sk_recv(r->wake[0], junk, sizeof junk);      /* it only had to wake us */
        }
        if (!full && (more || p[0].revents) && line_read(l) > 0) last_in = wall();
        for (int op; (op = message(l, &d, &n)) != 0;) {
            if (op == 8) {
                l->over = 1;
                break;
            }
            heard(r, op, d, n);
        }
        for (int i = 0; i < GUESTS; i++) end_give(r, i);
        t = wall();
        if (t >= next && left_in(&l->out) < ONCE && gather(r, buf)) next = t + GATHER, last_out = t;
        for (int i = 0; i < GUESTS; i++)
            if (r->end[i].fd >= 0 && r->end[i].shut) {
                /* the game has closed this one, and all it wrote before has gone */
                end_close(&r->end[i]);
                if (r->hosting) words(l, "out %d", i);
                else l->over = 1;
            }
        if (t - last_out >= STILL) {
            words(l, "still");
            frame(l, 9, "", 0);
            last_out = t;
        }
        if (closing && !bye && (r->end[0].fd < 0 || !r->hosting)) {
            int any = 0;
            for (int i = 0; i < GUESTS; i++) any |= r->end[i].fd >= 0;
            if (!any || !r->hosting) {
                static const uint8_t thousand[2] = { 1000 >> 8, 1000 & 255 };
                frame(l, 8, thousand, 2);
                bye = t;
            }
        }
        line_write(l);
        if (l->over || (bye && (!left_in(&l->out) || t - bye > 3)) || t - last_in > DEAD) {
            /* what came before the end still counts */
            for (int i = 0; i < GUESTS; i++) end_give(r, i);
            return;
        }
    }
}

static void unref(FwRooms *r)
{
    int n;
    pthread_mutex_lock(&r->lock);
    n = --r->refs;
    pthread_mutex_unlock(&r->lock);
    if (n) return;
    for (int i = 0; i < r->ndoor; i++) sk_close(r->door[i]);
    for (int i = 0; i < GUESTS; i++) end_close(&r->end[i]);
    line_free(r->line);
    sk_close(r->wake[0]);
    sk_close(r->wake[1]);
    pthread_mutex_destroy(&r->lock);
    free(r);
}

static void *host_main(void *arg)
{
    FwRooms *r = arg;
    uint8_t *buf = malloc(ONCE);
    double lost = 0, pause = 1;
    while (buf) {
        char path[128], err[160] = "";
        int status, closing;
        if (r->code[0]) snprintf(path, sizeof path, "/v1/host?code=%s&key=%s", r->code, r->key);
        else snprintf(path, sizeof path, "/v1/host");
        r->line = line_open(r->address, path, &status, err, sizeof err);
        if (r->line) {
            carry(r, buf);
            line_free(r->line);
            r->line = NULL;
            /* they come back by themselves with the same code */
            for (int i = 0; i < GUESTS; i++) end_close(&r->end[i]);
            lost = wall(), pause = 1;
            snprintf(err, sizeof err, "The line to the game rooms broke. Trying again...");
        }
        pthread_mutex_lock(&r->lock);
        closing = r->closing;
        pthread_mutex_unlock(&r->lock);
        if (closing) break;
        trouble(r, err);
        if (lost && wall() - lost > TRY_FOR) {
            r->code[0] = 0;           /* the server has forgotten it */
            lost = 0;
        }
        {
            SkPoll p = { .fd = r->wake[0], .events = POLLIN };
            if (sk_poll(&p, 1, (int)(pause * 1000)) > 0) {
                char junk[16];
                sk_recv(r->wake[0], junk, sizeof junk);      /* it only had to wake us */
            }
        }
        if (pause < 30) pause *= 2;
    }
    free(buf);
    unref(r);
    return NULL;
}

static void *guest_main(void *arg)
{
    FwRooms *r = arg;
    uint8_t *buf = malloc(ONCE);
    if (buf) carry(r, buf);
    free(buf);
    unref(r);
    return NULL;
}

static FwRooms *make(const char *address, int hosting)
{
    FwRooms *r = calloc(1, sizeof *r);
    if (!r) return NULL;
    sk_start();
    if (!sk_pair(r->wake)) {
        free(r);
        return NULL;
    }
    sk_nonblock(r->wake[0]), sk_nonblock(r->wake[1]);
    pthread_mutex_init(&r->lock, NULL);
    r->hosting = hosting;
    r->refs = 1;
    for (int i = 0; i < GUESTS; i++) r->end[i].fd = -1;
    snprintf(r->address, sizeof r->address, "%s", address);
    return r;
}

static int start(FwRooms *r, void *(*f)(void *))
{
    pthread_attr_t a;
    int ok;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    ok = pthread_create(&r->thread, &a, f, r) == 0;
    pthread_attr_destroy(&a);
    return ok;
}

/* ---------------------------------------------------------- the game's side */

#ifndef FW_ROOMS_ADDRESS
#define FW_ROOMS_ADDRESS ""
#endif

const char *rm_address(void)
{
    const char *e = getenv("GRACE_ROOMS");
    if (e) return e[0] ? e : NULL;
    return FW_ROOMS_ADDRESS[0] ? FW_ROOMS_ADDRESS : NULL;
}

int rm_code(const char *text, char *code)
{
    const char *link = strstr(text, "/j/");
    char one[12];
    int n = 0;
    if (!link) link = strstr(text, "join/");
    if (link) {                                 /* "https://rooms/j/CODE", "gracedread://join/CODE": what follows, up to the next space or sign */
        size_t len;
        link += *link == '/' ? 3 : 5;
        len = strcspn(link, " /?#&\r\n)");
        if (len >= sizeof one) return 0;
        memcpy(one, link, len);
        one[len] = 0;
        text = one;
    }
    for (const char *p = text; *p; p++) {
        char c = *p >= 'a' && *p <= 'z' ? (char)(*p - 32) : *p;
        if (c == ' ' || c == '-') continue;
        if (n == 6 || !strchr("BCDFGHJKLMNPQRSTVWXZ346789", c)) return 0;
        code[n++] = c;
    }
    code[n] = 0;
    return n == 6;
}

int rm_link(const char *code, char *link, int cap)
{
    const char *a = rm_address(), *host = a ? strstr(a, "://") : NULL;
    if (!host || strlen(code) < 6) return 0;
    return snprintf(link, (size_t)cap, "http%s%s/j/%s", strncmp(a, "wss", 3) ? "" : "s", host, code) < cap;
}

FwRooms *rm_host(const char *address)
{
    FwRooms *r = make(address, 1);
    const char *same = getenv("GRACE_ROOM");
    if (!r) return NULL;
    /* a code agreed beforehand, for tests: the server gives it if it is free */
    if (same && rm_code(same, r->code)) memset(r->key, '0', 32);
    r->refs = 2;
    if (!start(r, host_main)) {
        r->refs = 1;
        unref(r);
        return NULL;
    }
    return r;
}

const char *rm_its_code(FwRooms *r)
{
    pthread_mutex_lock(&r->lock);
    memcpy(r->shown, r->code, sizeof r->shown);
    pthread_mutex_unlock(&r->lock);
    return r->shown;
}

const char *rm_trouble(FwRooms *r)
{
    pthread_mutex_lock(&r->lock);
    memcpy(r->told, r->trouble, sizeof r->told);
    pthread_mutex_unlock(&r->lock);
    return r->told[0] ? r->told : NULL;
}

int rm_accept(FwRooms *r)
{
    int fd = -1;
    pthread_mutex_lock(&r->lock);
    if (r->ndoor) {
        fd = r->door[0];
        memmove(r->door, r->door + 1, sizeof *r->door * (size_t)--r->ndoor);
    }
    pthread_mutex_unlock(&r->lock);
    return fd;
}

int rm_join(const char *address, const char *code, char *err, int errcap)
{
    FwRooms *r = make(address, 0);
    char path[64];
    int status = 0, p[2];
    if (!r) return -1;
    snprintf(path, sizeof path, "/v1/join/%s", code);
    r->line = line_open(address, path, &status, err, (size_t)errcap);
    if (!r->line) {
        if (status == 404) snprintf(err, (size_t)errcap, "There is no game with the code %.3s-%.3s now. Is it typed right, and is the host's table still open?", code, code + 3);
        if (status == 409) snprintf(err, (size_t)errcap, "The game with the code %.3s-%.3s is full.", code, code + 3);
        unref(r);
        return -1;
    }
    if (!pair(p)) {
        snprintf(err, (size_t)errcap, "This program has too many files open.");
        unref(r);
        return -1;
    }
    r->end[0].fd = p[0];
    if (!start(r, guest_main)) {
        sk_close(p[1]);
        unref(r);
        return -1;
    }
    return p[1];
}

void rm_close(FwRooms *r)
{
    if (!r) return;
    pthread_mutex_lock(&r->lock);
    r->closing = 1;
    pthread_mutex_unlock(&r->lock);
    sk_send(r->wake[1], "", 1);
    unref(r);
}
