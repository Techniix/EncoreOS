/*
 * EncoreOS virtio-net Open Transport driver: build settings and types for
 * the SheepShaver DLPI code (sheepshaver/), compiled as native PowerPC
 * code running inside Mac OS 9. Copyright (c) 2026 Techniix.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef SYSDEPS_H
#define SYSDEPS_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define SIZEOF_VOID_P   4
#define WORDS_BIGENDIAN 1
#define REAL_ADDRESSING 1

/* Big-endian guest: network order is host order. */
#define ntohl(x) ((uint32)(x))
#define ntohs(x) ((uint16)(x))
#define htonl(x) ((uint32)(x))
#define htons(x) ((uint16)(x))
#define assert(expr)

typedef int8_t   int8;
typedef int16_t  int16;
typedef int32_t  int32;
typedef uint8_t  uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;
typedef uint32_t uintptr;

#endif
