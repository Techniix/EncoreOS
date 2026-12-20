/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreBridgeLib core: calls from Mac OS 9 programs to encored, the
 * host side of the Encore Bridge (docs/design/system-apps.md,
 * bridge/schema.toml).
 *
 * Portable C99 (Retro68 for Mac OS 9; also builds on Linux for tests).
 * Messages are a 4-byte big-endian length and a CBOR map, encoded and
 * parsed with TinyCBOR (vendor/tinycbor, MIT). The transport is supplied
 * by the caller: virtio-vsock in Mac OS 9 (driver to come), a Unix socket
 * in tests. Calls are synchronous for now; the asynchronous form
 * (completion at deferred-task time) builds on the same encoding.
 *
 * Typed calls for every schema method are generated into eb_methods.h/.c
 * by `encoreos bridge-gen` (tools/encoreos/bridge_gen.py).
 */
#ifndef EB_H
#define EB_H

#include <stddef.h>
#include <stdint.h>

#include "vendor/tinycbor/cbor.h"

typedef struct {
    /* send or receive exactly len bytes; 0 = ok */
    int (*send)(void *ctx, const void *buf, uint32_t len);
    int (*recv)(void *ctx, void *buf, uint32_t len);
    void *ctx;
} eb_transport;

typedef struct {
    eb_transport t;
    uint32_t next_id;
    uint8_t *buf;          /* message buffer, owned by the caller */
    size_t cap;
    size_t reply_len;
    char error[64];        /* error code from the host ("unknown", "off", ...) */
    char message[256];     /* the host's explanation for people (UTF-8), may be empty */
} eb_conn;

enum { EB_OK = 0, EB_ERR_TRANSPORT = -1, EB_ERR_ENCODE = -2, EB_ERR_REPLY = -3,
       EB_ERR_HOST = -4 /* the host answered with an error; see conn->error */ };

/* Set up a connection. Keep one eb_conn for the life of the program (not
 * one per call): request ids then keep increasing, which is how a late
 * reply to an earlier, timed-out call is told apart from the current one. */
void eb_init(eb_conn *c, eb_transport t, uint8_t *buf, size_t cap);

/* encode the method's args into the open args map */
typedef CborError (*eb_args_fn)(CborEncoder *args, const void *user);

/* send a call and wait for its reply; on EB_OK *ok is the reply's "ok"
 * value, parsed from conn->buf (valid until the next call) */
int eb_call(eb_conn *c, const char *method, eb_args_fn args, const void *user, CborValue *ok,
            CborParser *parser);

/* find a key in a map value; CborNoError if found */
CborError eb_map_find(const CborValue *map, const char *key, CborValue *out);

#endif
