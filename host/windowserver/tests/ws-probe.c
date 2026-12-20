/*
 * ws-probe — stands in for the Mac side of encore-ws in tests.
 *
 * Connects to the control socket, prints every event on stdout and runs
 * a script from stdin, one line at a time:
 *
 *   any protocol command         sent as is (screen, focus, key, ...)
 *   wait PREFIX [MS]             wait for an event starting with PREFIX
 *                                (default 10 s); exit 1 on timeout
 *   sleep MS                     keep printing events for MS
 *   dump ID FILE.ppm             write window ID's current frame
 *
 * Copyright (c) 2026 Techniix. MIT licence (see LICENSE).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "../wsproto.h"

static int fd;
static char buf[65536];
static size_t len;
static char paths[256][128];

static long ms(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void note(const char *ev) {
	unsigned id;
	int a, b, c, d;
	char path[128];
	if (sscanf(ev, "size %u %d %d %d %d %127s", &id, &a, &b, &c, &d,
			path) == 6 && id < 256)
		strcpy(paths[id], path);
}

/* Reads events until one starts with prefix (NULL: none) or the time is
 * up. Returns 1 when found. */
static int pump(const char *prefix, long until) {
	for (;;) {
		char *nl;
		while ((nl = memchr(buf, '\n', len))) {
			*nl = 0;
			printf("%s\n", buf);
			fflush(stdout);
			note(buf);
			int hit = prefix && !strncmp(buf, prefix, strlen(prefix));
			len -= nl + 1 - buf;
			memmove(buf, nl + 1, len);
			if (hit)
				return 1;
		}
		long left = until - ms();
		if (left <= 0)
			return 0;
		struct pollfd p = { fd, POLLIN, 0 };
		if (poll(&p, 1, (int)left) <= 0)
			continue;
		ssize_t n = read(fd, buf + len, sizeof buf - len);
		if (n <= 0) {
			fprintf(stderr, "ws-probe: server went away\n");
			exit(1);
		}
		len += n;
	}
}

static int dump(unsigned id, const char *out) {
	if (id >= 256 || !paths[id][0]) {
		fprintf(stderr, "ws-probe: no frame file for %u\n", id);
		return 1;
	}
	int f = open(paths[id], O_RDONLY);
	struct stat st;
	if (f < 0 || fstat(f, &st) < 0 || st.st_size < 32)
		return 1;
	uint8_t *m = mmap(NULL, st.st_size, PROT_READ, MAP_SHARED, f, 0);
	close(f);
	if (m == MAP_FAILED)
		return 1;
	uint32_t *h = (uint32_t *)m;
	uint32_t w = h[1], ht = h[2], stride = h[3];
	if (h[0] != 0x31535745 || 32 + (uint64_t)stride * ht > (uint64_t)st.st_size)
		return 1;
	FILE *o = fopen(out, "wb");
	if (!o)
		return 1;
	fprintf(o, "P6\n%u %u\n255\n", w, ht);
	for (uint32_t y = 0; y < ht; y++)
		for (uint32_t x = 0; x < w; x++) {
			const uint8_t *px = m + 32 + y * stride + x * 4;
			/* Show it over Platinum's white content background. */
			unsigned a = px[3];
			uint8_t rgb[3] = {
				(uint8_t)(px[2] + (255 - a)),
				(uint8_t)(px[1] + (255 - a)),
				(uint8_t)(px[0] + (255 - a)) };
			fwrite(rgb, 1, 3, o);
		}
	fclose(o);
	munmap(m, st.st_size);
	return 0;
}

int main(int argc, char **argv) {
	if (argc != 2) {
		fprintf(stderr, "usage: ws-probe CONTROL-SOCKET < script\n");
		return 2;
	}
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	snprintf(a.sun_path, sizeof a.sun_path, "%s", argv[1]);
	for (int i = 0; i < 100; i++) {
		fd = socket(AF_UNIX, SOCK_STREAM, 0);
		if (connect(fd, (struct sockaddr *)&a, sizeof a) == 0)
			break;
		close(fd);
		fd = -1;
		usleep(100000);
	}
	if (fd < 0) {
		perror("ws-probe: connect");
		return 1;
	}
	char line[1024];
	while (fgets(line, sizeof line, stdin)) {
		line[strcspn(line, "\n")] = 0;
		if (!line[0] || line[0] == '#')
			continue;
		char word[32], arg[512];
		long n = 0;
		unsigned id;
		if (sscanf(line, "wait %31s %ld", word, &n) >= 1 &&
				!strncmp(line, "wait ", 5)) {
			if (!pump(word, ms() + (n > 0 ? n : 10000))) {
				fprintf(stderr, "ws-probe: timed out waiting for %s\n", word);
				return 1;
			}
		} else if (sscanf(line, "sleep %ld", &n) == 1) {
			pump(NULL, ms() + n);
		} else if (sscanf(line, "dump %u %511s", &id, arg) == 2) {
			if (dump(id, arg)) {
				fprintf(stderr, "ws-probe: dump %u failed\n", id);
				return 1;
			}
		} else {
			struct ws_cmd c;
			if (!ws_parse(line, &c))
				fprintf(stderr, "ws-probe: warning: server will ignore: %s\n",
					line);
			dprintf(fd, "%s\n", line);
		}
	}
	return 0;
}
