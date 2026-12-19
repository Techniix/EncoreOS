/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Tests for core/blockio.c, on synthetic data (no Apple files):
 *  - a BIN image (raw 2352-byte sectors, Mode 1 and Mode 2 Form 1) reads
 *    back as the 2048-byte sectors it was made from, at any offset;
 *  - mc_block gives byte-exact reads from a device that refuses anything
 *    but whole sectors at sector offsets;
 *  - a compressed .dmg is recognised by its "koly" trailer;
 *  - install media made from the BIN image are byte-identical to media
 *    made from the plain image.
 * Exit status 0 when all pass.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/blockio.h"
#include "../core/media.h"

typedef struct { uint8_t *p; uint64_t n; int aligned_only; uint32_t sector; } mem;

static int mread(void *h, uint64_t off, void *buf, uint32_t len)
{
    mem *m = h;
    if (m->aligned_only && (off % m->sector || len % m->sector)) return -1;
    if (off + len > m->n) return -1;
    memcpy(buf, m->p + off, len);
    return 0;
}

static int mwrite(void *h, uint64_t off, const void *buf, uint32_t len)
{
    mem *m = h;
    if (off + len > m->n) return -1;
    memcpy(m->p + off, buf, len);
    return 0;
}

static const mc_io mem_io = { mread, mwrite, NULL };

static unsigned rnd_state = 12345;
static unsigned rnd(void) { rnd_state = rnd_state * 1103515245u + 12345u; return rnd_state >> 8; }

static int fails;
#define CHECK(c, what) do { if (!(c)) { printf("FAIL %s\n", what); fails++; } else printf("ok   %s\n", what); } while (0)

static void make_bin(const uint8_t *iso, uint64_t sectors, int mode, uint8_t *bin)
{
    static const uint8_t sync[12] = { 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0 };
    for (uint64_t s = 0; s < sectors; s++) {
        uint8_t *o = bin + s * 2352;
        memset(o, 0xee, 2352);              /* error-correction bytes: not data */
        memcpy(o, sync, 12);
        o[12] = 0; o[13] = 2; o[14] = (uint8_t)s; o[15] = (uint8_t)mode;   /* address, mode */
        if (mode == 1) memcpy(o + 16, iso + s * 2048, 2048);
        else { memset(o + 16, 0, 8); memcpy(o + 24, iso + s * 2048, 2048); }   /* subheader: Form 1 */
    }
}

int main(void)
{
    enum { SECTORS = 600 };
    uint64_t iso_n = (uint64_t)SECTORS * 2048;
    uint8_t *iso = malloc(iso_n), *bin = malloc((size_t)SECTORS * 2352), *got = malloc(1 << 20);
    for (uint64_t i = 0; i < iso_n; i++) iso[i] = (uint8_t)rnd();

    for (int mode = 1; mode <= 2; mode++) {
        make_bin(iso, SECTORS, mode, bin);
        mem m = { bin, (uint64_t)SECTORS * 2352, 0, 0 };
        mc_raw2352 r;
        char what[80];
        snprintf(what, sizeof what, "BIN Mode %d recognised, %d sectors of 2048", mode, SECTORS);
        CHECK(!mc_raw2352_detect(&mem_io, &m, m.n, &r) && mc_raw2352_size(&r) == iso_n, what);
        int same = 1;
        for (int t = 0; t < 300 && same; t++) {
            uint64_t off = rnd() % iso_n;
            uint32_t len = 1 + rnd() % 70000;
            if (off + len > iso_n) len = (uint32_t)(iso_n - off);
            same = !mc_raw2352_io.read(&r, off, got, len) && !memcmp(got, iso + off, len);
        }
        snprintf(what, sizeof what, "BIN Mode %d reads back the plain sectors at any offset", mode);
        CHECK(same, what);
    }
    mem plain = { iso, iso_n, 0, 0 };
    mc_raw2352 r;
    CHECK(mc_raw2352_detect(&mem_io, &plain, iso_n, &r) != 0, "a plain image is not taken for a BIN");

    /* a device that only reads whole 2048-byte sectors */
    mem dev = { iso, iso_n, 1, 2048 };
    mc_block b;
    CHECK(!mc_block_init(&b, &mem_io, &dev, 2048, iso_n, 64 * 1024), "mc_block set up");
    int same = 1;
    for (int t = 0; t < 400 && same; t++) {
        uint64_t off = rnd() % iso_n;
        uint32_t len = 1 + rnd() % 300000;
        if (off + len > iso_n) len = (uint32_t)(iso_n - off);
        same = !mc_block_io.read(&b, off, got, len) && !memcmp(got, iso + off, len);
    }
    CHECK(same, "mc_block: byte-exact reads from a sector-only device");
    CHECK(mc_block_io.read(&b, iso_n - 10, got, 20) != 0, "mc_block: no reads past the end");
    mc_block_free(&b);

    /* .dmg trailer */
    uint8_t dmg[4096];
    memset(dmg, 0, sizeof dmg);
    memcpy(dmg + sizeof dmg - 512, "koly", 4);
    mem dm = { dmg, sizeof dmg, 0, 0 };
    CHECK(mc_is_udif(&mem_io, &dm, sizeof dmg) && !mc_is_udif(&mem_io, &plain, iso_n), "compressed .dmg recognised");

    /* install media from the BIN and from the plain image are identical */
    enum { BASE = 4 << 20 };
    uint8_t *base = calloc(1, BASE), *out1 = calloc(1, BASE), *out2 = calloc(1, BASE);
    for (int i = 0; i < 1 << 20; i++) base[i] = (uint8_t)rnd();
    base[510] = 0x55; base[511] = 0xaa;
    uint8_t *e = base + 446 + 48;           /* partition 4: from 2 MiB, 2 MiB long */
    memset(e, 0, 16);
    e[4] = 0x83;
    uint32_t start = (2 << 20) / 512, count = (2 << 20) / 512;
    memcpy(e + 8, &start, 4);               /* little-endian hosts (x86, ARM) */
    memcpy(e + 12, &count, 4);
    make_bin(iso, SECTORS, 1, bin);
    mem mb = { base, BASE, 0, 0 }, mbin = { bin, (uint64_t)SECTORS * 2352, 0, 0 };
    mem o1 = { out1, BASE, 0, 0 }, o2 = { out2, BASE, 0, 0 };
    mc_raw2352_detect(&mem_io, &mbin, mbin.n, &r);
    mc_job j1, j2;
    static uint8_t buf[1 << 20];
    int ok = !mc_job_start(&j1, &mem_io, &mb, BASE, &plain, iso_n, &o1, 1) &&
             !mc_job_start(&j2, &mem_io, &mb, BASE, &r, mc_raw2352_size(&r), &o2, 1);
    j2.disc_io = &mc_raw2352_io;
    while (ok && j1.phase < MC_JOB_DONE) mc_job_step(&j1, buf, sizeof buf);
    while (ok && j2.phase < MC_JOB_DONE) mc_job_step(&j2, buf, sizeof buf);
    CHECK(ok && j1.phase == MC_JOB_DONE && j2.phase == MC_JOB_DONE && !memcmp(out1, out2, BASE) &&
          !memcmp(out1 + (2 << 20), iso, iso_n),
          "install media from a BIN image equal those from the plain image, and hold the disc");
    printf("%s\n", fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}
