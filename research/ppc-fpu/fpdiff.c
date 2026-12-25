/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * fpdiff: bit-exact differential test for a PowerPC FPU implementation.
 *
 * Runs every scalar FP instruction a Mac OS 9 program can use over a
 * deterministic stream of operands (random bit patterns biased towards
 * the edge cases where host and PowerPC floating point disagree: signed
 * zeros, denormals, values near the single and double overflow and
 * underflow thresholds, infinities, quiet and signalling NaNs with
 * payloads, single-representable doubles and doubles that are not).
 *
 * For every operation it records the result bits and the whole FPSCR
 * (via mffs) and folds them into a per-instruction checksum. Each case is
 * run with FPSCR in several states: all clear, sticky XX already set, each
 * rounding mode, and NI (non-IEEE) mode. Running the same binary on two
 * emulator builds and comparing the output shows any divergence, down to
 * one bit of FPSCR; --dump prints every case so a divergence can be
 * located.
 *
 * Build: powerpc-linux-gnu-gcc -O2 -static -mcpu=7450 -o fpdiff fpdiff.c
 * Run:   qemu-ppc -cpu 7450 ./fpdiff [cases] [--dump]
 *
 * Written for EncoreOS by Techniix. No Apple code or data.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef union { double d; uint64_t u; } du;

