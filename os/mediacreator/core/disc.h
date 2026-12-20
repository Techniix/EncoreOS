/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Media Creator: check the user's Mac OS disc image.
 *
 * Portable C99, no allocation beyond a few fixed buffers, so the same
 * file builds for Windows, Mac OS X, Linux and Mac OS 9 (Retro68). The
 * caller supplies a read callback, so the image can come from stdio, the
 * Mac File Manager or a CD device.
 *
 * Reference and test oracle: the Python reader in tools/encoreos/disk
 * and tools/encoreos/pipeline/inspect.py.
 */
#ifndef MC_DISC_H
#define MC_DISC_H

#include <stdint.h>

/* read len bytes at offset into buf; return 0 on success */
typedef int (*mc_read_fn)(void *ctx, uint64_t offset, void *buf, uint32_t len);

typedef enum {
    MC_DISC_OK = 0,
    MC_DISC_UNREADABLE,      /* the file could not be read */
    MC_DISC_NOT_MAC,         /* no HFS volume found */
    MC_DISC_HFS_PLUS,        /* no longer returned: HFS Plus volumes are checked like HFS */
    MC_DISC_NO_SYSTEM,       /* no blessed System Folder with a System file */
    MC_DISC_NO_ROM,          /* System Folder without "Mac OS ROM" (Old World) */
    MC_DISC_OLD_VERSION,     /* Mac OS earlier than 9.0.4 */
    MC_DISC_DAMAGED,         /* the Mac OS ROM file is not a boot script (e.g. all zeros) */
    MC_DISC_COMPRESSED,      /* a compressed .dmg: set by the front end (mc_is_udif), never by the check */
} mc_disc_status;

typedef struct {
    mc_disc_status status;
    char volume[32];         /* volume name, Mac Roman, NUL-terminated */
    char version[32];        /* System file's short version ("9.2.2"), or "" */
    int major, minor, bugfix;
    int region;              /* the System's 'vers' region code (0 US, 3 Germany, 14 Japan...), -1 unknown */
    uint64_t volume_offset;  /* where the HFS volume starts in the image */
} mc_disc_info;

/* Inspect an image. Always fills info->status; the other fields as far
 * as the check got. */
void mc_disc_check(mc_read_fn read, void *ctx, mc_disc_info *info);

/* write len bytes (the next part of a file being copied out); 0 on success */
typedef int (*mc_write_fn)(void *ctx, const void *buf, uint32_t len);

/* Copy the data fork of the blessed System Folder's "Mac OS ROM" file out
 * of an image that mc_disc_check found usable (the EncoreOS session puts
 * it next to the installed disk at first start). Returns the file's length,
 * or -1 if it could not be read. */
long mc_disc_read_rom(mc_read_fn read, void *ctx, mc_write_fn write, void *wctx);

/* Write the resource fork for the System file of an HFS wrapper around an
 * HFS Plus volume, built from the image's blessed System file: its own
 * wrapper startup code ('boot' 22460, as 'boot' 2), its 'KCHR' 0, 'itlb' 0
 * and 'itlc' 0 when present, and EncoreOS's 'vers' 1. The EncoreOS session
 * gives it to mkhfs -w so the user's Mac disk can start up from HFS Plus
 * (TN1150) without EncoreOS shipping Apple's code. Returns the fork's
 * length, or -1 (no such System file, or no 'boot' 22460 in it). */
long mc_disc_read_wrapper_system(mc_read_fn read, void *ctx, mc_write_fn write, void *wctx);

/* Is version a.b.c supported (9.0.4 or later)? */
int mc_disc_version_ok(int major, int minor, int bugfix);

#endif
