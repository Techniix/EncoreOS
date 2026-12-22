/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef ENCOREOS_PROGRAMS_H
#define ENCOREOS_PROGRAMS_H
#include "../wifi/core/wifimac.h"

/* Bring EncoreOS's own programs on the startup disk up to date with the
 * running system; call at every pass of the event loop (programs.c). True
 * while there is more to do soon. */
Boolean ProgramsStep(wm_bridge *b, void (*notify)(const char *));
#endif
