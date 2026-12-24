/*
 * Grace & Dread on Windows, macOS and other Linux systems.
 *
 * The game is written for Mac OS 9's Toolbox, which EncoreOS's SDK gives it
 * (main.c, sounds.c). Here desk.c gives it the part of that Toolbox it uses,
 * drawn and played through SDL3: one window of the system's own is the
 * screen; the map fills it, the menu bar runs along its top, and the game's
 * other windows lie on it.
 *
 * This header is included before anything else in those files (the
 * compiler's -include). Its names keep ours apart from the functions of the
 * same name in Windows.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
#ifndef FW_DESK_H
#define FW_DESK_H

#define FW_DESK 1

#define AppendMenu desk_AppendMenu
#define AppendResMenu desk_AppendResMenu
#define BeginUpdate desk_BeginUpdate
#define Button desk_Button
#define CheckItem desk_CheckItem
#define DeleteMenu desk_DeleteMenu
#define DisableItem desk_DisableItem
#define DisposeHandle desk_DisposeHandle
#define DisposeMenu desk_DisposeMenu
#define DragWindow desk_DragWindow
#define DrawMenuBar desk_DrawMenuBar
#define DrawString desk_DrawString
#define EnableItem desk_EnableItem
#define EndUpdate desk_EndUpdate
#define EqualRect desk_EqualRect
#define EraseRect desk_EraseRect
#define FindWindow desk_FindWindow
#define FrameRect desk_FrameRect
#define FrontWindow desk_FrontWindow
#define GetMenuItemText desk_GetMenuItemText
#define GetScrap desk_GetScrap
#define HideWindow desk_HideWindow
#define HiliteMenu desk_HiliteMenu
#define InsertMenu desk_InsertMenu
#define LineTo desk_LineTo
#define LocalToGlobal desk_LocalToGlobal
#define MenuKey desk_MenuKey
#define MenuSelect desk_MenuSelect
#define MoveTo desk_MoveTo
#define MoveWindow desk_MoveWindow
#define NewCWindow desk_NewCWindow
#define NewHandle desk_NewHandle
#define NewMenu desk_NewMenu
#define OffsetRect desk_OffsetRect
#define OpenDeskAcc desk_OpenDeskAcc
#define PaintRect desk_PaintRect
#define PopUpMenuSelect desk_PopUpMenuSelect
#define PutScrap desk_PutScrap
#define RGBForeColor desk_RGBForeColor
#define SelectWindow desk_SelectWindow
#define SetPortWindowPort desk_SetPortWindowPort
#define SetRect desk_SetRect
#define SetWTitle desk_SetWTitle
#define ShowWindow desk_ShowWindow
#define SizeWindow desk_SizeWindow
#define TextFont desk_TextFont
#define TextSize desk_TextSize
#define TrackGoAway desk_TrackGoAway
#define WaitNextEvent desk_WaitNextEvent
#define ZeroScrap desk_ZeroScrap

#include <time.h>
#include <unistd.h>

/* Windows has a function of this name in <io.h>; main.c has its own */
#define tell fw_tell

/* a short rest: what has been drawn is shown first */
void desk_rest(unsigned microseconds);
#define usleep(us) desk_rest(us)
/* the next link of a friend's that was opened, 0: none */
int EncoreNextInvitation(char *link, int cap);
/* Windows: have such links open this program; heard gets those that a second
   copy hands over, on the thread that draws */
void desk_take_links(void (*heard)(const char *link));
/* 1 if a copy that is open already has taken the link */
int desk_hand_over(const char *link);
/* how many processors there are */
int desk_processors(void);
/* the room for the game's own window: all that is under the menu bar */
void desk_room(int *w, int *h);

#endif
