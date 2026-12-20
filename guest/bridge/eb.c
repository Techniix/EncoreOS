/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EncoreBridgeLib core (eb.h). */
#include "eb.h"

#include <string.h>

void eb_init(eb_conn *c, eb_transport t, uint8_t *buf, size_t cap)
{
    memset(c, 0, sizeof *c);
    c->t = t;
    c->buf = buf;
    c->cap = cap;
    c->next_id = 1;
}

CborError eb_map_find(const CborValue *map, const char *key, CborValue *out)
{
    return cbor_value_map_find_value(map, key, out) != CborNoError || !cbor_value_is_valid(out)
               ? CborErrorUnknownType : CborNoError;
}

int eb_call(eb_conn *c, const char *method, eb_args_fn args, const void *user, CborValue *ok,
            CborParser *parser)
{
    CborEncoder enc, top, amap;
    uint8_t *body = c->buf + 4;
    size_t room = c->cap - 4;
    uint32_t id = c->next_id++;
    CborError e = CborNoError;

    c->error[0] = 0;
    c->message[0] = 0;
    cbor_encoder_init(&enc, body, room, 0);
    e |= cbor_encoder_create_map(&enc, &top, 4);
    e |= cbor_encode_text_stringz(&top, "v");
    e |= cbor_encode_uint(&top, 1);
    e |= cbor_encode_text_stringz(&top, "id");
    e |= cbor_encode_uint(&top, id);
    e |= cbor_encode_text_stringz(&top, "method");
    e |= cbor_encode_text_stringz(&top, method);
    e |= cbor_encode_text_stringz(&top, "args");
    e |= cbor_encoder_create_map(&top, &amap, CborIndefiniteLength);
    if (args) e |= args(&amap, user);
    e |= cbor_encoder_close_container(&top, &amap);
    e |= cbor_encoder_close_container(&enc, &top);
    if (e != CborNoError) return EB_ERR_ENCODE;

    uint32_t n = (uint32_t)cbor_encoder_get_buffer_size(&enc, body);
    c->buf[0] = (uint8_t)(n >> 24); c->buf[1] = (uint8_t)(n >> 16);
    c->buf[2] = (uint8_t)(n >> 8);  c->buf[3] = (uint8_t)n;
    if (c->t.send(c->t.ctx, c->buf, n + 4)) return EB_ERR_TRANSPORT;

    /* Read replies until ours. Earlier ones can still be in the stream: a
     * call that timed out (encored restarting, or slow) gets its answer
     * later, and requests the guest sent while the host side was
     * reconnecting are delivered when it is back. Their ids are older
     * than ours, so they are read and dropped instead of being taken for
     * this call's answer, which would leave every later call one behind. */
    CborValue reply, v;
    for (int skipped = 0;; skipped++) {
        uint8_t len[4];
        uint64_t got_id = 0;
        if (skipped > 16) return EB_ERR_REPLY;
        if (c->t.recv(c->t.ctx, len, 4)) return EB_ERR_TRANSPORT;
        n = (uint32_t)len[0] << 24 | (uint32_t)len[1] << 16 | (uint32_t)len[2] << 8 | len[3];
        if (n > c->cap) {
            /* too big for our buffer: drain it so the stream stays in step */
            while (n) {
                uint32_t k = n > c->cap ? (uint32_t)c->cap : n;
                if (c->t.recv(c->t.ctx, c->buf, k)) return EB_ERR_TRANSPORT;
                n -= k;
            }
            continue;
        }
        if (c->t.recv(c->t.ctx, c->buf, n)) return EB_ERR_TRANSPORT;
        c->reply_len = n;
        if (cbor_parser_init(c->buf, n, 0, parser, &reply) != CborNoError || !cbor_value_is_map(&reply))
            return EB_ERR_REPLY;
        if (eb_map_find(&reply, "id", &v) || !cbor_value_is_unsigned_integer(&v) ||
            cbor_value_get_uint64(&v, &got_id))
            return EB_ERR_REPLY;
        if (got_id == id) break;
    }
    if (eb_map_find(&reply, "error", &v) == CborNoError) {
        CborValue code;
        size_t l = sizeof c->error;
        if (eb_map_find(&v, "code", &code) == CborNoError && cbor_value_is_text_string(&code))
            cbor_value_copy_text_string(&code, c->error, &l, NULL);
        l = sizeof c->message;
        c->message[0] = 0;
        if (eb_map_find(&v, "message", &code) == CborNoError && cbor_value_is_text_string(&code) &&
            cbor_value_copy_text_string(&code, c->message, &l, NULL) != CborNoError)
            c->message[0] = 0;
        return EB_ERR_HOST;
    }
    if (eb_map_find(&reply, "ok", ok)) return EB_ERR_REPLY;
    return EB_OK;
}
