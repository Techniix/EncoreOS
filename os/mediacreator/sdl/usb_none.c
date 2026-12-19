/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Systems without a USB stick backend: ISO output only. */
#include <stdio.h>

#include "usb.h"

int mc_usb_list(mc_dest *out, int max) { (void)out; (void)max; return 0; }
int mc_usb_open(const mc_dest *d, const mc_io **io, void **h, char *err, int errlen)
{
    (void)d; (void)io; (void)h;
    snprintf(err, errlen, "Writing USB sticks is not available on this system.");
    return -1;
}
void mc_usb_close(void *h) { (void)h; }
int mc_usb_holds(const mc_dest *d, const char *path) { (void)d; (void)path; return 0; }
