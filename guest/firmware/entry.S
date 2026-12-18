/*
 * EncoreOS firmware: reset entry.
 *
 * A PowerPC 74xx starts at 0xfff00100 in real mode (MSR[IP]=1). Set up
 * every register the C code relies on, explicitly, because a reset does
 * not clear them: OpenBIOS's failure to restart after Mac OS has run comes
 * from state left behind (see docs/design/paravirt-machine.md).
 *
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 */
    .section .vectors, "ax"
    .globl _start
    .org 0x100
_start:
    /* MSR: exception prefix high, no translation, no interrupts, no FP */
    lis     r3, 0x0000
    ori     r3, r3, 0x0040          /* IP */
    mtmsr   r3
    isync
    /* Time base and decrementer to known values */
    li      r3, 0
    mttbl   r3
    mttbu   r3
    mttbl   r3
    lis     r3, 0x7fff
    ori     r3, r3, 0xffff
    mtdec   r3
    /* Invalidate the BATs: real mode does not use them, but Mac OS will
       find them cleared rather than left over from before a reset */
    li      r3, 0
    mtspr   528, r3     /* IBAT0U */
    mtspr   530, r3
    mtspr   532, r3
    mtspr   534, r3
    mtspr   536, r3     /* DBAT0U */
    mtspr   538, r3
    mtspr   540, r3
    mtspr   542, r3
    isync
    /* Stack and small-data base */
    lis     r1, _stack_top@ha
    addi    r1, r1, _stack_top@l
    li      r0, 0
    stw     r0, 0(r1)
    /* Copy .data from ROM to RAM */
    lis     r3, _data_start@ha
    addi    r3, r3, _data_start@l
    lis     r4, _data_end@ha
    addi    r4, r4, _data_end@l
    lis     r5, _data_load@ha
    addi    r5, r5, _data_load@l
1:  cmplw   r3, r4
    bge     2f
    lwz     r6, 0(r5)
    stw     r6, 0(r3)
    addi    r3, r3, 4
    addi    r5, r5, 4
    b       1b
    /* Clear .bss */
2:  lis     r3, _bss_start@ha
    addi    r3, r3, _bss_start@l
    lis     r4, _bss_end@ha
    addi    r4, r4, _bss_end@l
    li      r6, 0
3:  cmplw   r3, r4
    bge     4f
    stw     r6, 0(r3)
    addi    r3, r3, 4
    b       3b
4:  bl      fw_main
5:  b       5b
