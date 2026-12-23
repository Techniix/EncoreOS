/* The sounds, through Mac OS's Sound Manager. */
#ifndef FIRMAMENT_SOUNDS_H
#define FIRMAMENT_SOUNDS_H
#include "tones.h"

/* volume 0 to 255; the same sound is not repeated within a quarter second */
void sound_play(int which, int volume, double t);
void sound_off(int off);        /* 1: nothing is played */
void sound_close(void);

#endif
