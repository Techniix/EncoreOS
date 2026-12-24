/*
 * Grace & Dread: sockets as Linux, macOS and Windows have them, under one
 * set of names. Only what net.c and rooms.c need.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_SOCK_H
#define FW_SOCK_H

#include <stdint.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <stdio.h>
typedef WSAPOLLFD SkPoll;
#define SK_BUSY WSAEWOULDBLOCK
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
typedef struct pollfd SkPoll;
#endif

/* (a Windows socket is a handle whose number fits an int, as Microsoft promises) */

static inline void sk_start(void)
{
#ifdef _WIN32
    static int done;
    WSADATA d;
    if (!done) done = WSAStartup(MAKEWORD(2, 2), &d) == 0;
#endif
}

static inline int sk_error(void)
{
#ifdef _WIN32
    return WSAGetLastError();
#else
    return errno;
#endif
}

/* the last call would have had to wait: 1 */
static inline int sk_again(void)
{
#ifdef _WIN32
    return WSAGetLastError() == WSAEWOULDBLOCK;
#else
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
#endif
}

/* and a connection that has only begun */
static inline int sk_begun(void)
{
#ifdef _WIN32
    return WSAGetLastError() == WSAEWOULDBLOCK || WSAGetLastError() == WSAEINPROGRESS;
#else
    return errno == EINPROGRESS;
#endif
}

static inline const char *sk_why(void)
{
#ifdef _WIN32
    static char s[96];
    int e = WSAGetLastError();
    if (e == WSAECONNREFUSED) return "connection refused";
    if (e == WSAETIMEDOUT || e == WSAEWOULDBLOCK) return "no reply";
    if (e == WSAEHOSTUNREACH || e == WSAENETUNREACH) return "it cannot be reached";
    if (e == WSAEADDRINUSE || e == WSAEACCES) return "it is in use";
    snprintf(s, sizeof s, "Windows error %d", e);
    return s;
#else
    return errno == EINPROGRESS || errno == EAGAIN ? "no reply" : strerror(errno);
#endif
}

static inline void sk_close(int s)
{
#ifdef _WIN32
    closesocket((SOCKET)s);
#else
    close(s);
#endif
}

static inline void sk_nonblock(int s)
{
#ifdef _WIN32
    u_long on = 1;
    ioctlsocket((SOCKET)s, (long)FIONBIO, &on);
#else
    fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
#endif
}

/* not for a program we might start, and no signal when the other end is gone */
static inline int sk_own(int s)
{
#ifndef _WIN32
    if (s >= 0) fcntl(s, F_SETFD, FD_CLOEXEC);
#endif
#ifdef SO_NOSIGPIPE
    {
        int one = 1;
        if (s >= 0) setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
    }
#endif
    return s;
}

static inline int sk_new(int family, int type) { return sk_own((int)socket(family, type, 0)); }
static inline int sk_accept(int s) { return sk_own((int)accept(s, NULL, NULL)); }

static inline int sk_set(int s, int level, int what, int v) { return setsockopt(s, level, what, (const char *)&v, sizeof v); }

/* how long a blocking connect or send may take */
static inline void sk_patience(int s, int seconds)
{
#ifdef _WIN32
    DWORD ms = (DWORD)seconds * 1000;
    setsockopt((SOCKET)s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&ms, sizeof ms);
#else
    struct timeval tv = { seconds, 0 };
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#endif
}

static inline long sk_send(int s, const void *d, size_t n)
{
#ifdef MSG_NOSIGNAL
    return (long)send(s, d, n, MSG_NOSIGNAL);
#else
    return (long)send(s, (const char *)d, (int)(n > 1 << 30 ? 1 << 30 : n), 0);
#endif
}

static inline long sk_recv(int s, void *d, size_t n)
{
#ifdef _WIN32
    return (long)recv(s, (char *)d, (int)(n > 1 << 30 ? 1 << 30 : n), 0);
#else
    return (long)recv(s, d, n, 0);
#endif
}

static inline int sk_poll(SkPoll *p, int n, int ms)
{
#ifdef _WIN32
    return WSAPoll(p, (ULONG)n, ms);
#else
    return poll(p, (nfds_t)n, ms);
#endif
}

/* two sockets that are each other's other end; 1 if they were made */
static inline int sk_pair(int s[2])
{
#ifdef _WIN32
    /* Windows has no such call: a connection of this program to itself */
    struct sockaddr_in a, b;
    int len = sizeof a, l = sk_new(AF_INET, SOCK_STREAM);
    s[0] = s[1] = -1;
    if (l < 0) return 0;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(l, (struct sockaddr *)&a, sizeof a) == 0 && listen(l, 1) == 0 && getsockname(l, (struct sockaddr *)&a, &len) == 0 &&
        (s[0] = sk_new(AF_INET, SOCK_STREAM)) >= 0 && connect(s[0], (struct sockaddr *)&a, sizeof a) == 0) {
        int bl = sizeof b, cl = sizeof a;
        s[1] = (int)accept(l, (struct sockaddr *)&b, &bl);
        /* it could be someone else on this computer who was quicker */
        if (s[1] >= 0 && (getsockname(s[0], (struct sockaddr *)&a, &cl) != 0 || a.sin_port != b.sin_port)) sk_close(s[1]), s[1] = -1;
    }
    sk_close(l);
    if (s[1] >= 0) {
        sk_set(s[0], IPPROTO_TCP, TCP_NODELAY, 1), sk_set(s[1], IPPROTO_TCP, TCP_NODELAY, 1);
        return 1;
    }
    if (s[0] >= 0) sk_close(s[0]);
    return 0;
#else
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, s) < 0) return 0;
    sk_own(s[0]), sk_own(s[1]);
    return 1;
#endif
}

#endif
