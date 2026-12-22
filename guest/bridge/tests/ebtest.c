/* SPDX-License-Identifier: GPL-2.0-or-later */
/* ebtest SOCKET: EncoreBridgeLib (generated calls) against a running
 * encored on a Unix socket - the same code Mac OS 9 programs will use,
 * with a Unix-socket transport instead of virtio-vsock. Exit 0 = all ok. */
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <stdlib.h>
#include <unistd.h>

#include "../eb_methods.h"

static int s_send(void *ctx, const void *b, uint32_t n)
{
    return send(*(int *)ctx, b, n, 0) == (ssize_t)n ? 0 : -1;
}
static int s_recv(void *ctx, void *b, uint32_t n)
{
    return recv(*(int *)ctx, b, n, MSG_WAITALL) == (ssize_t)n ? 0 : -1;
}

static int services;
static void svc(void *u, const char *k, uint32_t v) { (void)u; printf("  service %s %u\n", k, v); services++; }
static void kv(void *u, const char *k, const char *v) { (void)u; printf("  %s=%s\n", k, v); }
static void item(void *u, const char *k) { printf("  %s: %s\n", (const char *)u, k); }

static char first_disk[64];
static void disk_item(void *u, const char *d)
{
    (void)u;
    if (!first_disk[0]) snprintf(first_disk, sizeof first_disk, "%s", d);
}

static int nets;
static char first_net[128], saved_net[64];
static void net_item(void *u, const char *line)
{
    (void)u;
    if (!nets++) snprintf(first_net, sizeof first_net, "%s", line);
    size_t n = strlen(line);
    if (n > 2 && !strcmp(line + n - 2, "\t1")) snprintf(saved_net, sizeof saved_net, "%.*s", (int)strcspn(line, "\t"), line);
    printf("  network: %s\n", line);
}

static int has_arg(int argc, char **argv, const char *a)
{
    for (int i = 2; i < argc; i++)
        if (!strcmp(argv[i], a)) return 1;
    return 0;
}

