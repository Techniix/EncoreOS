/* Firmament's sounds, worked out from numbers: no recordings. */
#ifndef FIRMAMENT_TONES_H
#define FIRMAMENT_TONES_H
#include <stdint.h>

#define TN_RATE 22050
enum { TN_TICK, TN_NO, TN_WARD, TN_KIND, TN_BOOM, TN_THUNDER, TN_OMEN, TN_RIFT, TN_SEALED, TN_HEART, TN_PRAYER, TN_HORN, TN_OLD,
       TN_SAINT, TN_JOINT, TN_WON, TN_LOST, TN_SPLASH, TN_TALK, TN_DAWN, TN_DUSK, TN_TAKEN, TN_COUNT };
/* makes one (the caller frees it); n: samples, 16 bits, one channel */
int16_t *tone_make(int which, int *n);

#endif
