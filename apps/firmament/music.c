/*
 * Firmament's music. A piece is a score: chords, one to a bar; melodies,
 * written out; patterns for the plucked strings, the bass and the drums;
 * and a form that says which part follows which. The players are a few
 * lines of arithmetic each: plucked strings (Karplus and Strong's delay
 * line), a flute with breath in it, bowed strings, a choir, a horn, bells, a
 * music box, a reed, drums and an anvil; and a hall round them all.
 *
 * The title's first four notes (up a fifth, up to the seventh, down to the
 * flat sixth) are the firmament's own; each god's theme bends them its own
 * way, and the night turns them upside down.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#include "music.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI2 6.28318530718f
#define R ((float)MU_RATE)

const char *const music_names[MU_COUNT] = {
    "Firmament", "Before the Shores", "The Sky Is Not Big Enough", "The Same Mountain", "Eaten from Her Hand", "What They Would Do", "Nobody Prays Out Loud",
    "Never Once Late", "Before the Others Arrived", "Barley Bridge", "The Road Out of the Sea", "What They Left Running", "Lanterns",
    "Something Beats, a Long Way Down", "Ice from the Poles", "Quick to War",
};

/* --------------------------------------------------------------- scores */

enum { I_NONE, I_HARP, I_LUTE, I_FLUTE, I_STRINGS, I_CHOIR, I_HORN, I_BELL, I_BOX, I_REED, I_BASS, I_PIZZ };

typedef struct {
    char name;                   /* A, B, C; i the way in, o the way out */
    const char *chords;          /* a bar each */
    const char *tune, *second;   /* note.length in eighths; - rests; second: another voice */
} Part;

typedef struct {
    float bpm;                   /* quarters a minute */
    int bar;                     /* eighths in a bar */
    float swing;                 /* the second of two eighths comes late by this much of one */
    const char *form;
    int lead[3], second, pluck, pad;             /* who plays the tune, in turn */
    float lead_v, second_v, pluck_v, pad_v, bass_v, drum_v, wet;
    const char *arp, *arp2, *bass;               /* steps of the chord, one to an eighth: 0 root, 1 third, 2 fifth, 3 root above... */
    const char *drum, *tap, *shake, *anvil;      /* X loud, x soft */
    int from;                    /* the drums come in at this part of the form */
    Part part[5];
} Score;

