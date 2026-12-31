/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * vexhaust: every single-precision operand through an AltiVec estimate
 * instruction. Prints a checksum for each 1/256 of the range; the output
 * of two emulator builds must be the same.
 *
 * Build: powerpc-linux-gnu-gcc -O2 -static -maltivec -mcpu=7450 -o vexhaust vexhaust.c
 * Run:   qemu-ppc -cpu 7450 ./vexhaust vrefp|vrsqrtefp|vlogefp|vexptefp [first [last]]
 *
 * Written for EncoreOS by Techniix. No Apple code or data.
 */
#include <altivec.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#undef vector
typedef __vector unsigned int vu;

#define LOOP(ins)                                                             \
    for (uint32_t n = 0; n < 1u << 22; n++) {                                 \
        vu r;                                                                 \
        __asm__ volatile(ins " %0,%1" : "=v"(r) : "v"(x));                    \
        h = vec_add(vec_xor(vec_rl(h, five), r), h);                          \
        x = vec_add(x, four);                                                 \
    }

int main(int argc, char **argv)
{
    unsigned first = argc > 2 ? strtoul(argv[2], NULL, 0) : 0;
    unsigned last = argc > 3 ? strtoul(argv[3], NULL, 0) : 255;
    const vu four = { 4, 4, 4, 4 }, five = { 5, 5, 5, 5 };

    if (argc < 2) return 1;
    for (unsigned hi = first; hi <= last; hi++) {
        uint32_t b = (uint32_t)hi << 24;
        vu x = { b, b + 1, b + 2, b + 3 }, h = { 1, 2, 3, 4 };
        uint32_t o[4] __attribute__((aligned(16)));

        if (!strcmp(argv[1], "vrefp")) LOOP("vrefp")
        else if (!strcmp(argv[1], "vrsqrtefp")) LOOP("vrsqrtefp")
        else if (!strcmp(argv[1], "vlogefp")) LOOP("vlogefp")
        else if (!strcmp(argv[1], "vexptefp")) LOOP("vexptefp")
        else return 1;
        vec_st(h, 0, o);
        printf("%s %02x %08x%08x%08x%08x\n", argv[1], hi, o[0], o[1], o[2], o[3]);
    }
    return 0;
}
