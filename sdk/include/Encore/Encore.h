/*
 * EncoreOS native SDK: the one header a native application includes
 * (docs/native-sdk.md).
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef ENCORE_ENCORE_H
#define ENCORE_ENCORE_H

#include "Encore/Toolbox.h"

#include <stdlib.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Connect to the app host. Mac OS's managers (QuickDraw, fonts, windows,
   menus, TextEdit, dialogs, the cursor) are already initialised by the app
   host, so this replaces the classic InitGraf ... InitCursor sequence. Any
   Toolbox call also connects on its own. */
void EncoreInitToolbox(void);

/* The window an update or activate event is for. Mac addresses are 32-bit
   and Mac objects are pointer-sized here, so convert through this macro
   (or the same uint32_t cast): a plain (WindowPtr)ev.message would sign-
   extend addresses above 2 GB and no longer compare equal. */
#define EncoreEventWindow(ev) ((WindowPtr)(uintptr_t)(uint32_t)(ev)->message)

/* Send drawing queued so far now (it is sent within a few milliseconds
   anyway, and with the next call that returns something). */
void EncoreFlush(void);

/* --- Pascal strings --- */

/* A C string as a Pascal string (at most 255 characters). */
void EncoreCToPStr(unsigned char *dst, const char *src);
/* A Pascal string as a C string; cap is the size of dst. */
void EncorePToCStr(char *dst, int cap, const unsigned char *src);
/* printf into a Pascal string (Str255); the length is what fits. */
void EncorePStrPrintf(unsigned char *dst, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
/* Apple's names for the same */
#define CopyCStringToPascal(src, dst) EncoreCToPStr((dst), (src))
#define CopyPascalStringToC(src, dst) EncorePToCStr((dst), 256, (src))
/* NumToString and StringToNum as the Toolbox defines them, computed here */
void NumToString(long n, unsigned char *s);
void StringToNum(const unsigned char *s, long *n);

/* --- how the application was opened --- */

/* 0: not known yet (no high-level event so far); 1: opened on its own
   (open application); 2: with documents (take them with
   EncoreNextDocument). */
short EncoreStartupKind(void);

/* The application's own data: a file of any size that add_application's
   DATA put inside the application (its data fork, behind the app host; the
   program itself is limited to 12 MB). Read in pieces: the number of bytes
   got is returned, 0 at the end or when there is none. */
long EncoreAppDataSize(void);
long EncoreReadAppData(long offset, void *buf, long len);

/* --- classic code that compiles unchanged ---

   Mac OS's managers are set up by the app host and memory is the
   program's own, so these classic calls have nothing to do here. Define
   ENCORE_NO_CLASSIC_COMPAT to leave them out. */
#ifndef ENCORE_NO_CLASSIC_COMPAT
#define InitGraf(port) ((void)0)
#define InitFonts() ((void)0)
#define InitWindows() ((void)0)
#define InitMenus() ((void)0)
#define TEInit() ((void)0)
#define InitDialogs(resume) ((void)0)
#define InitCursor() EncoreSetArrowCursor()
#define MaxApplZone() ((void)0)
#define MoreMasters() ((void)0)
#define FlushEvents(mask, stop) ((void)0)
#define ExitToShell() exit(0)
/* a handle's data is copied with EncoreGetHandleData, never addressed */
#define HLock(h) ((void)(h))
#define HUnlock(h) ((void)(h))
/* Mac OS 8.5's names for menu item calls */
#define EnableMenuItem(m, i) EnableItem((m), (i))
#define DisableMenuItem(m, i) DisableItem((m), (i))
#define CheckMenuItem(m, i, c) CheckItem((m), (i), (c))
#endif

#ifdef __cplusplus
}
#endif

#endif
