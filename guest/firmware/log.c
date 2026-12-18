/*
 * EncoreOS firmware: a text log in RAM. Until the firmware has a console
 * the host reads it with QMP pmemsave at LOG_ADDR (see README).
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 */
#include <stdarg.h>
#include <stdint.h>
#include "fw.h"

static char *pos = (char *)LOG_ADDR;

static void put(char c)
{
    if (pos < (char *)LOG_ADDR + LOG_SIZE - 1) { *pos++ = c; *pos = 0; }
}

static void puts_(const char *s) { while (*s) put(*s++); }

static void hex(uint32_t v, int digits)
{
    for (int i = digits - 1; i >= 0; i--) put("0123456789abcdef"[(v >> (i * 4)) & 15]);
}

static void dec(uint32_t v)
{
    char b[11]; int n = 0;
    do { b[n++] = '0' + v % 10; v /= 10; } while (v);
    while (n) put(b[--n]);
}

/* %s %x (8 digits) %2x %4x %d %c only */
void fw_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    for (; *fmt; fmt++) {
        if (*fmt != '%') { put(*fmt); continue; }
        int width = 8;
        fmt++;
        if (*fmt >= '1' && *fmt <= '8') width = *fmt++ - '0';
        switch (*fmt) {
        case 's': puts_(va_arg(ap, const char *)); break;
        case 'x': hex(va_arg(ap, uint32_t), width); break;
        case 'd': dec(va_arg(ap, uint32_t)); break;
        case 'c': put((char)va_arg(ap, int)); break;
        default: put('%'); put(*fmt); break;
        }
    }
    va_end(ap);
}
