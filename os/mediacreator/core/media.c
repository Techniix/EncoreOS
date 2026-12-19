/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EncoreOS Media Creator: image assembly, write and verify (media.h). */
#include "media.h"

#include <stdio.h>
#include <string.h>

int mc_media_layout(const mc_io *io, void *base, uint64_t base_size, mc_layout *out)
{
    uint8_t mbr[512];
    memset(out, 0, sizeof *out);
    if (base_size < 1 << 20 || io->read(base, 0, mbr, 512)) return -1;
    if (mbr[510] != 0x55 || mbr[511] != 0xaa) return -1;
    const uint8_t *e = mbr + 446 + 3 * 16;
    uint32_t start = e[8] | e[9] << 8 | e[10] << 16 | (uint32_t)e[11] << 24;
    uint32_t count = e[12] | e[13] << 8 | e[14] << 16 | (uint32_t)e[15] << 24;
    if (e[4] != 0x83 || !start || !count) return -1;
    out->base_size = base_size;
    out->disc_offset = (uint64_t)start * 512;
    out->disc_room = (uint64_t)count * 512;
    if (out->disc_offset + out->disc_room > base_size) return -1;
    return 0;
}

int mc_job_start(mc_job *job, const mc_io *io, void *base, uint64_t base_size, void *disc,
                 uint64_t disc_size, void *dest, int verify)
{
    memset(job, 0, sizeof *job);
    job->io = io; job->disc_io = io; job->dest_io = io; job->base = base; job->disc = disc; job->dest = dest;
    job->disc_size = disc_size; job->verify = verify;
    if (mc_media_layout(io, base, base_size, &job->layout)) {
        snprintf(job->error, sizeof job->error, "The EncoreOS base image is damaged or not an EncoreOS base.");
        job->phase = MC_JOB_FAILED;
        return -1;
    }
    if (disc_size > job->layout.disc_room) {
        snprintf(job->error, sizeof job->error, "The Mac OS disc is larger than this EncoreOS base allows.");
        job->phase = MC_JOB_FAILED;
        return -1;
    }
    mc_sha256_init(&job->written);
    mc_sha256_init(&job->readback);
    job->phase = MC_JOB_WRITING;
    return 0;
}

/* the image's bytes at pos: the disc inside partition 4, the base elsewhere */
static int image_read(mc_job *j, uint64_t pos, uint8_t *buf, uint32_t n)
{
    const mc_layout *l = &j->layout;
    uint64_t d0 = l->disc_offset, d1 = l->disc_offset + j->disc_size;
    while (n) {
        uint32_t take = n;
        if (pos < d0) {
            if (pos + take > d0) take = (uint32_t)(d0 - pos);
            if (j->io->read(j->base, pos, buf, take)) return -1;
        } else if (pos < d1) {
            if (pos + take > d1) take = (uint32_t)(d1 - pos);
            if (j->disc_io->read(j->disc, pos - d0, buf, take)) return -1;
        } else {
            if (j->io->read(j->base, pos, buf, take)) return -1;
        }
        buf += take; pos += take; n -= take;
    }
    return 0;
}

static mc_job_phase fail(mc_job *j, const char *why)
{
    snprintf(j->error, sizeof j->error, "%s", why);
    return j->phase = MC_JOB_FAILED;
}

mc_job_phase mc_job_step(mc_job *j, uint8_t *buf, uint32_t n)
{
    uint64_t total = j->layout.base_size;
    switch (j->phase) {
    case MC_JOB_WRITING: {
        uint32_t take = total - j->pos < n ? (uint32_t)(total - j->pos) : n;
        if (image_read(j, j->pos, buf, take)) return fail(j, "The Mac OS disc or the EncoreOS base could not be read.");
        if (j->dest_io->write(j->dest, j->pos, buf, take)) return fail(j, "Writing failed. The disk may be full, locked or removed.");
        mc_sha256_update(&j->written, buf, take);
        j->pos += take;
        if (j->pos >= total) {
            mc_sha256_final(&j->written, j->written_hash);
            j->phase = MC_JOB_FLUSHING;
        }
        return j->phase;
    }
    case MC_JOB_FLUSHING:
        if (j->dest_io->flush && j->dest_io->flush(j->dest)) return fail(j, "Writing failed while finishing. The disk may have been removed.");
        j->pos = 0;
        return j->phase = j->verify ? MC_JOB_VERIFYING : MC_JOB_DONE;
    case MC_JOB_VERIFYING: {
        uint32_t take = total - j->pos < n ? (uint32_t)(total - j->pos) : n;
        if (j->dest_io->read(j->dest, j->pos, buf, take)) return fail(j, "The written disk could not be read back.");
        mc_sha256_update(&j->readback, buf, take);
        j->pos += take;
        if (j->pos >= total) {
            uint8_t h[32];
            mc_sha256_final(&j->readback, h);
            if (memcmp(h, j->written_hash, 32))
                return fail(j, "Verification failed: what was read back differs from what was written. The disk may be faulty; try again or use another one.");
            j->phase = MC_JOB_DONE;
        }
        return j->phase;
    }
    default:
        return j->phase;
    }
}

int mc_job_permille(const mc_job *j)
{
    uint64_t total = j->layout.base_size ? j->layout.base_size : 1;
    int parts = j->verify ? 2 : 1;
    switch (j->phase) {
    case MC_JOB_WRITING: return (int)(j->pos * 1000 / total / parts);
    case MC_JOB_FLUSHING: return 1000 / parts;
    case MC_JOB_VERIFYING: return 500 + (int)(j->pos * 500 / total);
    case MC_JOB_DONE: return 1000;
    default: return 0;
    }
}
