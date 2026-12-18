/* Debug output goes to classicvirtio's log (virtio-serial emergency write),
 * and only when that device exists.
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef DEBUG_H
#define DEBUG_H
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
extern bool LogEnable;
int printf_(const char *format, ...);
#ifdef __cplusplus
}
#endif
#define bug(...) ((LogEnable) ? printf_(__VA_ARGS__) : 0)
#undef printf
#define printf(...) bug(__VA_ARGS__)
#if DEBUG
#define D(x) (x)
#else
#define D(x)
#endif
#endif
