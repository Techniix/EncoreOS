/*
 * EncoreOS firmware: exception vectors, the client-interface entry and
 * the jump into the client.
 *
 * The client (the Mac OS Trampoline) runs with translation on and the
 * exception prefix low, so exceptions go to 0x0000xxxx in RAM. The
 * firmware copies a four-instruction stub to each vector:
 *
 *     mtsprg  2, r1        save the client's r1
 *     mtsprg  3, r3        and r3
 *     li      r3, VECTOR
 *     ba      exc_common   (an absolute branch reaches 0xfff0xxxx: the
 *                           24-bit field is sign-extended)
 *
 * exc_common saves the volatile registers on the firmware's exception
 * stack and calls fw_exception(vector, frame) in C. A DSI or ISI there
 * fills the page table (mmu.c) and returns; anything else is logged and
 * stops the machine. SPRG2/SPRG3 belong to the firmware until the client
 * calls "quiesce" and installs its own vectors.
 *
 * The client calls the firmware through cif_entry with r3 = the argument
 * array. The firmware runs untranslated: it saves the client's MSR, stack
 * and LR, turns IR/DR off (safe because the firmware's addresses are
 * mapped 1:1), switches to its own stack and calls cif_handle(args).
 *
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT
 */
#define EXC_STACK_TOP 0x00df0000
#define CIF_STACK_TOP 0x00de0000
#define FRAME 112

    .text
    .globl exc_stub, exc_stub_end
exc_stub:
    mtsprg  2, r1
    mtsprg  3, r3
    li      r3, 0
    ba      exc_common
exc_stub_end:

    .globl exc_common
exc_common:
    lis     r1, EXC_STACK_TOP@ha
    addi    r1, r1, EXC_STACK_TOP@l
    stwu    r1, -FRAME(r1)
    stw     r0, 8(r1)
    stw     r2, 12(r1)
    stw     r4, 16(r1)
    stw     r5, 20(r1)
    stw     r6, 24(r1)
    stw     r7, 28(r1)
    stw     r8, 32(r1)
    stw     r9, 36(r1)
    stw     r10, 40(r1)
    stw     r11, 44(r1)
    stw     r12, 48(r1)
    stw     r13, 52(r1)
    mflr    r0
    stw     r0, 56(r1)
    mfcr    r0
    stw     r0, 60(r1)
    mfctr   r0
    stw     r0, 64(r1)
    mfxer   r0
    stw     r0, 68(r1)
    mfsrr0  r0
    stw     r0, 72(r1)
    mfsrr1  r0
    stw     r0, 76(r1)
    mr      r4, r1
    bl      fw_exception
    lwz     r0, 72(r1)
    mtsrr0  r0
    lwz     r0, 76(r1)
    mtsrr1  r0
    lwz     r0, 68(r1)
    mtxer   r0
    lwz     r0, 64(r1)
    mtctr   r0
    lwz     r0, 60(r1)
    mtcr    r0
    lwz     r0, 56(r1)
    mtlr    r0
    lwz     r0, 8(r1)
    lwz     r2, 12(r1)
    lwz     r4, 16(r1)
    lwz     r5, 20(r1)
    lwz     r6, 24(r1)
    lwz     r7, 28(r1)
    lwz     r8, 32(r1)
    lwz     r9, 36(r1)
    lwz     r10, 40(r1)
    lwz     r11, 44(r1)
    lwz     r12, 48(r1)
    lwz     r13, 52(r1)
    mfsprg  r3, 3
    mfsprg  r1, 2
    rfi

/* client-interface entry: r3 = argument array (client virtual address) */
    .globl cif_entry
cif_entry:
    lis     r4, cif_save@ha
    addi    r4, r4, cif_save@l
    stw     r1, 0(r4)
    mflr    r0
    stw     r0, 4(r4)
    mfmsr   r5
    stw     r5, 8(r4)
    stw     r2, 12(r4)
    stw     r13, 16(r4)
    li      r6, 0x30            /* IR | DR */
    andc    r6, r5, r6
    sync
    mtmsr   r6
    isync
    lis     r1, CIF_STACK_TOP@ha
    addi    r1, r1, CIF_STACK_TOP@l
    li      r0, 0
    stwu    r0, -16(r1)
    bl      cif_handle          /* r3 = 0 or -1 */
    lis     r4, cif_save@ha
    addi    r4, r4, cif_save@l
    lwz     r5, 8(r4)
    lwz     r0, 4(r4)
    mtlr    r0
    lwz     r1, 0(r4)
    lwz     r2, 12(r4)
    lwz     r13, 16(r4)
    sync
    mtmsr   r5
    isync
    blr

/* client_start(entry, stack, msr): r5 = client interface, rfi to entry */
    .globl client_start
client_start:
    mtsrr0  r3
    mtsrr1  r5
    mr      r1, r4
    li      r0, 0
    stwu    r0, -64(r1)
    lis     r5, cif_entry@ha
    addi    r5, r5, cif_entry@l
    li      r3, 0
    li      r4, 0
    li      r6, 0
    li      r7, 0
    sync
    rfi

    .data
    .globl cif_save
cif_save:
    .long 0, 0, 0, 0, 0, 0
