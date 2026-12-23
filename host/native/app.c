/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * encore.app: the PC side of EncoreOS native applications
 * (docs/design/native-apps.md, roadmap M11).
 *
 * A native application is a Mac application file whose PowerPC code is
 * the SDK's app host and whose resource 'ELF ' 128 is an x86-64 program.
 * The app host hands the program to this module, which starts it as its
 * own process on the PC with a SOCK_SEQPACKET socket pair as its channel,
 * and then moves frames (one Toolbox call or result each) between that
 * socket and Mac memory. The Mac is never blocked: receiving returns at
 * once when nothing is waiting.
 *
 * Services (hypercall, docs/design/hypercall.md):
 *
 *   app.start  elf, elf_len, name, name_len -> results[0] channel (1-63)
 *              The program is written to the cache under its SHA-256
 *              (ENCOREOS_APP_CACHE, default /var/cache/encoreos/apps) and
 *              started through ENCOREOS_APP_RUN (default
 *              /usr/libexec/encoreos/native-run, which sandboxes it) as
 *              "native-run PROGRAM NAME", or directly if that is missing,
 *              with the channel as file descriptor 3 (ENCORE_APP_FD=3).
 *   app.recv   channel, buf, cap -> results[0] length of the frame copied,
 *              0 when none is waiting. Status -3: buf is not accessible (a
 *              page no one has touched); the frame stays queued. Status -4: the program has ended
 *              (results[1] its exit status); -5: the frame is larger than
 *              cap (results[1] the size needed; it stays queued).
 *   app.send   channel, buf, len -> sends one frame (len <= 1 MiB).
 *   app.close  channel -> ends the program (SIGTERM, then SIGKILL after a
 *              second) and frees the channel.
 *
 * Frames are opaque here: their format belongs to the SDK (libencore and
 * the app host).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "encore_native.h"

#define MAX_CHANNELS 64
#define MAX_FRAME (1u << 20)
#define MAX_ELF (256u << 20)

typedef struct {
    int fd;
    pid_t pid;
    int ended;
    int status;
} Channel;

static Channel channels[MAX_CHANNELS];

/* ENCOREOS_APP_DEBUG=1: one line per frame on macrt's standard error */
static int debug = -1;

static void trace(const char *dir, uint32_t ch, const uint8_t *f, ssize_t n)
{
    if (debug < 0)
        debug = getenv("ENCOREOS_APP_DEBUG") && atoi(getenv("ENCOREOS_APP_DEBUG"));
    if (!debug || n < 12)
        return;
    fprintf(stderr, "encore.app %u %s kind %u len %zd first %02x%02x%02x%02x\n", ch, dir, f[2], n,
            n >= 16 ? f[12] : 0, n >= 16 ? f[13] : 0, n >= 16 ? f[14] : 0, n >= 16 ? f[15] : 0);
}

/* --- SHA-256 (FIPS 180-4), for the cache name --- */

typedef struct { uint32_t h[8]; uint64_t n; uint8_t buf[64]; uint32_t used; } Sha256;

static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha_block(Sha256 *s, const uint8_t *p)
{
    uint32_t w[64], a, b, c, d, e, f, g, h, t1, t2;
    int i;
    for (i = 0; i < 16; i++)
        w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (; i < 64; i++)
        w[i] = (ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10)) + w[i - 7] +
               (ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3)) + w[i - 16];
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3];
    e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
    for (i = 0; i < 64; i++) {
        t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d;
    s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}

