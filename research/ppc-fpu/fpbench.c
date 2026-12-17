/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * fpbench: floating-point throughput kernels shaped like Mac OS 9 workloads.
 *
 *   xform   single-precision 4x4 vertex transform + perspective divide
 *           (QuickDraw 3D / RAVE / game engine inner loop: fmadds, fdivs)
 *   matmul  double-precision matrix multiply (fmadd chains)
 *   poly    polynomial evaluation with an FPSCR save/restore around each
 *           call, the pattern MathLib uses (mffs ... mtfsf)
 *   mixed   adds, compares and float-to-int conversions (fctiwz), as in
 *           physics and audio code
 *   copy    lfd/stfd block copy, the way BlockMoveData moves memory
 *
 * Prints million operations per second for each kernel. Results are summed
 * and printed so the compiler cannot remove the work, and so a run on a
 * modified emulator can be checked against a run on the original.
 *
 * Build: powerpc-linux-gnu-gcc -O2 -static -mcpu=7450 -o fpbench fpbench.c
 * Written for EncoreOS by Techniix.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef ENCOREOS_MAC
/* Mac OS 9 build (Retro68): Microseconds() clock, results also written
 * to the oracle VM's Results volume. */
extern void ExitToShell(void);
/* InterfaceLib's Microseconds (not declared by Multiversal). */
typedef struct { unsigned long hi, lo; } EncWide;
extern void Microseconds(EncWide *);
static FILE *out_file;

static double now(void)
{
    EncWide us;
    Microseconds(&us);
    return (us.hi * 4294967296.0 + us.lo) * 1e-6;
}
#else
static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}
#endif

static void report(const char *name, double ops, double secs, double check)
{
    printf("%-7s %8.1f Mops/s  (%.3f s)  check=%.17g\n", name, ops / secs / 1e6, secs, check);
#ifdef ENCOREOS_MAC
    if (out_file) {
        fprintf(out_file, "%-7s %8.1f Mops/s  (%.3f s)  check=%.17g\n",
                name, ops / secs / 1e6, secs, check);
    }
#endif
}

static float verts[4096][4];
static float outv[4096][4];

static void bench_xform(int reps)
{
    float m[16];
    double t0, sum = 0;
    int r, i, k;
    for (k = 0; k < 16; k++)
        m[k] = 0.25f + k * 0.125f;
    for (i = 0; i < 4096; i++)
        for (k = 0; k < 4; k++)
            verts[i][k] = (float)(i % 97) * 0.01f + k;
    t0 = now();
    for (r = 0; r < reps; r++) {
        for (i = 0; i < 4096; i++) {
            float x = verts[i][0], y = verts[i][1], z = verts[i][2], w = verts[i][3];
            float ox = m[0] * x + m[4] * y + m[8] * z + m[12] * w;
            float oy = m[1] * x + m[5] * y + m[9] * z + m[13] * w;
            float oz = m[2] * x + m[6] * y + m[10] * z + m[14] * w;
            float ow = m[3] * x + m[7] * y + m[11] * z + m[15] * w;
            float inv = 1.0f / ow;
            outv[i][0] = ox * inv;
            outv[i][1] = oy * inv;
            outv[i][2] = oz * inv;
        }
        m[12] += 1e-3f;
    }
    for (i = 0; i < 4096; i++)
        sum += outv[i][0] + outv[i][1] + outv[i][2];
    /* 16 mul + 12 add (fused into fmadds) + 1 div + 3 mul per vertex */
    report("xform", (double)reps * 4096 * 32, now() - t0, sum);
}

static double ma[64][64], mb[64][64], mc[64][64];

static void bench_matmul(int reps)
{
    double t0, sum = 0;
    int r, i, j, k;
    for (i = 0; i < 64; i++)
        for (j = 0; j < 64; j++) {
            ma[i][j] = (i + 1) * 0.5 + j * 1e-3;
            mb[i][j] = (j + 1) * 0.25 - i * 1e-3;
        }
    t0 = now();
    for (r = 0; r < reps; r++)
        for (i = 0; i < 64; i++)
            for (j = 0; j < 64; j++) {
                double acc = 0;
                for (k = 0; k < 64; k++)
                    acc += ma[i][k] * mb[k][j];
                mc[i][j] = acc;
            }
    for (i = 0; i < 64; i++)
        sum += mc[i][i];
    report("matmul", (double)reps * 64 * 64 * 64 * 2, now() - t0, sum);
}

