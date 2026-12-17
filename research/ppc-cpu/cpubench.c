/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * cpubench: control-flow kernels shaped like Mac OS 9 code, to measure
 * the cost of calls and returns under translation.
 *
 *   loop     integer loop, no calls (baseline)
 *   call     direct calls to a small function in the same fragment (bl/blr)
 *   indirect calls through a function pointer, which CFM code compiles to
 *            a transition-vector call (lwz/mtctr/bctrl, then blr)
 *   xfrag    calls into another fragment (MathLib fabs/copysign) through
 *            CFM's cross-fragment glue
 *   toolbox  TickCount() from InterfaceLib, a typical Toolbox call
 *   switch   a dense switch statement (jump table: mtctr/bctr)
 *   recurse  recursive Fibonacci (deep call/return nesting)
 *
 * Mac OS 9 build only (Retro68): Microseconds timing, results to the
 * oracle VM's Results volume. Written for EncoreOS by Techniix.
 */
#include <stdio.h>
#include <stdlib.h>

#ifdef __linux__
/* Linux user-mode build (qemu-ppc): same kernels, host clock; "xfrag"
 * calls libm through the PLT and "toolbox" a libc function instead. */
#include <math.h>
#include <time.h>
static FILE *out_file;
static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}
static unsigned long TickCount(void)
{
    return (unsigned long)labs(rand());
}
#else
typedef struct { unsigned long hi, lo; } EncWide;
extern void Microseconds(EncWide *);
extern void ExitToShell(void);
extern unsigned long TickCount(void);
extern double fabs(double), copysign(double, double);

static FILE *out_file;

static double now(void)
{
    EncWide us;
    Microseconds(&us);
    return (us.hi * 4294967296.0 + us.lo) * 1e-6;
}
#endif

static void report(const char *name, double ops, double secs, unsigned long check)
{
    printf("%-8s %8.2f Mops/s  (%.3f s)  check=%lu\n", name, ops / secs / 1e6, secs, check);
    if (out_file) {
        fprintf(out_file, "%-8s %8.2f Mops/s  (%.3f s)  check=%lu\n",
                name, ops / secs / 1e6, secs, check);
    }
}

static unsigned long __attribute__((noinline)) leaf(unsigned long x)
{
    return x * 3 + 1;
}

static unsigned long __attribute__((noinline)) leaf2(unsigned long x)
{
    return (x >> 1) ^ 0x5bd1e995;
}

typedef unsigned long (*fn_t)(unsigned long);
static volatile fn_t table[2] = { leaf, leaf2 };

static unsigned long __attribute__((noinline)) fib(unsigned long n)
{
    return n < 2 ? n : fib(n - 1) + fib(n - 2);
}

static unsigned long __attribute__((noinline)) dispatch(unsigned long op, unsigned long x)
{
    switch (op & 15) {
    case 0: return x + 1;
    case 1: return x ^ 0x55;
    case 2: return x * 5;
    case 3: return x - 7;
    case 4: return x << 1;
    case 5: return x >> 1;
    case 6: return x | 0x100;
    case 7: return x & 0xfff0ffff;
    case 8: return x + 13;
    case 9: return ~x;
    case 10: return x * 9;
    case 11: return x ^ (x >> 3);
    case 12: return x + op;
    case 13: return x - op;
    case 14: return x * op;
    default: return x;
    }
}

int main(void)
{
    double t0;
    unsigned long i, acc;
    const unsigned long n = 20000000;

#ifndef __linux__
    out_file = fopen("Results:cpubench.out", "w");
#endif

    acc = 1;
    t0 = now();
    for (i = 0; i < n; i++) {
        acc = acc * 3 + 1;
        acc ^= i;
    }
    report("loop", n, now() - t0, acc);

    acc = 1;
    t0 = now();
    for (i = 0; i < n; i++) {
        acc = leaf(acc) ^ i;
    }
    report("call", n, now() - t0, acc);

    acc = 1;
    t0 = now();
    for (i = 0; i < n; i++) {
        acc = table[i & 1](acc) ^ i;
    }
    report("indirect", n, now() - t0, acc);

    {
        double d = 1.0;
        t0 = now();
        for (i = 0; i < n / 4; i++) {
            d = copysign(fabs(d) + 1.0, -d);
        }
        report("xfrag", n / 2, now() - t0, (unsigned long)fabs(d));
    }

    acc = 0;
    t0 = now();
    for (i = 0; i < n / 4; i++) {
        acc += TickCount() & 1;
    }
    report("toolbox", n / 4, now() - t0, acc > n ? 1 : 0);

    acc = 1;
    t0 = now();
    for (i = 0; i < n; i++) {
        acc = dispatch(i * 7, acc);
    }
    report("switch", n, now() - t0, acc);

    t0 = now();
    acc = fib(25);
    /* fib(25) makes 242785 calls */
    report("recurse", 242785.0 * 4, (now() - t0) * 4, acc);

    if (out_file) {
        fclose(out_file);
        out_file = fopen("Results:cpubench.done", "w");
        if (out_file) {
            fputs("done\n", out_file);
            fclose(out_file);
        }
    }
#ifndef __linux__
    ExitToShell();   /* quit so the EncoreOS Launcher moves on */
#endif
    return 0;
}
