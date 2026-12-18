/* SPDX-License-Identifier: GPL-2.0-or-later */
/* mkmedia BASE DISC OUT [--no-verify] [--corrupt]: make install media with
 * the Media Creator's core, as the app does; prints the SHA-256 written.
 * --corrupt flips one byte of OUT after writing, to test verification. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/stdio_io.h"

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
    for (int i = 4; i < argc; i++) {
        if (!strcmp(argv[i], "--no-verify")) verify = 0;
        if (!strcmp(argv[i], "--corrupt")) corrupt = 1;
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
    while (mc_job_step(&job, buf, sizeof buf) < MC_JOB_DONE) {}
    if (job.phase == MC_JOB_FAILED) { printf("failed: %s\n", job.error); return 1; }
    for (int i = 0; i < 32; i++) printf("%02x", job.written_hash[i]);
    printf("  %s (disc at %llu, %s)\n", argv[3], (unsigned long long)job.layout.disc_offset,
           verify ? "verified" : "not verified");
    fclose(base); fclose(disc); fclose(out);
    return 0;
}
