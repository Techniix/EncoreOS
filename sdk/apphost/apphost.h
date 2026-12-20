/*
 * The EncoreOS app host: the PowerPC half of every native application
 * (docs/design/native-apps.md). Shared by apphost.c, pseudo.c and the
 * generated dispatch.c.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef ENCORE_APPHOST_H
#define ENCORE_APPHOST_H

#include <Multiverse.h>
#include <stdint.h>
#include <string.h>

/* reading a record's arguments (big-endian, as PowerPC is) */
typedef struct {
    const uint8_t *p, *end;
    int bad;
} AHIn;

/* building a RESULT body */
typedef struct {
    uint8_t *p, *end;
    int bad;
} AHOut;

static inline const uint8_t *ah_take(AHIn *in, uint32_t n)
{
    const uint8_t *q = in->p;
    if (in->bad || (uint32_t)(in->end - in->p) < n) {
        static uint8_t zero[256 + 8];
        in->bad = 1;
        memset(zero, 0, sizeof zero);
        return zero;
    }
    in->p += n;
    return q;
}

static inline uint32_t ah_get32(AHIn *in)
{
    const uint8_t *q = ah_take(in, 4);
    uint32_t v;
    memcpy(&v, q, 4);           /* PowerPC: already big-endian */
    return v;
}

static inline const unsigned char *ah_take_pstr(AHIn *in)
{
    const uint8_t *q;
    if (in->bad || in->p >= in->end) {
        in->bad = 1;
        return (const unsigned char *)"\0";
    }
    q = in->p;
    ah_take(in, (q[0] + 1 + 3u) & ~3u);
    return q;
}

static inline const void *ah_take_buf(AHIn *in, uint32_t *n)
{
    *n = ah_get32(in);
    return ah_take(in, (*n + 3u) & ~3u);
}

static inline void ah_put(AHOut *out, const void *src, uint32_t n)
{
    if (out->bad || (uint32_t)(out->end - out->p) < n) {
        out->bad = 1;
        return;
    }
    memcpy(out->p, src, n);
    out->p += n;
}

static inline void ah_put32(AHOut *out, uint32_t v)
{
    ah_put(out, &v, 4);
}

/* room for an output buffer of n bytes (padded); NULL-safe for n == 0 */
static inline void *ah_out_space(AHOut *out, uint32_t n)
{
    uint32_t pad = (n + 3u) & ~3u;
    void *q = out->p;
    if (out->bad || (uint32_t)(out->end - out->p) < pad) {
        static uint8_t sink[4];
        out->bad = 1;
        return sink;
    }
    memset(out->p, 0, pad);
    out->p += pad;
    return q;
}

/* an event the program is about to see: Apple events are handled first */
void ah_event_hook(EventRecord *ev);
extern Boolean gQuitRequested;
extern short gStartupKind;
Boolean ah_next_document(FSSpec *spec, Boolean *print);

/* callbacks: the generated trampolines (dispatch.c) and the pseudo calls */
void ah_cb_begin(AHOut *o, uint32_t type, uint32_t id);
void ah_cb_call(AHOut *o, AHIn *r);
void ah_cb_end(void);
void ah_cb_full(const char *type);
void *ah_cb_upp(uint32_t type, uint32_t id);

int ah_changes_menu_bar(uint32_t fn);
int ah_dispatch_generated(uint32_t fn, AHIn *in, AHOut *out);
int ah_dispatch_pseudo(uint32_t fn, AHIn *in, AHOut *out);

#endif
