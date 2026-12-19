/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * USB sticks on Linux, from sysfs: whole disks that are removable or sit
 * on a USB bus, with a size, that hold no mounted system volume (/, /boot,
 * /usr, /home, swap). Names come from the device's vendor and model.
 *
 * Writing a whole disk needs permission. The Media Creator asks udisks
 * (udisksctl, which uses polkit) to unmount the stick's volumes, then asks
 * udisks2 for the open device (org.freedesktop.UDisks2.Block.OpenDevice,
 * through sd-bus when built with libsystemd): polkit asks the user for
 * their password the desktop's way and udisks passes back a descriptor,
 * so the program itself never runs as root. Without sd-bus, or if udisks
 * refuses, it opens the device itself (works for root or the disk group).
 */
#define _GNU_SOURCE
#include "usb.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#ifdef HAVE_SDBUS
#include <systemd/sd-bus.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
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
        o->size = bytes;
        o->holds_source = 0;
    }
    closedir(d);
    return n;
}

/* positioned I/O on a descriptor (from udisks or open()) */
struct fd_dev { int fd; };

static int f_read(void *h, uint64_t off, void *buf, uint32_t len)
{
    return pread(((struct fd_dev *)h)->fd, buf, len, (off_t)off) == (ssize_t)len ? 0 : -1;
}

static int f_write(void *h, uint64_t off, const void *buf, uint32_t len)
{
    return pwrite(((struct fd_dev *)h)->fd, buf, len, (off_t)off) == (ssize_t)len ? 0 : -1;
}

static int f_flush(void *h)
{
    int fd = ((struct fd_dev *)h)->fd;
    if (fsync(fd)) return -1;
    /* drop the cached pages so verification reads the stick itself */
    posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
    return 0;
}

static const mc_io fd_io = { f_read, f_write, f_flush };

/* ask udisks2 for an open descriptor of /dev/NAME (polkit asks the user
 * when needed); mode "r" or "rw". -1 when udisks is missing or refuses. */
int mc_udisks_open(const char *dev, const char *mode, int flags)
{
#ifdef HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_message *reply = NULL;
    sd_bus_error e = SD_BUS_ERROR_NULL;
    char path[128];
    int fd = -1;
    if (strncmp(dev, "/dev/", 5)) return -1;
    snprintf(path, sizeof path, "/org/freedesktop/UDisks2/block_devices/%.60s", dev + 5);
    if (sd_bus_open_system(&bus) < 0) return -1;
    if (sd_bus_call_method(bus, "org.freedesktop.UDisks2", path, "org.freedesktop.UDisks2.Block",
                           "OpenDevice", &e, &reply, "sa{sv}", mode, 1, "flags", "i", flags) >= 0) {
        int got;
        if (sd_bus_message_read(reply, "h", &got) >= 0) fd = fcntl(got, F_DUPFD_CLOEXEC, 3);
    }
    sd_bus_error_free(&e);
    sd_bus_message_unref(reply);
    sd_bus_unref(bus);
    return fd;
#else
    (void)dev; (void)mode; (void)flags;
    return -1;
#endif
}

/* does the file at path live on the disk dest (one of its partitions)? */
int mc_usb_holds(const mc_dest *dest, const char *path)
{
    struct stat sb;
    char link[600], sysdev[96];
    if (!dest->is_device || !path || !*path || stat(path, &sb)) return 0;
    snprintf(sysdev, sizeof sysdev, "/sys/dev/block/%u:%u", major(sb.st_dev), minor(sb.st_dev));
    ssize_t l = readlink(sysdev, link, sizeof link - 1);
    if (l <= 0) return 0;
    link[l] = 0;
    /* .../block/sdb/sdb1 or .../block/sdb */
    const char *disk = dest->path + 5;
    char a[80], b[80];
    snprintf(a, sizeof a, "/%.60s/", disk);
    snprintf(b, sizeof b, "/%.60s", disk);
    size_t n = strlen(link), m = strlen(b);
    return strstr(link, a) != NULL || (n >= m && !strcmp(link + n - m, b));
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
    int fd = mc_udisks_open(d->path, "rw", O_EXCL | O_CLOEXEC);
    if (fd < 0) fd = open(d->path, O_RDWR | O_EXCL | O_CLOEXEC);
    if (fd < 0) {
        snprintf(err, errlen, "The USB stick could not be opened for writing. The Media Creator needs permission to write to it.");
        return -1;
    }
    struct fd_dev *f = malloc(sizeof *f);
    if (!f) { close(fd); snprintf(err, errlen, "There is not enough memory."); return -1; }
    f->fd = fd;
    *io = &fd_io;
    *h = f;
    return 0;
}

void mc_usb_close(void *h)
{
    struct fd_dev *f = h;
    if (!f) return;
    close(f->fd);
    free(f);
}