static const Score kScore[MU_COUNT] = {
[MU_TITLE] = { 66, 8, 0, "iABCAo", { I_FLUTE, I_HORN, I_CHOIR }, I_STRINGS, I_HARP, I_STRINGS, .9f, .34f, .5f, .5f, .5f, .5f, .42f,
    "02345432", "03457543", "0-----2-", "X-------", "------x-", "", "", 2, {
    { 'i', "Dm Bbmaj7 Dm C", "", "" },
    { 'A', "Dm Bbmaj7 F C Gm Dm Bb Asus4", "d4.2 a4.4 c5.2 bb4.6 a4.2 f4.2 g4.2 a4.4 g4.6 e4.2 bb4.3 a4.1 g4.2 f4.2 a4.6 -.2 d5.3 c5.1 bb4.2 f4.2 a4.8",
      "" },
    { 'B', "F C Dm Bb F C Gm A", "c5.3 d5.1 a4.4 g4.3 a4.1 e4.4 f4.2 a4.2 d5.4 d5.2 c5.2 bb4.4 a4.3 c5.1 f5.4 e5.3 d5.1 c5.4 bb4.2 d5.2 g5.4 e5.8",
      "a4.8 g4.8 f4.8 f4.8 a4.8 g4.8 g4.8 c#5.8" },
    { 'C', "Bb C Dm Dm Bb C Dm A", "f5.6 d5.2 e5.4 c5.4 d5.3 e5.1 f5.2 a5.2 d5.8 f5.4 g5.2 f5.2 e5.4 g5.4 a5.6 f5.2 e5.8", "d4.8 e4.8 f4.8 a4.8 bb4.8 c5.8 d5.8 c#5.8" },
    { 'o', "Dm Bbmaj7 Gm D", "d4.2 a4.4 c5.2 bb4.8 g4.8 f#4.8", "" } } },
[MU_MAREN] = { 58, 6, 0, "iABAcBAo", { I_FLUTE, I_REED, I_FLUTE }, I_STRINGS, I_HARP, I_STRINGS, .8f, .3f, .55f, .42f, .4f, .22f, .5f,
    "024542", "035753", "0--2--", "X-----", "", "x--x--", "", 2, {
    { 'i', "G Aadd9 G Aadd9", "", "" },
    { 'A', "G A Em Bm G A D D", "d5.2 b4.1 g4.2 a4.1 c#5.3 a4.3 b4.2 e5.1 d5.2 b4.1 f#4.3 a4.3 b4.2 d5.1 g5.2 f#5.1 e5.3 c#5.3 d5.6 -.6", "" },
    { 'B', "Bm F#m G D Em Bm G A", "f#5.3 d5.2 b4.1 c#5.3 a4.3 b4.2 d5.1 b4.2 g4.1 a4.6 g4.2 b4.1 e5.2 g5.1 f#5.3 d5.3 b4.2 a4.1 g4.2 b4.1 a4.6",
      "d4.6 c#4.6 b3.6 a3.6 b3.6 d4.6 d4.6 e4.6" },
    { 'c', "G A G A", "", "b4.6 c#5.6 d5.6 e5.6" },
    { 'o', "G A G D", "d5.2 b4.1 g4.3 a4.6 b4.6 a4.6", "" } } },
[MU_VORR] = { 104, 8, 0, "iAABCABo", { I_HORN, I_STRINGS, I_HORN }, I_CHOIR, I_PIZZ, I_STRINGS, .85f, .35f, .42f, .4f, .6f, .85f, .34f,
    "00200320", "03230323", "0-00-0-0", "X--X--X-", "----x--x", "xxxxxxxx", "", 1, {
    { 'i', "Em Em C D", "", "" },
    { 'A', "Em C G D Em G C B", "e4.3 b4.3 d5.2 c5.6 b4.2 g4.3 a4.3 b4.2 a4.4 f#4.4 e4.3 g4.3 b4.2 d5.4 b4.4 e5.3 d5.3 c5.2 b4.8", "" },
    { 'B', "C D Em Em Am D G B", "g5.6 e5.2 f#5.6 d5.2 e5.3 f#5.1 g5.2 b5.2 e5.8 c5.3 d5.1 e5.4 f#5.3 e5.1 d5.4 b4.4 d5.4 d#5.8", "c5.8 a4.8 g4.8 b4.8 a4.8 f#4.8 g4.8 f#4.8" },
    { 'C', "Em F Em F Am G F B", "-.4 e5.1 f5.1 e5.2 c5.4 a4.4 b4.4 e5.1 f5.1 e5.2 c5.8 a4.2 c5.2 e5.2 a5.2 g5.4 d5.4 f5.3 e5.1 c5.4 b4.8", "" },
    { 'o', "C D Em Em", "g4.4 a4.4 b4.4 d5.4 e5.8 -.8", "g4.8 a4.8 b4.16" } } },
[MU_BRANNOC] = { 76, 8, 0, "iABACBo", { I_HORN, I_REED, I_STRINGS }, I_CHOIR, I_LUTE, I_STRINGS, .8f, .32f, .55f, .38f, .55f, .55f, .36f,
    "0-2-3-2-", "0-2432-2", "0---2---", "X---x---", "--x---x-", "", "X-----x-", 1, {
    { 'i', "G F G F", "", "" },
    { 'A', "G F C G G F Am D", "g3.2 d4.3 e4.1 f4.2 e4.4 c4.4 e4.3 d4.1 c4.2 e4.2 d4.8 g3.2 d4.3 e4.1 f4.2 a4.4 f4.4 e4.3 d4.1 c4.2 a3.2 d4.8", "" },
    { 'B', "C G F C Dm G F G", "g4.4 e4.2 c4.2 d4.4 b3.4 c4.2 f4.2 a4.2 f4.2 g4.6 e4.2 f4.3 e4.1 d4.4 g4.3 f4.1 d4.4 c4.2 d4.2 f4.4 g4.8", "e4.8 d4.8 f4.8 e4.8 a4.8 b4.8 a4.8 b4.8" },
    { 'C', "Em C G D Em C D D", "b4.6 g4.2 c5.4 g4.4 b4.3 a4.1 g4.4 a4.8 b4.4 e5.4 d5.3 c5.1 g4.4 a4.4 f#4.4 d4.8", "" },
    { 'o', "G F G G", "g3.2 d4.3 e4.1 f4.2 e4.4 c4.4 g3.16", "" } } },
[MU_YSOLDE] = { 92, 6, 0, "iABACABo", { I_REED, I_FLUTE, I_REED }, I_FLUTE, I_LUTE, I_STRINGS, .75f, .3f, .6f, .3f, .4f, .4f, .38f,
    "023432", "0-2-3-", "0-----", "X-----", "--x-x-", "x-xx-x", "", 1, {
    { 'i', "Am G Am G", "", "" },
    { 'A', "Am G F G Am G F E", "a4.2 e5.2 d5.1 c5.1 b4.3 g4.3 a4.2 c5.2 a4.1 f4.1 g4.6 a4.2 e5.2 d5.1 e5.1 g5.3 d5.3 f5.2 e5.1 c5.2 a4.1 b4.6", "" },
    { 'B', "C G D Am C G D E", "e5.4 g5.2 d5.4 b4.2 a4.2 d5.2 f#5.2 e5.6 g5.3 e5.3 d5.2 e5.1 b4.3 a4.2 b4.2 d5.2 e5.6", "c5.6 b4.6 f#4.6 a4.6 e5.6 d5.6 f#5.6 g#4.6" },
    { 'C', "F Am F Am Dm Am Bdim E", "-.1 c5.1 a4.1 f4.1 a4.1 c5.1 e5.6 -.1 c5.1 a4.1 f4.1 a4.1 c5.1 c5.6 d5.2 f5.2 a5.2 e5.4 c5.2 d5.2 b4.2 f4.2 e4.6", "" },
    { 'o', "Am G F A", "a4.2 e5.2 d5.2 b4.6 c5.6 c#5.6", "" } } },
[MU_KAZMAR] = { 112, 7, 0, "iABACABo", { I_REED, I_HORN, I_LUTE }, I_HORN, I_LUTE, I_STRINGS, .8f, .32f, .5f, .3f, .6f, .85f, .28f,
    "0-02-02", "0230234", "0--0-0-", "X--x-x-", "--x---x", "xxxxxxx", "x--X---", 1, {
    { 'i', "D D Eb D", "", "" },
    { 'A', "D D Eb D D Gm Eb D", "d4.3 a4.2 bb4.2 a4.3 f#4.2 eb4.2 g4.3 bb4.2 g4.2 f#4.7 d5.3 c5.2 bb4.2 bb4.3 a4.2 g4.2 g4.2 f#4.1 eb4.2 g4.2 d4.7", "" },
    { 'B', "Gm Cm D D Gm Cm Eb D", "d5.3 g5.2 f#5.2 eb5.3 c5.2 eb5.2 d5.3 c5.2 bb4.2 a4.7 bb4.3 d5.2 g5.2 g5.3 eb5.2 c5.2 bb4.2 c5.1 bb4.2 g4.2 a4.7", "g4.7 eb4.7 f#4.7 d4.7 g4.7 eb4.7 g4.7 f#4.7" },
    { 'C', "D Eb D Cm D Eb Cm D", "a4.1 bb4.1 a4.1 f#4.2 d4.2 g4.1 a4.1 bb4.1 g4.2 eb4.2 a4.1 bb4.1 c5.1 d5.2 a4.2 c5.3 eb5.4 d5.1 eb5.1 d5.1 a4.2 f#4.2 g4.1 bb4.1 eb5.1 d5.2 bb4.2 c5.3 g4.4 a4.7", "" },
    { 'o', "D Eb D D", "d4.3 a4.2 bb4.2 g4.7 d4.14", "" } } },
[MU_OMBRINE] = { 60, 8, 0, "iABACo", { I_BOX, I_CHOIR, I_BOX }, I_CHOIR, I_HARP, I_CHOIR, .7f, .28f, .34f, .4f, .4f, .2f, .55f,
    "0---3-1-", "0-2-4-1-", "0-------", "X-------", "", "", "", 2, {
    { 'i', "Bm Bm Cmaj7 Bm", "", "" },
    { 'A', "Bm G Em F# Bm G C F#", "b4.2 f#5.3 a5.1 g5.2 f#5.4 d5.2 b4.2 g5.3 f#5.1 e5.2 b4.2 c#5.6 a#4.2 b4.2 f#5.3 a5.1 b5.2 a5.4 g5.2 d5.2 e5.3 g5.1 c5.4 c#5.8", "" },
    { 'B', "Em Bm C Bm Em Bm C F#", "-.2 e5.2 g5.2 b5.2 f#5.6 d5.2 e5.2 c5.2 g5.4 f#5.8 -.2 g5.2 b5.2 e6.2 d6.4 b5.4 c6.2 g5.2 e5.4 f#5.8", "e4.8 f#4.8 g4.8 f#4.8 e4.8 d4.8 c4.8 c#4.8" },
    { 'C', "Cmaj7 Bm Cmaj7 Bm", "e5.6 b4.2 d5.8 g5.6 e5.2 f#5.8", "" },
    { 'o', "Bm G C Bm", "b4.2 f#5.3 a5.1 g5.2 d5.8 e5.8 b4.8", "" } } },
[MU_SOLENNE] = { 80, 8, 0, "iABACBAo", { I_STRINGS, I_FLUTE, I_HORN }, I_STRINGS, I_HARP, I_CHOIR, .8f, .32f, .55f, .36f, .45f, .4f, .45f,
    "02432432", "02354532", "0---2---", "X-------", "----x---", "", "", 2, {
    { 'i', "C D C D", "", "" },
    { 'A', "C D Em G C D G G", "g4.2 e5.4 g5.2 f#5.6 d5.2 e5.3 f#5.1 g5.2 b5.2 d5.8 e5.2 g5.4 c6.2 b5.3 a5.1 f#5.4 g5.8 -.8", "" },
    { 'B', "Em Bm C G Am Em F D", "b5.4 g5.2 e5.2 f#5.3 e5.1 d5.4 e5.2 g5.2 c5.4 d5.3 c5.1 b4.4 c5.2 e5.2 a5.4 g5.3 f#5.1 e5.4 f5.3 e5.1 c5.4 d5.8", "e4.8 d4.8 e4.8 d4.8 e4.8 e4.8 f4.8 f#4.8" },
    { 'C', "C G Am F C G F D", "g5.8 b5.3 a5.1 g5.4 a5.4 e5.4 f5.3 g5.1 a5.4 g5.4 c6.4 b5.6 g5.2 a5.3 g5.1 f5.4 f#5.8", "e5.8 d5.8 c5.8 c5.8 e5.8 d5.8 c5.8 a4.8" },
    { 'o', "C D C G", "g4.2 e5.4 g5.2 f#5.8 e5.8 d5.8", "" } } },
[MU_PIM] = { 116, 8, .33f, "iABACABo", { I_REED, I_BOX, I_FLUTE }, I_LUTE, I_PIZZ, I_NONE, .72f, .3f, .55f, 0, .55f, .5f, .26f,
    "0-2-3-2-", "-1-2-1-2", "0---2---", "x---x---", "--x---x-", "x-xxx-xx", "", 1, {
    { 'i', "D G D A", "", "" },
    { 'A', "D G D A D G A D", "d5.1 a4.1 b4.1 d5.2 -.1 f#5.2 e5.1 d5.1 b4.2 g4.2 -.2 a4.1 b4.1 d5.1 a4.2 f#4.1 a4.2 e5.3 c#5.1 a4.2 -.2 d5.1 a4.1 b4.1 d5.2 -.1 a5.2 g5.1 e5.1 d5.2 b4.2 -.2 c#5.1 e5.1 a5.1 g5.2 e5.1 c#5.2 d5.4 -.4", "" },
    { 'B', "Bm F#m G D Bm F#m E A", "b4.1 d5.1 f#5.2 b5.2 a5.2 c#5.1 f#5.1 a5.2 f#5.4 g5.1 f#5.1 e5.2 d5.2 b4.2 a4.4 -.4 b5.2 f#5.1 d5.1 b4.4 a5.2 f#5.1 c#5.1 a4.4 g#4.2 b4.2 e5.2 g#5.2 a5.4 -.4", "f#4.8 a4.8 b4.8 a4.8 d5.8 c#5.8 b4.8 c#5.8" },
    { 'C', "G D G D Em A F#m A", "-.2 b5.1 g5.1 d5.2 -.2 a5.1 f#5.1 d5.2 -.4 b5.1 g5.1 d5.2 g5.4 f#5.8 e5.1 g5.1 b5.2 a5.1 g5.1 e5.2 c#5.1 e5.1 a5.2 g5.1 e5.1 c#5.2 f#5.3 e5.1 c#5.2 a4.2 e5.4 -.4", "" },
    { 'o', "D G A D", "d5.1 a4.1 b4.1 d5.2 -.3 g5.1 e5.1 d5.2 b4.4 a4.2 c#5.2 e5.4 d5.2 -.2 d6.1 -.3", "" } } },
[MU_FIELDS] = { 96, 8, .12f, "iABABCABo", { I_FLUTE, I_LUTE, I_REED }, I_REED, I_LUTE, I_STRINGS, .75f, .32f, .6f, .28f, .45f, .5f, .32f,
    "02324232", "0-23-232", "0---2---", "X--x--x-", "--x---x-", "x-x-x-xx", "", 1, {
    { 'i', "Dm C Dm C", "", "" },
    { 'A', "Dm C Dm Am Bb C Dm Dm", "d5.2 e5.1 f5.1 a5.2 f5.2 e5.2 c5.2 g4.2 c5.2 d5.2 a4.2 d5.2 f5.2 e5.6 -.2 d5.2 f5.1 d5.1 bb4.2 d5.2 c5.2 e5.2 g5.3 e5.1 f5.1 e5.1 c5.2 d5.4 -.8", "" },
    { 'B', "F C Gm Dm F C Gm A", "a5.3 g5.1 f5.2 c5.2 g5.3 f5.1 e5.2 c5.2 d5.2 bb4.2 g4.2 bb4.2 a4.6 -.2 c5.2 f5.2 a5.2 c6.2 g5.3 a5.1 g5.4 bb5.2 a5.1 g5.1 d5.2 g5.2 e5.8", "f4.8 e4.8 d4.8 f4.8 a4.8 c5.8 bb4.8 c#5.8" },
    { 'C', "Bb F C Dm Bb F Gm A", "-.2 f5.2 d5.2 bb4.2 c5.6 a4.2 g4.2 c5.2 e5.2 g5.2 f5.8 -.2 d5.2 f5.2 bb5.2 a5.6 f5.2 g5.2 d5.2 bb4.2 g4.2 a4.8", "" },
    { 'o', "Dm C Dm Dm", "d5.2 e5.1 f5.1 a5.4 g5.2 e5.2 c5.4 d5.16", "" } } },
[MU_ROADS] = { 84, 8, 0, "iABACABo", { I_REED, I_HORN, I_FLUTE }, I_STRINGS, I_HARP, I_STRINGS, .75f, .34f, .52f, .4f, .5f, .5f, .42f,
    "03243234", "0-3-4-3-", "0--0--2-", "X--x----", "------x-", "x--x--x-", "", 2, {
    { 'i', "Am F Am G", "", "" },
    { 'A', "Am F C G Am F G Em", "a4.3 c5.1 e5.4 f5.3 e5.1 c5.4 e5.2 d5.1 c5.1 g4.4 b4.2 d5.2 g5.4 e5.3 c5.1 a4.4 c5.2 f5.2 a5.4 g5.3 f5.1 d5.4 e5.8", "" },
    { 'B', "F G Em Am F G C E", "a5.4 f5.2 c5.2 b5.4 g5.2 d5.2 g5.3 e5.1 b4.4 c5.8 f5.2 a5.2 c6.4 b5.3 a5.1 g5.4 e5.3 d5.1 c5.4 b4.8", "c5.8 d5.8 b4.8 a4.8 a4.8 b4.8 g4.8 g#4.8" },
    { 'C', "Dm Am Dm Am F C G E", "d5.6 f5.2 e5.8 f5.6 a5.2 e5.8 c5.3 a4.1 f5.4 e5.3 c5.1 g5.4 d5.6 b4.2 e5.8", "a4.8 a4.8 a4.8 c5.8 c5.8 g4.8 g4.8 g#4.8" },
    { 'o', "Am F G A", "a4.3 c5.1 e5.4 c5.8 b4.8 c#5.8", "" } } },
[MU_STONES] = { 54, 8, 0, "iABiAo", { I_CHOIR, I_BELL, I_FLUTE }, I_FLUTE, I_HARP, I_CHOIR, .6f, .3f, .4f, .5f, .4f, .25f, .6f,
    "0---4---", "0--3--5-", "0-------", "X-------", "", "", "", 2, {
    { 'i', "Dsus2 Dsus2 Bbmaj7 Csus2", "", "" },
    { 'A', "Dsus2 Bbmaj7 F Csus2 Dsus2 Bbmaj7 Gm Asus4", "a4.8 d5.4 f5.4 e5.4 c5.4 g4.8 a4.4 e5.4 d5.8 bb4.4 g4.4 a4.8", "" },
    { 'B', "Bb F C Dm Bb F Gm Dsus2", "f5.8 c5.8 e5.4 g5.4 a5.8 f5.8 c5.4 a4.4 bb4.8 a4.8", "-.4 d5.4 -.4 a4.4 -.4 c5.4 -.4 f5.4 -.4 bb4.4 -.4 f4.4 -.4 d5.4 e5.8" },
    { 'o', "Dsus2 Bbmaj7 Dsus2 Dsus2", "a4.8 d5.8 e5.8 -.8", "" }, { 0, 0, 0, 0 } } },
[MU_FESTIVAL] = { 126, 6, 0, "iABABCABo", { I_REED, I_FLUTE, I_LUTE }, I_FLUTE, I_LUTE, I_NONE, .72f, .34f, .6f, 0, .55f, .7f, .24f,
    "0-23-2", "02-32-", "0--2--", "X--x--", "--x--x", "x-xx-x", "", 1, {
    { 'i', "G C G D", "", "" },
    { 'A', "G C G D G C D G", "g4.1 b4.1 d5.1 g5.2 d5.1 e5.1 c5.1 e5.1 g5.3 d5.2 b4.1 g4.2 b4.1 a4.3 -.3 g4.1 b4.1 d5.1 g5.2 a5.1 b5.1 g5.1 e5.1 c5.3 d5.1 e5.1 f#5.1 a5.2 f#5.1 g5.3 -.3", "" },
    { 'B', "Em Bm C G Em Bm C D", "b5.2 g5.1 e5.2 g5.1 f#5.2 d5.1 b4.3 c5.1 e5.1 g5.1 e5.2 c5.1 d5.3 b4.3 g5.2 e5.1 b5.2 g5.1 a5.2 f#5.1 d5.3 e5.1 g5.1 e5.1 c5.2 e5.1 d5.6", "g4.6 f#4.6 e4.6 g4.6 b4.6 d5.6 g4.6 f#4.6" },
    { 'C', "C G D G C G A D", "c5.1 d5.1 e5.1 g5.3 b4.1 c5.1 d5.1 g5.3 a4.1 b4.1 c5.1 f#5.3 g5.6 e5.1 f#5.1 g5.1 c6.3 b5.2 g5.1 d5.3 c#5.1 e5.1 a5.1 g5.2 e5.1 f#5.6", "" },
    { 'o', "G C D G", "g4.1 b4.1 d5.1 g5.3 e5.3 c5.3 d5.3 f#5.3 g5.6", "" } } },
[MU_NIGHT] = { 72, 8, 0, "iAiBACo", { I_CHOIR, I_HORN, I_STRINGS }, I_BELL, I_PIZZ, I_STRINGS, .65f, .28f, .3f, .5f, .7f, .8f, .5f,
    "0---0-1-", "0-0-3-1-", "0--0----", "X-x-----", "----x---", "", "", 0, {
    { 'i', "Dm Eb Dm Eb", "", "" },
    { 'A', "Dm Eb Dm Dm Gm Eb Dm A", "d5.2 a4.4 g4.2 bb4.6 g4.2 a4.4 f4.4 d4.8 g4.2 d5.4 c5.2 bb4.4 g4.4 a4.3 g4.1 f4.4 e4.8", "" },
    { 'B', "Bb Eb Bb Eb Cm Gm Eb A", "f5.6 d5.2 eb5.8 f5.4 bb5.4 g5.8 eb5.3 d5.1 c5.4 d5.4 bb4.4 g4.4 bb4.4 a4.8", "bb4.8 g4.8 d5.8 bb4.8 g4.8 g4.8 eb5.8 c#5.8" },
    { 'C', "Dm Eb Dm A", "d4.2 a3.4 g3.2 bb3.8 d4.2 f4.2 a4.4 c#5.8", "a5.8 bb5.8 a5.8 e5.8" },
    { 'o', "Dm Eb Dm Dm", "d5.2 a4.4 g4.2 bb4.8 a4.16", "" } } },
[MU_FROST] = { 62, 6, 0, "iABACo", { I_BELL, I_FLUTE, I_BOX }, I_STRINGS, I_BOX, I_STRINGS, .6f, .32f, .3f, .46f, .35f, .15f, .6f,
    "4--5--", "3-4-5-", "0-----", "X-----", "", "x-----", "", 2, {
    { 'i', "F#m D F#m D", "", "" },
    { 'A', "F#m D A E F#m D Bm C#", "f#5.3 c#5.3 a5.2 f#5.1 d5.3 e5.3 c#5.2 a4.1 b4.6 a5.3 g#5.2 f#5.1 f#5.3 d5.3 b4.2 d5.1 f#5.2 e5.1 f5.6", "" },
    { 'B', "D A E F#m D A Bm C#", "a5.2 f#5.1 d5.3 e5.2 c#5.1 a4.3 b4.2 e5.1 g#5.3 a5.6 f#5.2 a5.1 d6.3 c#6.2 a5.1 e5.3 d5.2 b4.1 f#5.3 g#5.6", "f#4.6 e4.6 g#4.6 a4.6 f#4.6 e4.6 d4.6 c#4.6" },
    { 'C', "Dmaj7 E Dmaj7 E", "c#6.6 b5.6 a5.6 g#5.6", "f#5.6 g#5.6 a5.6 b5.6" },
    { 'o', "F#m D E F#m", "f#5.3 c#5.3 d5.6 b4.6 c#5.6", "" } } },
[MU_EMBERS] = { 96, 8, 0, "iABACABo", { I_HORN, I_STRINGS, I_REED }, I_HORN, I_PIZZ, I_STRINGS, .82f, .36f, .45f, .4f, .65f, .95f, .32f,
    "0-000200", "0-030230", "0-0-0-00", "X-xX--x-", "----X--x", "x-xxx-xx", "x-------", 1, {
    { 'i', "Cm Cm Ab G", "", "" },
    { 'A', "Cm Ab Fm G Cm Ab Db G", "c4.2 g4.3 ab4.1 bb4.2 ab4.4 eb4.4 f4.2 ab4.2 c5.4 b4.8 c5.2 g4.3 ab4.1 bb4.2 c5.4 eb5.4 f5.3 eb5.1 db5.4 b4.8", "" },
    { 'B', "Ab Bb Cm Cm Ab Bb Fm G", "eb5.6 c5.2 d5.6 bb4.2 c5.2 d5.2 eb5.2 g5.2 c5.8 eb5.4 ab5.4 f5.4 bb5.4 ab5.3 g5.1 f5.4 g5.8", "ab4.8 bb4.8 g4.8 g4.8 c5.8 d5.8 c5.8 b4.8" },
    { 'C', "Fm Cm Fm Cm Db Ab G G", "f5.3 c5.3 ab4.2 g4.8 ab5.3 f5.3 c5.2 eb5.8 f5.2 db5.2 ab4.4 c5.2 eb5.2 ab5.4 g5.6 f5.2 d5.8", "" },
    { 'o', "Ab G Cm Cm", "c5.2 g4.3 ab4.1 bb4.2 b4.8 c5.16", "" } } },
};

