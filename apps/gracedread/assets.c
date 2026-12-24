/*
 * Grace & Dread: the art built into the program. Each file of art/ named in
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

/* where constants go, and how a name of C is written in assembler */
#ifdef __APPLE__
#define SECTION ".const_data"
#define NAME(sym) "_" #sym
#define BACK ".text"
#elif defined(_WIN32)
#define SECTION ".section .rdata,\"dr\""
#define NAME(sym) #sym
#define BACK ".text"
#else
#define SECTION ".section .rodata"
#define NAME(sym) #sym
#define BACK ".previous"
#endif

#define INCBIN(sym, file)                                                                        \
    __asm__(SECTION "\n.balign 16\n.globl " NAME(sym) "\n" NAME(sym) ":\n.incbin \"" FW_ART_DIR "/" file \
            "\"\n.globl " NAME(sym##_end) "\n" NAME(sym##_end) ":\n.byte 0\n" BACK "\n");                      \
    extern const unsigned char sym[], sym##_end[];

INCBIN(fw_a_sheets, "sheets.txt")
INCBIN(fw_a_buildings, "buildings.png")
INCBIN(fw_a_nature, "nature.png")
INCBIN(fw_a_people, "people.png")
INCBIN(fw_a_creatures, "creatures.png")
INCBIN(fw_a_pantheon, "pantheon.png")
INCBIN(fw_a_font, "font.png")
INCBIN(fw_a_living, "living.png")
INCBIN(fw_a_towns, "towns.png")
INCBIN(fw_a_scenery, "scenery.png")
INCBIN(fw_a_plants, "plants.png")
INCBIN(fw_a_beasts, "beasts.png")
INCBIN(fw_a_mountains, "mountains.png")
INCBIN(fw_a_title, "title.png")

typedef struct {
    const char *name;
    const unsigned char *data;
    size_t size;
} FwAsset;

/* the table, with sizes worked out on first use (an address difference
   is not a constant the compiler may put in an initialiser) */
const FwAsset *fw_asset_table(int *n)
{
    static FwAsset t[14];
    static int ready;
    if (!ready) {
        t[0] = (FwAsset){ "sheets.txt", fw_a_sheets, (size_t)(fw_a_sheets_end - fw_a_sheets) };
        t[1] = (FwAsset){ "buildings.png", fw_a_buildings, (size_t)(fw_a_buildings_end - fw_a_buildings) };
        t[2] = (FwAsset){ "nature.png", fw_a_nature, (size_t)(fw_a_nature_end - fw_a_nature) };
        t[3] = (FwAsset){ "people.png", fw_a_people, (size_t)(fw_a_people_end - fw_a_people) };
        t[4] = (FwAsset){ "creatures.png", fw_a_creatures, (size_t)(fw_a_creatures_end - fw_a_creatures) };
        t[5] = (FwAsset){ "pantheon.png", fw_a_pantheon, (size_t)(fw_a_pantheon_end - fw_a_pantheon) };
        t[6] = (FwAsset){ "font.png", fw_a_font, (size_t)(fw_a_font_end - fw_a_font) };
        t[7] = (FwAsset){ "living.png", fw_a_living, (size_t)(fw_a_living_end - fw_a_living) };
        t[8] = (FwAsset){ "towns.png", fw_a_towns, (size_t)(fw_a_towns_end - fw_a_towns) };
        t[9] = (FwAsset){ "scenery.png", fw_a_scenery, (size_t)(fw_a_scenery_end - fw_a_scenery) };
        t[10] = (FwAsset){ "plants.png", fw_a_plants, (size_t)(fw_a_plants_end - fw_a_plants) };
        t[11] = (FwAsset){ "beasts.png", fw_a_beasts, (size_t)(fw_a_beasts_end - fw_a_beasts) };
        t[12] = (FwAsset){ "mountains.png", fw_a_mountains, (size_t)(fw_a_mountains_end - fw_a_mountains) };
        t[13] = (FwAsset){ "title.png", fw_a_title, (size_t)(fw_a_title_end - fw_a_title) };
        ready = 1;
    }
    *n = 14;
    return t;
}
