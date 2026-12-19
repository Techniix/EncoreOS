/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CD drives on Windows (see cdrom.h). Drives are the drive letters of
 * type DRIVE_CDROM, named from the drive's vendor and product
 * (IOCTL_STORAGE_QUERY_PROPERTY). Whether a disc is in, and whether it is
 * a new one, comes from IOCTL_STORAGE_CHECK_VERIFY2 and its media change
 * count, without spinning the disc up.
 *
 * The disc is read through the volume, \\.\D:. Windows can't read the
 * Mac's HFS file system, so the volume is "RAW"; FSCTL_ALLOW_EXTENDED_DASD_IO
 * lets reads go past what the file system claims, to the whole disc.
 * Volume reads must be whole sectors at sector offsets: mc_block (core)
 * turns them into byte-exact reads. The Media Creator already runs as
 * administrator (its manifest), which raw volume reads need.
 */
#include "cdrom.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <winioctl.h>

#include "../core/blockio.h"

static HANDLE open_volume(char letter, DWORD access)
{
    char path[] = "\\\\.\\A:";
    path[4] = letter;
    return CreateFileA(path, access, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
}

static void product(HANDLE h, char *out, int size)
{
    STORAGE_PROPERTY_QUERY q;
    BYTE buf[1024];
    DWORD ret = 0;
    out[0] = 0;
    memset(&q, 0, sizeof q);
    q.PropertyId = StorageDeviceProperty;
    q.QueryType = PropertyStandardQuery;
    if (!DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, buf, sizeof buf, &ret, NULL)) return;
    STORAGE_DEVICE_DESCRIPTOR *d = (STORAGE_DEVICE_DESCRIPTOR *)buf;
    char vendor[64] = "", model[64] = "";
    if (d->VendorIdOffset && d->VendorIdOffset < ret) snprintf(vendor, sizeof vendor, "%s", (char *)buf + d->VendorIdOffset);
    if (d->ProductIdOffset && d->ProductIdOffset < ret) snprintf(model, sizeof model, "%s", (char *)buf + d->ProductIdOffset);
    for (char *s = vendor + strlen(vendor); s > vendor && s[-1] == ' '; ) *--s = 0;
    for (char *s = model + strlen(model); s > model && s[-1] == ' '; ) *--s = 0;
    snprintf(out, size, "%s%s%s", vendor, vendor[0] && model[0] ? " " : "", model);
}

int mc_cd_list(mc_cd *out, int max)
{
    DWORD mask = GetLogicalDrives();
    int n = 0;
    for (int i = 0; i < 26 && n < max; i++) {
        if (!(mask & (1u << i))) continue;
        char root[4] = { (char)('A' + i), ':', '\\', 0 };
        if (GetDriveTypeA(root) != DRIVE_CDROM) continue;
        mc_cd *o = &out[n++];
        char name[80] = "";
        HANDLE h = open_volume((char)('A' + i), 0);   /* no access: queries only */
        DWORD changes = 0, ret = 0;
        o->has_disc = 0;
        o->stamp = 0;
        if (h != INVALID_HANDLE_VALUE) {
            product(h, name, sizeof name);
            if (DeviceIoControl(h, IOCTL_STORAGE_CHECK_VERIFY2, NULL, 0, &changes, sizeof changes, &ret, NULL)) {
                o->has_disc = 1;
                o->stamp = (uint64_t)changes + 1;
            }
            CloseHandle(h);
        }
        snprintf(o->name, sizeof o->name, "%.60s (%c:)", name[0] ? name : "CD Drive", 'A' + i);
        snprintf(o->path, sizeof o->path, "\\\\.\\%c:", 'A' + i);
    }
    return n;
}

struct cd {
    HANDLE h;
    mc_block block;
};

static int raw_read(void *p, uint64_t off, void *buf, uint32_t len)
{
    HANDLE h = (HANDLE)p;
    OVERLAPPED ov;
    DWORD got = 0;
    memset(&ov, 0, sizeof ov);
    ov.Offset = (DWORD)off;
    ov.OffsetHigh = (DWORD)(off >> 32);
    return ReadFile(h, buf, len, &got, &ov) && got == len ? 0 : -1;
}

static const mc_io raw_io = { raw_read, NULL, NULL };

int mc_cd_open(const char *path, const mc_io **io, void **hp, uint64_t *size, char *err, int errlen)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        snprintf(err, errlen, GetLastError() == ERROR_NOT_READY
                 ? "There is no disc in the CD drive, or it isn't ready yet. Wait a moment and try again."
                 : "The CD drive could not be opened. Start the Media Creator as an administrator.");
        return -1;
    }
    DWORD ret = 0;
    DeviceIoControl(h, FSCTL_ALLOW_EXTENDED_DASD_IO, NULL, 0, NULL, 0, &ret, NULL);
    uint64_t bytes = 0;
    uint32_t sector = 2048;
    GET_LENGTH_INFORMATION len;
    if (DeviceIoControl(h, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &len, sizeof len, &ret, NULL))
        bytes = (uint64_t)len.Length.QuadPart;
    DISK_GEOMETRY_EX geo;
    if (DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, NULL, 0, &geo, sizeof geo, &ret, NULL)) {
        if (!bytes) bytes = (uint64_t)geo.DiskSize.QuadPart;
        if (geo.Geometry.BytesPerSector >= 512) sector = geo.Geometry.BytesPerSector;
    }
    if (!bytes) {
        CloseHandle(h);
        snprintf(err, errlen, "There is no disc in the CD drive, or it can't be read.");
        return -1;
    }
    struct cd *c = calloc(1, sizeof *c);
    if (!c || mc_block_init(&c->block, &raw_io, h, sector, bytes, 64 * 1024)) {
        free(c);
        CloseHandle(h);
        snprintf(err, errlen, "There is not enough memory.");
        return -1;
    }
    c->h = h;
    *io = &mc_block_io;
    *hp = &c->block;    /* mc_cd_close finds c from it (offsetof) */
    *size = bytes;
    return 0;
}

void mc_cd_close(void *p)
{
    if (!p) return;
    struct cd *c = (struct cd *)((char *)p - offsetof(struct cd, block));
    mc_block_free(&c->block);
    CloseHandle(c->h);
    free(c);
}
