/* SPDX-License-Identifier: GPL-2.0-or-later */
/* mc_io on C stdio files (Windows, Mac OS X, Linux): disc and base images,
 * ISO output files, and device nodes opened by the platform layer. */
#ifndef MC_STDIO_IO_H
#define MC_STDIO_IO_H

#include <stdio.h>

#include "media.h"

extern const mc_io mc_stdio_io;
uint64_t mc_stdio_size(FILE *f);

#endif
