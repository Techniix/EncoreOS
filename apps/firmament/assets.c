/*
 * Firmament: the art built into the program. Each file of art/ named in
 * ASSETS below is included whole (the assembler's .incbin), so the
 * program needs no files beside it.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include <stddef.h>

#ifndef FW_ART_DIR
#error "FW_ART_DIR must name the art directory"
#endif

#define INCBIN(sym, file)                                                                        \
    __asm__(".section .rodata\n.balign 16\n.global " #sym "\n" #sym ":\n.incbin \"" FW_ART_DIR "/" file \
            "\"\n.global " #sym "_end\n" #sym "_end:\n.byte 0\n.previous\n");                     \
    extern const unsigned char sym[], sym##_end[];

INCBIN(fw_a_sheets, "sheets.txt")
INCBIN(fw_a_buildings, "buildings.png")
INCBIN(fw_a_nature, "nature.png")
INCBIN(fw_a_people, "people.png")
INCBIN(fw_a_creatures, "creatures.png")

typedef struct {
    const char *name;
    const unsigned char *data;
    size_t size;
} FwAsset;

/* the table, with sizes worked out on first use (an address difference
   is not a constant the compiler may put in an initialiser) */
const FwAsset *fw_asset_table(int *n)
{
    static FwAsset t[5];
    static int ready;
    if (!ready) {
        t[0] = (FwAsset){ "sheets.txt", fw_a_sheets, (size_t)(fw_a_sheets_end - fw_a_sheets) };
        t[1] = (FwAsset){ "buildings.png", fw_a_buildings, (size_t)(fw_a_buildings_end - fw_a_buildings) };
        t[2] = (FwAsset){ "nature.png", fw_a_nature, (size_t)(fw_a_nature_end - fw_a_nature) };
        t[3] = (FwAsset){ "people.png", fw_a_people, (size_t)(fw_a_people_end - fw_a_people) };
        t[4] = (FwAsset){ "creatures.png", fw_a_creatures, (size_t)(fw_a_creatures_end - fw_a_creatures) };
        ready = 1;
    }
    *n = 5;
    return t;
}