static void sha_init(Sha256 *s)
{
    static const uint32_t iv[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                    0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    memcpy(s->h, iv, sizeof iv);
    s->n = 0;
    s->used = 0;
}

static void sha_add(Sha256 *s, const uint8_t *p, size_t len)
{
    s->n += len;
    while (len) {
        uint32_t take = 64 - s->used;
        if (take > len) take = (uint32_t)len;
        memcpy(s->buf + s->used, p, take);
        s->used += take; p += take; len -= take;
        if (s->used == 64) { sha_block(s, s->buf); s->used = 0; }
    }
}

static void sha_hex(Sha256 *s, char out[65])
{
    uint64_t bits = s->n * 8;
    uint8_t pad = 0x80, z = 0, len[8];
    int i;
    sha_add(s, &pad, 1);
    while (s->used != 56) sha_add(s, &z, 1);
    for (i = 0; i < 8; i++) len[i] = (uint8_t)(bits >> (56 - 8 * i));
    sha_add(s, len, 8);
    for (i = 0; i < 8; i++) sprintf(out + 8 * i, "%08x", s->h[i]);
}

/* --- reading the program out of Mac memory --- */

typedef struct { uint8_t *dst; size_t off; } Copy;

static int copy_chunk(void *arg, void *host, uint32_t len)
{
    Copy *c = arg;
    memcpy(c->dst + c->off, host, len);
    c->off += len;
    return 0;
}

static const char *cache_dir(void)
{
    const char *d = getenv("ENCOREOS_APP_CACHE");
    return d && *d ? d : "/var/cache/encoreos/apps";
}

static void reap(Channel *c)
{
    int st;
    if (c->pid > 0 && !c->ended && waitpid(c->pid, &st, WNOHANG) == c->pid) {
        c->ended = 1;
        c->status = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
    }
}

static Channel *channel(uint32_t n)
{
    if (n < 1 || n >= MAX_CHANNELS || channels[n].fd <= 0)
        return NULL;
    return &channels[n];
}

static int32_t app_start(EncoreNativeCtx *ctx, const uint32_t args[7], uint32_t results[2])
{
    uint32_t elf = args[0], len = args[1], nlen = args[3];
    char name[64], hex[65], path[512], tmp[540];
    uint8_t *data;
    Copy cp;
    Sha256 sha;
    int sv[2], fd, n;
    pid_t pid;
    const char *run;
    FILE *f;

    if (len < 64 || len > MAX_ELF || nlen >= sizeof name)
        return -2;
    for (n = 1; n < MAX_CHANNELS && channels[n].fd > 0; n++)
        ;
    if (n == MAX_CHANNELS)
        return -2;
    memset(name, 0, sizeof name);
    if (nlen && ctx->read(ctx->opaque, args[2], name, nlen))
        return -3;
    /* the program's name only labels the process: keep it printable */
    for (uint32_t i = 0; i < nlen; i++)
        if ((unsigned char)name[i] < 0x20 || (unsigned char)name[i] > 0x7e || name[i] == '/')
            name[i] = '_';
    data = malloc(len);
    if (!data)
        return -2;
    cp.dst = data;
    cp.off = 0;
    if (ctx->each(ctx->opaque, elf, len, 0, copy_chunk, &cp)) {
        free(data);
        return -3;
    }
    if (memcmp(data, "\177ELF\2\1", 6)) {      /* 64-bit little-endian ELF only */
        free(data);
        return -2;
    }
    sha_init(&sha);
    sha_add(&sha, data, len);
    sha_hex(&sha, hex);
    {   /* mkdir -p */
        char d[512];
        snprintf(d, sizeof d, "%s", cache_dir());
        for (char *q = d + 1; *q; q++)
            if (*q == '/') { *q = 0; mkdir(d, 0755); *q = '/'; }
        mkdir(d, 0755);
    }
    snprintf(path, sizeof path, "%s/%s", cache_dir(), hex);
    if (access(path, X_OK)) {
        snprintf(tmp, sizeof tmp, "%s.%d", path, (int)getpid());
        f = fopen(tmp, "wb");
        if (!f || fwrite(data, 1, len, f) != len) {
            if (f) fclose(f);
            unlink(tmp);
            free(data);
            return -2;
        }
        fclose(f);
        chmod(tmp, 0755);
        rename(tmp, path);
    }
    free(data);

    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv))
        return -2;
    {
        int sz = 4 << 20;
        setsockopt(sv[0], SOL_SOCKET, SO_SNDBUF, &sz, sizeof sz);
        setsockopt(sv[0], SOL_SOCKET, SO_RCVBUF, &sz, sizeof sz);
    }
    run = getenv("ENCOREOS_APP_RUN");
    if (!run || !*run)
        run = "/usr/libexec/encoreos/native-run";
    /*
     * posix_spawn rather than fork: macrt has many threads. The child gets
     * the channel as fd 3 (macrt's own descriptors are close-on-exec, and
     * any others are closed), its own session (so app.close can end its
     * whole process group), default signal handling, and a clean
     * environment.
     */
    {
        posix_spawn_file_actions_t fa;
        posix_spawnattr_t at;
        sigset_t none, all;
        char *argv[4], *envp[12];
        int e = 0, i = 0;
        /* and native-run's own settings (where data, the Linux system and
           the window server's sockets are), which it does not pass on */
        const char *keep[] = { "HOME", "LANG", "PATH", "XDG_RUNTIME_DIR", "WAYLAND_DISPLAY",
                               "ENCOREOS_NATIVE_DATA", "ENCOREOS_LINUX_SYSTEM",
                               "ENCOREOS_WS_WAYLAND", "ENCOREOS_WS_NATIVE" };
        static char envbuf[9][512];
        for (size_t k = 0; k < sizeof keep / sizeof keep[0]; k++) {
            const char *v = getenv(keep[k]);
            if (v) {
                snprintf(envbuf[e], sizeof envbuf[e], "%s=%s", keep[k], v);
                envp[e] = envbuf[e];
                e++;
            }
        }
        envp[e++] = (char *)"ENCORE_APP_FD=3";
        envp[e] = NULL;
        if (access(run, X_OK) == 0) {
            argv[i++] = (char *)run;
            argv[i++] = path;
            argv[i++] = name;
        } else {
            argv[i++] = path;
        }
        argv[i] = NULL;
        posix_spawn_file_actions_init(&fa);
        posix_spawn_file_actions_adddup2(&fa, sv[1], 3);
        posix_spawn_file_actions_addclosefrom_np(&fa, 4);
        posix_spawnattr_init(&at);
        sigemptyset(&none);
        sigfillset(&all);
        posix_spawnattr_setsigmask(&at, &none);
        posix_spawnattr_setsigdefault(&at, &all);
        posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSID);
        fd = posix_spawn(&pid, argv[0], &fa, &at, argv, envp);
        posix_spawn_file_actions_destroy(&fa);
        posix_spawnattr_destroy(&at);
        close(sv[1]);
        if (fd) {
            close(sv[0]);
            return -2;
        }
    }
    channels[n].fd = sv[0];
    channels[n].pid = pid;
    channels[n].ended = 0;
    channels[n].status = 0;
    results[0] = (uint32_t)n;
    return 0;
}

