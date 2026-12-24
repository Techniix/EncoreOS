/* Firmament's music: scores of its own, played by a small orchestra of
   arithmetic (music.c). No recordings, nobody else's tunes. */
#ifndef FIRMAMENT_MUSIC_H
#define FIRMAMENT_MUSIC_H
#include <stdint.h>

#define MU_RATE 22050
enum {
    MU_TITLE,                    /* Firmament */
    MU_MAREN, MU_VORR, MU_BRANNOC, MU_YSOLDE, MU_KAZMAR, MU_OMBRINE, MU_SOLENNE, MU_PIM,   /* in the order of D_* */
    MU_FIELDS, MU_ROADS, MU_STONES, MU_FESTIVAL,        /* for everyone, by day */
    MU_NIGHT, MU_FROST, MU_EMBERS,                      /* rifts and the Long Night; the cold; war and the last act */
    MU_COUNT
};
extern const char *const music_names[MU_COUNT];
/* the whole piece: frames of two 16-bit channels (the caller frees it).
   *stop may be set from another thread to give up early (then NULL) */
int16_t *music_make(int which, int *frames, volatile int *stop);

#endif
