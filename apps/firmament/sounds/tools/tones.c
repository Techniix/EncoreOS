/*
 * The sounds that are worked out rather than recorded, written as raw
 * samples for bake.py, which lays them together with recordings:
 *
 *   tones FOLDER       one NAME.raw each, 16 bits, one channel, 22050 Hz
 *
 * Each is a few lines of arithmetic: bells are sums of partials
 * that are not quite in tune, stone and thunder are filtered noise, the
 * rifts are glass sliding down. All in one key (D, with the flat second
 * kept for what does not belong), so that they sit together.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define TN_RATE 22050
#define TONES T(TICK) T(NO) T(WARD) T(KIND) T(BOOM) T(THUNDER) T(OMEN) T(RIFT) T(SEALED) T(HEART) T(PRAYER) T(HORN) T(OLD) \
    T(SAINT) T(JOINT) T(WON) T(LOST) T(SPLASH) T(TALK) T(DAWN) T(DUSK) T(TAKEN) T(BOOM2) T(THUNDER2) T(WAVE) T(WIND) T(FIRE)
#define T(x) TN_##x,
enum { TONES TN_COUNT };
#undef T
#define T(x) #x,
static const char *const kName[TN_COUNT] = { TONES };
#undef T

#define PI2 6.28318530718f
#define D3 146.83f
#define EB3 155.56f
#define A3 220.0f
#define D4 293.66f
#define FS4 369.99f
#define A4 440.0f
#define D5 587.33f
#define E5 659.26f
#define FS5 739.99f
#define A5 880.0f

typedef struct { float *s; int n; uint32_t seed; } Mix;

static float rnd(Mix *m)
{
    m->seed = m->seed * 1664525u + 1013904223u;
    return (float)(int32_t)m->seed / 2147483648.0f;
}

/* struck: a bell (hard 1) down to a wooden bar (hard 0) */
static void bell(Mix *m, float at, float f, float v, float len, float hard)
{
    static const float r[6] = { 1, 2.003f, 2.76f, 4.07f, 5.41f, 6.9f }, a[6] = { 1, 0.45f, 0.34f, 0.2f, 0.12f, 0.07f };
    for (int k = 0; k < 6; k++)
        for (int i = (int)(at * TN_RATE), j = 0; i < m->n && f * r[k] < 9500; i++, j++) {
            float t = (float)j / TN_RATE, e = expf(-t * (3.2f + (float)k * 2.2f) / len) * (t < 0.004f ? t / 0.004f : 1);
            m->s[i] += sinf(PI2 * f * r[k] * t) * a[k] * (k ? hard : 1) * v * e;
            if (e < 0.0006f && t > 0.01f) break;
        }
}

/* breathed: several voices a little apart */
static void voices(Mix *m, float at, float f, float v, float in, float hold, float out, float vib)
{
    for (int k = 0; k < 3; k++) {
        float ph = (float)k * 1.7f, d = 1 + ((float)k - 1) * 0.0035f;
        int n = (int)((in + hold + out) * TN_RATE);
        for (int i = (int)(at * TN_RATE), j = 0; j < n && i < m->n; i++, j++) {
            float t = (float)j / TN_RATE, e = t < in ? t / in : t < in + hold ? 1 : 1 - (t - in - hold) / out;
            ph += PI2 * f * d * (1 + vib * 0.006f * sinf(PI2 * 5.1f * t + (float)k)) / TN_RATE;
            m->s[i] += (sinf(ph) + 0.35f * sinf(2 * ph) + 0.16f * sinf(3 * ph) + 0.06f * sinf(5 * ph)) * v * e * e / 3;
        }
    }
}

/* noise through a low-pass whose edge slides from f0 to f1 */
static void rush(Mix *m, float at, float f0, float f1, float v, float in, float len, float rough)
{
    float a = 0, b = 0;
    for (int i = (int)(at * TN_RATE), j = 0; i < m->n; i++, j++) {
        float t = (float)j / TN_RATE, k = t / len, f = f0 * powf(f1 / f0, k), c = 1 - expf(-PI2 * f / TN_RATE), e;
        if (k >= 1) break;
        e = (t < in ? t / in : 1) * (1 - k) * (1 - k);
        a += (rnd(m) - a) * c;
        b += (a - b) * c;
        m->s[i] += b * v * e * (1 + rough * sinf(PI2 * 23 * t) * sinf(PI2 * 3.1f * t)) * sqrtf(3000 / (f + 60));
    }
}

