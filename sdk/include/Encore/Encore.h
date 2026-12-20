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

#ifdef __cplusplus
}
#endif

#endif
