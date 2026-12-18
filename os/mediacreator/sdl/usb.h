/* SPDX-License-Identifier: GPL-2.0-or-later */
/* USB sticks: listing and opening for writing, per platform.
 * Linux: usb_linux.c (sysfs). Windows and Mac OS X: next, from Raspberry
 * Pi Imager's drive enumeration (Apache-2.0) behind this interface. */
#ifndef MC_USB_H
#define MC_USB_H

#include <stdio.h>

#include "../core/panes.h"

/* fill up to max removable disks (never the system disk); returns count */
int mc_usb_list(mc_dest *out, int max);
/* unmount its volumes and open the whole device for reading and writing */
FILE *mc_usb_open(const mc_dest *d);

#endif
