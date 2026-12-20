/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * touchpad: a laptop touchpad as an ordinary mouse for Mac OS.
 *
 *   touchpad /dev/input/eventN
 *
 * macrt reads input through SDL, and SDL 2 treats a touchpad like a
 * touchscreen: a finger's position on the pad becomes a position on the
 * screen, which is no way to move a pointer (owner's test on an Acer
 * Nitro 5, 2026-12-19: the trackpad did nothing useful, a USB mouse
 * worked). This program takes the touchpad for itself (EVIOCGRAB, so SDL
 * no longer sees it), lets libinput do what desktop Linux does with it
 * (pointer acceleration, palm and thumb detection, tap to click, two-
 * finger scrolling, the click areas or two- and three-finger clicks for
 * the other buttons) and writes the result to a virtual mouse (uinput),
 * which SDL takes like any USB mouse.
 *
 * Started by udev for each touchpad (90-encoreos-touchpad.rules,
 * encoreos-touchpad@.service); ends when the touchpad goes away.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <libinput.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int out = -1;
static volatile sig_atomic_t stop;

static int open_restricted(const char *path, int flags, void *user)
{
    (void)user;
    int fd = open(path, flags | O_CLOEXEC);
    if (fd < 0) return -errno;
    /* the touchpad is ours: SDL (and so Mac OS) stops seeing it directly */
    if (ioctl(fd, EVIOCGRAB, 1) < 0)
        fprintf(stderr, "touchpad: could not take %s for itself: %s\n", path, strerror(errno));
    return fd;
}

static void close_restricted(int fd, void *user)
{
    (void)user;
    ioctl(fd, EVIOCGRAB, 0);
    close(fd);
}

static const struct libinput_interface iface = { open_restricted, close_restricted };

static void emit(int type, int code, int value)
{
    struct input_event e;
    memset(&e, 0, sizeof e);
    e.type = (unsigned short)type;
    e.code = (unsigned short)code;
    e.value = value;
    if (write(out, &e, sizeof e) != (ssize_t)sizeof e) { /* the next event tries again */ }
}

