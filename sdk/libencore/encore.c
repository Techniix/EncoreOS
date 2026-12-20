/*
 * libencore: the native side of the remote Toolbox (frames, batching,
 * the handshake). docs/design/native-apps.md.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 *
 * The channel is file descriptor ENCORE_APP_FD (3), a SOCK_SEQPACKET
 * socket whose other end is macrt's encore.app module; each send is one
 * frame. Toolbox calls are made from one thread at a time (a recursive
 * lock held for the length of a call). Calls that answer nothing are
 * collected into one frame; a flusher thread sends them if the program
 * stops calling the Toolbox, so drawing never waits for the next call.
 */
#define _GNU_SOURCE
#include "encore_frame.h"
#include "../generated/callbacks.h"
#include "Encore/Encore.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

/*
 * Frames stay below the socket's default send buffer (net.core.wmem_max,
 * usually 208 KB): a SOCK_SEQPACKET message larger than that cannot be
 * sent at all. A record is at most RECORD_MAX.
 */
#define FRAME_MAX (128u << 10)
#define RECORD_MAX (96u << 10)
#define FLUSH_AT (64u << 10)

static pthread_mutex_t lock = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
static int fd = -1;
static uint8_t out[FRAME_MAX];
static size_t used = ENCORE_FRAME_HEADER;   /* bytes in out, header included */
static int records;
static uint32_t seq;
static uint8_t in[FRAME_MAX];
static int64_t last_queued;                 /* ns, when async records wait */
static int ready;
/*
 * Debug mode: every call is answered, so a call that the app host cannot
 * make stops the program with its number instead of failing unseen in a
 * batch. ENCORE_SYNC=1 in the environment, or a file named .encore-sync in
 * the program's home folder (its data folder under EncoreOS), turns it on.
 */
static int sync_mode;

static void die(const char *what)
{
    fprintf(stderr, "libencore: %s\n", what);
    _exit(70);
}

void encore_unsupported(const char *what)
{
    fprintf(stderr, "libencore: %s\n", what);
    abort();
}

static int64_t now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static void header(uint8_t *h, int kind, uint32_t len)
{
    h[0] = 'E';
    h[1] = 'N';
    h[2] = (uint8_t)kind;
    h[3] = ENCORE_FRAME_ABI;
    ew32(h + 4, ++seq);
    ew32(h + 8, len);
}

static void send_frame(int kind)
{
    header(out, kind, (uint32_t)(used - ENCORE_FRAME_HEADER));
    if (send(fd, out, used, MSG_NOSIGNAL) != (ssize_t)used) {
        if (errno == EPIPE || errno == ECONNRESET)
            _exit(0);       /* the Mac side has gone: the application was quit there */
        fprintf(stderr, "libencore: sending a frame of %zu bytes failed: %s\n", used, strerror(errno));
        _exit(70);
    }
    used = ENCORE_FRAME_HEADER;
    records = 0;
    last_queued = 0;
}

static ssize_t recv_frame(void)
{
    ssize_t r;
    do {
        r = recv(fd, in, sizeof in, 0);
    } while (r < 0 && errno == EINTR);
    if (r <= 0)
        _exit(0);          /* quit from the Mac side */
    if (r < ENCORE_FRAME_HEADER || in[0] != 'E' || in[1] != 'N')
        die("bad frame from the app host");
    return r;
}

static void *flusher(void *arg)
{
    (void)arg;
    for (;;) {
        struct timespec t = { 0, 4 * 1000 * 1000 };
        nanosleep(&t, NULL);
        pthread_mutex_lock(&lock);
        /* queued drawing older than ~8 ms goes out on its own */
        if (records && last_queued && now_ns() - last_queued > 8000000)
            send_frame(ENCORE_FRAME_CALLS);
        pthread_mutex_unlock(&lock);
    }
    return NULL;
}

