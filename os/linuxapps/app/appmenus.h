/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A Linux app's own menus in the Mac menu bar (appmenus.c). */
#ifndef ENCOREOS_APPMENUS_H
#define ENCOREOS_APPMENUS_H
#include "../../wifi/core/wifimac.h"

void am_init(wm_bridge *b, MenuHandle apple);
Boolean am_shown(void);
void am_changed(const char *app);               /* "menus APP" in linux.poll */
Boolean am_wanted(const char *app);             /* am_show would change something */
void am_name(ConstStringPtr name);              /* of the app am_show is about to show */
Boolean am_show(const char *app, short before); /* false: this app has none */
Boolean am_refresh(short before);
Boolean am_choose(short menu, short item);      /* false: not one of these menus */
Boolean am_about(void);                         /* the first item of the Apple menu */
#endif
