/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS: the PC's other operating systems for the Startup Disk
 * chooser, from the UEFI boot entries (UEFI 2.x, 3.1.3 "Load Options").
 *
 *   efiboot list        one line per active entry that starts a system
 *                       (not this boot, not firmware or network
 *                       entries): "XXXX<TAB>description"
 *   efiboot next XXXX   set BootNext, so the next restart starts that entry
 *
 * Needs efivarfs at /sys/firmware/efi/efivars (the init mounts it). On a
 * BIOS PC there are no entries; other systems are found another way
 * there (to do).
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define VARS "/sys/firmware/efi/efivars"
#define GLOBAL "8be4df61-93ca-11d2-aa0d-00e098032b8c"
#define LOAD_OPTION_ACTIVE 1

/* the entry this boot came from (EncoreOS itself) */
static int boot_current(void)
{
    unsigned char b[8];
    int fd = open(VARS "/BootCurrent-" GLOBAL, O_RDONLY);
    if (fd < 0) return -1;
    ssize_t n = read(fd, b, sizeof b);
    close(fd);
    return n >= 6 ? b[4] | b[5] << 8 : -1;
}

/* firmware and network entries are not systems the user would pick */
static int is_system(const char *desc)
{
    static const char *const skip[] = { "UiApp", "Boot Manager", "Shell", "PXE", "HTTP",
                                        "Setup", "Diagnostic", "EncoreOS", 0 };
    for (int i = 0; skip[i]; i++) if (strstr(desc, skip[i])) return 0;
    return *desc != 0;
}

static int list(void)
{
    int current = boot_current();
    DIR *d = opendir(VARS);
    struct dirent *e;
    if (!d) { perror("efiboot: " VARS); return 1; }
    while ((e = readdir(d))) {
        unsigned num;
        char tail[64];
        if (sscanf(e->d_name, "Boot%4X-%63s", &num, tail) != 2 || strcmp(tail, GLOBAL)) continue;
        if (strlen(e->d_name) != 4 + 4 + 1 + strlen(GLOBAL)) continue;
        char path[512];
        snprintf(path, sizeof path, VARS "/%s", e->d_name);
        unsigned char buf[4096];
        int fd = open(path, O_RDONLY);
        if (fd < 0) continue;
        ssize_t n = read(fd, buf, sizeof buf);
        close(fd);
        /* 4 bytes of variable attributes, then EFI_LOAD_OPTION:
           UINT32 Attributes, UINT16 FilePathListLength, CHAR16 Description[] */
        if (n < 4 + 6 + 2 || (int)num == current) continue;
        uint32_t attr = buf[4] | buf[5] << 8 | buf[6] << 16 | (uint32_t)buf[7] << 24;
        if (!(attr & LOAD_OPTION_ACTIVE)) continue;
        char desc[256];
        size_t k = 0;
        for (ssize_t i = 10; i + 1 < n && k < sizeof desc - 1; i += 2) {
            uint16_t c = buf[i] | buf[i + 1] << 8;
            if (!c) break;
            desc[k++] = c < 128 ? (char)c : '?';
        }
        desc[k] = 0;
        if (!is_system(desc)) continue;
        printf("%04X\t%s\n", num, desc);
    }
    closedir(d);
    return 0;
}

static int next(const char *hex)
{
    unsigned num;
    if (sscanf(hex, "%4X", &num) != 1) return 1;
    char path[256];
    snprintf(path, sizeof path, VARS "/BootNext-" GLOBAL);
    /* efivarfs files may be immutable; clear the flag on an existing one */
    int fd = open(path, O_RDONLY);
    if (fd >= 0) {
        int flags;
        if (ioctl(fd, FS_IOC_GETFLAGS, &flags) == 0) {
            flags &= ~FS_IMMUTABLE_FL;
            ioctl(fd, FS_IOC_SETFLAGS, &flags);
        }
        close(fd);
    }
    unsigned char buf[6] = { 7, 0, 0, 0, num & 255, num >> 8 };   /* NV|BS|RT, UINT16 */
    fd = open(path, O_WRONLY | O_CREAT, 0644);
    if (fd < 0 || write(fd, buf, sizeof buf) != (ssize_t)sizeof buf) {
        perror("efiboot: BootNext");
        return 1;
    }
    close(fd);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "list")) return list();
    if (argc == 3 && !strcmp(argv[1], "next")) return next(argv[2]);
    fprintf(stderr, "usage: efiboot list | efiboot next XXXX\n");
    return 2;
}
