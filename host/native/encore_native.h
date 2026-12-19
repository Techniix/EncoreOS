/*
 * EncoreOS native modules: x86-64 code that Mac OS 9 programs call through
 * the EncoreOS hypercall (target/ppc/encore_hcall.c).
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 *
 * (MIT so that native modules under any licence can include it; the
 * module is loaded into macrt, so it must itself be GPL-2.0-compatible to
 * be distributed with EncoreOS.)
 *
 * A module is a shared library in ENCOREOS_NATIVE_DIR (default
 * /usr/lib/encoreos/native) exporting
 *
 *     int encore_native_init(int abi, EncoreNativeRegisterFn reg);
 *
 * It returns non-zero if it cannot work with this ABI, and otherwise calls
 * reg("vendor.name", fn) for each service. Mac code finds a service's
 * number with the "encore.lookup" hypercall and calls it with up to seven
 * 32-bit arguments; the function returns a status (0 or negative) and up
 * to two 32-bit results.
 *
 * Guest addresses are Mac OS logical addresses. Use ctx->read, ctx->write
 * or ctx->each to reach guest memory: they never fault, and return
 * non-zero if a page is not present (the Mac side holds its buffers in
 * memory first). ctx->each hands over host pointers into guest RAM for
 * zero-copy work, one page or less at a time, valid only during the
 * callback. Multi-byte values in guest memory are big-endian.
 *
 * Services run on the vCPU thread with the guest stopped at the
 * hypercall: keep them short or hand long work to a thread of your own
 * and let the Mac side poll.
 */
#ifndef ENCORE_NATIVE_H
#define ENCORE_NATIVE_H

#include <stdint.h>

#define ENCORE_NATIVE_ABI 1

typedef int (*EncoreNativeChunkFn)(void *arg, void *host, uint32_t len);

typedef struct EncoreNativeCtx {
    int abi;
    void *opaque;
    int (*read)(void *opaque, uint32_t addr, void *buf, uint32_t len);
    int (*write)(void *opaque, uint32_t addr, const void *buf, uint32_t len);
    int (*each)(void *opaque, uint32_t addr, uint32_t len, int write,
                EncoreNativeChunkFn fn, void *arg);
} EncoreNativeCtx;

typedef int32_t (*EncoreNativeFn)(EncoreNativeCtx *ctx, const uint32_t args[7],
                                  uint32_t results[2]);
typedef int (*EncoreNativeRegisterFn)(const char *name, EncoreNativeFn fn);
typedef int (*EncoreNativeInitFn)(int abi, EncoreNativeRegisterFn reg);

#endif
