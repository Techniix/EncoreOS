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

int open_display(void)
{
    shot = getenv("DRMFB_SHOT");
    if (shot) {
        W = 1024; H = 768; pitch_px = W;
        fb = calloc((size_t)W * H, 4);
        return fb ? 0 : -1;
    }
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
