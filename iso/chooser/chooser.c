/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Startup Disk chooser, drawn from Linux (prototype).
 *
 * The boot loader shows the chooser when it can see the Option key
 * (BIOS PCs). Many UEFI PCs hide modifier keys from the boot loader, so
 * the initramfs checks the keys itself (keys/keys.c) and, when Option is
 * held, runs this program: the same Platinum "Startup Disk" window as the
 * GRUB theme (its background is written by theme/make-theme.py as raw
 * pixels), the entries drawn with the EncoreOS firmware's UI font
 * (guest/firmware/font_sys.c, from Fira Sans), arrow keys and Return
 * from the kernel's input devices. Another OS would be started by
 * setting the firmware's BootNext and restarting (boot-experience.md).
 *
 *   chooser BACKGROUND.bgra W H ICON.bgra ENTRY...
 *   exit status: the chosen entry's index (0-based), 255 on error
 */
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "font_sys.h"

/* list placement, percent of the screen (theme/make-theme.py LIST) */
#define LIST_L 28
#define LIST_T 33
#define LIST_W 44
#define LIST_H 30
#define ROW_H 38
#define HILITE 0xCCCCFFu

static uint32_t *fb;
static uint32_t W, H, pitch_px, fb_id;
static int drm_fd = -1;

static int open_display(void)
{
    int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
    if (fd < 0) return -1;
    ioctl(fd, DRM_IOCTL_SET_MASTER, 0);
    struct drm_mode_card_res res = {0};
    uint32_t conns[16], crtcs[16], encs[16], fbs[16];
    if (ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res)) return -1;
    if (res.count_connectors > 16) res.count_connectors = 16;
    if (res.count_crtcs > 16) res.count_crtcs = 16;
    if (res.count_encoders > 16) res.count_encoders = 16;
    if (res.count_fbs > 16) res.count_fbs = 16;
    res.connector_id_ptr = (uintptr_t)conns; res.crtc_id_ptr = (uintptr_t)crtcs;
    res.encoder_id_ptr = (uintptr_t)encs; res.fb_id_ptr = (uintptr_t)fbs;
    if (ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res)) return -1;
    for (uint32_t i = 0; i < res.count_connectors; i++) {
        struct drm_mode_modeinfo modes[64];
        struct drm_mode_get_connector c = { .connector_id = conns[i] };
        if (ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c)) continue;
        if (c.count_modes > 64) c.count_modes = 64;
        c.modes_ptr = (uintptr_t)modes; c.count_props = 0; c.count_encoders = 0;
        if (ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c) || c.connection != 1 || !c.count_modes) continue;
        struct drm_mode_get_encoder e = { .encoder_id = c.encoder_id };
        uint32_t crtc_id = 0;
        if (c.encoder_id && !ioctl(fd, DRM_IOCTL_MODE_GETENCODER, &e)) crtc_id = e.crtc_id;
        if (!crtc_id) crtc_id = crtcs[0];
        struct drm_mode_crtc crtc = { .crtc_id = crtc_id };
        ioctl(fd, DRM_IOCTL_MODE_GETCRTC, &crtc);
        struct drm_mode_modeinfo mode = crtc.mode_valid ? crtc.mode : modes[0];
        struct drm_mode_create_dumb db = { .width = mode.hdisplay, .height = mode.vdisplay, .bpp = 32 };
        if (ioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &db)) return -1;
        struct drm_mode_fb_cmd f = { .width = db.width, .height = db.height, .pitch = db.pitch,
                                     .bpp = 32, .depth = 24, .handle = db.handle };
        if (ioctl(fd, DRM_IOCTL_MODE_ADDFB, &f)) return -1;
        struct drm_mode_map_dumb map = { .handle = db.handle };
        if (ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &map)) return -1;
        fb = mmap(0, db.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, map.offset);
        if (fb == MAP_FAILED) return -1;
        W = db.width; H = db.height; pitch_px = db.pitch / 4;
        struct drm_mode_crtc set = { .crtc_id = crtc_id, .fb_id = f.fb_id,
                                     .set_connectors_ptr = (uintptr_t)&conns[i],
                                     .count_connectors = 1, .mode = mode, .mode_valid = 1 };
        if (ioctl(fd, DRM_IOCTL_MODE_SETCRTC, &set)) return -1;
        fb_id = f.fb_id;
        drm_fd = fd;
        return fd;
    }
    return -1;
}

static uint32_t *load(const char *path, size_t n)
{
    uint32_t *p = malloc(n * 4);
    int fd = open(path, O_RDONLY);
    if (fd < 0 || !p) return NULL;
    size_t got = 0;
    while (got < n * 4) {
        ssize_t r = read(fd, (char *)p + got, n * 4 - got);
        if (r <= 0) break;
        got += r;
    }
    close(fd);
    return got == n * 4 ? p : NULL;
}