static inline double get_fpscr(void)
{
    double f;
    __asm__ volatile("mffs %0" : "=f"(f));
    return f;
}

static inline void put_fpscr(double f)
{
    __asm__ volatile("mtfsf 0xff,%0" :: "f"(f));
}

static double __attribute__((noinline)) mathlib_like(double x)
{
    /* save the caller's FPSCR, force round-to-nearest, work, restore */
    double saved = get_fpscr();
    double r;
    __asm__ volatile("mtfsfi 7,0");
    r = ((((((x * 1.6059043836821613e-10 - 2.5052108385441720e-08) * x
         + 2.7557319223985893e-06) * x - 1.9841269841269841e-04) * x
         + 8.3333333333333333e-03) * x - 1.6666666666666666e-01) * x + 1.0);
    put_fpscr(saved);
    return r;
}

static void bench_poly(int reps)
{
    double t0, sum = 0, x = 0.001;
    int r;
    t0 = now();
    for (r = 0; r < reps; r++) {
        sum += mathlib_like(x);
        x += 1e-7;
    }
    report("poly", (double)reps * 13, now() - t0, sum);
}

static void bench_mixed(int reps)
{
    double t0, pos = 0, vel = 1.5, acc = -0.01, check = 0;
    long hits = 0;
    int r;
    t0 = now();
    for (r = 0; r < reps; r++) {
        vel += acc;
        pos += vel;
        if (pos < 0) {
            pos = -pos;
            vel = -vel * 0.9;
        }
        hits += (int)(pos * 16.0);
    }
    check = pos + hits;
    report("mixed", (double)reps * 6, now() - t0, check);
}

static double src[8192], dst[8192];

static void bench_copy(int reps)
{
    double t0, sum = 0;
    int r, i;
    for (i = 0; i < 8192; i++)
        src[i] = i;
    t0 = now();
    for (r = 0; r < reps; r++) {
        double *s = src, *d = dst;
        for (i = 0; i < 8192; i += 4) {
            double a = s[i], b = s[i + 1], c = s[i + 2], e = s[i + 3];
            d[i] = a; d[i + 1] = b; d[i + 2] = c; d[i + 3] = e;
        }
        __asm__ volatile("" ::: "memory");
    }
    for (i = 0; i < 8192; i += 1024)
        sum += dst[i];
    report("copy", (double)reps * 8192 * 2, now() - t0, sum);
}

#ifdef ENCOREOS_MAC
/* Apple MathLib from the System Folder: the most "real OS 9" FP load. */
extern double sin(double), cos(double);

static void bench_mathlib(int reps)
{
    double t0, sum = 0, x = 0.001;
    int r;
    t0 = now();
    for (r = 0; r < reps; r++) {
        sum += sin(x) + cos(x);
        x += 1e-4;
    }
    report("mathlib", (double)reps * 2, now() - t0, sum);
}
#endif

int main(int argc, char **argv)
{
#ifdef ENCOREOS_MAC
    double scale = 1.0;
    out_file = fopen("Results:fpbench.out", "w");
    bench_mathlib(200000);
#else
    double scale = argc > 1 ? atof(argv[1]) : 1.0;
#endif
    bench_xform((int)(400 * scale));
    bench_matmul((int)(40 * scale));
    bench_poly((int)(2000000 * scale));
    bench_mixed((int)(5000000 * scale));
    bench_copy((int)(400 * scale));
#ifdef ENCOREOS_MAC
    if (out_file) {
        fclose(out_file);
        out_file = fopen("Results:fpbench.done", "w");
        if (out_file) {
            fputs("done\n", out_file);     /* the oracle ignores empty files */
            fclose(out_file);
        }
    }
    ExitToShell();   /* quit so the EncoreOS Launcher moves on */
#endif
    return 0;
}
