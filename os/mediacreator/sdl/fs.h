/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Files and folders for the Media Creator's Choose dialog and output,
 * with every path in UTF-8 on every system (on Windows converted to and
 * from the wide-character API, so names in any language open).
 */
#ifndef MC_FS_H
#define MC_FS_H

#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#define MC_SEP '\\'
#else
#define MC_SEP '/'
#endif

typedef struct {
    char *name;        /* UTF-8, allocated */
    int is_dir;
    uint64_t size;     /* files */
} mc_fs_entry;

/* list a folder, hidden items left out; *out is allocated (mc_fs_free);
 * returns the count, or -1 when the folder can't be read */
int mc_fs_list(const char *dir, mc_fs_entry **out);
void mc_fs_free(mc_fs_entry *list, int n);

typedef struct {
    char name[96];     /* "Desktop", "Macintosh HD", "Local Disk (C:)" */
    char path[512];
    int kind;          /* MC_PLACE_ */
} mc_place;
enum { MC_PLACE_FOLDER, MC_PLACE_DISK, MC_PLACE_REMOVABLE };

/* the user's folders (home, Desktop, Documents, Downloads) and the disks
 * and volumes the system has mounted; returns the count */
int mc_fs_places(mc_place *out, int max);

const char *mc_fs_home(void);
/* is path a folder's root ("/", "C:\") */
int mc_fs_is_root(const char *path);
/* path of the enclosing folder, in place; 0 = changed */
int mc_fs_parent(char *path);
/* dir + name, with one separator */
void mc_fs_join(char *out, size_t size, const char *dir, const char *name);

FILE *mc_fopen(const char *path, const char *mode);
int mc_fs_exists(const char *path);
int mc_fs_remove(const char *path);
int mc_fs_is_dir(const char *path);
/* free bytes on the disk holding path's folder; UINT64_MAX when unknown */
uint64_t mc_fs_free_space(const char *path);

#endif
