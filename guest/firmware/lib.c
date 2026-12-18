/* EncoreOS firmware: the few C library functions it needs.
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT */
#include <stddef.h>
#include <stdint.h>
#include "fw.h"

size_t fw_strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
int fw_strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}
int fw_strncmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) {
        if (*a != *b) return (unsigned char)*a - (unsigned char)*b;
        if (!*a) return 0;
    }
    return 0;
}
void *memcpy(void *d, const void *s, size_t n)
{
    uint8_t *dp = d; const uint8_t *sp = s;
    while (n--) *dp++ = *sp++;
    return d;
}
void *memset(void *d, int c, size_t n)
{
    uint8_t *dp = d;
    while (n--) *dp++ = (uint8_t)c;
    return d;
}
int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *x = a, *y = b;
    for (; n; n--, x++, y++) if (*x != *y) return *x - *y;
    return 0;
}

/* Bump allocator in the firmware's RAM; nothing is freed before Mac OS
   takes over (the memory is reported as used in /memory "available"). */
static uint8_t *heap = (uint8_t *)HEAP_ADDR;
void *fw_alloc(size_t n)
{
    void *p = heap;
    heap += (n + 7) & ~(size_t)7;
    if (heap > (uint8_t *)(HEAP_ADDR + HEAP_SIZE)) {
        fw_log("out of firmware heap\n");
        for (;;) {}
    }
    memset(p, 0, n);
    return p;
}

char *fw_strdup(const char *s)
{
    size_t n = fw_strlen(s) + 1;
    char *p = fw_alloc(n);
    memcpy(p, s, n);
    return p;
}

/* "xxxx" hex formatting without the log, for building names */
char *fw_hex(char *out, uint32_t v)
{
    char tmp[9]; int n = 0;
    do { tmp[n++] = "0123456789abcdef"[v & 15]; v >>= 4; } while (v);
    while (n) *out++ = tmp[--n];
    *out = 0;
    return out;
}
