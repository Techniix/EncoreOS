/* Tests for the pointer pictures: ./wscursor_test [DIR for the theme] */
#include "../wscursor.h"

#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", \
	__FILE__, __LINE__, #c); fails++; } } while (0)

static uint32_t px[64 * 64];

static const char *row(const char *s, int n) {
	/* row n: skips "image HX HY ", then cells of one or three characters */
	for (int i = 0; i < 3; i++)
		s = strchr(s, ' ') + 1;
	for (int i = 0; i < n * 16; i++)
		s += *s == '.' ? 1 : 3;
	return s;
}

static int cells(const char *s) {
	int n = 0;
	for (s = row(s, 0); *s; n++)
		s += *s == '.' ? 1 : 3;
	return n;
}

int main(int argc, char **argv) {
	char d[WSC_MAX];

	/* nothing visible */
	wsc_describe(px, 64, 64, 64, 1, 0, 0, d);
	CHECK(!strcmp(d, "none"));
	wsc_describe(px, 0, 0, 0, 1, 0, 0, d);
	CHECK(!strcmp(d, "none"));

	/* a red dot of one point and a half-clear green one under it, away
	 * from the corner: the picture starts at the dot */
	px[10 * 64 + 20] = 0xffff0000;
	px[11 * 64 + 20] = 0x80008000;
	px[12 * 64 + 20] = 0x40004000;  /* shadow: not there */
	wsc_describe(px, 64, 64, 64, 1, 21, 11, d);
	CHECK(!strncmp(d, "image 1 1 f00.", 14));
	CHECK(!strncmp(row(d, 1), "0f0.", 4));
	CHECK(row(d, 2)[0] == '.');
	CHECK(cells(d) == 256);

	/* the same at twice the pixels */
	memset(px, 0, sizeof px);
	for (int y = 20; y < 22; y++)
		for (int x = 40; x < 42; x++)
			px[y * 64 + x] = 0xff0000ff;
	wsc_describe(px, 64, 64, 64, 2, 20, 10, d);
	CHECK(!strncmp(d, "image 0 0 00f..", 15));

	/* larger than 16 points: made to fit, the hot spot with it; the
	 * longest description fits too */
	for (int i = 0; i < 64 * 64; i++)
		px[i] = 0xffffffff;
	wsc_describe(px, 64, 64, 64, 1, 32, 63, d);
	CHECK(!strncmp(d, "image 8 15 fff", 14));
	CHECK(cells(d) == 256 && strlen(d) == 11 + 768 && strlen(d) < WSC_MAX);

	/* a hot spot outside the visible part stays on the picture */
	wsc_describe(px, 8, 8, 64, 1, 30, -4, d);
	CHECK(!strncmp(d, "image 15 0 ", 11));

	/* one colour that is no marker */
	for (int i = 0; i < 64 * 64; i++)
		px[i] = 0x02020102;
	wsc_describe(px, 8, 8, 64, 1, 0, 0, d);
	CHECK(!strcmp(d, "none"));

	if (argc > 1) {
		/* the theme's pictures come back as their names */
		static const struct { const char *file, *name; } t[] = {
			{ "left_ptr", "default" }, { "xterm", "text" },
			{ "hand2", "pointer" }, { "watch", "wait" },
			{ "sb_v_double_arrow", "ns-resize" },
			{ "zoom-out", "zoom-out" },
		};
		CHECK(wsc_write_theme(argv[1]));
		CHECK(wsc_write_theme(argv[1]));  /* again, over itself */
		for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
			char path[1024];
			unsigned char b[64 + 1024];
			snprintf(path, sizeof path, "%s/cursors/%s", argv[1], t[i].file);
			FILE *f = fopen(path, "rb");
			CHECK(f != NULL);
			if (!f)
				continue;
			CHECK(fread(b, 1, sizeof b, f) == sizeof b);
			CHECK(fgetc(f) == EOF && !memcmp(b, "Xcur", 4));
			fclose(f);
			for (int k = 0; k < 256; k++)
				px[k] = b[64 + 4 * k] | b[65 + 4 * k] << 8 |
					b[66 + 4 * k] << 16 | (uint32_t)b[67 + 4 * k] << 24;
			wsc_describe(px, 16, 16, 16, 1, 0, 0, d);
			CHECK(!strcmp(d, t[i].name));
		}
	}
	if (fails)
		return 1;
	puts("wscursor: all tests passed");
	return 0;
}
