/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "afpmount.h"

#include <string.h>

/* Field offsets of AFPXVolMountInfo (all big-endian, 68K packing). */
enum {
    kLength = 0, kMedia = 2, kFlags = 6, kNbpInterval = 8, kNbpCount = 9, kUamType = 10,
    kZoneOff = 12, kServerOff = 14, kVolOff = 16, kUserOff = 18, kUserPwOff = 20, kVolPwOff = 22,
    kExtFlags = 24, kUamNameOff = 26, kAltAddrOff = 28, kData = 30
};

static void Put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }

/* Appends a Pascal string at an even offset; returns its offset or 0. */
static size_t PStr(uint8_t *out, size_t cap, size_t *at, const char *s, size_t max)
{
    size_t n = strlen(s), o;
    if (n > max) n = max;
    if (*at & 1) out[(*at)++] = 0;
    if (*at + 1 + n > cap) return 0;
    o = *at;
    out[o] = (uint8_t)n;
    memcpy(out + o + 1, s, n);
    *at += 1 + n;
    return o;
}

size_t afp_mount_info(uint8_t *out, size_t cap, const char *server, const uint8_t ip[4], uint16_t port,
                      const char *macName)
{
    size_t at = kData, zone, srv, vol, user, upw, vpw, uam, alt;
    if (cap < 128 || !macName[0] || strlen(macName) > 27) return 0;
    memset(out, 0, cap);
    memcpy(out + kMedia, "afpm", 4);                  /* AppleShare */
    Put16(out + kFlags, 0x0080 | 0x0001);              /* extended record; no server login message */
    out[kNbpInterval] = 7;
    out[kNbpCount] = 5;
    Put16(out + kUamType, 1);                          /* kNoUserAuthentication: guest */
    if (!(zone = PStr(out, cap, &at, "*", 32)) || !(srv = PStr(out, cap, &at, server, 31))
        || !(vol = PStr(out, cap, &at, macName, 27)) || !(user = PStr(out, cap, &at, "", 31))
        || !(upw = PStr(out, cap, &at, "", 8)) || !(vpw = PStr(out, cap, &at, "", 8))
        || !(uam = PStr(out, cap, &at, "No User Authent", 31)))
        return 0;
    /* the server's TCP address (AFPAlternateAddress: version 0, one tag of
       type kAFPTagTypeIPPort: length 8, type 2, IPv4, port) */
    if (at & 1) out[at++] = 0;
    if (at + 2 + 8 > cap) return 0;
    alt = at;
    out[at++] = 0;
    out[at++] = 1;
    out[at++] = 8;
    out[at++] = 2;
    memcpy(out + at, ip, 4);
    at += 4;
    Put16(out + at, port);
    at += 2;
    Put16(out + kZoneOff, (unsigned)zone);
    Put16(out + kServerOff, (unsigned)srv);
    Put16(out + kVolOff, (unsigned)vol);
    Put16(out + kUserOff, (unsigned)user);
    Put16(out + kUserPwOff, (unsigned)upw);
    Put16(out + kVolPwOff, (unsigned)vpw);
    Put16(out + kExtFlags, 0x0001);                    /* kAFPExtendedFlagsAlternateAddressMask */
    Put16(out + kUamNameOff, (unsigned)uam);
    Put16(out + kAltAddrOff, (unsigned)alt);
    if (at & 1) out[at++] = 0;
    Put16(out + kLength, (unsigned)at);
    return at;
}
