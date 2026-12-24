/* Grace & Dread's effects (several takes of each) and the background: loops of
   two channels, called beds. */
#ifndef FW_GUARD_BANK_H
#define FW_GUARD_BANK_H
#include <stdint.h>

#define BANK_RATE 44100

#define SOUND(n, k, file)
#define NAME(n, k) SN_##n,
#define BED(n, file)
enum {
#include "sounds/bank.h"
    SN_COUNT
};
#undef NAME
#undef BED
#define NAME(n, k)
#define BED(n, file) BED_##n,
enum {
#include "sounds/bank.h"
    BED_COUNT
};
#undef NAME
#undef BED
#undef SOUND

int bank_takes(int which);
/* one take of an effect: samples of 16 bits, one channel (the caller frees it) */
int16_t *bank_sound(int which, int take, int *n);

typedef struct Bed Bed;
Bed *bed_open(int which);
int bed_ready(Bed *b, int most);                       /* as music_ready */
void bed_read(Bed *b, int16_t *out, int frames);      /* goes round for ever */
void bed_shut(Bed *b);

#endif
