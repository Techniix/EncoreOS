/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Dialogs built in memory that look like Mac OS 9's own: grey, with white
 * text fields and lists. The List Manager draws on whatever the window's
 * background is, so its calls are wrapped: the port is plain (white) while
 * they run. Include it after Multiverse.h in a program that links with
 * AppearanceLib.
 */
#ifndef ENCOREOS_GREYDIALOG_H
#define ENCOREOS_GREYDIALOG_H
#include "../../installer/appearance_compat.h"

/* Appearance Manager 1.0 */
pascal DialogPtr NewFeaturesDialog(void *storage, const Rect *bounds, ConstStringPtr title, Boolean visible, short proc,
                                   WindowPtr behind, Boolean goAway, long refCon, Handle items, UInt32 flags);

/* NewDialog with the theme's background, which alone also makes the text
 * fields white with a focus ring and leaves them the dialog record's
 * TextEdit. Not with a control hierarchy (flag 2): a list's scroll bar lies
 * in the list's item, each redraws the other, and Mac OS stops for good
 * (2027-01-01). */
static inline DialogPtr GreyDialogOf(short proc, const Rect *r, ConstStringPtr title, Handle items, long refCon)
{
    return NewFeaturesDialog(NULL, r, title, false, proc, (WindowPtr)-1, false, refCon, items, 1);
}
static inline DialogPtr GreyDialog(const Rect *r, ConstStringPtr title, Handle items)
{
    return GreyDialogOf(5 /* movableDBoxProc */, r, title, items, 0);
}

typedef struct { GrafPtr port; ThemeDrawingState state; } wm_plain;
static inline wm_plain PlainPort(ListHandle l)
{
    wm_plain p;
    GetPort(&p.port);
    SetPort((*l)->port);
    GetThemeDrawingState(&p.state);
    NormalizeThemeDrawingState();
    return p;
}
static inline void PlainDone(wm_plain p) { SetThemeDrawingState(p.state, true); SetPort(p.port); }

static inline void GreyLUpdate(RgnHandle rgn, ListHandle l)
{
    wm_plain p = PlainPort(l);
    Rect r = (*l)->rView;
    EraseRect(&r);                      /* below the last row, too */
    LUpdate(rgn, l);
    PlainDone(p);
}
static inline Boolean GreyLClick(Point at, short modifiers, ListHandle l)
{
    wm_plain p = PlainPort(l);
    Boolean twice = LClick(at, modifiers, l);
    PlainDone(p);
    return twice;
}
static inline void GreyLSetSelect(Boolean on, Cell c, ListHandle l)
{
    wm_plain p = PlainPort(l);
    LSetSelect(on, c, l);
    PlainDone(p);
}
static inline void GreyLAutoScroll(ListHandle l)
{
    wm_plain p = PlainPort(l);
    LAutoScroll(l);
    PlainDone(p);
}
static inline void GreyLSetCell(const void *data, short len, Cell c, ListHandle l)
{
    wm_plain p = PlainPort(l);
    LSetCell((Ptr)data, len, c, l);
    PlainDone(p);
}
static inline short GreyLAddRow(short n, short at, ListHandle l)
{
    wm_plain p = PlainPort(l);
    at = LAddRow(n, at, l);
    PlainDone(p);
    return at;
}
#define LUpdate     GreyLUpdate
#define LClick      GreyLClick
#define LSetSelect  GreyLSetSelect
#define LAutoScroll GreyLAutoScroll
#define LSetCell    GreyLSetCell
#define LAddRow     GreyLAddRow
#endif