static void start(void)
{
    const char *s = getenv("ENCORE_APP_FD");
    pthread_t th;
    uint8_t *p;

    if (ready)
        return;
    fd = s ? atoi(s) : -1;
    if (fd < 0) {
        fprintf(stderr, "This is an EncoreOS application: open it in Mac OS on EncoreOS.\n");
        exit(1);
    }
    ready = 1;
    {
        const char *h = getenv("HOME");
        char path[512];
        sync_mode = getenv("ENCORE_SYNC") && atoi(getenv("ENCORE_SYNC"));
        if (!sync_mode && h) {
            snprintf(path, sizeof path, "%s/.encore-sync", h);
            sync_mode = access(path, F_OK) == 0;
        }
    }
    /* hello: our ABI and the number of functions we may call */
    p = out + used;
    ew32(p, ENCORE_FRAME_ABI);
    ew32(p + 4, ENCORE_CALL_MAX);
    used += 8;
    send_frame(ENCORE_FRAME_HELLO);
    {
        ssize_t r = recv_frame();
        if (in[2] != ENCORE_FRAME_HELLO || er32(in + ENCORE_FRAME_HEADER) != ENCORE_FRAME_ABI)
            die("this app host speaks another version of the remote Toolbox");
        if (r >= ENCORE_FRAME_HEADER + 8 && er32(in + ENCORE_FRAME_HEADER + 4) < ENCORE_CALL_MAX)
            fprintf(stderr, "libencore: the app host knows calls up to %u, this program up to %u: "
                    "rebuild the application with one SDK\n", er32(in + ENCORE_FRAME_HEADER + 4),
                    (unsigned)ENCORE_CALL_MAX);
    }
    if (pthread_create(&th, NULL, flusher, NULL) == 0)
        pthread_detach(th);
}

void EncoreInitToolbox(void)
{
    pthread_mutex_lock(&lock);
    start();
    pthread_mutex_unlock(&lock);
}

void EncoreFlush(void)
{
    pthread_mutex_lock(&lock);
    start();
    if (records)
        send_frame(ENCORE_FRAME_CALLS);
    pthread_mutex_unlock(&lock);
}

void encore_begin(EncoreCall *c, uint32_t fn, int reply)
{
    (void)reply;
    pthread_mutex_lock(&lock);
    start();
    if (used + RECORD_MAX + 64 > FRAME_MAX)
        send_frame(ENCORE_FRAME_CALLS);
    c->record = used;
    ew32(out + used, fn);
    ew32(out + used + 4, 0);
    used += 8;
    c->res = c->res_end = NULL;
}

static void room(uint32_t n)
{
    if (used + n > FRAME_MAX || n > RECORD_MAX)
        die("a single call's arguments are larger than a record (96 KB): split the data");
}

void encore_put32(EncoreCall *c, uint32_t v)
{
    (void)c;
    room(4);
    ew32(out + used, v);
    used += 4;
}

uint8_t *encore_space(EncoreCall *c, uint32_t n)
{
    uint8_t *p;
    (void)c;
    room(n);
    p = out + used;
    memset(p, 0, n);
    used += n;
    return p;
}

void encore_put_bytes(EncoreCall *c, const void *p, uint32_t n)
{
    memcpy(encore_space(c, encore_pad4(n)), p, n);
}

void encore_put_pstr(EncoreCall *c, const unsigned char *s)
{
    if (!s) {
        static const unsigned char empty[1] = { 0 };
        s = empty;
    }
    encore_put_bytes(c, s, (uint32_t)s[0] + 1);
}

void encore_put_buf(EncoreCall *c, const void *p, uint32_t n)
{
    encore_put32(c, n);
    if (n)
        encore_put_bytes(c, p, n);
}

static void close_record(EncoreCall *c)
{
    ew32(out + c->record + 4, (uint32_t)(used - c->record - 8));
    records++;
}

void encore_send(EncoreCall *c)
{
    if (sync_mode) {
        encore_call(c);
        encore_end(c);
        return;
    }
    close_record(c);
    if (!last_queued)
        last_queued = now_ns();
    if (used >= FLUSH_AT)
        send_frame(ENCORE_FRAME_CALLS);
    pthread_mutex_unlock(&lock);
}

