/*
 * libencore: frames between a native app and its app host
 * (docs/design/native-apps.md). Used by the generated toolbox_calls.c and
 * by pseudo.c; not part of the public API.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 *
 * A frame is a 12-byte header (big-endian):
 *   'E' 'N' kind abi | sequence (32) | body length (32)
 * and a body. A CALLS frame holds records, each
 *   function (32) | argument bytes (32) | arguments (padded to 4)
 * Calls that answer nothing are kept and sent together with the next call
 * that needs an answer (CALLS_REPLY: the last record is answered with a
 * RESULT frame: status (32), then the results), or by the flusher thread
 * within a frame's time when the program stops calling.
 */
#ifndef ENCORE_FRAME_H
#define ENCORE_FRAME_H

#include <stdint.h>
#include <stddef.h>

enum {
    ENCORE_FRAME_CALLS = 1,         /* records, nothing answered */
    ENCORE_FRAME_CALLS_REPLY = 2,   /* records, the last one answered */
    ENCORE_FRAME_RESULT = 3,
    ENCORE_FRAME_CALLBACK = 4,      /* the Mac side runs one of our callbacks */
    ENCORE_FRAME_CALLBACK_RESULT = 5,
    ENCORE_FRAME_HELLO = 6,         /* ABI handshake, both ways */
};

#define ENCORE_FRAME_ABI 1
#define ENCORE_FRAME_HEADER 12

typedef struct EncoreCall {
    size_t record;          /* offset of this record's header in the frame */
    const uint8_t *res;     /* reading the result */
    const uint8_t *res_end;
} EncoreCall;

/* big-endian stores and loads */
static inline void ew8(uint8_t *p, uint8_t v) { p[0] = v; }
static inline void ew16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static inline void ew32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static inline uint8_t er8(const uint8_t *p) { return p[0]; }
static inline uint16_t er16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static inline uint32_t er32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static inline uint32_t encore_pad4(uint32_t n) { return (n + 3) & ~3u; }

/* building a record (takes the Toolbox lock until encore_send/encore_end) */
void encore_begin(EncoreCall *c, uint32_t fn, int reply);
void encore_put32(EncoreCall *c, uint32_t v);
uint8_t *encore_space(EncoreCall *c, uint32_t n);     /* n is a multiple of 4 */
void encore_put_bytes(EncoreCall *c, const void *p, uint32_t n);
void encore_put_pstr(EncoreCall *c, const unsigned char *s);
void encore_put_buf(EncoreCall *c, const void *p, uint32_t n);  /* length, bytes */

/* a call that answers nothing: queued (releases the lock) */
void encore_send(EncoreCall *c);
/* a call that answers: everything queued goes, then the result is read */
void encore_call(EncoreCall *c);
uint32_t encore_get32(EncoreCall *c);
const uint8_t *encore_take(EncoreCall *c, uint32_t n);
void encore_end(EncoreCall *c);                       /* releases the lock */

/* callbacks: a function's ID for the app host (0 for NULL, ~0 for -1) */
uint32_t encore_cb_ref(uint32_t type, void (*fn)(void));
/* generated: run fn for a CALLBACK frame's arguments, results into res */
int encore_cb_invoke(uint32_t type, void (*fn)(void), const uint8_t *a, const uint8_t *e,
                     uint8_t *res, uint32_t cap, uint32_t *n);

/* a call the SDK cannot make yet: says so and stops the program */
void encore_unsupported(const char *what) __attribute__((noreturn));

#endif