/* ------------------------------------------------------- reading a score */

typedef struct { int n; float *l, *r; uint32_t seed; volatile int *stop; } Hall;

static float rnd(Hall *h)
{
    h->seed = h->seed * 1664525u + 1013904223u;
    return (float)(int32_t)h->seed / 2147483648.0f;
}

/* a note's number (A4 is 69) from its letter; moves *s on */
static int letter(const char **s)
{
    static const int at[7] = { 9, 11, 0, 2, 4, 5, 7 };
    int c = **s | 32, n = at[(c - 'a') % 7];
    ++*s;
    if (**s == '#') n++, ++*s;
    else if (**s == 'b') n--, ++*s;
    return n;
}

static float hertz(float note) { return 440 * powf(2, (note - 69) / 12); }

typedef struct { int root, step[4], n; } Chord;

static const char *read_chord(const char *s, Chord *c)
{
    static const struct { const char *name; int step[4], n; } kind[] = {
        { "maj7", { 0, 4, 7, 11 }, 4 }, { "sus2", { 0, 2, 7 }, 3 }, { "sus4", { 0, 5, 7 }, 3 }, { "add9", { 0, 4, 7, 14 }, 4 }, { "dim", { 0, 3, 6 }, 3 },
        { "m7", { 0, 3, 7, 10 }, 4 }, { "m", { 0, 3, 7 }, 3 }, { "7", { 0, 4, 7, 10 }, 4 }, { "", { 0, 4, 7 }, 3 } };
    while (*s == ' ') s++;
    if (!*s) return NULL;
    c->root = letter(&s);
    for (int k = 0; k < 9; k++) {
        size_t l = strlen(kind[k].name);
        if (strncmp(s, kind[k].name, l) == 0 && (l || !*s || *s == ' ')) {
            memcpy(c->step, kind[k].step, sizeof c->step), c->n = kind[k].n, s += l;
            break;
        }
    }
    while (*s && *s != ' ') s++;
    return s;
}

