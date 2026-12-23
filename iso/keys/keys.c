/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS: which Mac OS startup keys are held right now, read from the
 * kernel's input devices (EVIOCGKEY), for PCs whose firmware does not
 * let the boot loader see modifier keys (many UEFI PCs). Prints the
 * names the EncoreOS firmware and keyboard driver understand, separated
 * by commas ("shift", "option", "command", "control", letters), or
 * nothing.
 *
 *   keys [WAIT_MS]   watch for WAIT_MS (default 300): keyboards may still be
 *                    appearing, and a key counts if it is down at any point
 */
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static const struct { int code; const char *name; } names[] = {
    { KEY_LEFTSHIFT, "shift" }, { KEY_RIGHTSHIFT, "shift" },
    { KEY_LEFTALT, "option" }, { KEY_RIGHTALT, "option" },
    { KEY_LEFTMETA, "command" }, { KEY_RIGHTMETA, "command" },
    { KEY_LEFTCTRL, "control" }, { KEY_RIGHTCTRL, "control" },
    { KEY_SPACE, "space" }, { KEY_C, "c" }, { KEY_D, "d" }, { KEY_N, "n" },
    { KEY_P, "p" }, { KEY_R, "r" }, { KEY_T, "t" }, { KEY_V, "v" },
    { KEY_X, "x" }, { KEY_Z, "z" },
};

int main(int argc, char **argv)
{
    int wait_ms = argc > 1 ? atoi(argv[1]) : 300;
    unsigned char held[KEY_MAX / 8 + 1];
    char out[128] = "";
    const char *last = NULL;

    memset(held, 0, sizeof held);
    /* sample for the whole window and keep every key seen held: a key
       is reported once it is down at any sample */
    for (int t = 0; t <= wait_ms; t += 50) {
        DIR *d = opendir("/dev/input");
        struct dirent *e;
        while (d && (e = readdir(d))) {
            if (strncmp(e->d_name, "event", 5)) continue;
            char path[300];
            snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
            int fd = open(path, O_RDONLY | O_CLOEXEC);
            if (fd < 0) continue;
            unsigned char bits[KEY_MAX / 8 + 1] = {0}, state[KEY_MAX / 8 + 1] = {0};
            /* keyboards only: devices that have KEY_A */
            if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof bits), bits) >= 0 &&
                    (bits[KEY_A / 8] >> (KEY_A % 8) & 1)) {
                if (ioctl(fd, EVIOCGKEY(sizeof state), state) >= 0)
                    for (size_t i = 0; i < sizeof held; i++) held[i] |= state[i];
            }
            close(fd);
        }
        if (d) closedir(d);
        usleep(50000);
    }
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        int c = names[i].code;
        if (!(held[c / 8] >> (c % 8) & 1)) continue;
        /* the left and right key of a pair have one name, next to each
           other here ("p" must not be taken for part of "option") */
        if (last && !strcmp(last, names[i].name)) continue;
        last = names[i].name;
        if (*out) strncat(out, ",", sizeof out - strlen(out) - 1);
        strncat(out, last, sizeof out - strlen(out) - 1);
    }
    if (*out) puts(out);
    return 0;
}
