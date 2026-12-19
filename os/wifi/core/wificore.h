/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The portable part of EncoreOS's Wi-Fi Control Strip module and control
 * panel: everything that is not a Toolbox call, so it is tested on Linux
 * (tests/wificore_test.c) as well as built for Mac OS 9.
 *
 *  - reading one network line from the Bridge's wifi.scan
 *    (bridge/schema.toml: name TAB signal TAB security TAB band TAB
 *    current TAB saved);
 *  - network names and passwords between UTF-8 (the Linux side) and Mac
 *    OS Roman (what Mac OS 9 menus and dialogs show and type);
 *  - the signal glyphs: EncoreOS's own 16x16 drawings (a Wi-Fi fan of a
 *    dot and three arcs, and a padlock for secured networks), made in code
 *    so no picture of anyone else's is involved, as 'ics#' (1-bit) and
 *    'ics8' (8-bit, Mac OS standard palette) icon data.
 */
#ifndef ENCOREOS_WIFICORE_H
#define ENCOREOS_WIFICORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char ssid[96];        /* UTF-8, as the PC knows it (joins use this) */
    unsigned signal;      /* 0-100 */
    char security[24];    /* "" when open */
    char band[12];        /* "2.4 GHz", "5 GHz", "6 GHz" */
    int current, saved;
} wc_net;

/* Parse one wifi.scan line; 0 = ok, -1 = malformed. */
int wc_parse_net(const char *line, wc_net *out);

/* Signal 0-100 as bars 1-4 (any network the radio hears shows at least
 * one); NetworkManager's scale puts a good link around 60-80. */
int wc_bars(unsigned signal);

/* A secured network asks for a password the first time (WPA, WPA2, WPA3,
 * WEP, Enterprise); open and Enhanced Open ones do not. */
int wc_needs_password(const char *security);

/* UTF-8 to Mac OS Roman, at most outsize-1 bytes plus a NUL; characters
 * Mac OS Roman lacks become '?'. Returns the length written. */
size_t wc_utf8_to_mac(const char *in, char *out, size_t outsize);

/* Mac OS Roman to UTF-8 (for names and passwords typed in Mac OS). */
size_t wc_mac_to_utf8(const char *in, size_t inlen, char *out, size_t outsize);

/* Glyph kinds */
enum { WC_GLYPH_OFF = -1, WC_GLYPH_SEARCHING = 0 /* bars 1..4 as themselves */ };

/* The glyph as 16x16 levels: 0 clear, 1 grey (unlit), 2 black (lit).
 * bars: 1-4 lit arcs+dot, WC_GLYPH_SEARCHING (dot only, arcs grey),
 * WC_GLYPH_OFF (everything grey). lock adds the padlock. */
void wc_glyph(int bars, int lock, uint8_t px[16][16]);

/* 'ics#' data (32 bytes of icon, 32 of mask) and 'ics8' data (256 bytes)
 * for a glyph. */
void wc_ics1(const uint8_t px[16][16], uint8_t out[64]);
void wc_ics8(const uint8_t px[16][16], uint8_t out[256]);

#ifdef __cplusplus
}
#endif
#endif
