/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * zapkey: restart a frozen Mac OS from the keyboard.
 *
 *   zapkey QMP_SOCKET
 *
 * Mac OS 9 has no memory protection: one program can freeze the whole
 * Mac, and on a real Mac the way out was the restart key combination
 * (Control-Command-Power). On a PC the same is Control-Alt-Delete held for
 * two seconds, or Control-Windows(Command)-Power: zapkey watches every
 * keyboard (without taking it from macrt) and, when either is held, asks
 * macrt to reset over QMP. Mac OS then starts again, and checks its disk
 * itself because it was not shut down properly, as after a crash on a real
 * Mac. Only Mac OS restarts; the PC and EncoreOS keep running.
 */
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define MAXDEV 32

static int is_keyboard(int fd)
{
    unsigned long keys[KEY_MAX / (8 * sizeof(long)) + 1] = { 0 };
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys) < 0) return 0;
#define HAS(k) (keys[(k) / (8 * sizeof(long))] >> ((k) % (8 * sizeof(long))) & 1)
    return HAS(KEY_LEFTCTRL) && HAS(KEY_DELETE);
}

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static int qmp_reset(const char *path)
{
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    snprintf(sa.sun_path, sizeof sa.sun_path, "%s", path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0 || connect(fd, (struct sockaddr *)&sa, sizeof sa)) { if (fd >= 0) close(fd); return -1; }
    static const char msg[] = "{\"execute\":\"qmp_capabilities\"}\n{\"execute\":\"system_reset\"}\n";
    char buf[512];
    int ok = write(fd, msg, sizeof msg - 1) == (ssize_t)(sizeof msg - 1);
    usleep(200000);
    (void)!read(fd, buf, sizeof buf);
    close(fd);
    return ok ? 0 : -1;
}

int main(int argc, char **argv)
{
    if (argc != 2) { fprintf(stderr, "usage: zapkey QMP_SOCKET\n"); return 2; }
    struct pollfd p[MAXDEV];
    int n = 0;
    double rescan = 0;
    int ctrl = 0, alt = 0, meta = 0, del = 0, power = 0;
    double since = 0;
    for (;;) {
        if (now() >= rescan) {          /* keyboards plugged in later */
            for (int i = 0; i < n; i++) close(p[i].fd);
            n = 0;
            DIR *d = opendir("/dev/input");
            struct dirent *e;
            while (d && (e = readdir(d)) && n < MAXDEV) {
                if (strncmp(e->d_name, "event", 5)) continue;
                char path[300];
                snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
                int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
                if (fd < 0) continue;
                if (is_keyboard(fd)) p[n++] = (struct pollfd){ fd, POLLIN, 0 };
                else {
                    /* the power button is its own input device */
                    unsigned long keys[KEY_MAX / (8 * sizeof(long)) + 1] = { 0 };
                    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys) >= 0 && HAS(KEY_POWER))
                        p[n++] = (struct pollfd){ fd, POLLIN, 0 };
                    else close(fd);
                }
            }
            if (d) closedir(d);
            rescan = now() + 5;
        }
        if (poll(p, (nfds_t)n, 500) < 0) continue;
        for (int i = 0; i < n; i++) {
            struct input_event ev;
            while (read(p[i].fd, &ev, sizeof ev) == sizeof ev) {
                if (ev.type != EV_KEY) continue;
                int down = ev.value != 0;
                switch (ev.code) {
                case KEY_LEFTCTRL: case KEY_RIGHTCTRL: ctrl = down; break;
                case KEY_LEFTALT: case KEY_RIGHTALT: alt = down; break;
                case KEY_LEFTMETA: case KEY_RIGHTMETA: meta = down; break;
                case KEY_DELETE: del = down; break;
                case KEY_POWER: power = down; break;
                }
            }
        }
        int combo = (ctrl && alt && del) || (ctrl && (meta || alt) && power);
        if (!combo) { since = 0; continue; }
        if (!since) { since = now(); continue; }
        if (now() - since >= (power ? 0.5 : 2.0)) {
            fprintf(stderr, "zapkey: restarting Mac OS\n");
            qmp_reset(argv[1]);
            since = 0;
            ctrl = alt = meta = del = power = 0;
            sleep(3);
        }
    }
}
