/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Drawing again between Control Strip's own draw messages: a module keeps
 * the port and rectangle of the last one and checks them here first.
 */
#ifndef ENCOREOS_STRIP_PORT_H
#define ENCOREOS_STRIP_PORT_H
#include <Multiverse.h>

/* Never draw through a cached port that may have gone away (a closed
 * strip window): check that it is still a colour port whose PixMap and
 * rectangle make sense before using it. */
static Boolean PortLooksAlive(GrafPtr p, const Rect *cell)
{
    unsigned long a = (unsigned long)p, h, m;
    short *pr;
    if (a < 0x1000 || (a & 1)) return false;
    if ((*(short *)((char *)p + 6) & 0xC000) != 0xC000) return false;     /* portVersion: CGrafPort */
    h = *(unsigned long *)((char *)p + 2);                                 /* portPixMap */
    if (h < 0x1000 || (h & 1)) return false;
    m = *(unsigned long *)h;
    if (m < 0x1000 || (m & 1)) return false;
    if (!(*(short *)((char *)m + 4) & 0x8000)) return false;              /* rowBytes: a PixMap */
    pr = (short *)((char *)p + 16);                                        /* portRect */
    return cell->top >= pr[0] && cell->left >= pr[1] && cell->bottom <= pr[2] && cell->right <= pr[3];
}
#endif
