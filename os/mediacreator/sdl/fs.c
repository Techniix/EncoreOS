/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Files and folders for the Media Creator (see fs.h). */
#ifndef _WIN32
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#define _FILE_OFFSET_BITS 64
#endif
#include "fs.h"

#include <stdlib.h>
#include <string.h>

static int by_name(const void *a, const void *b)
{
    const char *x = ((const mc_fs_entry *)a)->name, *y = ((const mc_fs_entry *)b)->name;
    for (;; x++, y++) {   /* ASCII case-insensitive, like the Finder's order */
        int cx = (unsigned char)*x, cy = (unsigned char)*y;
        if (cx >= 'A' && cx <= 'Z') cx += 32;
        if (cy >= 'A' && cy <= 'Z') cy += 32;
        if (cx != cy || !cx) return cx - cy;
    }
}

static int push(mc_fs_entry **list, int *n, int *cap, const char *name, int is_dir, uint64_t size)
{
    if (*n == *cap) {
        int c = *cap ? *cap * 2 : 64;
        mc_fs_entry *l = realloc(*list, (size_t)c * sizeof *l);
        if (!l) return -1;
        *list = l;
        *cap = c;
    }
    char *copy = malloc(strlen(name) + 1);
    if (!copy) return -1;
    strcpy(copy, name);
    (*list)[*n].name = copy;
    (*list)[*n].is_dir = is_dir;
    (*list)[*n].size = size;
    (*n)++;
    return 0;
}

void mc_fs_free(mc_fs_entry *list, int n)
{
    for (int i = 0; i < n; i++) free(list[i].name);
    free(list);
}

void mc_fs_join(char *out, size_t size, const char *dir, const char *name)
{
    size_t n = strlen(dir);
    int sep = n && (dir[n - 1] == MC_SEP || dir[n - 1] == '/');
    snprintf(out, size, "%s%s%s", dir, sep ? "" : (char[]){ MC_SEP, 0 }, name);
}

#ifdef _WIN32
/* ---------------- Windows ---------------- */
#include <windows.h>
#include <shlobj.h>
#include <knownfolders.h>

static wchar_t *wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = n > 0 ? malloc((size_t)n * sizeof *w) : NULL;
    if (w) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

static void narrow(const wchar_t *w, char *out, int size)
{
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, size, NULL, NULL)) out[0] = 0;
}

int mc_fs_list(const char *dir, mc_fs_entry **out)
{
    char pat[1100];
    mc_fs_join(pat, sizeof pat, dir, "*");
    wchar_t *wp = wide(pat);
    if (!wp) return -1;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wp, &fd);
    free(wp);
    *out = NULL;
    if (h == INVALID_HANDLE_VALUE) return -1;
    int n = 0, cap = 0;
    do {
        if (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) continue;
        if (fd.cFileName[0] == L'.') continue;
        char name[1024];
        narrow(fd.cFileName, name, sizeof name);
        if (!name[0]) continue;
        uint64_t size = (uint64_t)fd.nFileSizeHigh << 32 | fd.nFileSizeLow;
        if (push(out, &n, &cap, name, !!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY), size)) break;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (n) qsort(*out, (size_t)n, sizeof **out, by_name);
    return n;
}

static void known(mc_place *p, const KNOWNFOLDERID *id, const char *name)
{
    PWSTR w = NULL;
    p->path[0] = 0;
    if (SHGetKnownFolderPath(id, 0, NULL, &w) == S_OK) narrow(w, p->path, sizeof p->path);
    CoTaskMemFree(w);
    snprintf(p->name, sizeof p->name, "%s", name);
    p->kind = MC_PLACE_FOLDER;
}

