/* Grace & Dread's music: recordings of its own, from the pack. */
#ifndef FW_GUARD_MUSIC_H
#define FW_GUARD_MUSIC_H
#include <stdint.h>

#define MU_RATE 44100
enum {
    MU_TITLE,                    /* Grace & Dread */
    MU_MAREN, MU_VORR, MU_BRANNOC, MU_YSOLDE, MU_KAZMAR, MU_OMBRINE, MU_SOLENNE, MU_PIM,   /* in the order of D_* */
    MU_FIELDS, MU_ROADS, MU_STONES, MU_FESTIVAL,        /* for everyone, by day */
    MU_NIGHT, MU_FROST, MU_EMBERS,                      /* rifts and the Long Night; the cold; war and the last act */
    MU_COUNT
};
extern const char *const music_names[MU_COUNT];
/* a piece being played: opened, read in frames of two 16-bit channels until
   there are none left (0), and shut */
typedef struct MuPiece MuPiece;
MuPiece *music_open(int which);
int music_ready(MuPiece *p, int most);                 /* fetches up to most bytes. 1: it can be read, 0: call again, -1: it cannot */
int music_read(MuPiece *p, int16_t *out, int frames);
void music_shut(MuPiece *p);

#endif
