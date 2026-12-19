/* SPDX-License-Identifier: GPL-2.0-or-later */
/* stale_test: a late reply to an earlier, timed-out call (encored was
 * restarting) is still in the stream when the next call is made.
 * EncoreBridgeLib must skip it and return the current call's answer. */
#include <stdio.h>
#include <string.h>

#include "../eb_methods.h"

static uint8_t in[4096];
static size_t in_len, in_pos;

static int m_send(void *ctx, const void *b, uint32_t n) { (void)ctx; (void)b; (void)n; return 0; }
static int m_recv(void *ctx, void *b, uint32_t n)
{
    (void)ctx;
    if (in_pos + n > in_len) return -1;
    memcpy(b, in + in_pos, n);
    in_pos += n;
    return 0;
}

/* append {v:1, id:ID, ok:{state:STATE, ...}} as a framed reply */
static void reply(uint32_t id, const char *state)
{
    uint8_t body[256];
    CborEncoder e, top, ok;
    cbor_encoder_init(&e, body, sizeof body, 0);
    cbor_encoder_create_map(&e, &top, 3);
    cbor_encode_text_stringz(&top, "v"); cbor_encode_uint(&top, 1);
    cbor_encode_text_stringz(&top, "id"); cbor_encode_uint(&top, id);
    cbor_encode_text_stringz(&top, "ok");
    cbor_encoder_create_map(&top, &ok, 1);
    cbor_encode_text_stringz(&ok, "state"); cbor_encode_text_stringz(&ok, state);
    cbor_encoder_close_container(&top, &ok);
    cbor_encoder_close_container(&e, &top);
    size_t n = cbor_encoder_get_buffer_size(&e, body);
    in[in_len++] = 0; in[in_len++] = 0; in[in_len++] = (uint8_t)(n >> 8); in[in_len++] = (uint8_t)n;
    memcpy(in + in_len, body, n);
    in_len += n;
}

int main(void)
{
    static uint8_t buf[2048];
    eb_conn c;
    char state[32] = "";
    int bad = 0;
    eb_init(&c, (eb_transport){ m_send, m_recv, NULL }, buf, sizeof buf);
    c.next_id = 1000;
    reply(998, "stale-1");          /* two answers to calls that timed out */
    reply(999, "stale-2");
    reply(1000, "joining");         /* this call's */
    int r = eb_wifi_join(&c, "x", "", 0, state, sizeof state);
    printf("join with two stale replies ahead: %d %s\n", r, state);
    bad |= r != EB_OK || strcmp(state, "joining");
    /* the next call sees only its own reply */
    reply(1001, "joining");
    r = eb_wifi_join(&c, "y", "", 0, state, sizeof state);
    bad |= r != EB_OK || in_pos != in_len;
    /* a stream with nothing but stale replies ends in an error, not a hang */
    in_len = in_pos = 0;
    for (int i = 0; i < 20; i++) reply(500 + (uint32_t)i, "old");
    r = eb_wifi_join(&c, "z", "", 0, state, sizeof state);
    printf("only stale replies: %d\n", r);
    bad |= r != EB_ERR_REPLY;
    printf(bad ? "FAILED\n" : "all ok\n");
    return bad;
}