int mc_fs_places(mc_place *out, int max)
{
    int n = 0;
    static const struct { const KNOWNFOLDERID *id; const char *name; } folders[] = {
        { &FOLDERID_Desktop, "Desktop" }, { &FOLDERID_Documents, "Documents" },
        { &FOLDERID_Downloads, "Downloads" }, { &FOLDERID_Profile, "Home" },
    };
    for (unsigned i = 0; i < sizeof folders / sizeof folders[0] && n < max; i++) {
        known(&out[n], folders[i].id, folders[i].name);
        if (out[n].path[0] && mc_fs_is_dir(out[n].path)) n++;
    }
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26 && n < max; i++) {
        if (!(mask & (1u << i))) continue;
        char root[4] = { (char)('A' + i), ':', '\\', 0 };
        UINT type = GetDriveTypeA(root);
        if (type == DRIVE_NO_ROOT_DIR || type == DRIVE_UNKNOWN) continue;
        wchar_t label[MAX_PATH + 1] = L"", wroot[4] = { (wchar_t)('A' + i), L':', L'\\', 0 };
        char l8[200] = "";
        /* no label lookup for empty floppy or CD drives: it can spin or prompt */
        if (type != DRIVE_REMOVABLE && type != DRIVE_CDROM &&
            GetVolumeInformationW(wroot, label, MAX_PATH + 1, NULL, NULL, NULL, NULL, 0))
            narrow(label, l8, sizeof l8);
        const char *what = type == DRIVE_CDROM ? "CD Drive" : type == DRIVE_REMOVABLE ? "Removable Disk"
                         : type == DRIVE_REMOTE ? "Network Drive" : "Local Disk";
        snprintf(out[n].name, sizeof out[n].name, "%.60s (%c:)", l8[0] ? l8 : what, 'A' + i);
        snprintf(out[n].path, sizeof out[n].path, "%s", root);
        out[n].kind = type == DRIVE_FIXED ? MC_PLACE_DISK : MC_PLACE_REMOVABLE;
        n++;
    }
    return n;
}

const char *mc_fs_home(void)
{
    static char home[512];
    if (!home[0]) {
        mc_place p;
        known(&p, &FOLDERID_Profile, "Home");
        snprintf(home, sizeof home, "%s", p.path[0] ? p.path : "C:\\");
    }
    return home;
}

int mc_fs_is_root(const char *path)
{
    return strlen(path) <= 3 && path[0] && path[1] == ':';
}

int mc_fs_parent(char *path)
{
    if (mc_fs_is_root(path)) return -1;
    size_t n = strlen(path);
    while (n > 3 && (path[n - 1] == '\\' || path[n - 1] == '/')) path[--n] = 0;
    char *a = strrchr(path, '\\'), *b = strrchr(path, '/');
    char *p = a > b ? a : b;
    if (!p) return -1;
    if (p - path <= 2) p[1] = 0;     /* "C:\" */
    else *p = 0;
    return 0;
}

FILE *mc_fopen(const char *path, const char *mode)
{
    wchar_t *wp = wide(path), *wm = wide(mode);
    FILE *f = wp && wm ? _wfopen(wp, wm) : NULL;
    free(wp);
    free(wm);
    return f;
}

static DWORD attrs(const char *path)
{
    wchar_t *wp = wide(path);
    DWORD a = wp ? GetFileAttributesW(wp) : INVALID_FILE_ATTRIBUTES;
    free(wp);
    return a;
}

int mc_fs_exists(const char *path) { return attrs(path) != INVALID_FILE_ATTRIBUTES; }

