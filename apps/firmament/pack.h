/* The files that are too large for the program itself (music, sounds): one
   pack (tools/pack.py), read a file at a time from wherever it lies. */
#ifndef FIRMAMENT_PACK_H
#define FIRMAMENT_PACK_H

/* how the pack is read: the bytes got, 0 at the end. To be set first */
extern long (*pack_read)(long offset, void *buf, long len);

/* a file being fetched, in pieces so that nobody has to wait for it */
typedef struct {
    unsigned char *data;
    int size, got;
    long at;
} PackFile;

int pack_begin(PackFile *f, const char *name);        /* 0: there is no such file */
int pack_more(PackFile *f, int most);                 /* 1: it is all there, 0: not yet, -1: it cannot be read */
void pack_end(PackFile *f);                           /* frees it */

#endif