/* ----------------------------------------------------------- the players */

static void add(Hall *h, int i, float v, float pan) { h->l[i] += v * (1 - pan), h->r[i] += v * (1 + pan); }

/* a string set moving once and left to itself: noise in a loop, a little duller each time round */
static void plucked(Hall *h, int at, float f, float v, float len, float bright, float pan)
{
    float line[1024], out = 0, last = 0, frac, pick;
    float period = R / f - 0.5f;                        /* the mean of two neighbours is half a step late */
    int n = (int)period, p = 0, stop = (int)(len * R);
    if (n < 4 || n > 1000) return;
    frac = period - (float)n;
    for (int i = 0; i <= n; i++) {
        pick = rnd(h);
        out += (pick - out) * bright;
        line[i] = out;
    }
    out = 0;
    for (int i = 0; i < stop && at + i < h->n; i++) {
        /* between two places of the loop, so that it is in tune */
        float a = line[p], b = line[(p + 1) % (n + 1)], x = a + (b - a) * (1 - frac), e = i > stop - 1500 ? (float)(stop - i) / 1500 : 1;
        float y = (x * 0.5f + last * 0.5f) * (f < 200 ? 0.9985f : 0.9965f);
        last = x;
        line[p] = y;
        p = (p + 1) % (n + 1);
        out += (x - out) * 0.75f;
        add(h, at + i, out * v * 1.9f * e, pan);
    }
}

