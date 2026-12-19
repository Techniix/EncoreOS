/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CD drives on Mac OS X (see cdrom.h). A disc in a drive is an IOMedia
 * object of class IOCDMedia (IODVDMedia for a DVD); its whole-media BSD
 * name gives /dev/rdiskN, the drive's vendor and product come from the
 * parent's "Device Characteristics". Only drives holding a disc appear
 * (macOS has no media object for an empty drive).
 *
 * macOS mounts a Mac OS 9 CD as usual, and lets it be read raw while
 * mounted, but /dev/rdiskN is readable by administrators only: the disc
 * is opened through authopen with a read-only right (the same helper as
 * for USB sticks, usb_drivelist.cpp). Raw reads are whole blocks at block
 * offsets; mc_block (core) makes them byte-exact.
 */
#include "cdrom.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOBSD.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/storage/IOMedia.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/disk.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "../core/blockio.h"

extern "C" int mc_mac_authopen(const char *path, int flags, const char *prompt);

static void cfstr(CFTypeRef v, char *out, int size)
{
    out[0] = 0;
    if (v && CFGetTypeID(v) == CFStringGetTypeID())
        CFStringGetCString((CFStringRef)v, out, size, kCFStringEncodingUTF8);
}

static void list_class(const char *cls, mc_cd *out, int *n, int max)
{
    io_iterator_t it;
    if (IOServiceGetMatchingServices(MACH_PORT_NULL, IOServiceMatching(cls), &it) != KERN_SUCCESS) return;
    io_object_t o;
    while (*n < max && (o = IOIteratorNext(it))) {
        CFTypeRef whole = IORegistryEntryCreateCFProperty(o, CFSTR(kIOMediaWholeKey), kCFAllocatorDefault, 0);
        CFTypeRef bsd = IORegistryEntryCreateCFProperty(o, CFSTR(kIOBSDNameKey), kCFAllocatorDefault, 0);
        CFTypeRef size = IORegistryEntryCreateCFProperty(o, CFSTR(kIOMediaSizeKey), kCFAllocatorDefault, 0);
        CFTypeRef dc = IORegistryEntrySearchCFProperty(o, kIOServicePlane, CFSTR("Device Characteristics"),
                                                       kCFAllocatorDefault,
                                                       kIORegistryIterateRecursively | kIORegistryIterateParents);
        char name[64] = "", vendor[64] = "", model[64] = "";
        cfstr(bsd, name, sizeof name);
        if (dc && CFGetTypeID(dc) == CFDictionaryGetTypeID()) {
            cfstr(CFDictionaryGetValue((CFDictionaryRef)dc, CFSTR("Vendor Name")), vendor, sizeof vendor);
            cfstr(CFDictionaryGetValue((CFDictionaryRef)dc, CFSTR("Product Name")), model, sizeof model);
        }
        long long bytes = 0;
        if (size && CFGetTypeID(size) == CFNumberGetTypeID())
            CFNumberGetValue((CFNumberRef)size, kCFNumberLongLongType, &bytes);
        if (name[0] && whole == kCFBooleanTrue) {
            mc_cd *c = &out[(*n)++];
            if (vendor[0] || model[0])
                snprintf(c->name, sizeof c->name, "%.30s%s%.30s", vendor, vendor[0] && model[0] ? " " : "", model);
            else
                snprintf(c->name, sizeof c->name, "CD drive (%s)", name);
            snprintf(c->path, sizeof c->path, "/dev/r%s", name);
            c->has_disc = 1;
            c->stamp = (uint64_t)bytes;
        }
        if (whole) CFRelease(whole);
        if (bsd) CFRelease(bsd);
        if (size) CFRelease(size);
        if (dc) CFRelease(dc);
        IOObjectRelease(o);
    }
    IOObjectRelease(it);
}

extern "C" int mc_cd_list(mc_cd *out, int max)
{
    int n = 0;
    list_class("IOCDMedia", out, &n, max);
    list_class("IODVDMedia", out, &n, max);
    return n;
}

struct cd {
    int fd;
    mc_block block;
};

static int raw_read(void *h, uint64_t off, void *buf, uint32_t len)
{
    int fd = (int)(intptr_t)h;
    uint8_t *p = (uint8_t *)buf;
    while (len) {
        ssize_t got = pread(fd, p, len, (off_t)off);
        if (got <= 0) return -1;
        p += got; off += (uint64_t)got; len -= (uint32_t)got;
    }
    return 0;
}

static const mc_io raw_io = { raw_read, NULL, NULL };

/* The descriptor authopen gave for the disc last opened: the disc check
 * and the copy both open it, and the administrator password is asked for
 * once per disc, not each time. Dropped when another disc is opened. */
static char kept_path[256];
static int kept_fd = -1;

static int open_disc(const char *path)
{
    if (kept_fd >= 0 && !strcmp(kept_path, path)) {
        uint32_t block;
        if (!ioctl(kept_fd, DKIOCGETBLOCKSIZE, &block)) return dup(kept_fd);
        close(kept_fd);   /* ejected */
        kept_fd = -1;
    }
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) fd = mc_mac_authopen(path, O_RDONLY, "EncoreOS Media Creator needs to read the Mac OS CD.");
    if (fd < 0) return -1;
    if (kept_fd >= 0) close(kept_fd);
    kept_fd = dup(fd);
    snprintf(kept_path, sizeof kept_path, "%s", path);
    return fd;
}

extern "C" int mc_cd_open(const char *path, const mc_io **io, void **hp, uint64_t *size, char *err, int errlen)
{
    int fd = open_disc(path);
    if (fd < 0) {
        snprintf(err, errlen, "The CD could not be opened. Enter an administrator name and password when asked.");
        return -1;
    }
    uint32_t block = 0;
    uint64_t count = 0;
    if (ioctl(fd, DKIOCGETBLOCKSIZE, &block) || ioctl(fd, DKIOCGETBLOCKCOUNT, &count) || !block || !count) {
        close(fd);
        snprintf(err, errlen, "There is no disc in the CD drive, or it can't be read.");
        return -1;
    }
    struct cd *c = (struct cd *)calloc(1, sizeof *c);
    if (!c || mc_block_init(&c->block, &raw_io, (void *)(intptr_t)fd, block, (uint64_t)block * count, 64 * 1024)) {
        free(c);
        close(fd);
        snprintf(err, errlen, "There is not enough memory.");
        return -1;
    }
    fcntl(fd, F_NOCACHE, 1);
    c->fd = fd;
    *io = &mc_block_io;
    *hp = &c->block;
    *size = (uint64_t)block * count;
    return 0;
}

extern "C" void mc_cd_close(void *p)
{
    if (!p) return;
    struct cd *c = (struct cd *)((char *)p - offsetof(struct cd, block));
    mc_block_free(&c->block);
    close(c->fd);
    free(c);
}
