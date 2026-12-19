/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * demo: the smallest EncoreOS native module (encore_native.h).
 *
 * "demo.hostinfo": writes "<kernel> <release> <machine>" from uname(2)
 * into a Mac buffer: args[0] = buffer address, args[1] = its size;
 * results[0] = bytes written (without the NUL). It shows the whole path:
 * Mac OS PowerPC code -> hypercall -> native x86-64 code using a host
 * capability -> result in Mac memory.
 */
#include <string.h>
#include <stdio.h>
#include <sys/utsname.h>
#include "encore_native.h"

static int32_t hostinfo(EncoreNativeCtx *ctx, const uint32_t args[7], uint32_t results[2])
{
    struct utsname u;
    char text[256];
    uint32_t n;

    if (args[1] == 0)
        return -2;
    if (uname(&u))
        return -2;
    snprintf(text, sizeof text, "%s %s %s", u.sysname, u.release, u.machine);
    n = (uint32_t)strlen(text);
    if (n + 1 > args[1])
        n = args[1] - 1;
    text[n] = 0;
    if (ctx->write(ctx->opaque, args[0], text, n + 1))
        return -3;
    results[0] = n;
    return 0;
}

int encore_native_init(int abi, EncoreNativeRegisterFn reg)
{
    if (abi != ENCORE_NATIVE_ABI)
        return -1;
    return reg("demo.hostinfo", hostinfo) < 0;
}
