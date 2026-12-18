/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Until the Windows and Mac OS X drive listing lands (Raspberry Pi
 * Imager's drivelist, Apache-2.0): no sticks, ISO output only. */
#include "usb.h"

int mc_usb_list(mc_dest *out, int max) { (void)out; (void)max; return 0; }
FILE *mc_usb_open(const mc_dest *d) { (void)d; return NULL; }
