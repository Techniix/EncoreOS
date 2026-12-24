/* Tests for the encore-ws control protocol parser and text encoding. */
#include "../wsproto.h"

#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", \
	__FILE__, __LINE__, #c); fails++; } } while (0)

int main(void) {
	struct ws_cmd c;

	CHECK(ws_parse("screen 1440 900", &c) && c.op == WS_SCREEN &&
		c.a == 1440 && c.b == 900);
	CHECK(ws_parse("scale 1.5", &c) && c.op == WS_SCALE && c.f == 1.5);
	CHECK(ws_parse("place 3 -20 44", &c) && c.id == 3 && c.a == -20 &&
		c.b == 44);
	CHECK(ws_parse("configure 7 640 480", &c) && c.op == WS_CONFIGURE &&
		c.id == 7 && c.a == 640 && c.b == 480);
	CHECK(ws_parse("focus 0", &c) && c.op == WS_FOCUS && c.id == 0);
	CHECK(ws_parse("kill 2", &c) && c.op == WS_KILL && c.id == 2);
	CHECK(!ws_parse("kill 0", &c));
	CHECK(ws_parse("close 2", &c) && c.op == WS_CLOSE && c.id == 2);
	CHECK(ws_parse("motion 2 10.5 -3", &c) && c.x == 10.5 && c.y == -3);
	CHECK(ws_parse("button 272 1", &c) && c.a == 272 && c.b == 1);
	CHECK(ws_parse("axis 0 -1.5", &c) && c.op == WS_AXIS && c.y == -1.5);
	CHECK(ws_parse("key 30 0", &c) && c.op == WS_KEY && c.a == 30);
	CHECK(ws_parse("leave", &c) && c.op == WS_LEAVE);
	CHECK(ws_parse("key 30 1  ", &c));

	CHECK(ws_parse("launch a.b /home/x/A%20b.txt /c", &c) && !strcmp(c.name, "a.b") &&
		!strcmp(c.files, "/home/x/A%20b.txt /c"));
	CHECK(ws_parse("launch a.b", &c) && !c.files);
	CHECK(ws_parse("drop 3 10 20.5 files /a%20b /c", &c) && c.op == WS_DROP &&
		c.id == 3 && c.x == 10 && c.y == 20.5 && !strcmp(c.files, "/a%20b /c") && !c.text);
	CHECK(ws_parse("drop 3 10 20 text a%20b", &c) && !strcmp(c.text, "a%20b") && !c.files);
	CHECK(!ws_parse("drop 3 10 20 text a b", &c));
	CHECK(!ws_parse("drop 3 10 20 files a", &c));
	CHECK(!ws_parse("drop 3 10 20", &c));
	CHECK(!ws_parse("launch a.b c.txt", &c));
	CHECK(ws_parse("launch a.b https://example.com/a%2520b", &c) && !strcmp(c.files, "https://example.com/a%2520b"));
	CHECK(!ws_parse("launch a.b file:///etc/passwd", &c));
	CHECK(!ws_parse("launch a.b --new-window", &c));
	CHECK(!ws_parse("launch a.b /c d", &c));
	CHECK(!ws_parse("launch a.b /c%2", &c));
	CHECK(ws_parse("launch org.codeberg.dnkl.foot", &c) && c.op == WS_LAUNCH &&
		!strcmp(c.name, "org.codeberg.dnkl.foot"));
	CHECK(!ws_parse("launch ../etc/passwd", &c));
	CHECK(!ws_parse("launch foot --server", &c));
	CHECK(!ws_parse("launch", &c));
	CHECK(!ws_parse("launch .hidden", &c));
	CHECK(ws_parse("keymap fr", &c) && c.op == WS_KEYMAP && !strcmp(c.name, "fr"));
	CHECK(ws_parse("keymap ch:fr", &c) && !strcmp(c.name, "ch:fr"));
	CHECK(!ws_parse("keymap", &c));
	CHECK(!ws_parse("keymap fr:", &c));
	CHECK(!ws_parse("keymap a:b:c", &c));
	CHECK(!ws_parse("keymap ../x", &c));
	CHECK(!ws_parse("keymap fr extra", &c));
	CHECK(ws_parse("repeat 15 500", &c) && c.op == WS_REPEAT && c.a == 15 && c.b == 500);
	CHECK(ws_parse("repeat 0 0", &c));
	CHECK(!ws_parse("repeat 101 500", &c) && !ws_parse("repeat 10", &c));
	CHECK(ws_parse("clip Hello%20world%0A", &c) && c.op == WS_CLIP &&
		!strcmp(c.text, "Hello%20world%0A"));
	CHECK(ws_parse("char 233", &c) && c.op == WS_CHAR && c.a == 233);
	CHECK(!ws_parse("char 10", &c) && !ws_parse("char 55296", &c) && !ws_parse("char x", &c));
	CHECK(ws_parse("styled Hello%20world", &c) && c.op == WS_STYLED && !strcmp(c.text, "Hello%20world"));
	CHECK(!ws_parse("styled two words", &c));
	CHECK(ws_parse("clip", &c) && c.op == WS_CLIP && !strcmp(c.text, ""));
	CHECK(!ws_parse("clip two words", &c));
	CHECK(ws_parse("picture", &c) && c.op == WS_PICTURE);
	CHECK(!ws_parse("picture x", &c));
	CHECK(!ws_parse("clip cut%2", &c));
	CHECK(ws_parse("hello", &c) && c.op == WS_HELLO);
	CHECK(!ws_parse("hello again", &c));

	/* Rejected: unknown, malformed, trailing junk, out of range. */
	CHECK(!ws_parse("", &c));
	CHECK(!ws_parse("bogus 1", &c));
	CHECK(!ws_parse("screens 1 1", &c));
	CHECK(!ws_parse("screen 1440", &c));
	CHECK(!ws_parse("screen 1440 900 1", &c));
	CHECK(!ws_parse("screen 14x0 900", &c));
	CHECK(!ws_parse("configure 7 0 480", &c));
	CHECK(!ws_parse("configure 0 10 10", &c));
	CHECK(!ws_parse("button 1 1", &c));
	CHECK(!ws_parse("button 272 2", &c));
	CHECK(!ws_parse("key 0 1", &c));
	CHECK(!ws_parse("scale nan", &c));
	CHECK(!ws_parse("scale 100", &c));
	CHECK(!ws_parse("motion 2 inf 0", &c));
	CHECK(!ws_parse("leave now", &c));

	char buf[64];
	ws_encode("Untitled Document 1 – gedit", buf, sizeof buf);
	CHECK(!strcmp(buf, "Untitled%20Document%201%20–%20gedit"));
	ws_decode(buf);
	CHECK(!strcmp(buf, "Untitled Document 1 – gedit"));
	ws_encode("50%\nx", buf, sizeof buf);
	CHECK(!strcmp(buf, "50%25%0Ax"));
	ws_decode(buf);
	CHECK(!strcmp(buf, "50%\nx"));
	char small[6];
	ws_encode("a b c", small, sizeof small); /* "a%20b" fits, "%20" won't */
	CHECK(!strcmp(small, "a%20b"));
	ws_encode("", buf, sizeof buf);
	CHECK(buf[0] == 0);

	if (fails)
		return 1;
	puts("wsproto: all tests passed");
	return 0;
}
