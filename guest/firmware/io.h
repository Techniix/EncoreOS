/* EncoreOS firmware: port and memory access helpers.
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

static inline void sync_io(void) { __asm__ volatile("eieio; sync" ::: "memory"); }

/* PCI and most device registers are little-endian */
static inline uint32_t in_le32(volatile uint32_t *a)
{
    uint32_t v;
    __asm__ volatile("lwbrx %0,0,%1; eieio" : "=r"(v) : "r"(a) : "memory");
    return v;
}
static inline void out_le32(volatile uint32_t *a, uint32_t v)
{
    __asm__ volatile("stwbrx %0,0,%1; eieio" :: "r"(v), "r"(a) : "memory");
}
static inline uint16_t in_le16(volatile uint16_t *a)
{
    uint16_t v;
    __asm__ volatile("lhbrx %0,0,%1; eieio" : "=r"(v) : "r"(a) : "memory");
    return v;
}
static inline void out_le16(volatile uint16_t *a, uint16_t v)
{
    __asm__ volatile("sthbrx %0,0,%1; eieio" :: "r"(v), "r"(a) : "memory");
}