static int32_t app_recv(EncoreNativeCtx *ctx, const uint32_t args[7], uint32_t results[2])
{
    Channel *c = channel(args[0]);
    static uint8_t buf[MAX_FRAME];
    ssize_t r;

    if (!c)
        return -2;
    r = recv(c->fd, buf, sizeof buf, MSG_DONTWAIT | MSG_PEEK | MSG_TRUNC);
    if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        reap(c);
        if (c->ended) {
            results[1] = (uint32_t)c->status;
            return -4;
        }
        results[0] = 0;
        return 0;
    }
    if (r <= 0) {                       /* 0: the program closed its end */
        reap(c);
        if (!c->ended) {
            /* give it a moment to be reaped, without blocking the Mac */
            c->ended = 1;
            c->status = 0;
        }
        results[1] = (uint32_t)c->status;
        return -4;
    }
    if ((size_t)r > args[2] || (size_t)r > sizeof buf) {
        if (debug > 0)
            fprintf(stderr, "encore.app %u frame %zd larger than the Mac's buffer %u\n", args[0], r, args[2]);
        results[1] = (uint32_t)r;
        return -5;
    }
    trace("to Mac", args[0], buf, r);
    /* the frame leaves the queue only once the Mac has it: a page of its
       buffer may be missing from the page table, and then it asks again */
    if (ctx->write(ctx->opaque, args[1], buf, (uint32_t)r))
        return -3;
    {
        uint8_t none;
        if (recv(c->fd, &none, 1, MSG_DONTWAIT) <= 0)
            return -2;
    }
    results[0] = (uint32_t)r;
    return 0;
}

static int32_t app_send(EncoreNativeCtx *ctx, const uint32_t args[7], uint32_t results[2])
{
    Channel *c = channel(args[0]);
    static uint8_t buf[MAX_FRAME];
    (void)results;
    if (!c || args[2] == 0 || args[2] > MAX_FRAME)
        return -2;
    if (ctx->read(ctx->opaque, args[1], buf, args[2]))
        return -3;
    trace("to PC", args[0], buf, args[2]);
    if (send(c->fd, buf, args[2], MSG_NOSIGNAL) != (ssize_t)args[2]) {
        reap(c);
        return c->ended ? -4 : -2;
    }
    return 0;
}

static int32_t app_close(EncoreNativeCtx *ctx, const uint32_t args[7], uint32_t results[2])
{
    Channel *c = channel(args[0]);
    int i;
    (void)ctx;
    (void)results;
    if (!c)
        return -2;
    close(c->fd);
    reap(c);
    if (!c->ended && c->pid > 0) {
        kill(-c->pid, SIGTERM);
        kill(c->pid, SIGTERM);
        for (i = 0; i < 20 && !c->ended; i++) {
            struct timespec t = { 0, 50 * 1000 * 1000 };
            nanosleep(&t, NULL);
            reap(c);
        }
        if (!c->ended) {
            kill(-c->pid, SIGKILL);
            kill(c->pid, SIGKILL);
            waitpid(c->pid, NULL, 0);
        }
    }
    memset(c, 0, sizeof *c);
    return 0;
}

int encore_native_init(int abi, EncoreNativeRegisterFn reg)
{
    if (abi != ENCORE_NATIVE_ABI)
        return -1;
    return reg("app.start", app_start) < 0 || reg("app.recv", app_recv) < 0 ||
           reg("app.send", app_send) < 0 || reg("app.close", app_close) < 0;
}
