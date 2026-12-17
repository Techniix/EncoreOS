/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * vfpdiff: bit-exact differential test for AltiVec floating point.
 * Lanes are random 32-bit patterns biased to edge cases (signed zeros,
 * denormals, near overflow/underflow, infinities, qNaN/sNaN), run in both
 * Java (VSCR[NJ] = 0) and non-Java (NJ = 1) mode. Prints one checksum per
 * instruction; with --bench it times vmaddfp/vaddfp throughput instead.
 *
 * Build: powerpc-linux-gnu-gcc -O2 -static -mcpu=7450 -maltivec -mabi=altivec
 * Written for EncoreOS by Techniix.
 */
#include <altivec.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef union { vector float v; uint32_t u[4]; } vu;

static uint64_t st = 0x2545F4914F6CDD1Dull;
static uint64_t rng(void)
{
    uint64_t z = (st += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static const uint32_t specials[] = {
    0x00000000, 0x80000000, 0x3f800000, 0xbf800000, 0x00000001, 0x807fffff,
    0x00800000, 0x00ffffff, 0x7f7fffff, 0xff7fffff, 0x7f800000, 0xff800000,
    0x7fc00000, 0xffc00000, 0x7fc01234, 0x7f800001, 0xff812345, 0x3f000000,
    0x01000000, 0x00800001, 0x7f000000, 0x3effffff,
};

static uint32_t lane(void)
{
    uint64_t r = rng();
    switch (r & 7) {
    case 0: case 1:
        return specials[(r >> 8) % (sizeof(specials) / 4)];
    case 2:     /* tiny */
        return (uint32_t)((r >> 16) & 0x807fffff) | (uint32_t)(((r >> 40) % 24) << 23);
    case 3:     /* near 1 */
        return 0x3f800000 ^ (uint32_t)((r >> 16) & 0x800fffff);
    case 4:     /* huge */
        return (uint32_t)((r >> 16) & 0x807fffff) | (uint32_t)((0xfe - (r >> 40) % 24) << 23);
    default:
        return (uint32_t)(r >> 16);
    }
}

static vector float vec(void)
{
    vu x;
    for (int i = 0; i < 4; i++)
        x.u[i] = lane();
    return x.v;
}

static uint64_t fold(uint64_t h, uint32_t v)
{
    h ^= v;
    h *= 0x100000001B3ull;
    return h ^ (h >> 29);
}

static void set_nj(int nj)
{
    vector unsigned short v = (vector unsigned short){0, 0, 0, 0, 0, 0, nj ? 1 : 0, 0};
    vec_mtvscr(v);
}

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static int bench(void)
{
    static vector float buf[1024];
    vector float m0 = {1.0f, 0.5f, 0.25f, 0.125f}, m1 = {0.3f, 0.2f, 0.1f, 0.05f};
    vector float acc = {0, 0, 0, 0};
    const vector float half = {0.5f, 0.5f, 0.5f, 0.5f};
    double t0;
    vu out;
    int r, i;
    set_nj(0);
    for (i = 0; i < 1024; i++)
        buf[i] = (vector float){i * 0.001f, i * 0.002f, 1.0f + i, 2.0f};
    t0 = now();
    for (r = 0; r < 2000; r++) {
        for (i = 0; i < 1024; i++) {
            vector float v = vec_madd(buf[i], m0, m1);
            acc = vec_add(vec_madd(acc, half, v), m1);
        }
    }
    out.v = acc;
    printf("vbench  %8.1f Mflops (4 lanes x 2 madd + add per element)  check=%08x\n",
           2000.0 * 1024 * 4 * 5 / (now() - t0) / 1e6, out.u[0]);
    return 0;
}

int main(int argc, char **argv)
{
    long cases = argc > 1 ? atol(argv[1]) : 100000;
    static const char *const names[] = {
        "vaddfp", "vsubfp", "vmaddfp", "vnmsubfp", "vmaxfp", "vminfp", "vperm",
    };
    uint64_t h[7];
    uint64_t total = 0xCBF29CE484222325ull;
    if (argc > 2 && !strcmp(argv[2], "--bench"))
        return bench();
    for (int k = 0; k < 7; k++)
        h[k] = 0xCBF29CE484222325ull;
    for (long n = 0; n < cases; n++) {
        vector float a = vec(), b = vec(), c = vec();
        for (int nj = 0; nj < 2; nj++) {
            vu r[7];
            set_nj(nj);
            r[0].v = vec_add(a, b);
            r[1].v = vec_sub(a, b);
            r[2].v = vec_madd(a, c, b);
            r[3].v = vec_nmsub(a, c, b);
            r[4].v = vec_max(a, b);
            r[5].v = vec_min(a, b);
            r[6].v = (vector float)vec_perm((vector unsigned char)a,
                                            (vector unsigned char)b,
                                            (vector unsigned char)c);
            for (int k = 0; k < 7; k++)
                for (int i = 0; i < 4; i++)
                    h[k] = fold(h[k], r[k].u[i]);
        }
    }
    set_nj(0);
    for (int k = 0; k < 7; k++) {
        printf("%-9s %016llx\n", names[k], (unsigned long long)h[k]);
        total = fold(total, (uint32_t)h[k]);
    }
    printf("TOTAL     %016llx  (%ld cases x 2 modes)\n", (unsigned long long)total, cases);
    return 0;
}
