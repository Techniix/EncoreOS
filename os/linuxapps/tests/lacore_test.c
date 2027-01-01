#include "../core/lacore.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    la_event e;
    int k[4], d[4];
    CHECK(la_parse("hello 1", &e) == LA_HELLO);
    CHECK(la_parse("down", &e) == LA_DOWN);
    CHECK(la_parse("new 3 toplevel", &e) == LA_NEW && e.id == 3 && !e.popup);
    CHECK(la_parse("new 4 popup 3 -2 27", &e) == LA_NEW && e.popup && e.parent == 3 && e.x == -2 && e.y == 27);
    CHECK(la_parse("title 3 Untitled%20Document%201%20%E2%80%93%20gedit", &e) == LA_TITLE && e.id == 3
          && !strcmp(e.text, "Untitled Document 1 \xE2\x80\x93 gedit"));
    CHECK(la_parse("title 3 ", &e) == LA_TITLE && e.text[0] == 0);
    CHECK(la_parse("app 3 org.gnome.gedit", &e) == LA_APP && !strcmp(e.text, "org.gnome.gedit"));
    CHECK(la_parse("size 3 800 647 1200 971 /dev/shm/encore-ws.1.3", &e) == LA_SIZE && e.w == 800 && e.h == 647);
    CHECK(la_parse("size 3 0 647 0 971 /x", &e) == LA_NONE);
    {
        /* the app's own pointer */
        static la_pointer p;
        static char line[1024];
        int i, n = sprintf(line, "cursor 3 image 4 5 f00000");
        for (i = 2; i < 256; i++) line[n++] = '.';
        line[n] = 0;
        CHECK(la_parse(line, &e) == LA_CURSOR && !strcmp(e.text, "image") && e.x == 4 && e.y == 5 && e.image);
        CHECK(la_parse_pointer(e.image, &p) == 0);
        CHECK(p.mask[0] == 0xC000 && p.mask[1] == 0 && p.black[0] == 0xC000 && p.colours == 3);
        CHECK(p.pixel[0] == 1 && p.colour[1][0] == 255 && p.colour[1][1] == 0 && p.pixel[1] == 2 && p.pixel[2] == 0);
        line[n - 1] = 0;
        CHECK(la_parse(line, &e) == LA_CURSOR && la_parse_pointer(e.image, &p) == -1);   /* cut short */
        CHECK(la_parse("cursor 3 image 16 0 .", &e) == LA_CURSOR && !strcmp(e.text, "default") && !e.image);
        n = 0;
        for (i = 0; i < 256; i++) n += sprintf(line + n, "%03x", i);
        CHECK(la_parse_pointer(line, &p) == 0 && p.colours == 256 && p.mask[15] == 0xFFFF);
    }
    CHECK(la_parse("dragging 4", &e) == LA_DRAGGING && e.id == 4);
    CHECK(la_parse("focused 9", &e) == LA_FOCUSED && e.id == 9);
    CHECK(la_parse("refused 9", &e) == LA_REFUSED && e.id == 9);
    CHECK(la_parse("cursor 3 text", &e) == LA_CURSOR && !strcmp(e.text, "text"));
    CHECK(la_parse("wants 3 maximise", &e) == LA_WANTS && !strcmp(e.text, "maximise"));
    CHECK(la_parse("gone 3", &e) == LA_GONE && e.id == 3);
    CHECK(la_parse("frame 3 1 0 0 1 1", &e) == LA_NONE);
    CHECK(la_parse("", &e) == LA_NONE);
    CHECK(la_parse("new x toplevel", &e) == LA_NONE);

    CHECK(la_parse("failed foot not-installed", &e) == LA_FAILED && !strcmp(e.text, "foot"));
    {
        char id[64], name[64];
        CHECK(la_parse_app("org.codeberg.dnkl.foot\tFoot", id, sizeof id, name, sizeof name) == 0
              && !strcmp(id, "org.codeberg.dnkl.foot") && !strcmp(name, "Foot"));
        CHECK(la_parse_app("nofield", id, sizeof id, name, sizeof name) != 0);
        CHECK(la_parse_app("\tName", id, sizeof id, name, sizeof name) != 0);
    }
    CHECK(la_linux_key(0x00) == 30);    /* A */
    CHECK(la_linux_key(0x24) == 28);    /* Return */
    CHECK(la_linux_key(0x33) == 14);    /* Delete = Backspace */
    CHECK(la_linux_key(0x75) == 111);   /* forward delete */
    CHECK(la_linux_key(0x7E) == 103);   /* up */
    CHECK(la_linux_key(0x7A) == 59);    /* F1 */
    CHECK(la_linux_key(0x6F) == 88);    /* F12 */
    CHECK(la_linux_key(0x52) == 82 && la_linux_key(0x5C) == 73); /* keypad 0, 9 */
    CHECK(la_linux_key(0x37) == 0 && la_linux_key(200) == 0);

    CHECK(la_mod_changes(0, LA_MOD_CMD | LA_MOD_SHIFT, k, d) == 2 && k[0] == 42 && d[0] && k[1] == 29 && d[1]);
    CHECK(la_mod_changes(LA_MOD_CMD, 0, k, d) == 1 && k[0] == 29 && !d[0]);
    CHECK(la_code_point("e") == 'e' && la_code_point("\xC3\xA9x") == 0xE9 && la_code_point("\xE2\x82\xAC") == 0x20AC);
    CHECK(la_code_point("\xF0\x9F\x98\x80") == 0x1F600 && !la_code_point("") && !la_code_point("\xC3") && !la_code_point("\x80"));
    CHECK(la_mod_changes(LA_MOD_OPTION, LA_MOD_OPTION, k, d) == 0);

    {
        la_event e;
        char mac[64], lin[64], tiny[4];
        CHECK(la_parse("clip 7", &e) == LA_CLIP && e.id == 7);
        CHECK(la_parse("picture 8", &e) == LA_PICTURE && e.id == 8);
        CHECK(la_parse("clip", &e) == LA_NONE);
        /* LF and CR LF become CR, tabs stay, é is 0x8E in Mac OS Roman,
           the bell and the emoji go */
        la_clip_to_mac("Caf\xC3\xA9\tbar\nline 2\r\nend\a\xF0\x9F\x98\x80", mac, sizeof mac);
        CHECK(!strcmp(mac, "Caf\x8E\tbar\rline 2\rend?"));
        la_clip_to_linux(mac, strlen(mac), lin, sizeof lin);
        CHECK(!strcmp(lin, "Caf\xC3\xA9\tbar\nline 2\nend?"));
        CHECK(la_clip_to_mac("abcdef", tiny, sizeof tiny) == 3 && !strcmp(tiny, "abc"));
        CHECK(la_clip_to_linux("\x8E\x8E\x8E", 3, tiny, sizeof tiny) <= 3 && strlen(tiny) <= 3);
        CHECK(la_clip_to_mac("", mac, sizeof mac) == 0 && !mac[0]);
    }
    {   /* styled text: runs move with the characters */
        unsigned char r[4 * LA_RUN];
        char text[] = "Caf\xC3\xA9 \xF0\x9F\x98\x80\r\nbold", mac[64], lin[64], tiny[6];
        size_t n = 4, len;
        #define RUN(i, at) (memset(r + (i) * LA_RUN, (i) + 1, LA_RUN), la_put(r + (i) * LA_RUN, 4, at))
        #define AT(i) la_get(r + (i) * LA_RUN, 4)
        RUN(0, 0); RUN(1, 3); RUN(2, 11); RUN(3, 12);           /* 11: between CR and LF */
        len = la_styled_to_mac(text, mac, sizeof mac, r, &n);
        CHECK(len == strlen(mac) && !strcmp(mac, "Caf\x8E ?\rbold"));
        CHECK(!strcmp(text, "Caf\xC3\xA9 \xF0\x9F\x98\x80\r\nbold"));
        CHECK(n == 3 && AT(0) == 0 && AT(1) == 3 && AT(2) == 7 && r[2 * LA_RUN + 4] == 4);
        len = la_styled_to_linux(mac, strlen(mac), lin, sizeof lin, r, &n);
        CHECK(len == strlen(lin) && !strcmp(lin, "Caf\xC3\xA9 ?\nbold"));
        CHECK(n == 3 && AT(1) == 3 && AT(2) == 8);
        /* runs of another text: plain */
        n = 2; RUN(0, 0); RUN(1, 99);
        CHECK(la_styled_to_mac(text, mac, sizeof mac, r, &n) == 11 && n == 0);
        n = 3; RUN(0, 0); RUN(1, 5); RUN(2, 4);
        la_styled_to_linux("abcdefgh", 8, lin, sizeof lin, r, &n);
        CHECK(n == 0 && !strcmp(lin, "abcdefgh"));
        /* no room: what fits, and the runs in it */
        n = 3; RUN(0, 0); RUN(1, 3); RUN(2, 7);
        { char s[] = "abcdefghij"; CHECK(la_styled_to_mac(s, tiny, sizeof tiny, r, &n) == 5 && n == 2); }
    }

    /* notifications */
    {
        la_event ev;
        char mac[256], tiny[8];
        CHECK(la_parse("notify Firefox\tDownload finished\tr\xC3\xA9sum\xC3\xA9.pdf", &ev) == LA_NOTIFY);
        la_notice(ev.image, mac, sizeof mac);
        CHECK(!strcmp(mac, "Firefox: Download finished\rr\x8Esum\x8E.pdf"));
        CHECK(la_parse("link https://example.com/?a=b%20c", &ev) == LA_LINK && !strcmp(ev.image, "https://example.com/?a=b%20c"));
        CHECK(la_parse("opened org.mozilla.firefox", &ev) == LA_OPENED && !strcmp(ev.text, "org.mozilla.firefox"));
        CHECK(la_parse("link ", &ev) == LA_NONE);
        CHECK(la_parse("document PDF%20 Linux%20Home%3Aa.pdf", &ev) == LA_DOCUMENT && !strcmp(ev.image, "PDF%20 Linux%20Home%3Aa.pdf"));
        CHECK(la_parse("document ", &ev) == LA_NONE);
        CHECK(la_parse("changed Linux%20Home%3Aa", &ev) == LA_CHANGED && !strcmp(ev.image, "Linux%20Home%3Aa") && la_parse("changed", &ev) == LA_NONE);
        CHECK(la_parse("trash Linux%20Home%3Aa", &ev) == LA_TRASH && !strcmp(ev.image, "Linux%20Home%3Aa") && la_parse("trash ", &ev) == LA_NONE);
        la_notice("\tJust a title\t", mac, sizeof mac);
        CHECK(!strcmp(mac, "Just a title"));
        CHECK(la_notice("App\tLong summary\tbody", tiny, sizeof tiny) < sizeof tiny && strlen(tiny) < sizeof tiny);
        CHECK(la_parse("notify", &ev) == LA_NONE);
        CHECK(la_parse("ask 12 apt%20install%20nano", &ev) == LA_ASK && ev.id == 12 && !strcmp(ev.text, "apt install nano"));
        CHECK(la_parse("ask x", &ev) == LA_NONE);
        CHECK(la_parse("inuse 3", &ev) == LA_INUSE && ev.id == 3 && la_parse("inuse", &ev) == LA_NONE);
        CHECK(la_parse("choose 7", &ev) == LA_CHOOSE && ev.id == 7);
        CHECK(la_parse("choose", &ev) == LA_NONE);
        CHECK(la_parse("apps", &ev) == LA_APPS);
    }

    /* dialogs */
    {
        la_event ev;
        CHECK(la_parse("dialog 5 3", &ev) == LA_DIALOG && ev.id == 5 && ev.parent == 3);
        CHECK(la_parse("dialog 5", &ev) == LA_NONE);
    }

    /* crashes */
    {
        la_event ev;
        CHECK(la_parse("crashed org.mozilla.firefox 11", &ev) == LA_CRASHED &&
              !strcmp(ev.text, "org.mozilla.firefox") && ev.x == 11);
        CHECK(la_parse("crashed org.x.y", &ev) == LA_NONE);
        CHECK(la_crash_type(11) == 1 && la_crash_type(7) == 2 && la_crash_type(4) == 3 &&
              la_crash_type(8) == 4 && la_crash_type(6) == 10);
    }

    /* keyboard layouts */
    CHECK(!strcmp(la_xkb_layout(0), "us") && !strcmp(la_xkb_layout(1), "fr"));
    CHECK(!strcmp(la_xkb_layout(18), "ch:fr") && !strcmp(la_xkb_layout(16300), "us:dvorak"));
    CHECK(!strcmp(la_xkb_layout(-2), "us") && !strcmp(la_xkb_layout(9999), "us"));

    if (fails) return 1;
    puts("lacore: all tests passed");
    return 0;
}