int main(int argc, char **argv)
{
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", argc > 1 ? argv[1] : "/tmp/encored.sock");
    if (connect(fd, (struct sockaddr *)&a, sizeof a)) { perror("connect"); return 2; }
    static uint8_t buf[1 << 20];
    static uint8_t icns[1 << 18];
    eb_conn c;
    eb_init(&c, (eb_transport){ s_send, s_recv, &fd }, buf, sizeof buf);
    int bad = 0;

    uint32_t proto = 0;
    int r = eb_bridge_version(&c, &proto, svc, NULL);
    printf("bridge.version: %d protocol %u\n", r, proto);
    bad |= r != EB_OK || proto != EB_PROTOCOL_VERSION || services != EB_SERVICE_COUNT;

    const char *k[] = { "linux-badge", "mac-memory-mb" }, *v[] = { "1", "1024" };
    r = eb_prefs_set(&c, k, v, 2, item, "applied", item, "at restart");
    printf("prefs.set: %d\n", r);
    bad |= r != EB_OK;

    r = eb_prefs_get(&c, kv, NULL);
    printf("prefs.get: %d\n", r);
    bad |= r != EB_OK;

    const char *k2[] = { "LD_PRELOAD" }, *v2[] = { "x" };
    r = eb_prefs_set(&c, k2, v2, 1, NULL, NULL, NULL, NULL);
    printf("prefs.set bad key: %d (%s)\n", r, c.error);
    bad |= r != EB_ERR_HOST || strcmp(c.error, "bad-args");

    /* disks: the first one listed, then its details (read-only) */
    first_disk[0] = 0;
    r = eb_disks_list(&c, disk_item, NULL);
    printf("disks.list: %d, first %s\n", r, first_disk[0] ? first_disk : "(none)");
    bad |= r != EB_OK;
    if (first_disk[0]) {
        uint32_t mb = 0, removable = 0, free_mb = 0;
        char model[64] = "";
        r = eb_disks_info(&c, first_disk, &mb, model, sizeof model, &removable, item, "system", &free_mb);
        printf("disks.info %s: %d, %u MB, model \"%s\", removable %u, free %u MB\n", first_disk, r, mb, model,
               removable, free_mb);
        bad |= r != EB_OK || mb == 0;
    }
    r = eb_disks_info(&c, "../etc/passwd", NULL, NULL, 0, NULL, NULL, NULL, NULL);
    printf("disks.info bad name: %d (%s)\n", r, c.error);
    bad |= r != EB_ERR_HOST || strcmp(c.error, "not-found");

    /* wifi: always answers; with "fakewifi" encored runs tests/fake-nmcli.sh */
    char state[32] = "", ssid[64] = "", sec[32] = "", band[16] = "", addr[48] = "", msg[200] = "";
    uint32_t signal = 0;
    r = eb_wifi_status(&c, state, sizeof state, ssid, sizeof ssid, &signal, sec, sizeof sec, band, sizeof band,
                       addr, sizeof addr, msg, sizeof msg);
    printf("wifi.status: %d, %s\n", r, state);
    bad |= r != EB_OK || !state[0];
    if (has_arg(argc, argv, "fakewifi")) {
        nets = 0;
        r = eb_wifi_scan(&c, 1, net_item, NULL);
        printf("wifi.scan: %d, %d networks\n", r, nets);
        bad |= r != EB_OK || nets != 3 || strcmp(first_net, "Singleton Mesh\t88\tWPA2/WPA3\t5 GHz\t0\t0")
               || strcmp(saved_net, "Shop Guest");
        r = eb_wifi_join(&c, "Neighbour 6E", "wrongpass", 0, state, sizeof state);
        printf("wifi.join: %d, %s\n", r, state);
        bad |= r != EB_OK || strcmp(state, "joining");
        for (int i = 0; i < 30; i++) {
            eb_wifi_status(&c, state, sizeof state, ssid, sizeof ssid, &signal, sec, sizeof sec, band, sizeof band,
                           addr, sizeof addr, msg, sizeof msg);
            if (strcmp(state, "joining")) break;
            usleep(100000);
        }
        printf("wifi.status after a wrong password: %s \"%s\" (%s)\n", state, ssid, msg);
        bad |= strcmp(state, "bad-password") || strcmp(ssid, "Neighbour 6E");
        r = eb_wifi_forget(&c, "Shop Guest", &signal);
        printf("wifi.forget: %d, %u removed\n", r, signal);
        bad |= r != EB_OK || signal != 1;
        r = eb_wifi_power(&c, 0);
        printf("wifi.power off: %d\n", r);
        bad |= r != EB_OK;
    }

    /* power: whatever this machine has; a desktop or CI runner reports
       mains power and no battery */
    uint32_t ac = 9, bats = 9, pct, mins, health, cycles, limit, canlimit;
    char pstate[16] = "", profile[16] = "";
    r = eb_power_status(&c, &ac, &bats, &pct, pstate, sizeof pstate, &mins, &health, &cycles, &limit,
                        &canlimit, profile, sizeof profile);
    printf("power.status: %d, ac %u, %u batteries, %u%% %s, profile \"%s\"\n", r, ac, bats, pct, pstate,
           profile);
    bad |= r != EB_OK || ac > 1 || !pstate[0] || (bats == 0) != !strcmp(pstate, "none");
    /* game controllers: settings round trip through the grammar check */
    static char padtext[4096];
    r = eb_pads_set_settings(&c, "front-only 1\nkeys 1\nmap * button a spc\n");
    printf("pads.set_settings: %d\n", r);
    bad |= r != EB_OK;
    r = eb_pads_settings(&c, padtext, sizeof padtext);
    printf("pads.settings: %d, %zu bytes\n", r, strlen(padtext));
    bad |= r != EB_OK || !strstr(padtext, "map * button a spc");
    r = eb_pads_set_settings(&c, "map * button a $(reboot)\n");
    printf("pads.set_settings outside the grammar: %d (%s)\n", r, c.error);
    bad |= r != EB_ERR_HOST || strcmp(c.error, "invalid");
    r = eb_pads_front(&c, "mac:4d414353");
    printf("pads.front: %d\n", r);
    bad |= r != EB_OK;
    /* bad values are refused before they are stored */
    const char *pk[] = { "power-lid" }, *pv[] = { "hibernate" };
    r = eb_prefs_set(&c, pk, pv, 1, NULL, NULL, NULL, NULL);
    printf("prefs.set power-lid=hibernate: %d (%s)\n", r, c.error);
    bad |= r != EB_ERR_HOST || strcmp(c.error, "bad-args");

    if (has_arg(argc, argv, "noicons")) {
        close(fd);
        printf(bad ? "FAILED\n" : "all ok (icons skipped)\n");
        return bad;
    }
    size_t n = 0;
    char source[200] = "";
    r = eb_icons_for_app(&c, "libreoffice-writer", icns, sizeof icns, &n, source, sizeof source);
    printf("icons.for_app: %d, %zu bytes, %.4s, from %s\n", r, n, (char *)icns, source);
    bad |= r != EB_OK || n < 1000 || memcmp(icns, "icns", 4);

    close(fd);
    printf(bad ? "FAILED\n" : "all ok\n");
    return bad;
}