/* a drum: the pitch falls as it is struck */
static void thud(Mix *m, float at, float f, float v, float len)
{
    float ph = 0;
    for (int i = (int)(at * TN_RATE), j = 0; i < m->n; i++, j++) {
        float t = (float)j / TN_RATE, e = expf(-t * 5 / len) * (t < 0.006f ? t / 0.006f : 1);
        if (t > len * 1.6f) break;
        ph += PI2 * f * (1 + 1.2f * expf(-t * 28)) / TN_RATE;
        m->s[i] += (sinf(ph) + 0.25f * sinf(2 * ph)) * v * e;
    }
}

/* glass that slides: up when it closes, down when it opens */
static void glass(Mix *m, float at, float f0, float f1, float v, float len)
{
    float p1 = 0, p2 = 0, p3 = 0;
    for (int i = (int)(at * TN_RATE), j = 0; i < m->n; i++, j++) {
        float t = (float)j / TN_RATE, k = t / len, f = f0 * powf(f1 / f0, k * k), e;
        if (k >= 1) break;
        e = sinf(3.14159f * powf(k, 0.6f));
        p1 += PI2 * f / TN_RATE, p2 += PI2 * f * 1.414f / TN_RATE, p3 += PI2 * f * 2.83f / TN_RATE;
        m->s[i] += (sinf(p1 + 1.2f * sinf(p2)) * 0.7f + sinf(p3) * 0.2f) * v * e;
    }
}

static const float kLen[TN_COUNT] = { 0.08f, 0.22f, 0.7f, 1.3f, 1.2f, 1.9f, 2.2f, 2.0f, 2.0f, 0.75f, 1.1f, 1.5f, 2.2f,
                                      2.2f, 2.2f, 2.8f, 2.6f, 0.7f, 0.18f, 1.9f, 2.0f, 1.7f, 2.4f, 3.2f, 4.0f, 40, 30 };

