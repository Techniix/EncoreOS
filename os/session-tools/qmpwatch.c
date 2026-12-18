/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * qmpwatch: tell how Mac OS left macrt.
 *
 *   qmpwatch SOCKET
 *
 * Connects to macrt's QMP socket (-qmp unix:SOCKET,server,wait=off),
 * waits until macrt exits and prints the reason of the last SHUTDOWN
 * event: "guest-shutdown" (Shut Down in the Finder: the PC powers off),
 * "guest-reset" (Restart: macrt runs -no-reboot, so it exits and the
 * session starts it again with the settings saved meanwhile) or nothing
 * (macrt stopped some other way). Retries the connection for up to 10 s
 * while macrt starts.
 */
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc != 2 || strlen(argv[1]) >= sizeof(((struct sockaddr_un *)0)->sun_path)) {
        fprintf(stderr, "usage: qmpwatch SOCKET\n");
        return 2;
    }
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    strcpy(sa.sun_path, argv[1]);
    int fd = -1;
    for (int i = 0; i < 200; i++) {
        fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd >= 0 && connect(fd, (struct sockaddr *)&sa, sizeof sa) == 0) break;
        if (fd >= 0) close(fd);
        fd = -1;
        usleep(50000);
    }
    if (fd < 0) { perror(argv[1]); return 1; }
    static const char hello[] = "{\"execute\":\"qmp_capabilities\"}\n";
    if (write(fd, hello, sizeof hello - 1) != (ssize_t)(sizeof hello - 1)) return 1;

    /* QMP sends one JSON object per line; only SHUTDOWN events matter */
    char line[4096], reason[64] = "";
    size_t used = 0;
    for (;;) {
        ssize_t n = read(fd, line + used, sizeof line - 1 - used);
        if (n <= 0) break;
        used += (size_t)n;
        line[used] = 0;
        char *nl;
        while ((nl = strchr(line, '\n'))) {
            *nl = 0;
            if (strstr(line, "\"event\": \"SHUTDOWN\"") || strstr(line, "\"event\":\"SHUTDOWN\"")) {
                char *r = strstr(line, "\"reason\"");
                char *q = r ? strchr(r + 8, '"') : NULL;
                char *e = q ? strchr(q + 1, '"') : NULL;
                if (e && (size_t)(e - q - 1) < sizeof reason) {
                    memcpy(reason, q + 1, (size_t)(e - q - 1));
                    reason[e - q - 1] = 0;
                }
            }
            used -= (size_t)(nl + 1 - line);
            memmove(line, nl + 1, used + 1);
        }
        if (used == sizeof line - 1) used = 0;   /* overlong line: drop it */
    }
    puts(reason);
    return 0;
}
