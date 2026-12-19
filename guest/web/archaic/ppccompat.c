/* SPDX-License-Identifier: Apache-2.0 (Archaic's licence, so it can go upstream) */
/* ppccompat.c - Toolbox routines that are 68k traps with no PowerPC
 * import (InterfaceLib has none): defined here for the PowerPC build. */
#include <Multiverse.h>
pascal short HiWord(long x) { return (short)((unsigned long)x >> 16); }
pascal short LoWord(long x) { return (short)x; }