static int16_t *tone_make(int which, int *n)
{
    Mix mx, *m = &mx;
    int16_t *out;
    float top = 0.001f, want = 0.6f;
    if (which < 0 || which >= TN_COUNT)
        return NULL;
    m->n = (int)(kLen[which] * TN_RATE);
    m->seed = 77u + (uint32_t)which;
    m->s = calloc((size_t)m->n, sizeof *m->s);
    out = malloc((size_t)m->n * 2);
    if (!m->s || !out) {
        free(m->s), free(out);
        return NULL;
    }
    switch (which) {
    case TN_TICK: bell(m, 0, 1174, 1, 0.12f, 0.2f); want = 0.16f; break;
    case TN_NO: bell(m, 0, EB3, 1, 0.3f, 0.1f); bell(m, 0.07f, D3, 1, 0.3f, 0.1f); want = 0.3f; break;
    case TN_WARD: thud(m, 0, 70, 1, 0.3f); rush(m, 0, 1800, 300, 0.7f, 0.002f, 0.2f, 0); bell(m, 0.09f, D5, 0.4f, 0.7f, 0.7f); break;
    case TN_KIND: bell(m, 0, D4, 0.7f, 1, 0.5f); bell(m, 0.09f, FS4, 0.7f, 1, 0.5f); bell(m, 0.18f, A4, 0.7f, 1, 0.5f); bell(m, 0.27f, D5, 0.8f, 1.2f, 0.5f); want = 0.4f; break;
    case TN_BOOM: thud(m, 0, 48, 1.2f, 0.7f); rush(m, 0, 2600, 90, 1.4f, 0.003f, 1.1f, 0.3f); want = 0.75f; break;
    case TN_THUNDER: rush(m, 0, 6000, 1200, 1.2f, 0.001f, 0.14f, 0); rush(m, 0.06f, 900, 60, 1.6f, 0.05f, 1.8f, 0.8f); thud(m, 0.08f, 40, 0.6f, 0.9f); want = 0.7f; break;
    case TN_OMEN: voices(m, 0, D3 / 2, 0.9f, 0.8f, 0.4f, 1.0f, 0.5f); voices(m, 0.2f, EB3 / 2, 0.8f, 0.8f, 0.2f, 0.9f, 0.5f); glass(m, 0.5f, 900, 1240, 0.09f, 1.6f); want = 0.5f; break;
    case TN_RIFT: glass(m, 0, 1500, 70, 0.6f, 1.3f); rush(m, 0.15f, 300, 70, 1.6f, 0.3f, 1.8f, 1.2f); voices(m, 0.5f, EB3 / 2, 0.6f, 0.4f, 0.4f, 0.6f, 2); want = 0.7f; break;
    case TN_SEALED: glass(m, 0, 160, 1700, 0.35f, 0.55f); thud(m, 0.52f, 60, 1, 0.4f); bell(m, 0.55f, D4, 0.7f, 1.5f, 1); bell(m, 0.55f, A4, 0.5f, 1.4f, 1); break;
    case TN_HEART: thud(m, 0, 44, 1, 0.24f); thud(m, 0.24f, 38, 0.7f, 0.26f); rush(m, 0, 160, 60, 0.4f, 0.02f, 0.4f, 0); want = 0.55f; break;
    case TN_PRAYER: bell(m, 0, A4, 0.8f, 0.9f, 1); bell(m, 0.16f, E5, 0.5f, 0.9f, 1); want = 0.3f; break;
    case TN_HORN: voices(m, 0, D3, 1, 0.06f, 0.35f, 0.12f, 0.6f); voices(m, 0.45f, A3, 1, 0.06f, 0.55f, 0.4f, 1); want = 0.5f; break;
    case TN_OLD: thud(m, 0, 52, 0.6f, 0.6f); voices(m, 0, D3, 0.6f, 0.5f, 0.6f, 1.1f, 0.4f); voices(m, 0.15f, A3, 0.5f, 0.5f, 0.6f, 0.9f, 0.4f); bell(m, 0.5f, D5, 0.25f, 1.6f, 0.8f); want = 0.5f; break;
    case TN_SAINT: voices(m, 0, D4, 0.5f, 0.4f, 0.5f, 1.0f, 1); voices(m, 0.25f, FS4, 0.45f, 0.4f, 0.5f, 0.9f, 1); voices(m, 0.5f, A4, 0.45f, 0.4f, 0.4f, 0.8f, 1); want = 0.42f; break;
    case TN_JOINT: thud(m, 0, 50, 0.8f, 0.7f); for (int k = 0; k < 6; k++) bell(m, 0.07f * (float)k, (float[]){ D4, A4, D5, FS5, A5, 1174.7f }[k], 0.5f, 1.4f, 0.8f); voices(m, 0.3f, D4, 0.5f, 0.3f, 0.6f, 0.9f, 1); break;
    case TN_WON: for (int k = 0; k < 5; k++) { static const float at[5] = { 0, 0.22f, 0.36f, 0.58f, 0.95f }, f[5] = { D4, D4, A4, FS4, D5 }; voices(m, at[k], f[k], 0.7f, 0.03f, k == 4 ? 0.8f : 0.1f, k == 4 ? 0.9f : 0.12f, 0.8f); } bell(m, 0.95f, D4, 0.6f, 2, 1); bell(m, 0.95f, FS5, 0.3f, 2, 1); break;
    case TN_LOST: voices(m, 0, A3, 0.7f, 0.1f, 0.4f, 0.3f, 1); voices(m, 0.6f, 174.6f, 0.7f, 0.1f, 0.4f, 0.3f, 1); voices(m, 1.2f, D3, 0.8f, 0.1f, 0.4f, 0.8f, 1); want = 0.5f; break;
    case TN_SPLASH: rush(m, 0, 900, 4200, 0.9f, 0.05f, 0.6f, 0); thud(m, 0, 90, 0.4f, 0.12f); want = 0.35f; break;
    case TN_TALK: bell(m, 0, A5, 0.8f, 0.2f, 0.3f); bell(m, 0.05f, 1174.7f, 0.7f, 0.2f, 0.3f); want = 0.25f; break;
    case TN_DAWN: voices(m, 0, D4, 0.4f, 0.6f, 0.3f, 0.9f, 0.4f); for (int k = 0; k < 7; k++) glass(m, 0.35f + 0.17f * (float)k + (k % 3 == 2 ? 0.08f : 0), 2300 + 260 * (float)(k * 5 % 4), 3100 - 220 * (float)(k * 3 % 5), 0.08f, 0.09f); want = 0.28f; break;
    case TN_DUSK: bell(m, 0, D4, 0.8f, 2, 1); bell(m, 0.6f, A3, 0.8f, 2, 1); want = 0.32f; break;
    case TN_BOOM2: thud(m, 0, 41, 1.3f, 0.9f); thud(m, 0.13f, 33, 0.7f, 1.1f); rush(m, 0, 1900, 60, 1.5f, 0.004f, 1.9f, 0.5f); want = 0.75f; break;
    case TN_THUNDER2: rush(m, 0, 7000, 900, 1.0f, 0.001f, 0.1f, 0); rush(m, 0.12f, 5200, 700, 0.9f, 0.001f, 0.16f, 0); rush(m, 0.16f, 700, 45, 1.8f, 0.08f, 2.8f, 0.9f); thud(m, 0.2f, 36, 0.6f, 1.2f); want = 0.7f; break;
    case TN_WAVE: rush(m, 0, 200, 2600, 1.1f, 1.4f, 2.3f, 0.2f); rush(m, 1.3f, 3800, 260, 1.3f, 0.1f, 2.6f, 0.2f); thud(m, 1.35f, 52, 0.8f, 0.5f); want = 0.7f; break;
    case TN_WIND: {                       /* a loop: gusts of noise through a narrow band that wanders */
        float a = 0, b = 0;
        for (int i = 0; i < m->n; i++) {
            float t = (float)i / TN_RATE, w = PI2 / 40, g = 0.55f + 0.3f * sinf(3 * w * t) + 0.15f * sinf(7 * w * t + 1), f = 260 + 420 * g + 90 * sinf(11 * w * t), k = 2 * sinf(3.14159f * f / TN_RATE);
            a += k * b;
            b += k * (rnd(m) - a - 0.22f * b);
            m->s[i] = a * g * g;
        }
        want = 0.5f;
        break;
    }
    case TN_FIRE: {                       /* a loop: a low roar and crackling */
        float a = 0, snap = 0;
        for (int i = 0; i < m->n; i++) {
            float n = rnd(m), t = (float)i / TN_RATE;
            a += (n - a) * 0.03f;
            if (rnd(m) > 0.9992f) snap = 0.3f + 0.7f * fabsf(rnd(m));
            m->s[i] = a * (1.4f + 0.4f * sinf(PI2 * t * 5 / 30)) + n * snap * snap * 0.8f;
            snap *= 0.985f;
        }
        want = 0.6f;
        break;
    }
    case TN_TAKEN: voices(m, 0, 466, 0.5f, 0.5f, 0.2f, 0.9f, 3); glass(m, 0.2f, 700, 180, 0.2f, 1.3f); want = 0.4f; break;
    }
    for (int i = 0; i < m->n; i++) top = fabsf(m->s[i]) > top ? fabsf(m->s[i]) : top;
    for (int i = 0; i < m->n; i++) {
        /* no click at the end; a little shape so that quiet parts carry */
        float x = m->s[i] / top, tail = (float)(m->n - i) / 400;
        x = tanhf(x * 1.3f) / tanhf(1.3f) * want * (tail < 1 ? tail : 1);
        out[i] = (int16_t)(x * 32000);
    }
    free(m->s);
    *n = m->n;
    return out;
}

int main(int argc, char **argv)
{
    for (int k = 0; k < TN_COUNT && argc > 1; k++) {
        char path[1024];
        int n = 0;
        int16_t *s = tone_make(k, &n);
        FILE *f;
        snprintf(path, sizeof path, "%s/%s.raw", argv[1], kName[k]);
        if (!s || !(f = fopen(path, "wb"))) return 1;
        fwrite(s, 2, (size_t)n, f);
        fclose(f);
        free(s);
    }
    return argc < 2;
}
