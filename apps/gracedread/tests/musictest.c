/*
 * Grace & Dread: every piece of music unpacked whole, and written as WAV files
 * when a folder is named. Fails when a piece is missing, silent or clipped.
 *
 *   gracedread-musictest PACK [FOLDER]
 *
 * SPDX-License-Identifier: MIT
 */
#include "../bank.h"
#include "../music.h"
#include "../pack.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static FILE *gPack;

static long from_file(long offset, void *buf, long len)
{
    return fseek(gPack, offset, SEEK_SET) ? 0 : (long)fread(buf, 1, (size_t)len, gPack);
}

int main(int argc, char **argv)
{
    int bad = 0;
    if (argc < 2 || !(gPack = fopen(argv[1], "rb"))) return printf("gracedread-musictest PACK [FOLDER]\n"), 1;
    pack_read = from_file;
    argc--, argv++;
    for (int m = 0; m < MU_COUNT; m++) {
        enum { MOST = 400 * MU_RATE };
        int n = 0, peak = 0;
        double sum = 0;
        MuPiece *p = music_open(m);
        int16_t *s = p && music_ready(p, 1 << 26) == 1 ? malloc((size_t)MOST * 4) : NULL;
        if (!s) return printf("%d cannot be opened\n", m), 1;
        n = music_read(p, s, MOST);
        music_shut(p);
        if (n < 60 * MU_RATE || n == MOST) return printf("%d has %d frames\n", m, n), 1;
        for (int i = 0; i < n * 2; i++) {
            if (abs(s[i]) > peak) peak = abs(s[i]);
            sum += (double)s[i] * s[i];
        }
        sum = sqrt(sum / n / 2);
        printf("%2d %-34s %3d s, peak %d, mean %.0f\n", m, music_names[m], n / MU_RATE, peak, sum);
        if (sum < 1500 || peak > 32766) bad = 1, printf("FAIL\n");
        if (argc > 1) {
            char path[512];
            FILE *f;
            uint32_t data = (uint32_t)n * 4, head[11] = { 0x46464952, 36 + data, 0x45564157, 0x20746d66, 16, 2 << 16 | 1, MU_RATE, MU_RATE * 4, 16 << 16 | 4, 0x61746164, data };
            snprintf(path, sizeof path, "%s/%02d.wav", argv[1], m + 1);
            if ((f = fopen(path, "wb"))) {
                fwrite(head, 4, 11, f);
                fwrite(s, 4, (size_t)n, f);
                fclose(f);
            }
        }
        free(s);
    }
    for (int w = 0; w < SN_COUNT; w++)
        for (int k = 0; k < bank_takes(w); k++) {
            int n, peak = 0;
            int16_t *s = bank_sound(w, k, &n);
            for (int i = 0; s && i < n; i++) if (abs(s[i]) > peak) peak = abs(s[i]);
            if (!s || n < 1000 || peak < 1000) bad = 1, printf("FAIL: effect %d, take %d: %d samples, peak %d\n", w, k, n, peak);
            free(s);
        }
    for (int w = 0; w < BED_COUNT; w++) {
        static int16_t s[BANK_RATE * 2 * 70];
        Bed *b = bed_open(w);
        int peak = 0;
        if (b && bed_ready(b, 1 << 26) == 1) bed_read(b, s, BANK_RATE * 70), bed_shut(b);
        for (int i = BANK_RATE * 138; i < BANK_RATE * 140; i++) if (abs(s[i]) > peak) peak = abs(s[i]);   /* past its end */
        if (!b || peak < 60) bad = 1, printf("FAIL: background %d, peak %d\n", w, peak);
    }
    printf("%d effects, %d backgrounds\n", SN_COUNT, BED_COUNT);
    return bad;
}