int mc_fs_is_dir(const char *path)
{
    DWORD a = attrs(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

int mc_fs_remove(const char *path)
{
    wchar_t *wp = wide(path);
    int r = wp && DeleteFileW(wp) ? 0 : -1;
    free(wp);
    return r;
}

uint64_t mc_fs_free_space(const char *path)
{
    char dir[1024];
    snprintf(dir, sizeof dir, "%s", path);
    if (!mc_fs_is_dir(dir)) mc_fs_parent(dir);
    wchar_t *wp = wide(dir);
    ULARGE_INTEGER avail;
    uint64_t r = wp && GetDiskFreeSpaceExW(wp, &avail, NULL, NULL) ? avail.QuadPart : UINT64_MAX;
    free(wp);
    return r;
}

#else
/* ---------------- Mac OS X and Linux ---------------- */
#include <dirent.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

int mc_fs_list(const char *dir, mc_fs_entry **out)
{
    DIR *d = opendir(dir);
    *out = NULL;
    if (!d) return -1;
    int n = 0, cap = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char full[2048];
        struct stat sb;
        mc_fs_join(full, sizeof full, dir, e->d_name);
        if (stat(full, &sb)) continue;   /* broken links */
        if (push(out, &n, &cap, e->d_name, S_ISDIR(sb.st_mode),
                 S_ISREG(sb.st_mode) ? (uint64_t)sb.st_size : 0)) break;
    }
    closedir(d);
    if (n) qsort(*out, (size_t)n, sizeof **out, by_name);
    return n;
}

const char *mc_fs_home(void)
{
    const char *h = getenv("HOME");
    return h && *h ? h : "/";
}

static int add(mc_place *out, int n, int max, const char *name, const char *path, int kind)
{
    if (n >= max || !mc_fs_is_dir(path)) return n;
    snprintf(out[n].name, sizeof out[n].name, "%s", name);
    snprintf(out[n].path, sizeof out[n].path, "%s", path);
    out[n].kind = kind;
    return n + 1;
}

/* every folder in dir as a volume (/Volumes, /media/USER, /run/media/USER) */
static int volumes_in(mc_place *out, int n, int max, const char *dir)
{
    mc_fs_entry *l;
    int k = mc_fs_list(dir, &l);
    for (int i = 0; i < k; i++) {
        if (!l[i].is_dir) continue;
        char p[1024];
        mc_fs_join(p, sizeof p, dir, l[i].name);
        n = add(out, n, max, l[i].name, p, MC_PLACE_REMOVABLE);
    }
    if (k > 0) mc_fs_free(l, k);
    return n;
}

int mc_fs_places(mc_place *out, int max)
{
    const char *home = mc_fs_home();
    char p[1024];
    int n = 0;
    static const char *const folders[] = { "Desktop", "Documents", "Downloads" };
    for (unsigned i = 0; i < 3; i++) {
        mc_fs_join(p, sizeof p, home, folders[i]);
        n = add(out, n, max, folders[i], p, MC_PLACE_FOLDER);
    }
    n = add(out, n, max, "Home", home, MC_PLACE_FOLDER);
#ifdef __APPLE__
    n = volumes_in(out, n, max, "/Volumes");
#else
    n = add(out, n, max, "Computer", "/", MC_PLACE_DISK);
    const char *user = getenv("USER");
    if (user && *user) {
        snprintf(p, sizeof p, "/media/%s", user);
        n = volumes_in(out, n, max, p);
        snprintf(p, sizeof p, "/run/media/%s", user);
        n = volumes_in(out, n, max, p);
    }
    n = volumes_in(out, n, max, "/mnt");
#endif
    return n;
}

int mc_fs_is_root(const char *path) { return !strcmp(path, "/"); }

int mc_fs_parent(char *path)
{
    size_t n = strlen(path);
    while (n > 1 && path[n - 1] == '/') path[--n] = 0;
    if (!strcmp(path, "/")) return -1;
    char *p = strrchr(path, '/');
    if (!p) return -1;
    if (p == path) p[1] = 0;
    else *p = 0;
    return 0;
}

FILE *mc_fopen(const char *path, const char *mode) { return fopen(path, mode); }

int mc_fs_exists(const char *path)
{
    struct stat sb;
    return !stat(path, &sb);
}

int mc_fs_is_dir(const char *path)
{
    struct stat sb;
    return !stat(path, &sb) && S_ISDIR(sb.st_mode);
}

int mc_fs_remove(const char *path) { return unlink(path); }

uint64_t mc_fs_free_space(const char *path)
{
    char dir[1024];
    snprintf(dir, sizeof dir, "%s", path);
    if (!mc_fs_is_dir(dir)) mc_fs_parent(dir);
    struct statvfs v;
    if (statvfs(dir, &v)) return UINT64_MAX;
    return (uint64_t)v.f_bavail * v.f_frsize;
}
#endif
