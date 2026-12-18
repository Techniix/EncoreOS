/* SPDX-License-Identifier: GPL-2.0-or-later */
/* disccheck IMAGE...: print what the Media Creator's disc check finds,
 * one line per image: status, volume name, System version. Used by
 * tests/test_disc.sh against the Python reader. */
#include <stdio.h>

#include "../core/disc.h"

static int file_read(void *ctx, uint64_t off, void *buf, uint32_t len)
{
    FILE *f = ctx;
    if (fseeko(f, (off_t)off, SEEK_SET)) return -1;
    return fread(buf, 1, len, f) == len ? 0 : -1;
}

static const char *const names[] = {
    "ok", "unreadable", "not-mac", "hfs-plus", "no-system", "no-rom", "old-version", "damaged",
};

int main(int argc, char **argv)
{
    int bad = 0;
    for (int i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        mc_disc_info info;
        if (!f) { printf("unreadable\t\t\t%s\n", argv[i]); bad = 1; continue; }
        mc_disc_check(file_read, f, &info);
        fclose(f);
        printf("%s\t%s\t%s\t%s\n", names[info.status], info.volume, info.version, argv[i]);
        if (info.status != MC_DISC_OK) bad = 1;
    }
    return bad;
}
