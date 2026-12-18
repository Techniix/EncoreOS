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
 */
#define _FILE_OFFSET_BITS 64
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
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
                printf("%s %llu %s\t%s\n", dev, (unsigned long long)s.base, info.volume, info.version);
                found = 1;
            }
        }
    }
    close(fd);
    return found;
}

int main(void)
{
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
