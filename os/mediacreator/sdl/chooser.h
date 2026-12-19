/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The Media Creator's "Choose a Mac OS Disc Image" dialog, after Mac OS
 * 9's Navigation Services Open dialog: a Shortcuts pop-up (the user's
 * folders, disks and volumes), a location pop-up (the enclosing folders),
 * a list with Name and Size columns and a scroll bar, a Show pop-up (disc
 * images or all files), Cancel and Open. Drawn by the Platinum renderer.
 */
#ifndef MC_CHOOSER_H
#define MC_CHOOSER_H

#include <stddef.h>

#include "../platinum/platinum.h"

void chooser_open(const char *dir);      /* NULL: the last folder, else Downloads, else home */
int chooser_is_open(void);
void chooser_close(void);
void chooser_draw(pt_canvas *c);

enum { CH_DOWN, CH_UP, CH_MOVE };
void chooser_mouse(int what, int x, int y, unsigned ms);
void chooser_wheel(int lines);           /* positive: towards the top */
/* key: an SDL keycode; cmd: Command or Control held */
void chooser_key(int key, int cmd);
void chooser_text(const char *utf8);     /* typing selects by name */
void chooser_tick(unsigned ms);          /* repeats held scroll arrows */

/* the chosen file, once: 1 and path filled, else 0 */
int chooser_take(char *path, size_t size);

/* Show: All Files (1) or Disc Images (0), as if picked from the menu */
void chooser_show_all(int on);

/* is this file name a disc image the Media Creator reads? */
int chooser_is_image_name(const char *name);

#endif
