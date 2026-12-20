/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Platinum renderer: draws Mac OS 9 style windows and controls into a
 * 32-bit 0x00RRGGBB pixel buffer, for the Media Creator on systems whose
 * own widgets would look like that system (Windows, Mac OS X, Linux).
 *
 * All drawing is original, after the Mac OS 8/9 Human Interface
 * Guidelines' descriptions and the colours EncoreOS already uses for its
 * boot chooser (iso/theme/make-theme.py) and firmware alert. Text uses
 * the EncoreOS UI font (guest/firmware/font_sys.c, Fira Sans, SIL OFL).
 */
#ifndef PLATINUM_H
#define PLATINUM_H

#include <stdint.h>

#include "../../../guest/firmware/font_sys.h"  /* not on the include path: the firmware has its own io.h */

typedef struct { int x, y, w, h; } pt_rect;

typedef struct {
    uint32_t *px;
    int w, h, pitch;   /* pitch in pixels */
} pt_canvas;

enum {
    PT_WHITE = 0xffffff, PT_BLACK = 0x000000, PT_BODY = 0xdddddd,
    PT_LIGHT = 0xffffff, PT_SHADOW = 0x888888, PT_MID = 0xbbbbbb,
    PT_HILITE = 0xccccff, PT_DESK = 0x666699, PT_DIM = 0x888888,
    PT_BAR = 0x6666cc, PT_BAR_LIGHT = 0x9999ff, PT_TEXT_GREY = 0x444444,
};

extern const struct sys_font *const pt_regular, *const pt_bold;

void pt_fill(pt_canvas *c, pt_rect r, uint32_t rgb);
void pt_frame(pt_canvas *c, pt_rect r, uint32_t rgb);
void pt_bevel(pt_canvas *c, pt_rect r, int raised);   /* 1-pixel Platinum bevel */
int pt_text_width(const char *s, const struct sys_font *f);
/* Text is UTF-8; the font has ASCII only, so accented letters are shown
 * without their accents and anything else as '?'. */
/* draw text with its top at y; returns the x after it */
int pt_text(pt_canvas *c, int x, int y, const char *s, const struct sys_font *f, uint32_t rgb);
/* the same, cut with "..." to fit in maxw pixels */
int pt_text_fit(pt_canvas *c, int x, int y, int maxw, const char *s, const struct sys_font *f,
                uint32_t rgb);
/* word-wrapped paragraph in width w ('\n' breaks lines); returns its height */
int pt_paragraph(pt_canvas *c, int x, int y, int w, const char *s, const struct sys_font *f,
                 uint32_t rgb);

/* a document window: frame, pinstriped title bar with the title centred
 * and a close box, body filled; returns the content rectangle */
enum { PT_TITLE_H = 22 };
pt_rect pt_window(pt_canvas *c, pt_rect frame, const char *title, int active);
pt_rect pt_close_box(pt_rect frame);

enum { PT_BUTTON_H = 20 };
void pt_button(pt_canvas *c, pt_rect r, const char *label, int is_default, int pressed,
               int enabled);
void pt_checkbox(pt_canvas *c, int x, int y, const char *label, int on, int enabled);
void pt_radio(pt_canvas *c, int x, int y, const char *label, int on, int enabled);
void pt_progress(pt_canvas *c, pt_rect r, int permille);   /* 0..1000 */
/* list frame with rows of the given height; returns the inner rect */
pt_rect pt_list_frame(pt_canvas *c, pt_rect r);
void pt_list_row(pt_canvas *c, pt_rect inner, int row, int row_h, const char *label,
                 int icon, int selected);
/* a row at pixel y (may be partly outside the list: it is clipped), with
 * an optional detail right-aligned (a size); labels are cut with "..." */
void pt_list_row_ex(pt_canvas *c, pt_rect inner, int y, int row_h, const char *label,
                    const char *detail, int icon, int selected, int dim);

/* vertical scroll bar: pos is the first visible unit, page the visible
 * units, total all of them; pressed is a PT_SB_ part drawn pressed */
enum { PT_SCROLL_W = 16 };
enum { PT_SB_NONE, PT_SB_UP, PT_SB_DOWN, PT_SB_PAGE_UP, PT_SB_PAGE_DOWN, PT_SB_THUMB };
void pt_scrollbar(pt_canvas *c, pt_rect r, int pos, int page, int total, int pressed);
int pt_scroll_hit(pt_rect r, int pos, int page, int total, int x, int y);
pt_rect pt_scroll_thumb(pt_rect r, int pos, int page, int total);
/* the position for a thumb dragged so its top is at thumb_top */
int pt_scroll_pos_for(pt_rect r, int page, int total, int thumb_top);

/* pop-up button (a label, an optional icon, the arrow at the right) and
 * its menu; an item without a label is a separator */
void pt_popup(pt_canvas *c, pt_rect r, const char *label, int icon, int pressed, int enabled);
enum { PT_MENU_ROW = 18 };
typedef struct { const char *label; int icon, indent, enabled, checked; } pt_menu_item;
pt_rect pt_menu_rect(int x, int y, int w, int n);
int pt_menu_hit(pt_rect menu, int n, int x, int y);   /* item, or -1 */
void pt_menu(pt_canvas *c, pt_rect menu, const pt_menu_item *items, int n, int hilite);
enum { PT_ICON_NONE, PT_ICON_DISC, PT_ICON_DRIVE, PT_ICON_FOLDER, PT_ICON_FILE };
void pt_icon(pt_canvas *c, int x, int y, int kind);   /* 16x16 small icons */
void pt_caution(pt_canvas *c, int x, int y);          /* 32x32 caution icon */
void pt_separator(pt_canvas *c, int x, int y, int w);

#endif
