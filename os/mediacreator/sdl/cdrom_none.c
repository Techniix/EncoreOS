/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Systems without a CD drive backend: disc images only. */
#include <stdio.h>

#include "cdrom.h"

int mc_cd_list(mc_cd *out, int max) { (void)out; (void)max; return 0; }
int mc_cd_open(const char *path, const mc_io **io, void **h, uint64_t *size, char *err, int errlen)
{
    (void)path; (void)io; (void)h; (void)size;
    snprintf(err, errlen, "Reading CDs is not available on this system.");
    return -1;
}
void mc_cd_close(void *h) { (void)h; }