/* sounds that are held: a few partials, how they come and go, and how they waver */
static void held(Hall *h, int at, float f, float v, float len, const float *part, int np, float in, float outt, float vib, float breath, int voices, float pan)
{
    int stop = (int)((len + outt) * R);
    for (int k = 0; k < voices; k++) {
        float ph = (float)k * 2.1f, d = 1 + ((float)k - (float)(voices - 1) / 2) * 0.0042f, noise = 0, side = pan + (voices > 1 ? ((float)k / (float)(voices - 1) - 0.5f) * 0.7f : 0);
        float cp = PI2 * f * d / R;
        for (int i = 0; i < stop && at + i < h->n; i++) {
            float t = (float)i / R, e = t < in ? t / in : t < len ? 1 - 0.18f * (t - in) / (len + 0.01f) : 0.82f * (1 - (t - len) / outt), s = 0;
            float w = vib * (t > 0.25f ? t < 0.8f ? (t - 0.25f) / 0.55f : 1 : 0);
            if (e <= 0) break;
            ph += cp * (1 + 0.0055f * w * sinf(PI2 * (4.7f + 0.3f * (float)k) * t + (float)k));
            for (int q = 0; q < np && f * (float)(q + 1) < R * 0.45f; q++) s += part[q] * sinf(ph * (float)(q + 1));
            if (breath > 0) noise += (rnd(h) - noise) * 0.35f, s += noise * breath * (1 + 2 * expf(-t * 18));
            add(h, at + i, s * v * e * sqrtf(e) / (float)voices, side);
        }
    }
}

