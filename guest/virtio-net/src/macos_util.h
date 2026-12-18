/*
 * Calls into Open Transport for the SheepShaver DLPI code. In SheepShaver
 * these go through an emulator thunk; here the code already runs inside
 * Mac OS, so a looked-up symbol (a CFM transition vector) is called
 * directly through a function pointer of the right type.
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef MACOS_UTIL_H
#define MACOS_UTIL_H

#define CallMacOS(type, tvect) ((type)(tvect))()
#define CallMacOS1(type, tvect, a1) ((type)(tvect))(a1)
#define CallMacOS2(type, tvect, a1, a2) ((type)(tvect))(a1, a2)
#define CallMacOS3(type, tvect, a1, a2, a3) ((type)(tvect))(a1, a2, a3)
#define CallMacOS7(type, tvect, a1, a2, a3, a4, a5, a6, a7) ((type)(tvect))(a1, a2, a3, a4, a5, a6, a7)

#define FOURCC(a,b,c,d) (((uint32)(a) << 24) | ((uint32)(b) << 16) | ((uint32)(c) << 8) | (uint32)(d))

#ifdef __cplusplus
extern "C" {
#endif
/* lib and sym are Pascal strings */
uint32 FindLibSymbol(const char *lib, const char *sym);
uint32 Mac_sysalloc(uint32 size);
void Mac_sysfree(uint32 addr);
#ifdef __cplusplus
}
#endif

#endif
