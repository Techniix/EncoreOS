/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * hctest: proves Mac OS 9 PowerPC code calling native x86-64 code through
 * the EncoreOS hypercall, and checks every answer against the same work
 * done by PowerPC code in Mac OS (the behavioural oracle).
 *
 *  1. availability (firmware property) and version;
 *  2. CRC-32 of an 8 MB buffer: native vs a PowerPC table-driven CRC,
 *     equal results, and the time of each (Microseconds);
 *  3. memmove with overlapping ranges both ways vs BlockMoveData;
 *  4. memset vs a loop;
 *  5. lookup by name, and a native module's service (demo.hostinfo:
 *     the PC's kernel name and release, written into a Mac buffer).
 *
 * Results go to "Results:EncoreOS hctest.out", else next to the program,
 * and to the console: one "ok"/"FAIL" line per check, then timings.
 */
#include <stdio.h>
#include <string.h>
#include <MacMemory.h>
#include "encore_hcall.h"

/* InterfaceLib calls the multiversal headers do not declare */
typedef struct { uint32_t hi, lo; } EncWide;
extern pascal void Microseconds(EncWide *w);
extern pascal OSErr HoldMemory(void *address, unsigned long count);
extern pascal OSErr UnholdMemory(void *address, unsigned long count);
extern pascal Handle TempNewHandle(Size size, OSErr *err);

/* 8 MB from Mac OS's temporary memory (the program's own partition is
 * small), locked */
static uint8_t *big(void)
{
    OSErr err;
    Handle h = TempNewHandle(8 << 20, &err);
    if (!h || err) return NULL;
    HLock(h);
    return (uint8_t *)*h;
}

static FILE *out;
static int failures;

static void say(const char *fmt, const char *a, unsigned long b, unsigned long c)
{
    char line[256];
    snprintf(line, sizeof line, fmt, a, b, c);
    printf("%s\n", line);
    if (out) fprintf(out, "%s\n", line);
}

static void check(int ok, const char *what)
{
    if (!ok) failures++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (out) fprintf(out, "%s %s\n", ok ? "ok  " : "FAIL", what);
}

static uint32_t table[256];

static uint32_t crc_ppc(uint32_t crc, const uint8_t *p, uint32_t n)
{
    crc = ~crc;
    while (n--) crc = table[(crc ^ *p++) & 0xff] ^ (crc >> 8);
    return ~crc;
}

static double us_now(void)
{
    EncWide w;
    Microseconds(&w);
    return (double)w.hi * 4294967296.0 + (double)w.lo;
}

int main(void)
{
    enum { N = 8 << 20 };
    uint8_t *a, *b;
    uint32_t r0, r1, ver = 0, nsvc = 0;
    double t0, t_ppc, t_hc;

    out = fopen("Results:EncoreOS hctest.out", "w");
    if (!out) out = fopen("EncoreOS hctest.out", "w");

    if (!EncoreHCallAvailable()) {
        check(0, "hypercall available (encoreos,hypercall in the device tree)");
        goto done;
    }
    check(1, "hypercall available");
    check(EncoreHCall(kEncoreHCallVersion, 0, 0, 0, 0, &ver, &nsvc) == 0 && ver >= 1,
          "version call");
    say("version %s%lu, %lu services", "", ver, nsvc);

    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        table[i] = c;
    }
    a = big();
    b = big();
    if (!a || !b) { check(0, "8 MB buffers"); goto done; }
    for (uint32_t i = 0; i < N; i++) a[i] = (uint8_t)(i * 2654435761u >> 13);

    /* CRC-32: PowerPC vs native */
    t0 = us_now();
    uint32_t c_ppc = crc_ppc(0, a, N);
    t_ppc = us_now() - t0;
    t0 = us_now();
    int32_t st = EncoreHCall(kEncoreHCallCRC32, (uint32_t)a, N, 0, 0, &r0, NULL);
    t_hc = us_now() - t0;
    check(st == 0 && r0 == c_ppc, "crc32 of 8 MB equals the PowerPC result");
    say("crc32 %s%08lx; PowerPC %lu us", "", c_ppc, (unsigned long)t_ppc);
    say("crc32 native %s%lu us (%lu x faster)", "", (unsigned long)t_hc,
        (unsigned long)(t_hc > 0 ? t_ppc / t_hc : 0));

    /* small CRC with a running value, unaligned start */
    check(EncoreHCall(kEncoreHCallCRC32, (uint32_t)(a + 3), 1001, 0x12345678, 0, &r0, NULL) == 0 &&
          r0 == crc_ppc(0x12345678, a + 3, 1001), "crc32 unaligned, running value");

    /* memmove: forward and backward overlap vs BlockMoveData */
    memcpy(b, a, N);
    BlockMoveData(b + 100, b + 4196, N / 2);             /* reference in b */
    EncoreHCall(kEncoreHCallMemMove, (uint32_t)(a + 4196), (uint32_t)(a + 100), N / 2, 0, NULL, NULL);
    check(memcmp(a, b, N) == 0, "memmove, destination after source (overlap)");
    BlockMoveData(b + 5000, b + 7, N / 3);
    EncoreHCall(kEncoreHCallMemMove, (uint32_t)(a + 7), (uint32_t)(a + 5000), N / 3, 0, NULL, NULL);
    check(memcmp(a, b, N) == 0, "memmove, destination before source (overlap)");

    t0 = us_now();
    BlockMoveData(a, b, N);
    t_ppc = us_now() - t0;
    t0 = us_now();
    EncoreHCall(kEncoreHCallMemMove, (uint32_t)b, (uint32_t)a, N, 0, NULL, NULL);
    t_hc = us_now() - t0;
    say("copy 8 MB: BlockMoveData %s%lu us, native %lu us", "", (unsigned long)t_ppc,
        (unsigned long)t_hc);

    /* memset */
    memset(b, 0x5A, 12345);
    EncoreHCall(kEncoreHCallMemSet, (uint32_t)(a + 1), 0x5A, 12345, 0, NULL, NULL);
    check(memcmp(a + 1, b, 12345) == 0, "memset");

    /* cost of one call: 100,000 version calls */
    t0 = us_now();
    for (int i = 0; i < 100000; i++)
        EncoreHCall(kEncoreHCallVersion, 0, 0, 0, 0, &r0, &r1);
    t_hc = us_now() - t0;
    say("one hypercall: %s%lu ns (100,000 calls in %lu us)", "",
        (unsigned long)(t_hc * 1000 / 100000), (unsigned long)t_hc);

    /* errors */
    check(EncoreHCall(0x7777, 0, 0, 0, 0, NULL, NULL) == kEncoreHCallNoService, "unknown service");
    check(EncoreHCallLookup("encore.crc32") == kEncoreHCallCRC32, "lookup by name");

    /* a native module: the host's own information into a Mac buffer */
    long svc = EncoreHCallLookup("demo.hostinfo");
    if (svc < 0) {
        say("demo.hostinfo: no native module loaded (%s%ld)", "", (unsigned long)svc, 0);
    } else {
        char info[128];
        memset(info, 0, sizeof info);
        HoldMemory(info, sizeof info);
        st = EncoreHCall((uint32_t)svc, (uint32_t)info, sizeof info, 0, 0, &r0, NULL);
        UnholdMemory(info, sizeof info);
        check(st == 0 && r0 > 0 && info[0], "native module demo.hostinfo");
        say("host: %s", info, 0, 0);
    }
done:
    say(failures ? "hctest: %s%lu FAILED" : "hctest: all passed%s", "", failures, 0);
    if (out) fclose(out);
    return 0;
}