static uint32_t blend(uint32_t a, uint32_t b, int k)    /* k/3 of b over a */
{
    uint32_t r = ((a >> 16 & 255) * (3 - k) + (b >> 16 & 255) * k) / 3;
    uint32_t g = ((a >> 8 & 255) * (3 - k) + (b >> 8 & 255) * k) / 3;
    uint32_t bl = ((a & 255) * (3 - k) + (b & 255) * k) / 3;
    return r << 16 | g << 8 | bl;
}

static void text(uint32_t x, uint32_t y, const char *s, const struct sys_font *f)
{
    for (; *s; s++) {
        unsigned c = (unsigned char)*s;
        if (c < 32 || c > 126) c = '?';
        const struct sys_glyph *g = &f->g[c - 32];
        for (int r = 0; r < f->height && y + r < H; r++)
            for (int b = 0; b < g->width && x + b < W; b++) {
                int k = g->rows[r] >> (2 * b) & 3;
                uint32_t *p = &fb[(y + r) * pitch_px + x + b];
                if (k) *p = blend(*p, 0, k);
            }
        x += g->width;
    }
}

static void draw(const uint32_t *bg, uint32_t bw, uint32_t bh, const uint32_t *icon,
                 char **entries, int n, int sel)
{
    for (uint32_t y = 0; y < H; y++) {           /* background, scaled */
        const uint32_t *src = bg + (y * bh / H) * bw;
        for (uint32_t x = 0; x < W; x++) fb[y * pitch_px + x] = src[x * bw / W] & 0xFFFFFF;
    }
    uint32_t lx = W * LIST_L / 100 + 4, ly = H * LIST_T / 100 + 4, lw = W * LIST_W / 100 - 8;
    uint32_t lh = H * LIST_H / 100 - 8;
    int rows = lh / (ROW_H + 2), first = sel >= rows ? sel - rows + 1 : 0;
    for (int i = first; i < n && i < first + rows; i++) {
        uint32_t top = ly + (i - first) * (ROW_H + 2);
        if (i == sel)
            for (uint32_t y = top; y < top + ROW_H; y++)
                for (uint32_t x = lx; x < lx + lw; x++) fb[y * pitch_px + x] = HILITE;
        if (icon)
            for (uint32_t y = 0; y < 32; y++)
                for (uint32_t x = 0; x < 32; x++) {
                    uint32_t p = icon[y * 32 + x], a = p >> 24;
                    uint32_t *d = &fb[(top + 3 + y) * pitch_px + lx + 4 + x];
                    if (a > 128) *d = p & 0xFFFFFF;
                }
        text(lx + 46, top + (ROW_H - font_bold.height) / 2, entries[i], &font_bold);
    }
    /* drivers that scan out from a copy (simpledrm on firmware
       framebuffers) need to be told the buffer changed */
    struct drm_mode_fb_dirty_cmd dirty = { .fb_id = fb_id };
    ioctl(drm_fd, DRM_IOCTL_MODE_DIRTYFB, &dirty);
}

/* arrow keys and Return from any keyboard */
static int read_keys(void)
{
    struct pollfd p[16];
    int n = 0;
    DIR *d = opendir("/dev/input");
    struct dirent *e;
    while (d && (e = readdir(d)) && n < 16) {
        if (strncmp(e->d_name, "event", 5)) continue;
        char path[300];
        snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
        int fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd >= 0) { p[n].fd = fd; p[n].events = POLLIN; n++; }
    }
    if (d) closedir(d);
    for (;;) {
        if (poll(p, n, -1) <= 0) continue;
        for (int i = 0; i < n; i++) {
            if (!(p[i].revents & POLLIN)) continue;
            struct input_event ev;
            if (read(p[i].fd, &ev, sizeof ev) != sizeof ev) continue;
            if (ev.type != EV_KEY || ev.value == 0) continue;
            if (ev.code == KEY_UP || ev.code == KEY_DOWN || ev.code == KEY_ENTER ||
                    ev.code == KEY_KPENTER)
                return ev.code;
        }
    }
}

int main(int argc, char **argv)
{
    if (argc < 6) { fprintf(stderr, "usage: chooser BG.bgra W H ICON.bgra ENTRY...\n"); return 255; }
    uint32_t bw = atoi(argv[2]), bh = atoi(argv[3]);
    uint32_t *bg = load(argv[1], (size_t)bw * bh), *icon = load(argv[4], 32 * 32);
    if (!bg) { fprintf(stderr, "chooser: cannot read %s\n", argv[1]); return 255; }
    if (open_display() < 0) { fprintf(stderr, "chooser: no display\n"); return 255; }
    char **entries = argv + 5;
    int n = argc - 5, sel = 0;
    for (;;) {
        draw(bg, bw, bh, icon, entries, n, sel);
        int k = read_keys();
        if (k == KEY_UP && sel > 0) sel--;
        else if (k == KEY_DOWN && sel < n - 1) sel++;
        else if (k == KEY_ENTER || k == KEY_KPENTER) return sel;
    }
}
