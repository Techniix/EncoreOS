/* SPDX-License-Identifier: GPL-2.0-or-later */
/* drmfb: see drmfb.h */
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "drmfb.h"

uint32_t *fb;
uint32_t W, H, pitch_px;
static uint32_t fb_id;
static int drm_fd = -1;

/* DRMFB_SHOT=FILE.ppm (tests): draw into memory at 1024x768 and write the
   picture on flush instead of using a display; keys return at once */
static const char *shot;

/* The display on one card; -1 when it has none that can be used. */
static int open_card(int fd)
{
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

int open_display(void)
{
    shot = getenv("DRMFB_SHOT");
    if (shot) {
        W = 1024; H = 768; pitch_px = W;
        fb = calloc((size_t)W * H, 4);
        return fb ? 0 : -1;
    }
    /* Not always card0: where the kernel starts with the firmware's own
     * picture (simpledrm), that is card0 until the graphics chip's driver
     * takes over as card1. With two chips, the one with a monitor. */
    for (int n = 0; n < 8; n++) {
        char path[24];
        snprintf(path, sizeof path, "/dev/dri/card%d", n);
        int fd = open(path, O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;
        if (open_card(fd) >= 0) return fd;
        close(fd);
    }
    return -1;
}

void flush_display(void)
{
    if (shot) {
        FILE *f = fopen(shot, "wb");
        if (!f) return;
        fprintf(f, "P6\n%u %u\n255\n", W, H);
        for (uint32_t i = 0; i < W * H; i++) {
            unsigned char px[3] = { fb[i] >> 16, fb[i] >> 8, fb[i] };
            fwrite(px, 1, 3, f);
        }
        fclose(f);
        return;
    }
    /* drivers that scan out from a copy (simpledrm on firmware
       framebuffers) need to be told the buffer changed */
    struct drm_mode_fb_dirty_cmd dirty = { .fb_id = fb_id };
    ioctl(drm_fd, DRM_IOCTL_MODE_DIRTYFB, &dirty);
}

/* the given keys from any keyboard */
int wait_key(const int *codes, int n_codes)
{
    if (shot) return n_codes ? codes[0] : -1;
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
    int got = -1;
    while (got < 0) {
        if (poll(p, n, -1) <= 0) continue;
        for (int i = 0; i < n && got < 0; i++) {
            if (!(p[i].revents & POLLIN)) continue;
            struct input_event ev;
            if (read(p[i].fd, &ev, sizeof ev) != sizeof ev) continue;
            if (ev.type != EV_KEY || ev.value == 0) continue;
            for (int k = 0; k < n_codes; k++)
                if (ev.code == codes[k]) got = ev.code;
        }
    }
    for (int i = 0; i < n; i++) close(p[i].fd);
    return got;
}

/* ---- pointer ----
 *
 * An original arrow (1 black outline, 2 white fill), drawn with the pixels
 * under it saved, so the screen can be redrawn by the caller between
 * moves. */
static const char *const arrow[] = {
    "1          ",
    "11         ",
    "121        ",
    "1221       ",
    "12221      ",
    "122221     ",
    "1222221    ",
    "12222221   ",
    "122222221  ",
    "1222222221 ",
    "12222211111",
    "1221221    ",
    "121 1221   ",
    "11  1221   ",
    "1    1221  ",
    "     1221  ",
    "      11   ",
};
enum { AW = 11, AH = 17 };
static uint32_t under[AH][AW];
static int cur_x = -1, cur_y = -1;

static void cursor_hide(void)
{
    if (cur_x < 0) return;
    for (int r = 0; r < AH; r++)
        for (int c = 0; c < AW; c++)
            if ((uint32_t)(cur_y + r) < H && (uint32_t)(cur_x + c) < W && arrow[r][c] != ' ')
                fb[(cur_y + r) * pitch_px + cur_x + c] = under[r][c];
    cur_x = -1;
}

static void cursor_show(int x, int y)
{
    for (int r = 0; r < AH; r++)
        for (int c = 0; c < AW; c++) {
            if ((uint32_t)(y + r) >= H || (uint32_t)(x + c) >= W || arrow[r][c] == ' ') continue;
            uint32_t *px = &fb[(y + r) * pitch_px + x + c];
            under[r][c] = *px;
            *px = arrow[r][c] == '1' ? 0x000000u : 0xFFFFFFu;
        }
    cur_x = x;
    cur_y = y;
}

int wait_input(const int *codes, int n_codes,
               int (*hit)(int x, int y, int down, void *arg), void *arg)
{
    if (shot) return n_codes ? codes[0] : -1;
    struct pollfd p[16];
    struct input_absinfo ax[16], ay[16];
    int n = 0;
    DIR *d = opendir("/dev/input");
    struct dirent *e;
    while (d && (e = readdir(d)) && n < 16) {
        if (strncmp(e->d_name, "event", 5)) continue;
        char path[300];
        snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
        int fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        p[n].fd = fd;
        p[n].events = POLLIN;
        if (ioctl(fd, EVIOCGABS(ABS_X), &ax[n]) || ax[n].maximum <= ax[n].minimum) ax[n].maximum = 0;
        if (ioctl(fd, EVIOCGABS(ABS_Y), &ay[n]) || ay[n].maximum <= ay[n].minimum) ay[n].maximum = 0;
        n++;
    }
    if (d) closedir(d);
    int x = W / 2, y = H / 2, got = -1;
    cursor_show(x, y);
    flush_display();
    while (got == -1) {
        if (poll(p, n, -1) <= 0) continue;
        int moved = 0;
        for (int i = 0; i < n && got == -1; i++) {
            if (!(p[i].revents & POLLIN)) continue;
            struct input_event ev;
            if (read(p[i].fd, &ev, sizeof ev) != sizeof ev) continue;
            if (ev.type == EV_REL && ev.code == REL_X) { x += ev.value; moved = 1; }
            else if (ev.type == EV_REL && ev.code == REL_Y) { y += ev.value; moved = 1; }
            else if (ev.type == EV_ABS && ev.code == ABS_X && ax[i].maximum) {
                x = (int)((long long)(ev.value - ax[i].minimum) * (W - 1) /
                          (ax[i].maximum - ax[i].minimum));
                moved = 1;
            } else if (ev.type == EV_ABS && ev.code == ABS_Y && ay[i].maximum) {
                y = (int)((long long)(ev.value - ay[i].minimum) * (H - 1) /
                          (ay[i].maximum - ay[i].minimum));
                moved = 1;
            } else if (ev.type == EV_KEY && (ev.code == BTN_LEFT || ev.code == BTN_TOUCH) &&
                       ev.value != 2 && hit) {
                cursor_hide();
                int r = hit(x, y, ev.value, arg);
                cursor_show(x, y);
                flush_display();
                if (r) got = DRMFB_CLICK;
            } else if (ev.type == EV_KEY && ev.value == 1) {
                for (int k = 0; k < n_codes; k++)
                    if (ev.code == codes[k]) got = ev.code;
            }
        }
        if (moved && got == -1) {
            if (x < 0) x = 0;
            if (y < 0) y = 0;
            if (x >= (int)W) x = W - 1;
            if (y >= (int)H) y = H - 1;
            cursor_hide();
            cursor_show(x, y);
            flush_display();
        }
    }
    cursor_hide();
    for (int i = 0; i < n; i++) close(p[i].fd);
    return got;
}
