/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef ENCOREOS_GETAPPS_H
#define ENCOREOS_GETAPPS_H
#include <Multiverse.h>
#include "../../wifi/core/wifimac.h"

/* The Get Linux Apps window (modal); installing carries on after it. */
void GetLinuxApps(wm_bridge *b);
/* An install started there is still being watched. */
Boolean GetAppsWatching(void);
/* Progress of that install: true once it has finished (doneMsg says how);
 * doneMsg holds the progress line otherwise ("" when nothing new). */
Boolean GetAppsPoll(char *doneMsg, size_t cap);
#endif
