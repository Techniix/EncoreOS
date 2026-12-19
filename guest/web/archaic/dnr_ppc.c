/* SPDX-License-Identifier: Apache-2.0 (Archaic's licence, so it can go upstream) */
/* dnr_ppc.c - the resolver for Archaic on PowerPC Mac OS (EncoreOS
 * evaluation build). MacTCP's resolver is 68k code called through a
 * code resource (dnr.c); on PowerPC only dotted addresses are taken for
 * now, which is all EncoreOS needs: WRP is the PC itself, 10.0.2.2. */
#include <MacTypes.h>
#include "dnr.h"

OSErr dnr_open(void) { return noErr; }
void dnr_close(void) {}
OSErr dnr_lookup(const char *host, unsigned long *addr, long timeoutTicks)
{
    (void)host; (void)addr; (void)timeoutTicks;
    return -23041;   /* nameSyntaxErr-ish: a name, not an address */
}
