/*
 * Firmament: every piece of music worked out and written as WAV files, to
 * listen to without EncoreOS. Fails when a piece is silent or clipped.
 *
 *   firmament-musictest FOLDER
 *
 * SPDX-License-Identifier: MIT
 */
#include "../music.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    int bad = 0;
    for (int m = 0; m < MU_COUNT; m++) {
        int n = 0, peak = 0;
        double sum = 0;
        int16_t *s = music_make(m, &n, NULL);
        if (!s) return 1;
        for (int i = 0; i < n * 2; i++) {
            if (abs(s[i]) > peak) peak = abs(s[i]);
            sum += (double)s[i] * s[i];
        }
        sum = sqrt(sum / n / 2);
        printf("%2d %-34s %3d s, peak %d, mean %.0f\n", m, music_names[m], n / MU_RATE, peak, sum);
        if (sum < 1500 || peak > 31500) bad = 1, printf("FAIL\n");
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
    return bad;
}