static uint64_t rng_state = 0x9E3779B97F4A7C15ull;
static uint64_t rng(void)
{
    /* splitmix64: deterministic across hosts */
    uint64_t z = (rng_state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static const uint64_t specials[] = {
    0x0000000000000000ull, 0x8000000000000000ull,       /* +-0 */
    0x3FF0000000000000ull, 0xBFF0000000000000ull,       /* +-1 */
    0x0000000000000001ull, 0x800FFFFFFFFFFFFFull,       /* denormals */
    0x0010000000000000ull, 0x001FFFFFFFFFFFFFull,       /* min normal */
    0x7FEFFFFFFFFFFFFFull, 0xFFEFFFFFFFFFFFFFull,       /* max double */
    0x7FF0000000000000ull, 0xFFF0000000000000ull,       /* +-inf */
    0x7FF8000000000000ull, 0xFFF8000000000000ull,       /* qNaN */
    0x7FF8000000001234ull, 0xFFFC00000000ABCDull,       /* qNaN payloads */
    0x7FF0000000000001ull, 0xFFF4000000005678ull,       /* sNaN */
    0x47EFFFFFE0000000ull, 0x47EFFFFFF0000000ull,       /* FLT_MAX, just above */
    0x3810000000000000ull, 0x380FFFFFFFFFFFFFull,       /* FLT_MIN, just below */
    0x36A0000000000000ull, 0x3690000000000000ull,       /* single denormal range */
    0x41DFFFFFFFC00000ull, 0x41E0000000000000ull,       /* INT_MAX, 2^31 */
    0xC1E0000000000000ull, 0xC1E0000000200000ull,       /* INT_MIN, below */
    0x3FE0000000000000ull, 0x3FF8000000000000ull,       /* 0.5, 1.5 (ties) */
    0x4330000000000000ull, 0x3CA0000000000000ull,       /* 2^52, 2^-53 */
};
#define NSPECIAL (sizeof(specials) / sizeof(specials[0]))

static double operand(void)
{
    du v;
    uint64_t r = rng();
    switch (r & 7) {
    case 0: case 1:
        v.u = specials[(r >> 8) % NSPECIAL];
        break;
    case 2: {                       /* a single-representable value */
        union { float f; uint32_t u; } s;
        s.u = (uint32_t)(r >> 16);
        v.d = s.f;
        break;
    }
    case 3:                         /* near 1.0: cancellation, ties */
        v.u = 0x3FF0000000000000ull ^ ((r >> 12) & 0x80000000000FFFFFull);
        break;
    case 4:                         /* tiny: underflow paths */
        v.u = ((r >> 12) & 0x800FFFFFFFFFFFFFull) | ((uint64_t)((r >> 3) % 80) << 52);
        break;
    case 5:                         /* huge: overflow paths */
        v.u = ((r >> 12) & 0x800FFFFFFFFFFFFFull) | ((uint64_t)(0x7FE - (r >> 3) % 80) << 52);
        break;
    default:                        /* any bit pattern */
        v.u = rng();
        break;
    }
    return v.d;
}

static inline uint64_t mffs(void)
{
    du v;
    __asm__ volatile("mffs %0" : "=f"(v.d));
    return v.u;
}

static inline void set_fpscr(uint32_t value)
{
    du v;
    v.u = value;
    __asm__ volatile("mtfsf 0xff,%0" :: "f"(v.d));
}

#define OP3(name, insn) \
    static double name(double a, double b, double c) \
    { double t; __asm__ volatile(insn " %0,%1,%2,%3" : "=f"(t) : "f"(a), "f"(c), "f"(b)); return t; }
#define OP2(name, insn) \
    static double name(double a, double b, double c) \
    { double t; (void)c; __asm__ volatile(insn " %0,%1,%2" : "=f"(t) : "f"(a), "f"(b)); return t; }
#define OP1(name, insn) \
    static double name(double a, double b, double c) \
    { double t; (void)b; (void)c; __asm__ volatile(insn " %0,%1" : "=f"(t) : "f"(a)); return t; }

OP2(op_fadd, "fadd")     OP2(op_fadds, "fadds")
OP2(op_fsub, "fsub")     OP2(op_fsubs, "fsubs")
OP2(op_fmul, "fmul")     OP2(op_fmuls, "fmuls")
OP2(op_fdiv, "fdiv")     OP2(op_fdivs, "fdivs")
OP3(op_fmadd, "fmadd")   OP3(op_fmadds, "fmadds")
OP3(op_fmsub, "fmsub")   OP3(op_fmsubs, "fmsubs")
OP3(op_fnmadd, "fnmadd") OP3(op_fnmadds, "fnmadds")
OP3(op_fnmsub, "fnmsub") OP3(op_fnmsubs, "fnmsubs")
OP3(op_fsel, "fsel")
OP1(op_frsp, "frsp")     OP1(op_fctiw, "fctiw")   OP1(op_fctiwz, "fctiwz")
OP1(op_fres, "fres")     OP1(op_frsqrte, "frsqrte")
OP1(op_fneg, "fneg")     OP1(op_fabs, "fabs")     OP1(op_fnabs, "fnabs")

static double op_fcmpu(double a, double b, double c)
{
    uint32_t cr;
    du r;
    (void)c;
    __asm__ volatile("fcmpu 6,%1,%2\n\tmfcr %0" : "=r"(cr) : "f"(a), "f"(b) : "cr6");
    r.u = cr & 0xF0;
    return r.d;
}

static double op_fcmpo(double a, double b, double c)
{
    uint32_t cr;
    du r;
    (void)c;
    __asm__ volatile("fcmpo 6,%1,%2\n\tmfcr %0" : "=r"(cr) : "f"(a), "f"(b) : "cr6");
    r.u = cr & 0xF0;
    return r.d;
}

/* Record form: CR1 receives FX FEX VX OX. */
static double op_fadd_rc(double a, double b, double c)
{
    double t;
    uint32_t cr;
    du r;
    (void)c;
    __asm__ volatile("fadd. %0,%2,%3\n\tmfcr %1" : "=f"(t), "=r"(cr) : "f"(a), "f"(b) : "cr1");
    r.d = t;
    return (du){ .u = r.u ^ ((uint64_t)(cr & 0x0F000000) << 8) }.d;
}

/* lfs of an arbitrary 32-bit pattern (all classes, incl. sNaN and
 * denormals): the single->double conversion must be bit-exact. */
static double op_lfs(double a, double b, double c)
{
    du in, r;
    volatile uint32_t mem;
    (void)c;
    in.d = a;
    mem = (uint32_t)(in.u ^ (in.u >> 32));
    if ((in.u & 3) == 0) {
        du bb;
        bb.d = b;
        mem = (uint32_t)(bb.u >> 32);   /* a float-looking pattern */
    }
    __asm__ volatile("lfs %0,0(%1)" : "=f"(r.d) : "b"(&mem) : "memory");
    return r.d;
}

/* stfs of an arbitrary double: double->single store conversion. */
static double op_stfs(double a, double b, double c)
{
    volatile uint32_t mem = 0;
    du r;
    (void)b; (void)c;
    __asm__ volatile("stfs %1,0(%0)" :: "b"(&mem), "f"(a) : "memory");
    r.u = mem;
    return r.d;
}

/* lfs straight into single-precision arithmetic in the same block: the
 * path where an implementation may know statically that operands are
 * singles. Arbitrary 32-bit patterns, so NaNs, infinities and denormals
 * are covered too. */
static double op_lfs_chain(double a, double b, double c)
{
    du ua, ub, uc, r;
    volatile uint32_t m[3];
    ua.d = a; ub.d = b; uc.d = c;
    m[0] = (uint32_t)(ua.u >> 32) ^ (uint32_t)ua.u;
    m[1] = (uint32_t)(ub.u >> 32);
    m[2] = (uint32_t)(uc.u >> 32);
    __asm__ volatile(
        "lfs 1,0(%1)\n\tlfs 2,4(%1)\n\tlfs 3,8(%1)\n\t"
        "fmadds 4,1,2,3\n\tfmuls 5,4,1\n\tfadds 6,5,2\n\t"
        "fnmsubs 7,6,3,4\n\tfdivs 8,7,2\n\tfsubs 9,8,1\n\t"
        "fmr %0,9"
        : "=f"(r.d) : "b"(m) : "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7",
          "fr8", "fr9", "memory");
    return r.d;
}

/* Double-precision instructions back to back in one block, with a compare,
 * a move, a record form and an FPSCR read among them: the path where an
 * implementation may leave out an update the next instruction replaces. */
static double op_dbl_chain(double a, double b, double c)
{
    du r, f, g;
    __asm__ volatile(
        "fadd 4,%3,%4\n\tfmadd 5,4,%5,%3\n\tmffs %1\n\t"
        "fmul 6,5,%4\n\tfsub. 7,6,4\n\tfdiv 8,7,%5\n\tfcmpu 6,8,%3\n\t"
        "fnmsub 9,8,%3,%4\n\tfmr 10,9\n\tfadd 11,10,7\n\tfmsub 12,11,%4,%5\n\t"
        "mffs %2\n\tfmul 13,12,%3\n\tfadds %0,13,4"
        : "=&f"(r.d), "=&f"(f.d), "=&f"(g.d) : "f"(a), "f"(b), "f"(c)
        : "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10", "fr11", "fr12", "fr13", "cr1", "cr6");
    r.u ^= (f.u << 32) ^ (f.u >> 32) ^ (g.u & 0xFFFFFFFFull) * 0x10001ull;
    return r.d;
}

struct opdef {
    const char *name;
    double (*fn)(double, double, double);
};

static const struct opdef ops[] = {
    { "fadd", op_fadd }, { "fadds", op_fadds }, { "fsub", op_fsub }, { "fsubs", op_fsubs },
    { "fmul", op_fmul }, { "fmuls", op_fmuls }, { "fdiv", op_fdiv }, { "fdivs", op_fdivs },
    { "fmadd", op_fmadd }, { "fmadds", op_fmadds }, { "fmsub", op_fmsub }, { "fmsubs", op_fmsubs },
    { "fnmadd", op_fnmadd }, { "fnmadds", op_fnmadds }, { "fnmsub", op_fnmsub },
    { "fnmsubs", op_fnmsubs }, { "fsel", op_fsel }, { "frsp", op_frsp }, { "fctiw", op_fctiw },
    { "fctiwz", op_fctiwz }, { "fres", op_fres }, { "frsqrte", op_frsqrte },
    { "fneg", op_fneg }, { "fabs", op_fabs }, { "fnabs", op_fnabs },
    { "fcmpu", op_fcmpu }, { "fcmpo", op_fcmpo }, { "fadd.", op_fadd_rc },
    { "lfs", op_lfs }, { "stfs", op_stfs }, { "lfs+sgl", op_lfs_chain },
    { "dbl", op_dbl_chain },
};
#define NOPS (sizeof(ops) / sizeof(ops[0]))

/* FPSCR states each case runs under. 0x02000000 = XX (sticky inexact);
 * low two bits = RN; 0x4 = NI. Exceptions stay disabled, as on Mac OS 9. */
static const uint32_t fpscr_states[] = {
    0x00000000, 0x02000000, 0x82000000, 0x82000001, 0x82000002, 0x82000003, 0x82000004, 0x02000001,
};
#define NSTATES (sizeof(fpscr_states) / sizeof(fpscr_states[0]))

static uint64_t fold(uint64_t h, uint64_t v)
{
    h ^= v;
    h *= 0x100000001B3ull;
    return h ^ (h >> 29);
}

/*
 * --frcheck: FPSCR[FR] ("fraction rounded": rounding increased the
 * magnitude) checked against its definition, using the emulator's own
 * round-to-zero mode as the reference: FR must be set exactly when the
 * round-to-nearest result differs from the round-to-zero result.
 */
static int frcheck(long cases)
{
    static const char *const arith[] = {
        "fadd", "fadds", "fsub", "fsubs", "fmul", "fmuls", "fdiv", "fdivs",
        "fmadd", "fmadds", "fmsub", "fmsubs", "fnmadd", "fnmadds", "fnmsub",
        "fnmsubs", "frsp",
    };
    long n, checked = 0, bad = 0;
    unsigned i, k;
    for (n = 0; n < cases; n++) {
        double a = operand(), b = operand(), c = operand();
        for (k = 0; k < sizeof(arith) / sizeof(arith[0]); k++) {
            for (i = 0; i < NOPS; i++)
                if (!strcmp(ops[i].name, arith[k]))
                    break;
            du rn, rz;
            uint64_t f;
            set_fpscr(0x82000000);              /* FX XX, round to nearest */
            rn.d = ops[i].fn(a, b, c);
            f = mffs();
            set_fpscr(0x82000001);              /* round toward zero */
            rz.d = ops[i].fn(a, b, c);
            if (((rn.u >> 52) & 0x7FF) == 0x7FF || ((rz.u >> 52) & 0x7FF) == 0x7FF)
                continue;                        /* NaN/inf: FR undefined-ish */
            checked++;
            if (!!(f & 0x40000) != (rn.u != rz.u)) {
                if (bad++ < 10)
                    printf("FR mismatch %s %016llx %016llx %016llx fpscr %08llx\n",
                           arith[k], (unsigned long long)(du){.d = a}.u,
                           (unsigned long long)(du){.d = b}.u,
                           (unsigned long long)(du){.d = c}.u,
                           (unsigned long long)(f & 0xFFFFFFFF));
            }
        }
    }
    set_fpscr(0);
    printf("frcheck: %ld results checked, %ld FR mismatches\n", checked, bad);
    return bad != 0;
}

/*
 * --fxcheck: the sticky exception bits against the architecture's words.
 * FX is set exactly when an exception bit goes from 0 to 1, and is never
 * cleared by arithmetic; compares leave FI and FR alone. Every instruction
 * runs from many combinations of sticky bits, alone and in chains; a chain
 * must end with the same FPSCR whether or not it is read on the way, so
 * deferred updates are checked as well.
 */
#define EXC_BITS 0x1FF80700u    /* OX UX ZX XX VXSNAN ISI IDI ZDZ IMZ VC, SOFT SQRT CVI */
#define FI_FR    0x00060000u

static int fxcheck(long cases)
{
    long n, checked = 0, bad = 0;
    unsigned i, k;
    for (n = 0; n < cases; n++) {
        double v[4];
        uint32_t start = (uint32_t)rng() & EXC_BITS & (uint32_t)rng(), at, end;
        uint64_t picks = rng();
        unsigned len = 1 + (rng() & 7);
        if (rng() & 1) start |= 0x02000000;             /* XX: the fast paths */
        if (rng() & 1) start |= 0x80000000;
        for (k = 0; k < 4; k++) v[k] = operand();
        set_fpscr(start);
        at = (uint32_t)mffs();
        for (k = 0; k < len; k++) {
            i = ((picks >> (k * 5)) & 31) % NOPS;
            const struct opdef *o = &ops[i];
            double a = v[k & 3], b = v[(k + 1) & 3], c = v[(k + 2) & 3];
            int cmp = !strncmp(o->name, "fcmp", 4), wrong;
            uint32_t was = at, want;
            o->fn(a, b, c);
            at = (uint32_t)mffs();
            want = (was & 0x80000000u) | (at & ~was & EXC_BITS ? 0x80000000u : 0);
            wrong = (at & 0x80000000u) != want || (was & ~at & EXC_BITS) ||
                    (cmp && ((was ^ at) & FI_FR));
            if (i >= 30) wrong = (was & ~at & (EXC_BITS | 0x80000000u)) != 0;   /* several in one */
            checked++;
            if (wrong && bad++ < 20)
                printf("%s %016llx %016llx %016llx: fpscr %08x -> %08x\n", o->name,
                       (unsigned long long)(du){.d = a}.u, (unsigned long long)(du){.d = b}.u,
                       (unsigned long long)(du){.d = c}.u, was, at);
        }
        set_fpscr(start);
        for (k = 0; k < len; k++)
            ops[((picks >> (k * 5)) & 31) % NOPS].fn(v[k & 3], v[(k + 1) & 3], v[(k + 2) & 3]);
        end = (uint32_t)mffs();
        checked++;
        if (end != at && bad++ < 20)
            printf("chain %ld of %u: %08x read on the way, %08x not\n", n, len, at, end);
    }
#define MTFSB1(bit) do { \
        uint32_t f, g; \
        set_fpscr(0); __asm__ volatile("mtfsb1 " #bit); f = (uint32_t)mffs(); \
        set_fpscr(0x80000000u >> bit); __asm__ volatile("mtfsb1 " #bit); g = (uint32_t)mffs(); \
        checked += 2; \
        if (!(f & 0x80000000u) || (g & 0x80000000u)) { bad++; printf("mtfsb1 " #bit ": %08x %08x\n", f, g); } \
    } while (0)
    MTFSB1(3); MTFSB1(4); MTFSB1(5); MTFSB1(6); MTFSB1(7); MTFSB1(8); MTFSB1(9);
    MTFSB1(10); MTFSB1(11); MTFSB1(12); MTFSB1(21); MTFSB1(22); MTFSB1(23);
    set_fpscr(0);
    printf("fxcheck: %ld checks, %ld wrong\n", checked, bad);
    return bad != 0;
}

int main(int argc, char **argv)
{
    if (argc > 2 && !strcmp(argv[2], "--fxcheck"))
        return fxcheck(atol(argv[1]));
    if (argc > 2 && !strcmp(argv[2], "--frcheck"))
        return frcheck(atol(argv[1]));
    long cases = argc > 1 ? atol(argv[1]) : 200000;
    int dump = argc > 2 && !strcmp(argv[2], "--dump");
    uint64_t hash[NOPS];
    uint64_t total = 0xCBF29CE484222325ull;
    uint64_t chain = 0xCBF29CE484222325ull;
    long n, mismatched = 0;
    unsigned i, s;

    for (i = 0; i < NOPS; i++)
        hash[i] = 0xCBF29CE484222325ull;

    for (n = 0; n < cases; n++) {
        double a = operand(), b = operand(), c = operand();
        for (i = 0; i < NOPS; i++) {
            for (s = 0; s < NSTATES; s++) {
                du r, ia, ib, ic;
                uint64_t f;
                set_fpscr(fpscr_states[s]);
                r.d = ops[i].fn(a, b, c);
                f = mffs() & 0xFFFFFFFFull;
                hash[i] = fold(fold(hash[i], r.u), f);
                if (dump) {
                    ia.d = a; ib.d = b; ic.d = c;
                    printf("%ld %s s%u %016llx %016llx %016llx -> %016llx %08llx\n",
                           n, ops[i].name, s, (unsigned long long)ia.u,
                           (unsigned long long)ib.u, (unsigned long long)ic.u,
                           (unsigned long long)r.u, (unsigned long long)f);
                }
            }
        }
    }
    /*
     * Chains: 1-8 instructions back to back, FPSCR read only at the end
     * (mffs, or mcrfs of the FR/FI/C field and the FPCC field). This is
     * what exercises deferred (lazy) FPSCR updates in an implementation.
     */
    for (n = 0; n < cases; n++) {
        double v[4];
        unsigned len = 1 + (rng() & 7), k;
        uint64_t picks = rng();
        s = rng() % NSTATES;
        for (k = 0; k < 4; k++)
            v[k] = operand();
        uint64_t fr_mask = 0;
        set_fpscr(fpscr_states[s]);
        for (k = 0; k < len; k++) {
            const struct opdef *o = &ops[(picks >> (k * 5)) % NOPS];
            du r;
            static const char *const keep[] = { "fsel", "fneg", "fabs", "fnabs", "fcmpu", "fcmpo",
                                                "lfs", "stfs" };
            unsigned q;
            r.d = o->fn(v[k & 3], v[(k + 1) & 3], v[(k + 2) & 3]);
            /* the architecture leaves FR undefined after the estimates */
            for (q = 0; q < sizeof keep / sizeof *keep && strcmp(o->name, keep[q]); q++) ;
            if (q == sizeof keep / sizeof *keep)
                fr_mask = !strcmp(o->name, "fres") || !strcmp(o->name, "frsqrte") ? 0x40000 : 0;
            if (strcmp(o->name, "fcmpu") && strcmp(o->name, "fcmpo") &&
                strcmp(o->name, "fadd."))
                v[(k + 3) & 3] = r.d;
        }
        {
            du f;
            uint32_t cr;
            if (rng() & 1) {
                f.u = mffs();
                chain = fold(chain, f.u & 0xFFFFFFFFull & ~fr_mask);
            } else {
                __asm__ volatile("mcrfs 6,3\n\tmcrfs 7,4\n\tmfcr %0" : "=r"(cr) :: "cr6", "cr7");
                chain = fold(chain, cr & 0xFF & ~(fr_mask >> 12));
                chain = fold(chain, mffs() & 0xFFFFFFFFull & ~fr_mask);
            }
            for (k = 0; k < 4; k++) {
                du t;
                t.d = v[k];
                chain = fold(chain, t.u);
            }
            if (dump)
                printf("chain %ld len %u s%u -> %016llx\n", n, len, s,
                       (unsigned long long)chain);
        }
    }
    set_fpscr(0);
    printf("chain    %016llx\n", (unsigned long long)chain);
    total = fold(total, chain);
    for (i = 0; i < NOPS; i++) {
        printf("%-8s %016llx\n", ops[i].name, (unsigned long long)hash[i]);
        total = fold(total, hash[i]);
    }
    printf("TOTAL    %016llx  (%ld cases x %u states)\n",
           (unsigned long long)total, cases, (unsigned)NSTATES);
    (void)mismatched;
    return 0;
}
