/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * vintdiff: bit-exact differential test (and throughput) for the AltiVec
 * instructions vfpdiff does not cover: sums of products, sums across,
 * packs, multiplies, saturating arithmetic, shifts, conversions, float
 * estimates and compares. Every result, VSCR[SAT] and, for the record
 * forms, CR6 go into one checksum per instruction. Operands are random
 * bytes mixed with the values where saturation happens (0, 1, 7F, 80, FF
 * runs) and float edge cases. --bench prints millions a second instead.
 *
 * Build: powerpc-linux-gnu-gcc -O2 -static -mcpu=7450 -maltivec -mabi=altivec
 * Run:   qemu-ppc -cpu 7450 ./vintdiff [cases] | --bench | --estimates
 * --estimates holds vrefp, vrsqrtefp, vexptefp and vlogefp to the accuracy
 * the architecture asks for.
 *
 * Written for EncoreOS by Techniix. No Apple code or data.
 */
#include <altivec.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef vector unsigned int V;
typedef union { V v; uint32_t u[4]; uint8_t b[16]; } U;

static uint64_t st = 0x2545F4914F6CDD1Dull;
static uint64_t rng(void)
{
    uint64_t z = (st += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static V vec(void)
{
    static const uint8_t edge[] = { 0, 1, 0x7F, 0x80, 0xFF, 0xFE, 0x81 };
    static const uint32_t fl[] = {
        0, 0x80000000, 0x3f800000, 0xbf800000, 1, 0x807fffff, 0x00800000, 0x7f7fffff, 0xff7fffff,
        0x7f800000, 0xff800000, 0x7fc00000, 0x7f800001, 0x4f000000, 0xcf000000, 0x4effffff,
        0x4f7fffff, 0x4f800000, 0x3f000000, 0x3effffff, 0xbf000000, 0x4b000001, 0x47000000,
    };
    U x;
    uint64_t r = rng();
    for (int i = 0; i < 16; i += 8) {
        uint64_t q = rng();
        memcpy(x.b + i, &q, 8);
    }
    switch (r & 3) {
    case 0:                                             /* saturating corners */
        for (int i = 0; i < 16; i++) if (rng() & 3) x.b[i] = edge[rng() % sizeof edge];
        break;
    case 1:                                             /* floats */
        for (int i = 0; i < 4; i++)
            x.u[i] = rng() & 1 ? fl[rng() % (sizeof fl / 4)]
                               : (uint32_t)(rng() & 0x807fffff) | (uint32_t)(100 + rng() % 64) << 23;
        break;
    }
    return x.v;
}

#define A3(n) static V f_##n(V a, V b, V c) { V r; __asm__ volatile(#n " %0,%1,%2,%3" : "=v"(r) : "v"(a), "v"(b), "v"(c)); return r; }
#define A2(n) static V f_##n(V a, V b, V c) { V r; (void)c; __asm__ volatile(#n " %0,%1,%2" : "=v"(r) : "v"(a), "v"(b)); return r; }
#define A1(n) static V f_##n(V a, V b, V c) { V r; (void)b; (void)c; __asm__ volatile(#n " %0,%1" : "=v"(r) : "v"(a)); return r; }
#define AI(n, m, i) static V f_##m(V a, V b, V c) { V r; (void)b; (void)c; __asm__ volatile(#n " %0,%1," #i : "=v"(r) : "v"(a)); return r; }
#define AC(n, m) static V f_##m(V a, V b, V c) { V r; uint32_t cr; (void)c; \
    __asm__ volatile(#n ". %0,%2,%3\n\tmfcr %1" : "=v"(r), "=r"(cr) : "v"(a), "v"(b) : "cr6"); \
    return vec_xor(r, (V){ cr & 0xF0, 0, 0, 0 }); }

A3(vmsumubm) A3(vmsummbm) A3(vmsumuhm) A3(vmsumshm) A3(vmsumuhs) A3(vmsumshs)
A3(vmladduhm) A3(vmhaddshs) A3(vmhraddshs) A3(vperm) A3(vsel)
A2(vsum4ubs) A2(vsum4sbs) A2(vsum4shs) A2(vsum2sws) A2(vsumsws)
A2(vaddubs) A2(vaddsbs) A2(vadduhs) A2(vaddshs) A2(vadduws) A2(vaddsws)
A2(vsububs) A2(vsubsbs) A2(vsubuhs) A2(vsubshs) A2(vsubuws) A2(vsubsws)
A2(vaddcuw) A2(vsubcuw)
A2(vpkuhum) A2(vpkuwum) A2(vpkuhus) A2(vpkuwus) A2(vpkshus) A2(vpkswus) A2(vpkshss) A2(vpkswss) A2(vpkpx)
A1(vupkhsb) A1(vupklsb) A1(vupkhsh) A1(vupklsh) A1(vupkhpx) A1(vupklpx)
A2(vmrghb) A2(vmrglb) A2(vmrghh) A2(vmrglh) A2(vmrghw) A2(vmrglw)
A2(vmuloub) A2(vmulouh) A2(vmulosb) A2(vmulosh) A2(vmuleub) A2(vmuleuh) A2(vmulesb) A2(vmulesh)
A2(vavgub) A2(vavgsb) A2(vavguh) A2(vavgsh) A2(vavguw) A2(vavgsw)
A2(vmaxub) A2(vmaxsh) A2(vminuw) A2(vminsb)
A2(vrlb) A2(vrlh) A2(vrlw) A2(vslb) A2(vslh) A2(vslw) A2(vsrb) A2(vsrh) A2(vsrw) A2(vsrab) A2(vsrah) A2(vsraw)
A2(vslo) A2(vsro)
AI(vctsxs, vctsxs0, 0) AI(vctsxs, vctsxs16, 16) AI(vctuxs, vctuxs0, 0) AI(vctuxs, vctuxs8, 8)
AI(vcfsx, vcfsx0, 0) AI(vcfsx, vcfsx15, 15) AI(vcfux, vcfux0, 0) AI(vcfux, vcfux31, 31)
A1(vrfin) A1(vrfiz) A1(vrfip) A1(vrfim) A1(vrefp) A1(vrsqrtefp) A1(vexptefp) A1(vlogefp)
AC(vcmpequb, vcmpequb) AC(vcmpgtsh, vcmpgtsh) AC(vcmpgtuw, vcmpgtuw)
AC(vcmpeqfp, vcmpeqfp) AC(vcmpgefp, vcmpgefp) AC(vcmpgtfp, vcmpgtfp) AC(vcmpbfp, vcmpbfp)

/* vsl and vsr are defined only when every byte has the same shift count */
static V f_vsl(V a, V b, V c) { V r; (void)c; b = (V)vec_splat((vector unsigned char)b, 15);
    __asm__ volatile("vsl %0,%1,%2" : "=v"(r) : "v"(a), "v"(b)); return r; }
static V f_vsr(V a, V b, V c) { V r; (void)c; b = (V)vec_splat((vector unsigned char)b, 15);
    __asm__ volatile("vsr %0,%1,%2" : "=v"(r) : "v"(a), "v"(b)); return r; }

#define O(n) { #n, f_##n }
static const struct { const char *name; V (*fn)(V, V, V); } ops[] = {
    O(vmsumubm), O(vmsummbm), O(vmsumuhm), O(vmsumshm), O(vmsumuhs), O(vmsumshs),
    O(vmladduhm), O(vmhaddshs), O(vmhraddshs), O(vperm), O(vsel),
    O(vsum4ubs), O(vsum4sbs), O(vsum4shs), O(vsum2sws), O(vsumsws),
    O(vaddubs), O(vaddsbs), O(vadduhs), O(vaddshs), O(vadduws), O(vaddsws),
    O(vsububs), O(vsubsbs), O(vsubuhs), O(vsubshs), O(vsubuws), O(vsubsws), O(vaddcuw), O(vsubcuw),
    O(vpkuhum), O(vpkuwum), O(vpkuhus), O(vpkuwus), O(vpkshus), O(vpkswus), O(vpkshss), O(vpkswss), O(vpkpx),
    O(vupkhsb), O(vupklsb), O(vupkhsh), O(vupklsh), O(vupkhpx), O(vupklpx),
    O(vmrghb), O(vmrglb), O(vmrghh), O(vmrglh), O(vmrghw), O(vmrglw),
    O(vmuloub), O(vmulouh), O(vmulosb), O(vmulosh), O(vmuleub), O(vmuleuh), O(vmulesb), O(vmulesh),
    O(vavgub), O(vavgsb), O(vavguh), O(vavgsh), O(vavguw), O(vavgsw), O(vmaxub), O(vmaxsh), O(vminuw), O(vminsb),
    O(vrlb), O(vrlh), O(vrlw), O(vslb), O(vslh), O(vslw), O(vsrb), O(vsrh), O(vsrw), O(vsrab), O(vsrah), O(vsraw),
    O(vsl), O(vsr), O(vslo), O(vsro),
    O(vctsxs0), O(vctsxs16), O(vctuxs0), O(vctuxs8), O(vcfsx0), O(vcfsx15), O(vcfux0), O(vcfux31),
    O(vrfin), O(vrfiz), O(vrfip), O(vrfim), O(vrefp), O(vrsqrtefp), O(vexptefp), O(vlogefp),
    O(vcmpequb), O(vcmpgtsh), O(vcmpgtuw), O(vcmpeqfp), O(vcmpgefp), O(vcmpgtfp), O(vcmpbfp),
};
#define NOPS (sizeof ops / sizeof ops[0])

static void set_vscr(uint32_t v) { U x = { .u = { 0, 0, 0, v } }; __asm__ volatile("mtvscr %0" :: "v"(x.v)); }
static uint32_t vscr(void) { U x; __asm__ volatile("mfvscr %0" : "=v"(x.v)); return x.u[3]; }

/* vrefp and vrsqrtefp within one part in 4096, vexptefp within 1/16 and
 * exact for whole numbers, vlogefp within 1/32 and exact for powers of 2 */
static int estimates(void)
{
    long bad = 0, n;
    for (n = 0; n < 400000; n++) {
        U in, r;
        union { uint32_t u; float f; } x, y;
        double want, got;
        float e;
        x.u = (uint32_t)(rng() & 0x7fffff) | (uint32_t)(3 + rng() % 249) << 23;
        for (int i = 0; i < 4; i++) in.u[i] = x.u;
        r.v = f_vrefp(in.v, in.v, in.v); y.u = r.u[0];
        if (__builtin_fabs((double)y.f * x.f - 1) > 1.0 / 4096) bad++, printf("vrefp %g -> %g\n", x.f, y.f);
        r.v = f_vrsqrtefp(in.v, in.v, in.v); y.u = r.u[0];
        if (__builtin_fabs((double)y.f * y.f * x.f - 1) > 2.0 / 4096) bad++, printf("vrsqrtefp %g -> %g\n", x.f, y.f);
        e = (float)((long)(rng() % 252000) - 126000) / 1000.f;
        if (n & 1) e = (float)(int)e;
        y.f = e;
        for (int i = 0; i < 4; i++) in.u[i] = y.u;
        r.v = f_vexptefp(in.v, in.v, in.v); y.u = r.u[0];
        want = __builtin_exp2(e); got = y.f;
        if (n & 1 ? got != want : __builtin_fabs(got / want - 1) > 1.0 / 16)
            if (bad++ < 12) printf("vexptefp %g -> %g, not %g\n", e, got, want);
        if (n & 1) x.u &= 0x7f800000;
        for (int i = 0; i < 4; i++) in.u[i] = x.u;
        r.v = f_vlogefp(in.v, in.v, in.v); y.u = r.u[0];
        want = __builtin_log2(x.f);
        if (n & 1 ? y.f != want : __builtin_fabs(y.f - want) > 1.0 / 32)
            if (bad++ < 12) printf("vlogefp %g -> %g, not %g\n", x.f, y.f, want);
    }
    printf("estimates: %ld wrong of %ld\n", bad, 4 * n);
    return bad != 0;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--estimates")) return estimates();
    if (argc > 1 && !strcmp(argv[1], "--bench")) {
        U a, b, c;
        for (int i = 0; i < 16; i++) a.b[i] = (uint8_t)(i * 7 + 3), b.b[i] = (uint8_t)(i * 5), c.b[i] = (uint8_t)i;
        for (unsigned i = 0; i < NOPS; i++) {
            struct timespec t0, t1;
            U x = a;
            long n = 3000000;
            if (!strncmp(ops[i].name, "vct", 3) || !strncmp(ops[i].name, "vr", 2) || strstr(ops[i].name, "fp"))
                x.v = (V)(vector float){ 1.5f, -20.25f, 300.f, 0.125f };
            clock_gettime(CLOCK_MONOTONIC, &t0);
            for (long k = 0; k < n; k++) ops[i].fn(x.v, b.v, c.v);
            clock_gettime(CLOCK_MONOTONIC, &t1);
            printf("%-10s %7.1f\n", ops[i].name,
                   n / 1e6 / ((double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) / 1e9));
        }
        return 0;
    }
    long cases = argc > 1 ? atol(argv[1]) : 200000;
    uint64_t total = 0;
    static uint64_t h[NOPS];
    for (long n = 0; n < cases; n++) {
        V a = vec(), b = vec(), c = vec();
        for (unsigned i = 0; i < NOPS; i++) {
            U r;
            set_vscr(n & 1 ? 0x10000 : 0);              /* non-Java mode, too */
            r.v = ops[i].fn(a, b, c);
            for (int k = 0; k < 4; k++) h[i] = (h[i] ^ r.u[k]) * 0x100000001B3ull, h[i] ^= h[i] >> 29;
            h[i] = (h[i] ^ vscr()) * 0x100000001B3ull;
        }
    }
    for (unsigned i = 0; i < NOPS; i++) {
        printf("%-10s %016llx\n", ops[i].name, (unsigned long long)h[i]);
        total = (total ^ h[i]) * 0x100000001B3ull;
    }
    printf("TOTAL      %016llx (%ld cases)\n", (unsigned long long)total, cases);
    return 0;
}
