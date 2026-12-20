/* SPDX-License-Identifier: GPL-2.0-or-later */
/* mkmedia BASE DISC OUT [--no-verify] [--corrupt] [--stick GIB]: make
 * install media with the Media Creator's core, as the app does; prints the
 * SHA-256 written. --corrupt flips one byte of OUT after writing, to test
 * verification. --stick makes OUT a (sparse) stick of GIB GiB, so the live
 * system's partition is added in its empty space. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/stdio_io.h"

#ifndef _WIN32
#include <unistd.h>
#endif

static int corrupt;
static int flaky_flush(void *h)
{
    if (fflush(h)) return -1;
    if (corrupt) {   /* simulate a bad stick: change a byte after writing */
        unsigned char c;
        if (fseek(h, 4096, SEEK_SET) || fread(&c, 1, 1, h) != 1) return -1;
        c ^= 0x55;
        if (fseek(h, 4096, SEEK_SET) || fwrite(&c, 1, 1, h) != 1) return -1;
        fflush(h);
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 4) { fprintf(stderr, "usage: mkmedia BASE DISC OUT [--no-verify] [--corrupt]\n"); return 2; }
    int verify = 1;
    unsigned long long stick = 0;
    for (int i = 4; i < argc; i++) {
        if (!strcmp(argv[i], "--no-verify")) verify = 0;
        if (!strcmp(argv[i], "--corrupt")) corrupt = 1;
        if (!strcmp(argv[i], "--stick") && i + 1 < argc) stick = strtoull(argv[++i], NULL, 10) << 30;
    }
    FILE *base = fopen(argv[1], "rb"), *disc = fopen(argv[2], "rb"), *out = fopen(argv[3], "w+b");
    if (!base || !disc || !out) { perror("open"); return 2; }
    mc_io io = mc_stdio_io;
    io.flush = flaky_flush;
    mc_job job;
    static uint8_t buf[1 << 20];
    if (mc_job_start(&job, &io, base, mc_stdio_size(base), disc, mc_stdio_size(disc), out, verify)) {
        printf("failed: %s\n", job.error);
        return 1;
    }
#ifndef _WIN32
    if (stick) {
        fflush(out);
        if (ftruncate(fileno(out), (off_t)stick)) { perror("ftruncate"); return 2; }
        job.live_size = stick;
        job.live_seed = 0x1234567;
    }
#endif
    while (mc_job_step(&job, buf, sizeof buf) < MC_JOB_DONE) {}
    if (job.phase == MC_JOB_FAILED) { printf("failed: %s\n", job.error); return 1; }
    for (int i = 0; i < 32; i++) printf("%02x", job.written_hash[i]);
    printf("  %s (disc at %llu, %s)\n", argv[3], (unsigned long long)job.layout.disc_offset,
           verify ? "verified" : "not verified");
    if (stick) printf("live partition: %s%s%s\n", job.live_made ? "added" : "not added", job.note[0] ? ": " : "", job.note);
    fclose(base); fclose(disc); fclose(out);
    return 0;
}
