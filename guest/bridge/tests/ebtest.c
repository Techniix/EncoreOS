/* SPDX-License-Identifier: GPL-2.0-or-later */
/* ebtest SOCKET: EncoreBridgeLib (generated calls) against a running
 * encored on a Unix socket - the same code Mac OS 9 programs will use,
 * with a Unix-socket transport instead of virtio-vsock. Exit 0 = all ok. */
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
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
    bad |= r != EB_OK || proto != EB_PROTOCOL_VERSION || services != 4;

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

    if (argc > 2 && !strcmp(argv[2], "noicons")) {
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
