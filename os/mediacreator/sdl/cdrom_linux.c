/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CD drives on Linux (see cdrom.h): /sys/block/sr* lists them, with the
 * vendor and model; its size is the loaded disc's size (0 without a
 * disc). The disc is read through /dev/srN, which desktop systems let
 * the logged-in user open (udev's uaccess); otherwise udisks2 is asked
 * for a read-only descriptor (polkit), as for USB sticks.
 *
 * MC_SYSFS (default /sys) and MC_DEV (default /dev) let the tests use a
 * stand-in sysfs tree and a disc image in place of /dev/srN.
 */
#define _GNU_SOURCE
#include "cdrom.h"

#include <dirent.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "usb.h"

static const char *sysfs(void)
{
    const char *s = getenv("MC_SYSFS");
    return s && *s ? s : "/sys";
}

static int read_line(const char *path, char *out, int size)
{
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    if (!fgets(out, size, f)) { fclose(f); return -1; }
    fclose(f);
    out[strcspn(out, "\n")] = 0;
    for (int n = (int)strlen(out); n && out[n - 1] == ' '; n--) out[n - 1] = 0;
    return 0;
}

int mc_cd_list(mc_cd *out, int max)
{
    char dir[600];
    snprintf(dir, sizeof dir, "%s/block", sysfs());
    DIR *d = opendir(dir);
    if (!d) return 0;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) && n < max) {
        if (strncmp(e->d_name, "sr", 2)) continue;
        char p[900], v[128], vendor[64] = "", model[64] = "";
        snprintf(p, sizeof p, "%s/%.40s/device/vendor", dir, e->d_name);
        read_line(p, vendor, sizeof vendor);
        snprintf(p, sizeof p, "%s/%.40s/device/model", dir, e->d_name);
        read_line(p, model, sizeof model);
        snprintf(p, sizeof p, "%s/%.40s/size", dir, e->d_name);
        unsigned long long sectors = read_line(p, v, sizeof v) ? 0 : strtoull(v, NULL, 10);
        mc_cd *o = &out[n++];
        if (vendor[0] || model[0])
            snprintf(o->name, sizeof o->name, "%.24s%s%.24s", vendor, vendor[0] && model[0] ? " " : "", model);
        else
            snprintf(o->name, sizeof o->name, "CD drive %.40s", e->d_name);
        const char *dev = getenv("MC_DEV");
        snprintf(o->path, sizeof o->path, "%.180s/%.40s", dev && *dev ? dev : "/dev", e->d_name);
        o->has_disc = sectors > 0;
        o->stamp = sectors;
    }
    closedir(d);
    /* sr0, sr1, ... in order */
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && strcmp(out[j - 1].path, out[j].path) > 0; j--) {
            mc_cd t = out[j]; out[j] = out[j - 1]; out[j - 1] = t;
        }
    return n;
}

struct cd { int fd; };

static int cd_read(void *h, uint64_t off, void *buf, uint32_t len)
{
    int fd = ((struct cd *)h)->fd;
    uint8_t *p = buf;
    while (len) {
        ssize_t got = pread(fd, p, len, (off_t)off);
        if (got <= 0) return -1;
        p += got; off += (uint64_t)got; len -= (uint32_t)got;
    }
    return 0;
}

static const mc_io cd_io = { cd_read, NULL, NULL };

int mc_cd_open(const char *path, const mc_io **io, void **h, uint64_t *size, char *err, int errlen)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) fd = mc_udisks_open(path, "r", O_CLOEXEC);
    if (fd < 0) {
        snprintf(err, errlen, "The CD drive could not be opened. The Media Creator needs permission to read it.");
        return -1;
    }
    uint64_t bytes = 0;
    struct stat sb;
    if (ioctl(fd, BLKGETSIZE64, &bytes) || !bytes) {
        if (!fstat(fd, &sb) && S_ISREG(sb.st_mode)) bytes = (uint64_t)sb.st_size;   /* tests */
    }
    if (!bytes) {
        close(fd);
        snprintf(err, errlen, "There is no disc in the CD drive, or it can't be read.");
        return -1;
    }
    struct cd *c = malloc(sizeof *c);
    if (!c) { close(fd); snprintf(err, errlen, "There is not enough memory."); return -1; }
    c->fd = fd;
    posix_fadvise(fd, 0, 0, POSIX_FADV_SEQUENTIAL);
    *io = &cd_io;
    *h = c;
    *size = bytes;
    return 0;
}

void mc_cd_close(void *h)
{
    struct cd *c = h;
    if (!c) return;
    close(c->fd);
    free(c);
}