/* --- callbacks --- */

/*
 * The program's callback functions, numbered from 1 in the order they are
 * first passed. The app host keeps one trampoline per (type, number) and
 * sends a CALLBACK frame when Mac code calls it.
 */
#define CB_MAX 4096
static struct { uint32_t type; void (*fn)(void); } cbs[CB_MAX];
static uint32_t ncbs;

uint32_t encore_cb_ref(uint32_t type, void (*fn)(void))
{
    uint32_t i;
    if (!fn)
        return 0;
    if (fn == (void (*)(void))(intptr_t)-1)
        return 0xFFFFFFFFu;         /* TrackControl's "the control's own action" */
    for (i = 0; i < ncbs; i++)
        if (cbs[i].fn == fn && cbs[i].type == type)
            return i + 1;
    if (ncbs == CB_MAX)
        die("too many different callback functions");
    cbs[ncbs].type = type;
    cbs[ncbs].fn = fn;
    return ++ncbs;
}

/*
 * A CALLBACK frame arrived while we waited for a result: run the function.
 * Its own Toolbox calls use the frame buffers, so the arguments are copied
 * out first; what it leaves queued goes out before its answer, so the Mac
 * side sees them inside the callback, where they were made.
 */
static void run_callback(ssize_t r)
{
    uint8_t res[1024];
    uint32_t n = 0, type, id;
    size_t len = (size_t)r - ENCORE_FRAME_HEADER;
    uint8_t *args;
    int st = -1;

    if (len < 8)
        die("short callback frame from the app host");
    args = malloc(len);
    if (!args)
        die("out of memory for a callback");
    memcpy(args, in + ENCORE_FRAME_HEADER, len);
    type = er32(args);
    id = er32(args + 4);
    if (id >= 1 && id <= ncbs && cbs[id - 1].type == type)
        st = encore_cb_invoke(type, cbs[id - 1].fn, args + 8, args + len, res + 4, sizeof res - 4, &n);
    free(args);
    if (st != 0) {
        fprintf(stderr, "libencore: the app host asked for callback %u of type %u, which this program "
                "did not pass (status %d)\n", id, type, st);
        n = 0;
    }
    if (records)
        send_frame(ENCORE_FRAME_CALLS);
    ew32(res, (uint32_t)st);
    memcpy(out + used, res, n + 4);
    used += n + 4;
    send_frame(ENCORE_FRAME_CALLBACK_RESULT);
}

void encore_call(EncoreCall *c)
{
    ssize_t r;
    uint32_t fn;
    close_record(c);
    fn = er32(out + c->record);
    send_frame(ENCORE_FRAME_CALLS_REPLY);
    for (;;) {
        r = recv_frame();
        if (in[2] == ENCORE_FRAME_CALLBACK) {
            run_callback(r);
            continue;
        }
        break;
    }
    if (in[2] != ENCORE_FRAME_RESULT)
        die("expected a result from the app host");
    if ((int32_t)er32(in + ENCORE_FRAME_HEADER) != 0) {
        fprintf(stderr, "libencore: the app host could not make call %u (status %d)\n",
                fn, (int)(int32_t)er32(in + ENCORE_FRAME_HEADER));
        abort();
    }
    c->res = in + ENCORE_FRAME_HEADER + 4;
    c->res_end = in + r;
}

const uint8_t *encore_take(EncoreCall *c, uint32_t n)
{
    const uint8_t *p = c->res;
    if (!p || c->res_end - p < (ptrdiff_t)n)
        die("short result from the app host");
    c->res += n;
    return p;
}

uint32_t encore_get32(EncoreCall *c)
{
    return er32(encore_take(c, 4));
}

void encore_end(EncoreCall *c)
{
    (void)c;
    pthread_mutex_unlock(&lock);
}
