/* SPDX-License-Identifier: GPL-2.0-or-later */
/* wificore_test [glyphs.txt]: the portable Wi-Fi code on Linux. With an
 * argument it also writes every glyph as text art, for review. */
#include <stdio.h>
#include <string.h>

#include "../core/wificore.h"

static int bad;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); bad = 1; } } while (0)

int main(int argc, char **argv)
{
    wc_net n;
    CHECK(wc_parse_net("Singleton Mesh\t88\tWPA2/WPA3\t5 GHz\t1\t0", &n) == 0);
    CHECK(!strcmp(n.ssid, "Singleton Mesh") && n.signal == 88 && !strcmp(n.security, "WPA2/WPA3"));
    CHECK(!strcmp(n.band, "5 GHz") && n.current && !n.saved);
    CHECK(wc_parse_net("Shop Guest\t42\t\t2.4 GHz\t0\t1", &n) == 0 && n.security[0] == 0 && n.saved);
    CHECK(wc_parse_net("\t42\t\t2.4 GHz\t0\t1", &n) == -1);
    CHECK(wc_parse_net("x\t42", &n) == -1);

    CHECK(wc_bars(0) == 1 && wc_bars(30) == 2 && wc_bars(55) == 3 && wc_bars(88) == 4);
    CHECK(wc_needs_password("WPA3") && wc_needs_password("Enterprise"));
    CHECK(!wc_needs_password("") && !wc_needs_password("Enhanced Open"));

    char mac[64], back[96];
    /* é ü ™ € and a character Mac OS Roman lacks (Ω is there, 网 is not) */
    wc_utf8_to_mac("Caf\xc3\xa9 \xc3\xbc\xe2\x84\xa2\xe2\x82\xac \xce\xa9\xe7\xbd\x91", mac, sizeof mac);
    CHECK(!strcmp(mac, "Caf\x8e \x9f\xaa\xdb \xbd?"));
    wc_mac_to_utf8(mac, strlen(mac) - 1, back, sizeof back);
    CHECK(!strcmp(back, "Caf\xc3\xa9 \xc3\xbc\xe2\x84\xa2\xe2\x82\xac \xce\xa9"));
    /* every Mac OS Roman character survives the round trip */
    char all[129], u[400], again[129];
    for (int i = 0; i < 128; i++) all[i] = (char)(0x80 + i);
    all[128] = 0;
    wc_mac_to_utf8(all, 128, u, sizeof u);
    wc_utf8_to_mac(u, again, sizeof again);
    CHECK(!memcmp(all, again, 128));
    /* control characters never reach a menu; a truncated sequence is '?' */
    wc_utf8_to_mac("a\tb\xe2\x82", mac, sizeof mac);
    CHECK(!strcmp(mac, "a?b?"));
    wc_utf8_to_mac("abcdef", mac, 4);
    CHECK(!strcmp(mac, "abc"));

    uint8_t g[16][16], ics[64], ics8[256];
    wc_glyph(4, 0, g);
    int lit = 0, grey = 0;
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) { lit += g[y][x] == 2; grey += g[y][x] == 1; }
    CHECK(lit > 60 && grey == 0);
    wc_glyph(1, 0, g);
    lit = grey = 0;
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) { lit += g[y][x] == 2; grey += g[y][x] == 1; }
    CHECK(lit == 12 && grey > 30);                    /* only the dot */
    CHECK(g[14][7] == 2 && g[14][8] == 2);
    wc_glyph(WC_GLYPH_OFF, 0, g);
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) CHECK(g[y][x] != 2);
    wc_glyph(3, 1, g);
    CHECK(g[13][12] == 2 && g[10][10] == 0 && g[10][4] == 2);   /* padlock body, cleared margin, fan */
    wc_ics1(g, ics);
    wc_ics8(g, ics8);
    CHECK((ics[13 * 2 + 1] & 0x08) && (ics[32 + 13 * 2 + 1] & 0x08));   /* x 12 = bit 3 of byte 1 */
    CHECK(ics8[13 * 16 + 12] == 255 && ics8[0] == 0);

    if (argc > 1) {
        FILE *f = fopen(argv[1], "w");
        static const int kinds[] = { WC_GLYPH_OFF, WC_GLYPH_SEARCHING, 1, 2, 3, 4 };
        for (int lock = 0; lock < 2; lock++)
            for (unsigned k = 0; k < sizeof kinds / sizeof *kinds; k++) {
                wc_glyph(kinds[k], lock, g);
                fprintf(f, "bars %d lock %d\n", kinds[k], lock);
                for (int y = 0; y < 16; y++) {
                    for (int x = 0; x < 16; x++) fputc(" +#"[g[y][x]], f);
                    fputc('\n', f);
                }
            }
        fclose(f);
    }
    printf(bad ? "FAILED\n" : "all ok\n");
    return bad;
}
