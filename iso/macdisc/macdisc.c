/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * macdisc: find the user's Mac OS disc on EncoreOS install media.
 *
 * The Media Creator puts the user's disc image, unchanged, in the install
 * image's appended partition (MBR entry 4, type 0x83, also in the GPT;
 * iso/build-base.sh). Linux doesn't scan partition tables on optical
 * drives, so this reads entry 4 of the MBR itself on each whole disk and
 * checks what it points at with the Media Creator's own disc check
 * (os/mediacreator/core/disc.c).
 *
 *   macdisc     prints "DEVICE OFFSET VOLUME-NAME VERSION" for the first
 *               usable disc found; exit 1 if none
 *   macdisc --rom FILE OFFSET OUT
 *               copies the "Mac OS ROM" file of the disc at OFFSET in FILE
 *               (a device or image) to OUT (first start: macrt boots with
 *               the ROM from the user's own disc)
 *   macdisc --wrapper-system FILE OFFSET OUT
 *               writes to OUT the resource fork for the System file of the
 *               HFS wrapper around the user's HFS Plus Mac disk, built from
 *               the disc's own System file (mc_disc_read_wrapper_system:
 *               Mac OS starts up from HFS Plus through that code, which is
 *               Apple's and so comes from the user's disc; mkhfs -w)
 *   macdisc --volume FILE OFFSET
 *               prints where the disc's Mac OS volume starts, in bytes from
 *               OFFSET (0 for a disc copied as its HFS partition, the
 *               Apple_HFS partition's start for a whole disc): the session
 *               starts Mac OS from that volume through the virtio disk driver
 *   macdisc --installed FILE
 *               exit 0 if FILE holds a Mac OS that can start (blessed
 *               System Folder with System and Mac OS ROM, 9.0.4 or later):
 *               the session's check that the installation finished
 */
#define _FILE_OFFSET_BITS 64
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../../os/mediacreator/core/disc.h"

struct src { int fd; uint64_t base; };

static int rd(void *ctx, uint64_t off, void *buf, uint32_t len)
{
    struct src *s = ctx;
    return pread(s->fd, buf, len, (off_t)(s->base + off)) == (ssize_t)len ? 0 : -1;
}

static int check(const char *dev)
{
    int fd = open(dev, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    unsigned char mbr[512];
    int found = 0;
    if (pread(fd, mbr, 512, 0) == 512 && mbr[510] == 0x55 && mbr[511] == 0xaa) {
        const unsigned char *e = mbr + 446 + 3 * 16;
        uint32_t start = e[8] | e[9] << 8 | e[10] << 16 | (uint32_t)e[11] << 24;
        if (e[4] == 0x83 && start) {
            struct src s = { fd, (uint64_t)start * 512 };
            mc_disc_info info;
            mc_disc_check(rd, &s, &info);
            if (info.status == MC_DISC_OK) {
                /* the volume name may hold spaces: version and region follow a tab */
                printf("%s %llu %s\t%s\t%d\n", dev, (unsigned long long)s.base, info.volume, info.version,
                       info.region);
                found = 1;
            }
        }
    }
    close(fd);
    return found;
}

static int out_fd;

static int wr(void *ctx, const void *buf, uint32_t len)
{
    (void)ctx;
    return write(out_fd, buf, len) == (ssize_t)len ? 0 : -1;
}

int main(int argc, char **argv)
{
    if (argc == 5 && (!strcmp(argv[1], "--rom") || !strcmp(argv[1], "--wrapper-system"))) {
        int rom = !strcmp(argv[1], "--rom");
        struct src s = { open(argv[2], O_RDONLY | O_CLOEXEC), strtoull(argv[3], NULL, 0) };
        if (s.fd < 0) { perror(argv[2]); return 1; }
        out_fd = open(argv[4], O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        if (out_fd < 0) { perror(argv[4]); return 1; }
        long n = rom ? mc_disc_read_rom(rd, &s, wr, NULL) : mc_disc_read_wrapper_system(rd, &s, wr, NULL);
        if (n < 0 || fsync(out_fd) || close(out_fd)) {
            fprintf(stderr, rom ? "macdisc: could not copy the Mac OS ROM file\n"
                                : "macdisc: the disc's System file has no HFS wrapper startup code\n");
            unlink(argv[4]);
            return 1;
        }
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "--volume")) {
        struct src s = { open(argv[2], O_RDONLY | O_CLOEXEC), strtoull(argv[3], NULL, 0) };
        if (s.fd < 0) { perror(argv[2]); return 1; }
        mc_disc_info info;
        mc_disc_check(rd, &s, &info);
        if (info.status != MC_DISC_OK) return 1;
        printf("%llu\n", (unsigned long long)info.volume_offset);
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "--installed")) {
        struct src s = { open(argv[2], O_RDONLY | O_CLOEXEC), 0 };
        if (s.fd < 0) return 1;
        mc_disc_info info;
        mc_disc_check(rd, &s, &info);
        if (info.status != MC_DISC_OK) return 1;
        printf("%s\t%s\n", info.volume, info.version);
        return 0;
    }

    DIR *d = opendir("/sys/block");
    struct dirent *e;
    if (!d) return 1;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.' || !strncmp(e->d_name, "loop", 4) || !strncmp(e->d_name, "ram", 3))
            continue;
        char dev[300];
        snprintf(dev, sizeof dev, "/dev/%s", e->d_name);
        if (check(dev)) { closedir(d); return 0; }
    }
    closedir(d);
    return 1;
}
