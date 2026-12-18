/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * chime: the EncoreOS startup chime, played from the initramfs as soon as
 * the kernel's sound driver is up, like a Mac's chime at power-on
 * (docs/design/boot-experience.md, "The chime").
 *
 * The sound is EncoreOS's own: a quick rising bell arpeggio (D, A, D,
 * F sharp) with inharmonic bell partials and a long warm decay, about two
 * seconds. Apple's chime is a sustained chord and is a registered sound
 * mark, so nothing of it is recorded or imitated here.
 *
 *   chime [VOLUME]        play on every sound card that has a playback
 *                         device; VOLUME 0..100 (default 60), 0 = silent
 *   chime --wav FILE      write the sound as a WAV file instead (tests)
 *
 * Plays with ALSA directly through tinyalsa (vendor/tinyalsa, BSD-3):
 * no alsa-lib, no PipeWire, nothing else running yet. Freshly started HD
 * Audio codecs come up muted, so the main playback switches are turned
 * on and their volumes set first.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <tinyalsa/asoundlib.h>

#define RATE 48000
#define SECONDS 2.4

static int16_t *samples;   /* interleaved stereo */
static size_t frames;

static void synthesize(double gain)
{
    /* four bell strikes, 70 ms apart, panned slightly left to right */
    static const double notes[] = { 293.66, 440.00, 587.33, 739.99 };
    static const double pan[] = { -0.25, -0.08, 0.08, 0.25 };
    /* bell partials (ratio, level, decay time in s): inharmonic upper
       partials die quickly, the fundamental rings */
    static const double part[][3] = {
        { 1.000, 1.00, 1.30 }, { 2.000, 0.45, 0.70 }, { 2.756, 0.25, 0.35 },
        { 4.070, 0.12, 0.20 }, { 5.404, 0.06, 0.12 },
    };
    frames = (size_t)(RATE * SECONDS);
    double *mix = calloc(frames * 2, sizeof *mix);
    samples = calloc(frames * 2, sizeof *samples);
    if (!mix || !samples) exit(1);
    for (int n = 0; n < 4; n++) {
        size_t start = (size_t)(RATE * 0.07 * n);
        double l = sqrt(0.5 * (1 - pan[n])), r = sqrt(0.5 * (1 + pan[n]));
        for (size_t i = start; i < frames; i++) {
            double t = (double)(i - start) / RATE, v = 0;
            double attack = t < 0.004 ? t / 0.004 : 1;
            for (size_t p = 0; p < sizeof part / sizeof part[0]; p++)
                v += part[p][1] * exp(-t / part[p][2]) * sin(2 * M_PI * notes[n] * part[p][0] * t);
            v *= attack * (n == 3 ? 0.85 : 1.0);
            mix[2 * i] += v * l;
            mix[2 * i + 1] += v * r;
        }
    }
    /* normalise to the requested level, fade the last 150 ms to silence */
    double peak = 1e-9;
    for (size_t i = 0; i < frames * 2; i++) if (fabs(mix[i]) > peak) peak = fabs(mix[i]);
    for (size_t i = 0; i < frames; i++) {
        double fade = (double)(frames - i) / (RATE * 0.15);
        if (fade > 1) fade = 1;
        for (int c = 0; c < 2; c++)
            samples[2 * i + c] = (int16_t)lrint(mix[2 * i + c] / peak * 0.8 * 32767 * gain * fade);
    }
    free(mix);
}

static int write_wav(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return 1;
    uint32_t data = (uint32_t)(frames * 4), riff = data + 36, fmt = 16, rate = RATE, bps = RATE * 4;
    uint16_t pcm = 1, ch = 2, align = 4, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fmt, 4, 1, f); fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f);
    fwrite(&bps, 4, 1, f); fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
    fwrite(samples, 4, frames, f);
    return fclose(f) ? 1 : 0;
}

/* turn on the main outputs of a card: playback switches on, volumes to
 * about three quarters (the chime's own level does the rest) */
static void unmute(unsigned card)
{
    static const char *const outputs[] = {
        "Master", "PCM", "Speaker", "Headphone", "Front", "Line Out", "Auto-Mute Mode",
    };
    struct mixer *m = mixer_open(card);
    if (!m) return;
    for (unsigned i = 0; i < mixer_get_num_ctls(m); i++) {
        struct mixer_ctl *c = mixer_get_ctl(m, i);
        const char *name = mixer_ctl_get_name(c);
        int ours = 0;
        for (size_t o = 0; o < sizeof outputs / sizeof outputs[0]; o++)
            if (!strncmp(name, outputs[o], strlen(outputs[o]))) ours = 1;
        if (!ours || !strstr(name, "Playback")) continue;
        unsigned n = mixer_ctl_get_num_values(c);
        if (mixer_ctl_get_type(c) == MIXER_CTL_TYPE_BOOL) {
            for (unsigned v = 0; v < n; v++) mixer_ctl_set_value(c, v, 1);
        } else if (mixer_ctl_get_type(c) == MIXER_CTL_TYPE_INT && strstr(name, "Volume")) {
            for (unsigned v = 0; v < n; v++) mixer_ctl_set_percent(c, v, 75);
        }
    }
    mixer_close(m);
}

static int play(unsigned card)
{
    struct pcm_config cfg = {
        .channels = 2, .rate = RATE, .format = PCM_FORMAT_S16_LE,
        .period_size = 1024, .period_count = 4,
    };
    struct pcm *p = pcm_open(card, 0, PCM_OUT, &cfg);
    if (!p || !pcm_is_ready(p)) {
        fprintf(stderr, "chime: card %u: %s\n", card, p ? pcm_get_error(p) : "cannot open");
        if (p) pcm_close(p);
        return -1;
    }
    unmute(card);
    size_t done = 0, chunk = 1024;
    while (done < frames) {
        size_t n = frames - done < chunk ? frames - done : chunk;
        if (pcm_writei(p, samples + 2 * done, (unsigned)n) < 0) break;
        done += n;
    }
    pcm_wait(p, 3000);
    pcm_close(p);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--wav")) {
        synthesize(1.0);
        return write_wav(argv[2]);
    }
    int volume = argc > 1 ? atoi(argv[1]) : 60;
    if (volume <= 0) return 0;
    if (volume > 100) volume = 100;
    synthesize(volume / 100.0);
    /* the sound driver may still be probing the codec: look for up to 5 s */
    int played = 0;
    for (int tries = 0; tries < 50 && !played; tries++) {
        for (unsigned card = 0; card < 8; card++) {
            char path[64];
            snprintf(path, sizeof path, "/dev/snd/pcmC%uD0p", card);
            if (access(path, F_OK)) continue;
            if (!play(card)) { played = 1; break; }
        }
        if (!played) usleep(100000);
    }
    if (played) fprintf(stderr, "chime: played\n");
    else {
        fprintf(stderr, "chime: no sound card could play it; /dev/snd:");
        for (unsigned card = 0; card < 8; card++) {
            char path[64];
            snprintf(path, sizeof path, "/dev/snd/controlC%u", card);
            if (!access(path, F_OK)) fprintf(stderr, " card%u", card);
        }
        fprintf(stderr, "\n");
    }
    return played ? 0 : 1;
}
