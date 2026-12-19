/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CD drives as a source: the Mac OS 9 install CD in the PC's drive (or a
 * USB one) is read sector by sector, exactly as a disc image of it would
 * be, so the disc check, the media job and the install media are the same.
 *   Linux:    cdrom_linux.c  (/sys/block/sr*, /dev/srN; udisks if needed)
 *   Windows:  cdrom_win.c    (CD drive letters, \\.\D: read in sectors)
 *   Mac OS X: cdrom_mac.cpp  (IOCDMedia/IODVDMedia, /dev/rdiskN through
 *                             authopen: macOS lets only administrators read
 *                             raw disks)
 */
#ifndef MC_CDROM_H
#define MC_CDROM_H

#include <stdint.h>

#include "../core/media.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char name[96];      /* "HL-DT-ST DVDRAM GH24NSD1 (D:)" */
    char path[256];     /* "/dev/sr0", "\\.\D:", "/dev/rdisk3" */
    int has_disc;
    uint64_t stamp;     /* changes when another disc is put in (its size) */
} mc_cd;

/* the CD and DVD drives, with or without a disc (macOS: drives holding a
 * disc); returns the count. Quick: no disc is read. */
int mc_cd_list(mc_cd *out, int max);
/* open the disc in a drive for reading; its size in *size. 0 = ok, else
 * err holds a sentence for the user. Reads through *io are byte-exact. */
int mc_cd_open(const char *path, const mc_io **io, void **h, uint64_t *size, char *err, int errlen);
void mc_cd_close(void *h);

#ifdef __cplusplus
}
#endif

#endif
