/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * drmfb: a full-screen dumb framebuffer on the first connected display
 * (KMS, no libdrm) and keys from the kernel's input devices. Shared by
 * the initramfs's chooser (iso/chooser) and the session's alerts
 * (os/session-tools/alert.c). DRMFB_SHOT=FILE.ppm draws into memory
 * (1024x768) and writes the picture instead, for tests.
 */
#ifndef DRMFB_H
#define DRMFB_H
#include <stdint.h>

extern uint32_t *fb;              /* XRGB8888 pixels */
extern uint32_t W, H, pitch_px;   /* size, row length in pixels */

int open_display(void);           /* -1 if there is no display */
void flush_display(void);         /* tell copy-scanout drivers it changed */
/* wait for one of the given key codes (linux/input.h), return it */
int wait_key(const int *codes, int n);

#endif
