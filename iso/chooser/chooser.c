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
#include "../drmfb/drmfb.h"

/* list placement, percent of the screen (theme/make-theme.py LIST) */
#define LIST_L 28
#define LIST_T 33
#define LIST_W 44
#define LIST_H 30
#define ROW_H 38
#define HILITE 0xCCCCFFu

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
    flush_display();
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
        static const int keys[] = { KEY_UP, KEY_DOWN, KEY_ENTER, KEY_KPENTER };
        int k = wait_key(keys, 4);
        if (k == KEY_UP && sel > 0) sel--;
        else if (k == KEY_DOWN && sel < n - 1) sel++;
        else if (k == KEY_ENTER || k == KEY_KPENTER) return sel;
    }
}
