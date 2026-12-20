/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Media Creator: assemble the install image and write it, then
 * verify it.
 *
 * The image is the EncoreOS base (a hybrid CD/USB, BIOS/UEFI image built
 * by CI, iso/build-proto.sh with DISC_PARTITION_MB) with the user's disc
 * image copied, unchanged, to the start of the base's MBR partition 4.
 * The same bytes go to a USB stick or an ISO file.
 *
 * The job is stepped by the front end (one chunk per call), so the
 * interface stays live without threads, also on Mac OS 9. While writing
 * it hashes the bytes it sends (SHA-256); verification reads the
 * destination back and compares (the approach of Raspberry Pi Imager and
 * balenaEtcher).
 */
#ifndef MC_MEDIA_H
#define MC_MEDIA_H

#include <stdint.h>

#include "disc.h"
#include "sha256.h"

/* the platform layer: positioned reads and writes on an open handle */
typedef struct {
    int (*read)(void *h, uint64_t off, void *buf, uint32_t len);    /* 0 = ok */
    int (*write)(void *h, uint64_t off, const void *buf, uint32_t len);
    int (*flush)(void *h);   /* push everything to the device; 0 = ok */
} mc_io;

typedef struct {
    uint64_t base_size;      /* bytes of the base image */
    uint64_t disc_offset;    /* where partition 4 starts */
    uint64_t disc_room;      /* its size */
} mc_layout;

/* read MBR entry 4 of the base; 0 = ok, -1 = not an EncoreOS base */
int mc_media_layout(const mc_io *io, void *base, uint64_t base_size, mc_layout *out);

typedef enum { MC_JOB_WRITING, MC_JOB_FLUSHING, MC_JOB_VERIFYING, MC_JOB_LIVE, MC_JOB_DONE, MC_JOB_FAILED } mc_job_phase;

/* A stick larger than the image keeps a live EncoreOS in its empty space
   (docs/design/live-session.md): after the image is written and verified,
   one GPT partition named ENCOREOS-DATA is added after the image's last
   partition, its first MiB zeroed; the first start formats it. Needs at
   least this much room. */
#define MC_LIVE_MIN ((uint64_t)8 << 30)

typedef struct {
    const mc_io *io;        /* the base */
    const mc_io *disc_io;   /* the disc (a CD drive or a BIN image needs its own); = io by default */
    const mc_io *dest_io;   /* the destination (a device may need its own); = io by default */
    void *base, *disc, *dest;
    uint64_t disc_size;
    mc_layout layout;
    int verify;
    mc_job_phase phase;
    uint64_t pos;
    mc_sha256 written, readback;
    uint8_t written_hash[32];
    char error[160];
    uint64_t live_size;     /* the stick's size, to keep a live system in its empty space; 0 = no */
    uint64_t live_seed;     /* random bits from the platform, for the partition's GUID */
    int live_made;          /* 1 when the partition was added */
    char note[200];         /* a remark for the final pane (not a failure) */
} mc_job;

/* set up; returns -1 with job->error set when the disc doesn't fit */
int mc_job_start(mc_job *job, const mc_io *io, void *base, uint64_t base_size, void *disc,
                 uint64_t disc_size, void *dest, int verify);
/* do one chunk (buf of size n, at least 64 KiB); returns the phase */
mc_job_phase mc_job_step(mc_job *job, uint8_t *buf, uint32_t n);
int mc_job_permille(const mc_job *job);   /* progress through write + verify */

/* add the live system's partition to the GPT of a written image on a
   device of dest_size bytes; buf: scratch, at least 64 KiB, 4 KiB aligned.
   0 = added, 1 = not enough room (nothing written), -1 = failed (why). */
int mc_add_live_partition(const mc_io *io, void *dest, uint64_t dest_size, uint64_t seed, uint8_t *buf,
                          char *why, int whylen);

#endif