static void struck(Hall *h, int at, float f, float v, float len, int kind, float pan)
{
    static const float ratio[2][5] = { { 1, 2.003f, 2.76f, 4.07f, 5.41f }, { 1, 3.01f, 6.1f, 0, 0 } }, loud[2][5] = { { 1, .42f, .3f, .16f, .08f }, { 1, .22f, .06f, 0, 0 } };
    for (int k = 0; k < 5; k++) {
        float fk = f * ratio[kind][k];
        if (fk < 20 || fk > R * 0.45f) continue;
        for (int i = 0; at + i < h->n; i++) {
            float t = (float)i / R, e = expf(-t * (1.7f + (float)k * 1.9f) / len) * (t < 0.003f ? t / 0.003f : 1);
            if (e < 0.0008f && t > 0.01f) break;
            add(h, at + i, sinf(PI2 * fk * t) * loud[kind][k] * v * e, pan);
        }
    }
}

static void play(Hall *h, int who, int at, float note, float v, float len, float pan)
{
    static const float flute[4] = { 1, .32f, .1f, .04f }, bow[9] = { 1, .62f, .46f, .33f, .24f, .17f, .12f, .08f, .05f }, choir[7] = { 1, .5f, .12f, .28f, .18f, .05f, .03f },
                       horn[7] = { 1, .8f, .52f, .3f, .16f, .08f, .04f }, reed[8] = { 1, .16f, .56f, .12f, .3f, .08f, .13f, .05f };
    float f = hertz(note);
    v *= 0.94f + 0.06f * rnd(h);                      /* nobody plays every note alike, or quite together */
    at += (int)(rnd(h) * 70 + 70);
    switch (who) {
    case I_HARP: plucked(h, at, f, v, 2.6f, .55f, pan); break;
    case I_LUTE: plucked(h, at, f, v, 1.5f, .8f, pan); plucked(h, at + 90, f * 1.0015f, v * .5f, 1.4f, .9f, -pan); break;
    case I_PIZZ: plucked(h, at, f, v, .45f, .4f, pan); break;
    case I_BASS: plucked(h, at, f, v * 1.2f, len + .4f, .25f, 0); held(h, at, f, v * .22f, len * .8f, flute, 2, .02f, .15f, 0, 0, 1, 0); break;
    case I_FLUTE: held(h, at, f, v * .30f, len * .92f, flute, 4, .055f, .12f, 1, .10f, 1, pan); break;
    case I_REED: held(h, at, f, v * .20f, len * .9f, reed, 8, .035f, .09f, .8f, .015f, 1, pan); break;
    case I_HORN: held(h, at, f, v * .20f, len * .93f, horn, 7, .075f, .16f, .35f, 0, 2, pan); break;
    case I_STRINGS: held(h, at, f, v * .17f, len * .98f, bow, 9, len > .8f ? .2f : .05f, .3f, .9f, .01f, 3, pan); break;
    case I_CHOIR: held(h, at, f, v * .23f, len, choir, 7, .24f, .5f, 1, .02f, 3, pan); break;
    case I_BELL: struck(h, at, f, v * .30f, 1.6f, 0, pan); break;
    case I_BOX: struck(h, at, f, v * .34f, .9f, 1, pan); break;
    }
}

