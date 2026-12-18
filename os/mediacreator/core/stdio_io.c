/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "stdio_io.h"

static int seek(FILE *f, uint64_t off)
{
#ifdef _WIN32
    return _fseeki64(f, (long long)off, SEEK_SET);
#else
    return fseeko(f, (off_t)off, SEEK_SET);
#endif
}

static int rd(void *h, uint64_t off, void *buf, uint32_t len)
{
    return seek(h, off) || fread(buf, 1, len, h) != len ? -1 : 0;
}

static int wr(void *h, uint64_t off, const void *buf, uint32_t len)
{
    return seek(h, off) || fwrite(buf, 1, len, h) != len ? -1 : 0;
}

static int fl(void *h) { return fflush(h) ? -1 : 0; }

const mc_io mc_stdio_io = { rd, wr, fl };

uint64_t mc_stdio_size(FILE *f)
{
#ifdef _WIN32
    if (_fseeki64(f, 0, SEEK_END)) return 0;
    return (uint64_t)_ftelli64(f);
#else
    if (fseeko(f, 0, SEEK_END)) return 0;
    return (uint64_t)ftello(f);
#endif
}
