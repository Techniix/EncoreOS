/* SPDX-License-Identifier: MIT */
/*
 * EncoreOS hypercalls from Mac OS 9 PowerPC code (docs/design/hypercall.md).
 *
 * EncoreHCallAvailable() first: on anything but EncoreOS the instruction is
 * illegal. Then call services by number (built-in) or look them up by name
 * (built-in and native modules):
 *
 *   if (EncoreHCallAvailable()) {
 *       long svc = EncoreHCallLookup("demo.hostinfo");
 *       ...
 *   }
 *
 * Buffers passed to native modules must stay in memory during the call
 * (HoldMemory with virtual memory on); built-in services page buffers in
 * themselves.
 */
#ifndef ENCORE_HCALL_H
#define ENCORE_HCALL_H

#include <stdint.h>

enum {
    kEncoreHCallVersion = 0,    /* -> r4 version, r5 number of services */
    kEncoreHCallCRC32 = 1,      /* buf, len, crc -> crc (zlib CRC-32) */
    kEncoreHCallMemMove = 2,    /* dst, src, len */
    kEncoreHCallMemSet = 3,     /* dst, byte, len */
    kEncoreHCallLookup = 4      /* C string -> service number */
};

enum { kEncoreHCallOK = 0, kEncoreHCallNoService = -1, kEncoreHCallBadArgs = -2,
       kEncoreHCallFault = -3 };

/* the instruction: primary opcode 6, "ENC" */
static inline int32_t EncoreHCall(uint32_t svc, uint32_t a0, uint32_t a1, uint32_t a2,
                                  uint32_t a3, uint32_t *res0, uint32_t *res1)
{
    register uint32_t r3 __asm__("r3") = svc;
    register uint32_t r4 __asm__("r4") = a0;
    register uint32_t r5 __asm__("r5") = a1;
    register uint32_t r6 __asm__("r6") = a2;
    register uint32_t r7 __asm__("r7") = a3;
    __asm__ __volatile__(".long 0x18454E43"
                         : "+r"(r3), "+r"(r4), "+r"(r5)
                         : "r"(r6), "r"(r7)
                         : "memory");
    if (res0) *res0 = r4;
    if (res1) *res1 = r5;
    return (int32_t)r3;
}

/* 1 when the firmware says the hypercall is there (Name Registry) */
int EncoreHCallAvailable(void);

/* service number for a name, or a negative status */
long EncoreHCallLookup(const char *name);

#endif
