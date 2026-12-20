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
            j->phase = j->live_size ? MC_JOB_LIVE : MC_JOB_DONE;
        }
        return j->phase;
    }
    case MC_JOB_LIVE: {
        /* the media is written and verified: a failure here leaves it
           usable, with the live system in memory only */
        char why[120] = "";
        int r = mc_add_live_partition(j->dest_io, j->dest, j->live_size, j->live_seed ^ j->written_hash[0], buf, why,
                                      sizeof why);
        if (r == 0) {
            j->live_made = 1;
            snprintf(j->note, sizeof j->note, "The rest of the stick is kept for EncoreOS: what you try is saved there.");
        } else if (r < 0) {
            snprintf(j->note, sizeof j->note, "The stick works, but its empty space could not be prepared (%s), so a "
                     "live EncoreOS will keep nothing between starts.", why);
        }
        if (j->dest_io->flush) j->dest_io->flush(j->dest);
        return j->phase = MC_JOB_DONE;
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
    case MC_JOB_LIVE: return 999;
    case MC_JOB_DONE: return 1000;
    default: return 0;
    }
}

/* ---------------------------------------------- the live system's partition */

static uint32_t crc32_le(const uint8_t *p, size_t n)
{
    uint32_t c = 0xffffffffu;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
    }
    return ~c;
}

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t le64(const uint8_t *p) { return le32(p) | (uint64_t)le32(p + 4) << 32; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void put64(uint8_t *p, uint64_t v) { put32(p, (uint32_t)v); put32(p + 4, (uint32_t)(v >> 32)); }

#define LIVE_CHUNK 65536u
#define LIVE_TABLE 65536u          /* up to 512 entries of 128 bytes (xorriso writes 248) */

/* read-modify-write len bytes at off through 4 KiB aligned chunks (sticks
   are written unbuffered) */
static int put_bytes(const mc_io *io, void *h, uint64_t off, const uint8_t *data, uint32_t len, uint8_t *buf)
{
    while (len) {
        uint64_t a = off & ~(uint64_t)4095;
        uint32_t in = (uint32_t)(off - a), take = len;
        if (in + take > LIVE_CHUNK) take = LIVE_CHUNK - in;
        {
            uint32_t span = (in + take + 4095) & ~4095u;
            if (io->read(h, a, buf, span)) return -1;
            memcpy(buf + in, data, take);
            if (io->write(h, a, buf, span)) return -1;
        }
        off += take; data += take; len -= take;
    }
    return 0;
}

int mc_add_live_partition(const mc_io *io, void *dest, uint64_t dest_size, uint64_t seed, uint8_t *buf,
                          char *why, int whylen)
{
    static uint8_t hdr[512], tab[LIVE_TABLE];
    /* Linux filesystem data, as stored (mixed endian) */
    static const uint8_t linux_type[16] = { 0xaf, 0x3d, 0xc6, 0x0f, 0x83, 0x84, 0x72, 0x47,
                                            0x8e, 0x79, 0x3d, 0x69, 0xd8, 0x47, 0x7d, 0xe4 };
    const char *name = "ENCOREOS-DATA";
    uint64_t sectors = dest_size / 512, last_used = 0, start, end, ent_lba, backup_lba, backup_ent;
    uint32_t n, esz, free_slot = 0xffffffffu;
    if (sectors < 1024 || io->read(dest, 0, buf, 4096)) { snprintf(why, (size_t)whylen, "it could not be read"); return -1; }
    memcpy(hdr, buf + 512, 512);
    if (memcmp(hdr, "EFI PART", 8)) { snprintf(why, (size_t)whylen, "the image has no GPT"); return -1; }
    n = le32(hdr + 80);
    esz = le32(hdr + 84);
    ent_lba = le64(hdr + 72);
    if (esz != 128 || n == 0 || (uint64_t)n * esz > LIVE_TABLE) { snprintf(why, (size_t)whylen, "its GPT is unusual"); return -1; }
    if (io->read(dest, ent_lba * 512, buf, (n * esz + 4095) & ~4095u)) { snprintf(why, (size_t)whylen, "it could not be read"); return -1; }
    memcpy(tab, buf, (size_t)n * esz);
    if (crc32_le(tab, (size_t)n * esz) != le32(hdr + 88)) { snprintf(why, (size_t)whylen, "its GPT is damaged"); return -1; }
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *e = tab + (size_t)i * esz;
        int empty = 1;
        for (int k = 0; k < 16; k++) if (e[k]) empty = 0;
        if (empty) { if (free_slot == 0xffffffffu) free_slot = i; continue; }
        if (le64(e + 40) > last_used) last_used = le64(e + 40);
    }
    if (free_slot == 0xffffffffu) { snprintf(why, (size_t)whylen, "its GPT is full"); return -1; }
    /* the backup table and header move to the stick's real end */
    backup_lba = sectors - 1;
    backup_ent = backup_lba - ((uint64_t)n * esz + 511) / 512;
    start = ((last_used + 1 + 2047) / 2048) * 2048;
    end = ((backup_ent) / 2048) * 2048 - 1;            /* 1 MiB aligned end */
    if (end <= start || (end - start + 1) * 512 < MC_LIVE_MIN) return 1;
    {
        uint8_t *e = tab + (size_t)free_slot * esz;
        uint64_t s = seed ? seed : 0x9e3779b97f4a7c15ull;
        memset(e, 0, esz);
        memcpy(e, linux_type, 16);
        for (int k = 0; k < 16; k++) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; e[16 + k] = (uint8_t)s; }
        e[16 + 7] = (uint8_t)((e[16 + 7] & 0x0f) | 0x40);  /* a version 4 GUID */
        e[16 + 8] = (uint8_t)((e[16 + 8] & 0x3f) | 0x80);
        put64(e + 32, start);
        put64(e + 40, end);
        for (int k = 0; name[k]; k++) e[56 + 2 * k] = (uint8_t)name[k];
    }
    /* zero the new partition's first MiB, so nothing left on the stick from
       before looks like a file system there */
    memset(buf, 0, LIVE_CHUNK);
    for (uint64_t off = 0; off < (1u << 20); off += LIVE_CHUNK)
        if (io->write(dest, start * 512 + off, buf, LIVE_CHUNK)) { snprintf(why, (size_t)whylen, "writing failed"); return -1; }
    /* primary header: the new usable end and backup place, new CRCs */
    put64(hdr + 32, backup_lba);                        /* AlternateLBA */
    put64(hdr + 48, backup_ent - 1);                    /* LastUsableLBA */
    put32(hdr + 88, crc32_le(tab, (size_t)n * esz));
    put32(hdr + 16, 0);
    put32(hdr + 16, crc32_le(hdr, le32(hdr + 12)));
    /* the backup first (entries, header), then the primary */
    if (put_bytes(io, dest, backup_ent * 512, tab, n * esz, buf)) goto werr;
    {
        static uint8_t bh[512];
        memcpy(bh, hdr, 512);
        put64(bh + 24, backup_lba);                     /* MyLBA */
        put64(bh + 32, 1);                              /* AlternateLBA */
        put64(bh + 72, backup_ent);                     /* PartitionEntryLBA */
        put32(bh + 16, 0);
        put32(bh + 16, crc32_le(bh, le32(bh + 12)));
        if (put_bytes(io, dest, backup_lba * 512, bh, 512, buf)) goto werr;
    }
    if (put_bytes(io, dest, ent_lba * 512, tab, n * esz, buf)) goto werr;
    if (put_bytes(io, dest, 512, hdr, 512, buf)) goto werr;
    return 0;
werr:
    snprintf(why, (size_t)whylen, "writing failed");
    return -1;
}