/* a skin (its pitch falls as it is struck), a stick, seeds in a gourd, iron */
static void beat(Hall *h, int at, int what, float v)
{
    float ph = 0, a = 0, b = 0;
    int stop = (int)((what == 0 ? .7f : what == 1 ? .16f : what == 2 ? .07f : .9f) * R);
    for (int i = 0; i < stop && at + i < h->n; i++) {
        float t = (float)i / R, x = 0, n = rnd(h);
        switch (what) {
        case 0: ph += PI2 * 58 * (1 + 1.1f * expf(-t * 32)) / R; a += (n - a) * .12f; x = sinf(ph) * expf(-t * 7.5f) + a * .9f * expf(-t * 40); break;
        case 1: ph += PI2 * 188 * (1 + .5f * expf(-t * 60)) / R; a += (n - a) * .5f; x = (sinf(ph) * .5f + a * .6f) * expf(-t * 30); break;
        case 2: a += (n - a) * .7f; b += (a - b) * .25f; x = (a - b) * .55f * (t < .012f ? t / .012f : expf(-(t - .012f) * 70)); break;
        default: x = (sinf(PI2 * 1210 * t) + .7f * sinf(PI2 * 1893 * t) + .5f * sinf(PI2 * 3127 * t)) * .22f * expf(-t * 6) + n * .3f * expf(-t * 220);
        }
        if (i < 40) x *= (float)i / 40;
        add(h, at + i, x * v, what == 1 ? -.25f : what == 2 ? .35f : what == 3 ? .3f : 0);
    }
}

/* eight echoes that feed each other, each duller as it goes: a hall */
static void hall(Hall *h, float wet)
{
    static const int len[8] = { 1123, 1277, 1409, 1553, 1693, 1861, 2029, 2203 };
    float *line[8], low[8] = { 0 };
    int at[8] = { 0 }, ok = 1;
    for (int k = 0; k < 8; k++) ok &= (line[k] = calloc((size_t)len[k], sizeof(float))) != NULL;
    for (int i = 0; ok && i < h->n; i++) {
        float in = (h->l[i] + h->r[i]) * .35f, v[8], sum = 0, L = 0, Q = 0;
        for (int k = 0; k < 8; k++) {
            v[k] = line[k][at[k]];
            low[k] += (v[k] - low[k]) * .42f;
            sum += low[k];
        }
        for (int k = 0; k < 8; k++) {
            line[k][at[k]] = in + (low[k] - sum * .25f) * .86f;
            at[k] = at[k] + 1 == len[k] ? 0 : at[k] + 1;
            if (k & 1) L += v[k]; else Q += v[k];
        }
        h->l[i] += L * wet * .5f, h->r[i] += Q * wet * .5f;
    }
    for (int k = 0; k < 8; k++) free(line[k]);
}

/* ------------------------------------------------------------- a piece */

static const Part *find(const Score *S, char name)
{
    for (int k = 0; k < 5; k++) if (S->part[k].name == name) return &S->part[k];
    return NULL;
}

static int bars(const char *s)
{
    Chord c;
    int n = 0;
    while ((s = read_chord(s, &c))) n++;
    return n;
}

static void tune(Hall *h, const Score *S, const char *s, int who, float t0, float eighth, float v, float up, float pan)
{
    float t = 0;
    while (s && *s) {
        const char *dot;
        float len, late, end;
        int rest;
        float note = 0;
        while (*s == ' ') s++;
        if (!*s) break;
        rest = *s == '-';
        if (!rest) {
            int n = letter(&s);
            note = (float)(n + 12 * (*s++ - '0' + 1));
        } else s++;
        dot = s;
        len = (float)strtod(dot + 1, (char **)&s);
        late = fmodf(t, 2) == 1 ? S->swing : 0, end = fmodf(t + len, 2) == 1 ? S->swing : 0;
        if (!rest) play(h, who, (int)((t0 + (t + late) * eighth) * R), note + up, v * (fmodf(t, (float)S->bar) == 0 ? 1.06f : .96f), (len + end - late) * eighth, pan);
        t += len;
        if (h->stop && *h->stop) return;
    }
}

