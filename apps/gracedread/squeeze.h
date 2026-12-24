/*
 * Grace & Dread: a world made smaller for the way through the network (zlib's
 * format).
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_SQUEEZE_H
#define FW_SQUEEZE_H

#include <stddef.h>
#include <stdint.h>

/* the caller frees it; NULL if there is no memory */
uint8_t *fw_squeeze(const uint8_t *data, size_t len, size_t *outlen);
/* into out, which has room for cap bytes: how many it was, 0 if it is damaged or too large */
size_t fw_unsqueeze(uint8_t *out, size_t cap, const uint8_t *data, size_t len);

#endif
