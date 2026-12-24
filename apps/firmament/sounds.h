/* The sounds, through Mac OS's Sound Manager. */
#ifndef FIRMAMENT_SOUNDS_H
#define FIRMAMENT_SOUNDS_H
#include "music.h"
#include "tones.h"

/* volume 0 to 255; the same sound is not repeated within a quarter second */
void sound_play(int which, int volume, double t);
void sound_off(int off);        /* 1: nothing is played */
void sound_close(void);

/* Music, on a channel of its own: a piece is worked out beside the game (on
   another core), then played from a ring of short buffers. */
void music_volume(int v);                    /* 0 to 255; 0: none, and nothing is worked out */
void music_play(int which, double t);        /* what is playing fades out, then this begins */
void music_stop(double t);                   /* fades out */
/* call often. The piece playing or on its way, or -1 */
int music_tick(double t);

#endif