static int make_mouse(void)
{
    struct uinput_setup s;
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return -1;
    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ioctl(fd, UI_SET_KEYBIT, BTN_LEFT);
    ioctl(fd, UI_SET_KEYBIT, BTN_RIGHT);
    ioctl(fd, UI_SET_KEYBIT, BTN_MIDDLE);
    ioctl(fd, UI_SET_EVBIT, EV_REL);
    ioctl(fd, UI_SET_RELBIT, REL_X);
    ioctl(fd, UI_SET_RELBIT, REL_Y);
    ioctl(fd, UI_SET_RELBIT, REL_WHEEL);
    ioctl(fd, UI_SET_RELBIT, REL_HWHEEL);
    memset(&s, 0, sizeof s);
    s.id.bustype = BUS_VIRTUAL;
    s.id.vendor = 0x454e;        /* "EN" */
    s.id.product = 0x0001;
    snprintf(s.name, sizeof s.name, "EncoreOS touchpad");
    if (ioctl(fd, UI_DEV_SETUP, &s) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* A setting from the EncoreOS control panel (Trackpad section), as encored
 * stores it: KEY=VALUE lines; the last one wins. */
static void setting(const char *key, char *out, size_t cap)
{
    const char *path = getenv("ENCOREOS_SETTINGS");
    char line[160];
    size_t kl = strlen(key);
    FILE *f = fopen(path ? path : "/var/lib/encoreos/settings.conf", "r");
    out[0] = 0;
    if (!f) return;
    while (fgets(line, sizeof line, f))
        if (!strncmp(line, key, kl) && line[kl] == '=') {
            snprintf(out, cap, "%s", line + kl + 1);
            out[strcspn(out, "\r\n")] = 0;
        }
    fclose(f);
}

/* the usual laptop setup: tap to click, two-finger scrolling, no
 * accidental pointer moves while typing; tap, scrolling direction and
 * speed as chosen in the EncoreOS control panel */
static void configure(struct libinput_device *d)
{
    char v[32];
    setting("trackpad-tap", v, sizeof v);
    if (libinput_device_config_tap_get_finger_count(d) > 0) {
        int tap = strcmp(v, "0") != 0;                 /* on unless turned off */
        libinput_device_config_tap_set_enabled(d, tap ? LIBINPUT_CONFIG_TAP_ENABLED : LIBINPUT_CONFIG_TAP_DISABLED);
        libinput_device_config_tap_set_drag_enabled(d, tap ? LIBINPUT_CONFIG_DRAG_ENABLED : LIBINPUT_CONFIG_DRAG_DISABLED);
    }
    if (libinput_device_config_scroll_get_methods(d) & LIBINPUT_CONFIG_SCROLL_2FG)
        libinput_device_config_scroll_set_method(d, LIBINPUT_CONFIG_SCROLL_2FG);
    setting("trackpad-natural", v, sizeof v);
    if (libinput_device_config_scroll_has_natural_scroll(d))
        libinput_device_config_scroll_set_natural_scroll_enabled(d, !strcmp(v, "1"));
    setting("trackpad-speed", v, sizeof v);
    if (libinput_device_config_accel_is_available(d))
        libinput_device_config_accel_set_speed(d, !strcmp(v, "slow") ? -0.4 : !strcmp(v, "fast") ? 0.4 : 0.0);
    if (libinput_device_config_dwt_is_available(d))
        libinput_device_config_dwt_set_enabled(d, LIBINPUT_CONFIG_DWT_ENABLED);
    /* clickpads: two fingers click right, three middle, as on a Mac */
    if (libinput_device_config_click_get_methods(d) & LIBINPUT_CONFIG_CLICK_METHOD_CLICKFINGER)
        libinput_device_config_click_set_method(d, LIBINPUT_CONFIG_CLICK_METHOD_CLICKFINGER);
}

static void on_stop(int sig) { (void)sig; stop = 1; }

int main(int argc, char **argv)
{
    struct libinput *li;
    struct libinput_device *dev;
    double fx = 0, fy = 0, scroll_v = 0, scroll_h = 0;

    if (argc != 2) {
        fprintf(stderr, "usage: touchpad /dev/input/eventN\n");
        return 2;
    }
    signal(SIGTERM, on_stop);
    signal(SIGINT, on_stop);
    out = make_mouse();
    if (out < 0) {
        fprintf(stderr, "touchpad: no /dev/uinput: %s\n", strerror(errno));
        return 1;
    }
    li = libinput_path_create_context(&iface, NULL);
    if (!li || !(dev = libinput_path_add_device(li, argv[1]))) {
        fprintf(stderr, "touchpad: libinput could not use %s\n", argv[1]);
        return 1;
    }
    configure(dev);

    struct pollfd p = { libinput_get_fd(li), POLLIN, 0 };
    while (!stop) {
        if (poll(&p, 1, -1) < 0) { if (errno == EINTR) continue; break; }
        if (p.revents & (POLLHUP | POLLERR)) break;
        libinput_dispatch(li);
        struct libinput_event *e;
        int synced = 0;
        while ((e = libinput_get_event(li))) {
            enum libinput_event_type t = libinput_event_get_type(e);
            if (t == LIBINPUT_EVENT_DEVICE_REMOVED) stop = 1;
            else if (t == LIBINPUT_EVENT_POINTER_MOTION) {
                struct libinput_event_pointer *m = libinput_event_get_pointer_event(e);
                /* whole pixels out, the fractions kept for the next move */
                fx += libinput_event_pointer_get_dx(m);
                fy += libinput_event_pointer_get_dy(m);
                int ix = (int)trunc(fx), iy = (int)trunc(fy);
                fx -= ix;
                fy -= iy;
                if (ix) emit(EV_REL, REL_X, ix);
                if (iy) emit(EV_REL, REL_Y, iy);
                synced = 1;
            } else if (t == LIBINPUT_EVENT_POINTER_BUTTON) {
                struct libinput_event_pointer *b = libinput_event_get_pointer_event(e);
                emit(EV_KEY, (int)libinput_event_pointer_get_button(b),
                     libinput_event_pointer_get_button_state(b) == LIBINPUT_BUTTON_STATE_PRESSED);
                synced = 1;
            } else if (t == LIBINPUT_EVENT_POINTER_SCROLL_FINGER) {
                struct libinput_event_pointer *s = libinput_event_get_pointer_event(e);
                /* one wheel step per 15 units of finger travel, like a mouse */
                if (libinput_event_pointer_has_axis(s, LIBINPUT_POINTER_AXIS_SCROLL_VERTICAL))
                    scroll_v += libinput_event_pointer_get_scroll_value(s, LIBINPUT_POINTER_AXIS_SCROLL_VERTICAL);
                if (libinput_event_pointer_has_axis(s, LIBINPUT_POINTER_AXIS_SCROLL_HORIZONTAL))
                    scroll_h += libinput_event_pointer_get_scroll_value(s, LIBINPUT_POINTER_AXIS_SCROLL_HORIZONTAL);
                int sv = (int)(scroll_v / 15), sh = (int)(scroll_h / 15);
                scroll_v -= sv * 15;
                scroll_h -= sh * 15;
                if (sv) emit(EV_REL, REL_WHEEL, -sv);      /* finger up = wheel up */
                if (sh) emit(EV_REL, REL_HWHEEL, sh);
                synced = 1;
            }
            libinput_event_destroy(e);
        }
        if (synced) emit(EV_SYN, SYN_REPORT, 0);
    }
    libinput_unref(li);
    ioctl(out, UI_DEV_DESTROY);
    close(out);
    return 0;
}
