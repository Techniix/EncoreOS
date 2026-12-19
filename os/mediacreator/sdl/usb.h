/* SPDX-License-Identifier: GPL-2.0-or-later */
/* USB sticks: listing, and opening the whole device for writing.
 *   Linux: usb_linux.c (sysfs, udisks to unmount)
 *   Windows, Mac OS X: usb_drivelist.cpp (Raspberry Pi Imager's drive
 *   enumeration, vendor/drivelist, Apache-2.0)
 * Only removable, non-system disks are ever listed. */
#ifndef MC_USB_H
#define MC_USB_H

#include "../core/media.h"
#include "../core/panes.h"

#ifdef __cplusplus
extern "C" {
#endif

/* fill up to max removable disks (never the system disk); returns count */
int mc_usb_list(mc_dest *out, int max);
/* unmount (dismount) the stick's volumes and open the whole device for
 * reading and writing; 0 = ok, else err holds a sentence for the user.
 * I/O through *io must use sector-aligned buffers, offsets and sizes. */
int mc_usb_open(const mc_dest *d, const mc_io **io, void **h, char *err, int errlen);
void mc_usb_close(void *h);
/* does the file at path live on the stick (so erasing it would destroy
 * the file)? 0 when not, or when it can't be told */
int mc_usb_holds(const mc_dest *d, const char *path);
#ifdef __linux__
int mc_udisks_open(const char *dev, const char *mode, int flags);
#endif

#ifdef __cplusplus
}
#endif

#endif
