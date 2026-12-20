/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Control Strip and Menu Manager declarations that Multiversal lacks,
 * written from Apple's published documentation (Technical Note OS 06
 * "Control Strip Modules", and the Mac OS 8.5 Menu Manager reference):
 * prototypes and constant values only. The routines are in Mac OS
 * (ControlStripLib in the Control Strip extension, AppearanceLib);
 * Retro68 supplies the import libraries.
 */
#ifndef ENCOREOS_STRIP_COMPAT_H
#define ENCOREOS_STRIP_COMPAT_H
#include <Multiverse.h>

/* messages to a module */
enum {
    sdevInitModule = 0, sdevCloseModule = 1, sdevFeatures = 2, sdevGetDisplayWidth = 3,
    sdevPeriodicTickle = 4, sdevDrawStatus = 5, sdevMouseClick = 6, sdevSaveSettings = 7,
    sdevShowBalloonHelp = 8
};
/* feature bits returned for sdevFeatures */
enum { sdevWantMouseClicks = 0, sdevDontAutoTrack = 1, sdevHasCustomHelp = 2, sdevKeepModuleLocked = 3 };
/* bits a module may return from sdevPeriodicTickle */
enum { sdevResizeDisplay = 0, sdevNeedToSave = 1, sdevHelpStateChange = 2, sdevCloseNow = 3 };
/* the mark Control Strip menus put beside the current choice */
enum { sdevMenuItemMark = 0xA5 };

pascal Boolean SBIsControlStripVisible(void);
pascal short SBTrackPopupMenu(const Rect *moduleRect, MenuHandle theMenu);
pascal OSErr SBShowHelpString(const Rect *moduleRect, StringPtr helpString);
pascal void SBModalDialogInContext(ModalFilterUPP filterProc, short *itemHit);

/* Mac OS 8.5 Menu Manager: an icon suite beside a menu item */
enum { kMenuIconSuiteType = 5 };
pascal OSErr SetMenuItemIconHandle(MenuHandle theMenu, SInt16 inItem, UInt8 inIconType, Handle inIconHandle);
#endif
