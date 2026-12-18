/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS startup splash (prototype): the first thing a PC shows after
 * the boot loader, standing in for the moment a Mac lights its screen.
 *
 * It takes the display with the kernel's DRM interface (raw ioctls, no
 * libdrm, so the initramfs needs nothing else), keeps the mode the
 * firmware and boot loader already set (no mode change, so no flicker),
 * and fills the screen with the classic 50% grey. Later stages (M6) add
 * the Happy Mac taken from the user's own disc at build time, and hand
 * the same framebuffer to `macrt` without a blank frame.
 *
 *   splash [SECONDS]     paint, keep the screen for SECONDS (default:
 *                        until killed), then exit
 */
#include <errno.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define GREY 0x00808080u

static int xioctl(int fd, unsigned long req, void *arg)
{
    int r;
    do r = ioctl(fd, req, arg); while (r == -1 && errno == EINTR);
    return r;
}

int main(int argc, char **argv)
{
    int hold = argc > 1 ? atoi(argv[1]) : -1;
    int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
    if (fd < 0) { perror("splash: /dev/dri/card0"); return 1; }
    ioctl(fd, DRM_IOCTL_SET_MASTER, 0);

    struct drm_mode_card_res res = {0};
    if (xioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res)) { perror("splash: resources"); return 1; }
    uint32_t conns[16], crtcs[16], encs[16], fbs[16];
    if (res.count_connectors > 16) res.count_connectors = 16;
    if (res.count_crtcs > 16) res.count_crtcs = 16;
    if (res.count_encoders > 16) res.count_encoders = 16;
    if (res.count_fbs > 16) res.count_fbs = 16;
    res.connector_id_ptr = (uintptr_t)conns;
    res.crtc_id_ptr = (uintptr_t)crtcs;
    res.encoder_id_ptr = (uintptr_t)encs;
    res.fb_id_ptr = (uintptr_t)fbs;
    if (xioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res)) { perror("splash: resources"); return 1; }

    /* the first connected connector, its current CRTC and mode */
    for (uint32_t i = 0; i < res.count_connectors; i++) {
        struct drm_mode_modeinfo modes[64];
        struct drm_mode_get_connector c = { .connector_id = conns[i] };
        if (xioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c)) continue;
        if (c.count_modes > 64) c.count_modes = 64;
        c.modes_ptr = (uintptr_t)modes;
        c.count_props = 0; c.count_encoders = 0;
        if (xioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c)) continue;
        if (c.connection != 1 || !c.count_modes) continue;

        struct drm_mode_get_encoder e = { .encoder_id = c.encoder_id };
        uint32_t crtc_id = 0;
        if (c.encoder_id && !xioctl(fd, DRM_IOCTL_MODE_GETENCODER, &e)) crtc_id = e.crtc_id;
        if (!crtc_id) crtc_id = crtcs[0];
        struct drm_mode_crtc crtc = { .crtc_id = crtc_id };
        xioctl(fd, DRM_IOCTL_MODE_GETCRTC, &crtc);
        struct drm_mode_modeinfo mode = crtc.mode_valid ? crtc.mode : modes[0];

        struct drm_mode_create_dumb db = { .width = mode.hdisplay, .height = mode.vdisplay, .bpp = 32 };
        if (xioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &db)) { perror("splash: dumb buffer"); return 1; }
        struct drm_mode_fb_cmd fb = { .width = db.width, .height = db.height, .pitch = db.pitch,
                                      .bpp = 32, .depth = 24, .handle = db.handle };
        if (xioctl(fd, DRM_IOCTL_MODE_ADDFB, &fb)) { perror("splash: framebuffer"); return 1; }
        struct drm_mode_map_dumb map = { .handle = db.handle };
        if (xioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &map)) { perror("splash: map"); return 1; }
        uint8_t *px = mmap(0, db.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, map.offset);
        if (px == MAP_FAILED) { perror("splash: mmap"); return 1; }
        for (uint32_t y = 0; y < db.height; y++) {
            uint32_t *row = (uint32_t *)(px + y * db.pitch);
            for (uint32_t x = 0; x < db.width; x++) row[x] = GREY;
        }
        struct drm_mode_crtc set = { .crtc_id = crtc_id, .fb_id = fb.fb_id,
                                     .set_connectors_ptr = (uintptr_t)&conns[i],
                                     .count_connectors = 1, .mode = mode, .mode_valid = 1 };
        if (xioctl(fd, DRM_IOCTL_MODE_SETCRTC, &set)) { perror("splash: set crtc"); return 1; }
        fprintf(stderr, "splash: %ux%u grey on connector %u\n", mode.hdisplay, mode.vdisplay, conns[i]);
        if (hold < 0) for (;;) pause();
        sleep(hold);
        return 0;
    }
    fprintf(stderr, "splash: no connected display\n");
    return 1;
}
