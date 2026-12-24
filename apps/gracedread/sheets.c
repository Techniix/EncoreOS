/*
 * Grace & Dread: sprite sheets. See sheets.h.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "sheets.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STB_IMAGE_IMPLEMENTATION
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wunused-parameter"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#include "third_party/stb_image.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

/* the files built into the program (assets.c) */
typedef struct {
    const char *name;
    const unsigned char *data;
    size_t size;
} FwAsset;
const FwAsset *fw_asset_table(int *n);

typedef struct {
    char name[24];
    uint32_t *px;
    int w, h;
} Sheet;

typedef struct {
    char name[32];
    FwSprite s;
} Named;

static Sheet gSheets[16];
static int gNSheets;
static Named *gNamed;
static int gNNamed, gReady;
static void build_hash(void);

static const FwAsset *asset(const char *name)
{
    int n;
    const FwAsset *t = fw_asset_table(&n);
    for (int i = 0; i < n; i++)
        if (!strcmp(t[i].name, name))
            return &t[i];
    return NULL;
}

static Sheet *sheet(const char *name)
{
    char file[48];
    const FwAsset *a;
    int w, h, n;
    unsigned char *rgba;
    for (int i = 0; i < gNSheets; i++)
        if (!strcmp(gSheets[i].name, name))
            return &gSheets[i];
    if (gNSheets == (int)(sizeof gSheets / sizeof gSheets[0]))
        return NULL;
    snprintf(file, sizeof file, "%s.png", name);
    if (!(a = asset(file)))
        return NULL;
    rgba = stbi_load_from_memory(a->data, (int)a->size, &w, &h, &n, 4);
    if (!rgba)
        return NULL;
    {
        Sheet *s = &gSheets[gNSheets++];
        snprintf(s->name, sizeof s->name, "%s", name);
        s->w = w;
        s->h = h;
        s->px = malloc(sizeof *s->px * (size_t)w * (size_t)h);
        for (int i = 0; s->px && i < w * h; i++)
            s->px[i] = (uint32_t)rgba[i * 4 + 3] << 24 | (uint32_t)rgba[i * 4] << 16 | (uint32_t)rgba[i * 4 + 1] << 8 |
                       rgba[i * 4 + 2];
        stbi_image_free(rgba);
        if (!s->px) {
            gNSheets--;
            return NULL;
        }
        return s;
    }
}

int fw_sheets_init(void)
{
    const FwAsset *d;
    const char *p, *end;
    if (gReady)
        return gNNamed > 0;
    gReady = 1;
    if (!(d = asset("sheets.txt")))
        return 0;
    p = (const char *)d->data;
    end = p + d->size;
    while (p < end) {
        char line[160], nm[32], sh[24];
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t len = (size_t)((nl ? nl : end) - p);
        int x, y, w, h, fx, fy;
        Sheet *s;
        if (len >= sizeof line) len = sizeof line - 1;
        memcpy(line, p, len);
        line[len] = 0;
        p = nl ? nl + 1 : end;
        if (line[0] == '#' || sscanf(line, "%31s %23s %d %d %d %d %d %d", nm, sh, &x, &y, &w, &h, &fx, &fy) != 8)
            continue;
        if (!(s = sheet(sh)) || x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > s->w || y + h > s->h)
            continue;
        if (!(gNNamed & 255)) {
            Named *n = realloc(gNamed, sizeof *gNamed * (size_t)(gNNamed + 256));
            if (!n)
                break;
            gNamed = n;
        }
        snprintf(gNamed[gNNamed].name, sizeof gNamed[gNNamed].name, "%s", nm);
        gNamed[gNNamed].s = (FwSprite){ s->px + (size_t)y * (size_t)s->w + x, s->w, w, h, fx, fy };
        gNNamed++;
    }
    build_hash();
    return gNNamed > 0;
}

/* names to sprites: an open-addressed table, built once */
#define HASH_SLOTS 8192
static int gHash[HASH_SLOTS];          /* index + 1 */

static unsigned hash_of(const char *s)
{
    unsigned h = 5381;
    while (*s) h = h * 33 + (unsigned char)*s++;
    return h;
}

static void build_hash(void)
{
    memset(gHash, 0, sizeof gHash);
    for (int i = 0; i < gNNamed && i < HASH_SLOTS / 2; i++) {
        unsigned k = hash_of(gNamed[i].name) & (HASH_SLOTS - 1);
        while (gHash[k]) k = (k + 1) & (HASH_SLOTS - 1);
        gHash[k] = i + 1;
    }
}

const FwSprite *fw_sprite(const char *name)
{
    unsigned k;
    if (!gReady)
        fw_sheets_init();
    k = hash_of(name) & (HASH_SLOTS - 1);
    while (gHash[k]) {
        if (!strcmp(gNamed[gHash[k] - 1].name, name))
            return &gNamed[gHash[k] - 1].s;
        k = (k + 1) & (HASH_SLOTS - 1);
    }
    return NULL;
}

int fw_sprite_tallest(const char *prefix)
{
    int most = 0;
    for (int i = 0; fw_sheets_init() && i < gNNamed; i++)
        if (!strncmp(gNamed[i].name, prefix, strlen(prefix)) && gNamed[i].s.h > most) most = gNamed[i].s.h;
    return most;
}

const FwSprite *fw_spritef(const char *name, int n)
{
    char buf[40];
    snprintf(buf, sizeof buf, "%s%d", name, n);
    return fw_sprite(buf);
}
