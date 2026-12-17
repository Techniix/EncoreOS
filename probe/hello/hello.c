/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * hello: the smallest guest program EncoreOS builds.
 *
 * It proves the guest toolchain end to end (milestone M0): Retro68 builds a
 * PEF application, Mac OS 9 runs it, and the host can tell that it ran.
 *
 * The program reports the system version from Gestalt. It writes a marker
 * line to "EncoreOS hello.out" on the oracle VM's "Results" volume (a
 * USB-attached HFS disk the host reads afterwards), or next to itself when
 * there is no Results volume, and echoes it in its console window.
 *
 *     encoreos oracle run BOOT.img EncoreOSHello.bin --expect "EncoreOS hello.out"
 *
 * Build with -DENCOREOS_HELLO_WAIT to keep the console window open until
 * Return is pressed, which helps when checking a run by screenshot.
 *
 * Documented Toolbox calls only (Gestalt; the File Manager via Retro68's
 * stdio, Inside Macintosh: Files).
 */
#include <stdio.h>
#include <Gestalt.h>

static void finish(void)
{
#ifdef ENCOREOS_HELLO_WAIT
    printf("press Return to quit\n");
    getchar();
#endif
}

int main(void)
{
    long sysv = 0;
    FILE *out;

    /* gestaltSystemVersion: e.g. 0x0922 for Mac OS 9.2.2. */
    if (Gestalt(gestaltSystemVersion, &sysv) != noErr)
        sysv = 0;
    printf("encoreos-hello ok system=%lx\n", (unsigned long)sysv);

    out = fopen("Results:EncoreOS hello.out", "w");
    if (out == NULL)
        out = fopen("EncoreOS hello.out", "w");
    if (out == NULL) {
        printf("output file: not writable here\n");
        finish();
        return 0;
    }
    fprintf(out, "encoreos-hello ok system=%lx\n", (unsigned long)sysv);
    fclose(out);
    printf("output file: written\n");
    finish();
    return 0;
}
