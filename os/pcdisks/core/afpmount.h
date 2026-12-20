/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The AppleShare mount record for one volume of the PC's AFP server, built
 * byte by byte in the 68K layout Mac OS expects (AFPXVolMountInfo, Inside
 * Macintosh: Files and Technote 1089), so it is the same whatever the
 * compiler's structure alignment. Portable; tested on Linux.
 */
#ifndef ENCOREOS_AFPMOUNT_H
#define ENCOREOS_AFPMOUNT_H

#include <stddef.h>
#include <stdint.h>

/* Builds the record for a guest connection to server (shown as the
 * server's name) at ip:port, volume macName (Mac OS Roman, at most 27
 * bytes). Returns its length, or 0 when it does not fit. */
size_t afp_mount_info(uint8_t *out, size_t cap, const char *server, const uint8_t ip[4], uint16_t port,
                      const char *macName);

#endif
