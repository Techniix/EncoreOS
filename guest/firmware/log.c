/*
 * EncoreOS firmware: a text log in RAM. Until the firmware has a console
 * the host reads it with QMP pmemsave at LOG_ADDR (see README).
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 */
#include <stdarg.h>
#include <stdint.h>
#include "fw.h"

static char *pos = (char *)LOG_ADDR;

/*
 * Once the PCI scan has placed MacIO, the log is also sent to the ESCC's
 * channel A (the machine's first serial port, -serial on the host),
 * because Mac OS reuses the RAM log as soon as it starts.
 */
static volatile uint8_t *escc_ctl, *escc_data;

static void serial_put(char c)
{
    if (!escc_data) return;
    if (c == '\n') serial_put('\r');
    for (int i = 0; i < 100000 && !(*escc_ctl & 0x04); i++) ;   /* TX buffer empty */
    *escc_data = c;
    __asm__ volatile("eieio");
}

void log_serial(uint32_t macio)
{
    escc_ctl = (volatile uint8_t *)(macio + 0x13020);   /* channel A control */
    escc_data = (volatile uint8_t *)(macio + 0x13030);  /* channel A data */
    static const uint8_t init[][2] = {
        {9, 0x80},   /* reset channel A */
        {4, 0x44},   /* x16 clock, 1 stop bit, no parity */
        {3, 0xc1},   /* rx 8 bits, rx enable */
        {5, 0x68},   /* tx 8 bits, tx enable */
    };
    for (unsigned i = 0; i < sizeof init / sizeof init[0]; i++) {
        *escc_ctl = init[i][0]; __asm__ volatile("eieio");
        *escc_ctl = init[i][1]; __asm__ volatile("eieio");
    }
    for (const char *p = (const char *)LOG_ADDR; p < pos; p++) serial_put(*p);
}

const char *log_position(void) { return pos; }

static void put(char c)
{
    if (pos < (char *)LOG_ADDR + LOG_SIZE - 1) { *pos++ = c; *pos = 0; }
    serial_put(c);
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