static int hit(const char *pat, int step) { int c = pat && *pat && step < (int)strlen(pat) ? pat[step] : '-'; return c == 'X' ? 2 : c == 'x' ? 1 : 0; }

int16_t *music_make(int which, int *frames, volatile int *stop)
{
    const Score *S;
    Hall H, *h = &H;
    int total = 0, seen[128] = { 0 };
    float eighth, t = 0.3f, top = 0.01f, gain;
    int16_t *out;
    if (which < 0 || which >= MU_COUNT) return NULL;
    S = &kScore[which], eighth = 30 / S->bpm;
    for (const char *f = S->form; *f; f++) if (find(S, *f)) total += bars(find(S, *f)->chords);
    H = (Hall){ (int)(((float)(total * S->bar) * eighth + 4.5f) * R), NULL, NULL, 991u + (uint32_t)which * 77, stop };
    h->l = calloc((size_t)h->n, sizeof(float)), h->r = calloc((size_t)h->n, sizeof(float));
    out = malloc((size_t)h->n * 4);
    if (!h->l || !h->r || !out) goto give_up;
    for (int f = 0; S->form[f]; f++) {
        const Part *P = find(S, S->form[f]);
        const char *s = P ? P->chords : NULL;
        Chord c;
        int b = 0, n = P ? bars(P->chords) : 0, again = seen[(int)S->form[f]]++, last = !S->form[f + 1], soft = S->form[f] == 'i' || last;
        const char *arp = (again & 1) || S->form[f] == 'B' ? S->arp2 : S->arp;
        if (!P) continue;
        tune(h, S, P->tune, S->lead[again % 3], t, eighth, S->lead_v, 0, -.12f);
        if (P->second && *P->second) tune(h, S, P->second, S->second, t, eighth, S->second_v * 1.5f, 0, .3f);
        /* the tune's second time has somebody an octave below it */
        else if (again == 2) tune(h, S, P->tune, S->second, t, eighth, S->second_v, -12, .3f);
        while (s && (s = read_chord(s, &c))) {
            float bt = t + (float)(b * S->bar) * eighth;
            int low = c.root > 7 ? c.root - 12 : c.root;         /* the bass lies between A flat and G */
            for (int k = 0; k < S->bar; k++) {
                float at = bt + ((float)k + (k & 1 ? S->swing : 0)) * eighth;
                int ch = k < (int)strlen(arp) ? arp[k] : '-', d;
                if (S->pluck && ch >= '0' && ch <= '9') {
                    d = ch - '0';
                    play(h, S->pluck, (int)(at * R), (float)(48 + (low < 0 ? low + 12 : low) + c.step[d % c.n] + 12 * (d / c.n)), S->pluck_v * (k == 0 ? .8f : .62f) * (soft ? .85f : 1), eighth, k & 1 ? .35f : -.3f);
                }
                ch = S->bass && k < (int)strlen(S->bass) ? S->bass[k] : '-';
                if (S->bass_v > 0 && ch >= '0' && ch <= '9' && (f > 0 || b >= n / 2)) {
                    d = ch - '0';
                    play(h, I_BASS, (int)(at * R), (float)(36 + low + c.step[d % c.n] + 12 * (d / c.n)), S->bass_v * .62f, eighth * 2, 0);
                }
                if (f >= S->from && !last) {
                    int full = b == n - 1 && k >= S->bar - 2 && S->drum_v > .4f;       /* a little run into the next part */
                    d = hit(S->drum, k);
                    if (d || full) beat(h, (int)(at * R), 0, S->drum_v * (d == 2 ? .6f : .36f));
                    if ((d = hit(S->tap, k))) beat(h, (int)(at * R), 1, S->drum_v * (d == 2 ? .5f : .3f));
                    if ((d = hit(S->shake, k))) beat(h, (int)(at * R), 2, S->drum_v * (k & 1 ? .2f : .3f));
                    if ((d = hit(S->anvil, k))) beat(h, (int)(at * R), 3, S->drum_v * (d == 2 ? .3f : .16f));
                }
            }
            if (S->pad)
                for (int k = 0; k < c.n; k++) {
                    int nt = 55 + (c.root + c.step[k] + 5) % 12;           /* close together, round the middle */
                    play(h, S->pad, (int)(bt * R), (float)nt, S->pad_v * (soft ? .6f : .5f), (float)S->bar * eighth * .98f, ((float)k / (float)(c.n - 1) - .5f) * .9f);
                }
            b++;
            if (stop && *stop) goto give_up;
        }
        t += (float)(n * S->bar) * eighth;
    }
    hall(h, S->wet);
    for (int i = 0; i < h->n; i++) {
        float a = fabsf(h->l[i]) > fabsf(h->r[i]) ? fabsf(h->l[i]) : fabsf(h->r[i]);
        if (a > top) top = a;
    }
    /* all about as loud as each other: by their mean, and held below the top */
    {
        double sum = 0;
        for (int i = 0; i < h->n; i++) sum += (double)h->l[i] * h->l[i] + (double)h->r[i] * h->r[i];
        gain = 0.105f / (float)sqrt(sum / (2.0 * h->n) + 1e-9);
    }
    for (int i = 0; i < h->n; i++) {
        float fade = i > h->n - 40000 ? (float)(h->n - i) / 40000 : 1;
        out[i * 2] = (int16_t)(tanhf(h->l[i] * gain) * fade * 31000), out[i * 2 + 1] = (int16_t)(tanhf(h->r[i] * gain) * fade * 31000);
    }
    free(h->l), free(h->r);
    *frames = h->n;
    return out;
give_up:
    free(h->l), free(h->r), free(out);
    return NULL;
}
