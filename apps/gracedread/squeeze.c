/*
 * Grace & Dread: zlib's format, with stb's packer and unpacker (squeeze.h).
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "squeeze.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "third_party/stb_image_write.h"
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_FAILURE_STRINGS
#include "third_party/stb_image.h"

/* (the warnings stay off to the end: gcc looks for unused functions there) */

uint8_t *fw_squeeze(const uint8_t *data, size_t len, size_t *outlen)
{
    int n = 0;
    uint8_t *z = len < INT_MAX ? stbi_zlib_compress((unsigned char *)(uintptr_t)data, (int)len, &n, 5) : NULL;
    *outlen = z ? (size_t)n : 0;
    return z;
}

size_t fw_unsqueeze(uint8_t *out, size_t cap, const uint8_t *data, size_t len)
{
    int n;
    if (len > INT_MAX || cap > INT_MAX) return 0;
    n = stbi_zlib_decode_buffer((char *)out, (int)cap, (const char *)data, (int)len);
    return n > 0 ? (size_t)n : 0;
}
