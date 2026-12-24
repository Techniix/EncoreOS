/* The sounds, through Mac OS's Sound Manager. */
#ifndef FIRMAMENT_SOUNDS_H
#define FIRMAMENT_SOUNDS_H
#include "bank.h"
#include "music.h"

/* volume 0 to 255, pan -100 (left) to 100; the same sound is not repeated
   within a quarter of a second */
void sound_play(int which, int volume, int pan, double t);
/* the small sounds of daily life: on half the channels at most, never in place
   of another, and the first to make room for what matters */
void sound_small(int which, int volume, int pan, double t);
void sound_off(int off);        /* 1: nothing is played */
void sound_close(void);

/* the background: how loud each bed should be, 0 to 255; they drift there */
void beds_want(const uint8_t want[BED_COUNT]);
void beds_tick(double t);       /* call often */

/* Music, on a channel of its own, streamed through a ring of buffers. */
void music_volume(int v);                    /* 0 to 255; 0: none */
void music_play(int which, double t);        /* what is playing fades out, then this begins */
void music_stop(double t);                   /* fades out */
/* call often. The piece playing or on its way, or -1 */
int music_tick(double t);

#endif
