/*
 * EncoreOS firmware: QEMU fw_cfg (memory-mapped variant on paravirt).
 * Selector: 16-bit big-endian register at FWCFG_CTL; data: byte register at
 * FWCFG_CTL + 2. Numeric items are little-endian, the file directory is
 * big-endian (QEMU docs/specs/fw_cfg.rst).
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include "fw.h"
#include "io.h"

#define FWCFG_CTL  ((volatile uint16_t *)0xf0000510)
#define FWCFG_DATA ((volatile uint8_t *)0xf0000512)
#define FW_CFG_FILE_DIR 0x19

void fwcfg_select(uint16_t key)
{
    *FWCFG_CTL = key;   /* big-endian register: plain store */
    sync_io();
}

void fwcfg_read(void *buf, uint32_t len)
{
    uint8_t *p = buf;
    while (len--) *p++ = *FWCFG_DATA;
}

uint32_t fwcfg_u32(uint16_t key)
{
    uint8_t b[4];
    fwcfg_select(key);
    fwcfg_read(b, 4);
    return b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24;
}

uint64_t fwcfg_u64(uint16_t key)
{
    uint8_t b[8];
    uint64_t v = 0;
    fwcfg_select(key);
    fwcfg_read(b, 8);
    for (int i = 7; i >= 0; i--) v = v << 8 | b[i];
    return v;
}

uint16_t fwcfg_u16(uint16_t key)
{
    uint8_t b[2];
    fwcfg_select(key);
    fwcfg_read(b, 2);
    return b[0] | b[1] << 8;
}

/* Find a named file; returns its selector (0 if absent) and size. */
uint16_t fwcfg_file(const char *name, uint32_t *size)
{
    uint8_t b[4];
    fwcfg_select(FW_CFG_FILE_DIR);
    fwcfg_read(b, 4);
    uint32_t count = (uint32_t)b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3];
    for (uint32_t i = 0; i < count; i++) {
        struct { uint8_t size[4], select[2], reserved[2]; char name[56]; } e;
        fwcfg_read(&e, sizeof e);
        if (fw_strcmp(e.name, name) == 0) {
            if (size) *size = (uint32_t)e.size[0] << 24 | e.size[1] << 16 | e.size[2] << 8 | e.size[3];
            return e.select[0] << 8 | e.select[1];
        }
    }
    return 0;
}
