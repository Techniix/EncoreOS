/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Appearance Manager declarations Multiversal lacks (noted in the reuse
 * audit), written from Apple's published "Mac OS 8 Toolbox Reference"
 * and "Appearance Manager" documentation: prototypes and constant values
 * only. The functions themselves are in Mac OS (AppearanceLib,
 * InterfaceLib); Retro68 provides the import libraries.
 */
#ifndef ENCOREOS_APPEARANCE_COMPAT_H
#define ENCOREOS_APPEARANCE_COMPAT_H
#include <Multiverse.h>

typedef UInt32 ThemeDrawState;
typedef SInt16 ThemeBrush;
enum { kThemeStateActive = 1 };
enum { kThemeBrushDialogBackgroundActive = 1 };
enum { kWindowDocumentProc = 1024, kWindowMovableModalDialogProc = 1043 };

/* Folder Manager constants (Inside Macintosh: Files) */
#ifndef kOnSystemDisk
enum { kOnSystemDisk = -32768 };
#endif
enum { kCreateFolder = true };

pascal OSStatus RegisterAppearanceClient(void);
pascal OSStatus DrawThemeListBoxFrame(const Rect *inRect, ThemeDrawState inState);
pascal OSStatus DrawThemeSeparator(const Rect *inRect, ThemeDrawState inState);
pascal OSStatus DrawThemePrimaryGroup(const Rect *inRect, ThemeDrawState inState);
/* Appearance 1.1: the port's pens, colours and patterns, kept and put back */
typedef struct OpaqueThemeDrawingState *ThemeDrawingState;
pascal OSStatus NormalizeThemeDrawingState(void);
pascal OSStatus GetThemeDrawingState(ThemeDrawingState *outState);
pascal OSStatus SetThemeDrawingState(ThemeDrawingState inState, Boolean inDisposeNow);
pascal OSStatus SetThemeWindowBackground(WindowPtr inWindow, ThemeBrush inBrush,
                                         Boolean inUpdate);
/* Push button default ring: SetControlData with kControlPushButtonDefaultTag */
enum { kControlEntireControl = 0, kControlPushButtonDefaultTag = 'dflt' };
pascal OSErr SetControlData(ControlHandle inControl, SInt16 inPart, ResType inTagName,
                            Size inSize, void *inData);

/* StandardAlert (Dialog Manager, Mac OS 8) */
typedef SInt16 AlertType;
enum { kAlertStopAlert = 0, kAlertNoteAlert = 1, kAlertCautionAlert = 2 };
enum { kAlertStdAlertOKButton = 1, kAlertStdAlertCancelButton = 2 };
enum { kWindowDefaultPosition = 0 };
/* Toolbox structures use 68K alignment (2-byte), even on PowerPC */
#pragma pack(push, 2)
typedef struct AlertStdAlertParamRec {
    Boolean movable;
    Boolean helpButton;
    ModalFilterUPP filterProc;
    ConstStringPtr defaultText;
    ConstStringPtr cancelText;
    ConstStringPtr otherText;
    SInt16 defaultButton;
    SInt16 cancelButton;
    UInt16 position;
} AlertStdAlertParamRec;
#pragma pack(pop)
pascal OSErr StandardAlert(AlertType inAlertType, ConstStringPtr inError,
                           ConstStringPtr inExplanation,
                           const AlertStdAlertParamRec *inAlertParam, SInt16 *outItemHit);
#endif
