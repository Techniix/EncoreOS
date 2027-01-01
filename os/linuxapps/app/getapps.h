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

/* For a dialog's event filter: paints Linux windows behind it */
Boolean PaintUnder(const EventRecord *e);

/* For dialogs built in memory */
void DlgAddItem(Handle h, short t, short l, short b, short r, unsigned char type, const char *text);
void DlgSetText(DialogPtr d, short item, const char *utf8);

/* Linux App Settings (appset.c): what each app may use. app: the one to
 * begin with, its desktop ID, or "". */
void LinuxAppSettings(wm_bridge *b, const char *app);
#endif
