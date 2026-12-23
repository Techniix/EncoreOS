/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef ENCOREOS_PRINTER_H
#define ENCOREOS_PRINTER_H
#include "../wifi/core/wifimac.h"
/* Puts the PC's printer on the desktop once it has one (printer.c) and says
 * so with notify (Mac OS Roman). */
void DesktopPrinter(wm_bridge *bridge, void (*notify)(const char *));
#endif
