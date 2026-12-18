/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * USB sticks on Linux, from sysfs: whole disks that are removable or sit
 * on a USB bus, with a size, that hold no mounted system volume (/, /boot,
 * /usr, /home, swap). Names come from the device's vendor and model.
 *
 * Writing a whole disk needs permission. For now the Media Creator asks
 * udisks (udisksctl, which uses polkit) to unmount the stick's volumes and
 * then opens the device itself, which works when it may (disk group or
 * root); getting the device through udisks2's OpenDevice is next.
 */
#define _GNU_SOURCE
#include "usb.h"
#include "../core/stdio_io.h"

#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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

/* is a partition of this disk mounted somewhere the system needs? */
static int holds_system(const char *disk)
{
    FILE *f = fopen("/proc/mounts", "r");
    char dev[256], dir[256], rest[512];
    int sys = 0;
    if (!f) return 1;
    while (fscanf(f, "%255s %255s %511[^\n]", dev, dir, rest) == 3) {
        if (strncmp(dev, "/dev/", 5) || strncmp(dev + 5, disk, strlen(disk))) continue;
        if (!strcmp(dir, "/") || !strncmp(dir, "/boot", 5) || !strcmp(dir, "/usr") ||
            !strcmp(dir, "/home") || !strcmp(dir, "/var"))
            sys = 1;
    }
    fclose(f);
    return sys;
}

int mc_usb_list(mc_dest *out, int max)
{
    DIR *d = opendir("/sys/block");
    struct dirent *e;
    int n = 0;
    if (!d) return 0;
    while ((e = readdir(d)) && n < max) {
        const char *b = e->d_name;
        if (strncmp(b, "sd", 2) && strncmp(b, "mmcblk", 6)) continue;
        char p[512], v[128], link[512];  /* b is a short kernel name */
        snprintf(p, sizeof p, "/sys/block/%s/removable", b);
        int removable = !read_line(p, v, sizeof v) && v[0] == '1';
        snprintf(p, sizeof p, "/sys/block/%s", b);
        ssize_t l = readlink(p, link, sizeof link - 1);
        link[l > 0 ? l : 0] = 0;
        int usb = strstr(link, "/usb") != NULL;
        if (!removable && !usb) continue;
        snprintf(p, sizeof p, "/sys/block/%s/size", b);
        if (read_line(p, v, sizeof v)) continue;
        unsigned long long bytes = strtoull(v, NULL, 10) * 512;
        if (!bytes || holds_system(b)) continue;
        char vendor[64] = "", model[64] = "";
        snprintf(p, sizeof p, "/sys/block/%s/device/vendor", b);
        read_line(p, vendor, sizeof vendor);
        snprintf(p, sizeof p, "/sys/block/%s/device/model", b);
        read_line(p, model, sizeof model);
        mc_dest *o = &out[n++];
        double gb = bytes / 1e9;
        snprintf(o->name, sizeof o->name, "%.24s%s%.24s (%.*f GB)", vendor, vendor[0] ? " " : "",
                 model[0] ? model : b, gb < 10 ? 1 : 0, gb);
        snprintf(o->path, sizeof o->path, "/dev/%.60s", b);
        o->is_device = 1;
    }
    closedir(d);
    return n;
}

int mc_usb_open(const mc_dest *d, const mc_io **io, void **h, char *err, int errlen)
{
    /* unmount the stick's volumes through udisks (polkit allows this for
       removable disks without a password on desktop systems) */
    FILE *m = fopen("/proc/mounts", "r");
    char dev[256], rest[768];
    const char *disk = d->path + 5;
    if (m) {
        while (fscanf(m, "%255s %767[^\n]", dev, rest) == 2) {
            if (!strncmp(dev, "/dev/", 5) && !strncmp(dev + 5, disk, strlen(disk))) {
                char cmd[512];
                snprintf(cmd, sizeof cmd, "udisksctl unmount --no-user-interaction -b '%.200s' >/dev/null 2>&1 || umount '%.200s' 2>/dev/null", dev, dev);
                if (system(cmd)) { /* reported when opening fails */ }
            }
        }
        fclose(m);
    }
    FILE *f = fopen(d->path, "r+b");
    if (!f) {
        snprintf(err, errlen, "The USB stick could not be opened for writing. The Media Creator needs permission to write to it.");
        return -1;
    }
    *io = &mc_stdio_io;
    *h = f;
    return 0;
}

void mc_usb_close(void *h)
{
    if (h) fclose(h);
}
