/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Install EncoreOS: the Mac OS 9 style installer (docs/design/
 * boot-experience.md, "Installing EncoreOS"). It runs inside Mac OS 9 in
 * the live session, so it is a real Mac application with the system's
 * own Appearance (Platinum push buttons, progress bar, fonts), laid out
 * like the installers Mac users know: one window, a pane title, the
 * pane's content, and Go Back / Continue at the bottom right.
 *
 * Panes: Welcome, Important Information, Select Destination, License
 * (with the Agree/Disagree sheet-style alert), Install (progress), Done
 * (Restart).
 *
 * Text and layout are EncoreOS's own; nothing is taken from Apple's
 * installer. The PC side (listing disks, partitioning, copying) belongs
 * to `encored` through the Bridge (M5/M6). Until the Bridge exists the
 * Select Destination list and the Install pane run in demonstration
 * mode, shown as such, and nothing is written anywhere.
 *
 * Documented Toolbox calls only (Inside Macintosh: Macintosh Toolbox
 * Essentials, Text; Mac OS 8 Toolbox Reference for Appearance controls).
 *
 * Keyboard: Return/Enter = default button, Cmd-. or Esc = Go Back,
 * Cmd-Q = Quit (asks while installing).
 */
#include <Multiverse.h>   /* Multiversal: Toolbox interfaces in one header */
#include <string.h>

#include "appearance_compat.h"

/* Appearance control definitions (Mac OS 8 Toolbox Reference) */
enum { kProcPushButton = 368, kProcProgressBar = 80 };
enum { kTagProgressIndeterminate = 'inde' };

enum Pane { kWelcome, kInfo, kDestination, kLicense, kInstall, kDone, kPaneCount };

static const char *const kPaneTitles[kPaneCount] = {
    "Welcome", "Important Information", "Select Destination",
    "Software License Agreement", "Installing EncoreOS", "Installation Complete"
};

static const char *const kWelcomeText =
    "Welcome to the EncoreOS Installer.\r\r"
    "This program installs EncoreOS on this computer: Mac OS 9 from your own "
    "install disc, running on this PC with its graphics, sound, network and "
    "disks.\r\r"
    "You will be asked where to install EncoreOS and to agree to the license. "
    "Nothing is changed on your disks until you click Install.\r\r"
    "Click Continue to go on.";

static const char *const kInfoText =
    "Before you install:\r\r"
    "\xA5 EncoreOS needs at least 8 GB of free space.\r"
    "\xA5 Your Mac OS 9 install disc stays yours: EncoreOS copies what it needs "
    "from it onto this computer and never shares it.\r"
    "\xA5 Windows and Linux on this computer are kept. They appear in the "
    "Startup Disk control panel and when you hold Option at startup.\r"
    "\xA5 Back up anything important first, as with any installation.";

static const char *const kLicenseText =
    "EncoreOS is free software: you can redistribute it and modify it under "
    "the terms of the GNU General Public License, version 2 or later, as "
    "published by the Free Software Foundation. Some parts carry other free "
    "licenses, listed in the EncoreOS Read Me.\r\r"
    "EncoreOS comes with ABSOLUTELY NO WARRANTY.\r\r"
    "Mac OS 9 is not part of EncoreOS. It is installed from your own disc, "
    "under Apple's license for that disc, which Apple's installer shows you "
    "during installation.";

/* Destinations. In the live session they come from encored over the
 * Bridge; until then a fixed demonstration list (marked as such). */
struct Destination {
    const char *name;     /* what the user sees */
    const char *detail;   /* size and what is on it */
    Boolean usable;       /* enough free space, not another OS's system */
};
static const struct Destination kDemoDestinations[] = {
    { "Free space on Disk 1", "120 GB available (demonstration)", true },
    { "Windows (Disk 1)", "Windows is installed here and is kept (demonstration)", false },
    { "Disk 2", "500 GB, empty (demonstration)", true },
};
enum { kDestCount = sizeof kDemoDestinations / sizeof kDemoDestinations[0] };

static WindowPtr gWin;
static ControlHandle gBack, gContinue, gProgress;
static enum Pane gPane = kWelcome;
static short gSelected = 0;
static short gProgressValue;
static Boolean gQuit;

static Rect gContent;    /* the pane's content area */
static Rect gList;       /* destination list */
enum { kRowHeight = 40 };

static void SetButtonTitle(ControlHandle c, const char *s)
{
    Str255 p;
    size_t n = strlen(s);
    p[0] = (unsigned char)n;
    memcpy(p + 1, s, n);
    SetControlTitle(c, p);
}

static void DrawCString(const char *s)
{
    DrawText((Ptr)s, 0, (short)strlen(s));
}

static void DrawPaneText(const char *text, Rect *r)
{
    TextFont(1);    /* application font */
    TextSize(12);
    TextFace(0);
    TETextBox((Ptr)text, (long)strlen(text), r, teFlushDefault);
}

/* An original hard-disk icon in the classic style, 32 x 32 */
static void DrawDiskIcon(short left, short top, Boolean dimmed)
{
    RGBColor body = { 0xCCCC, 0xCCCC, 0xCCCC }, topc = { 0xEEEE, 0xEEEE, 0xEEEE },
             side = { 0x9999, 0x9999, 0x9999 }, black = { 0, 0, 0 },
             led = { 0x2222, 0xAAAA, 0x2222 };
    Rect front;
    PolyHandle poly;

    SetRect(&front, left + 3, top + 13, left + 23, top + 24);
    RGBForeColor(&topc);
    poly = OpenPoly();
    MoveTo(left + 3, top + 13); LineTo(left + 9, top + 7); LineTo(left + 29, top + 7);
    LineTo(left + 23, top + 13); LineTo(left + 3, top + 13);
    ClosePoly();
    PaintPoly(poly);
    RGBForeColor(&black);
    FramePoly(poly);
    KillPoly(poly);
    RGBForeColor(&side);
    poly = OpenPoly();
    MoveTo(left + 23, top + 13); LineTo(left + 29, top + 7); LineTo(left + 29, top + 18);
    LineTo(left + 23, top + 24); LineTo(left + 23, top + 13);
    ClosePoly();
    PaintPoly(poly);
    RGBForeColor(&black);
    FramePoly(poly);
    KillPoly(poly);
    RGBForeColor(&body);
    PaintRect(&front);
    RGBForeColor(&black);
    FrameRect(&front);
    RGBForeColor(&led);
    MoveTo(left + 6, top + 20); LineTo(left + 8, top + 20);
    RGBForeColor(&black);
    if (dimmed) {
        Rect all;
        SetRect(&all, left, top, left + 32, top + 32);
        PenPat(&qd.gray);
        PenMode(patBic);
        PaintRect(&all);
        PenNormal();
    }
}

static void DrawDestinations(void)
{
    RGBColor white = { 0xFFFF, 0xFFFF, 0xFFFF }, hilite = { 0xCCCC, 0xCCCC, 0xFFFF },
             grey = { 0x7777, 0x7777, 0x7777 }, black = { 0, 0, 0 };
    Rect frame = gList, row;
    short i;

    InsetRect(&frame, -1, -1);
    DrawThemeListBoxFrame(&frame, kThemeStateActive);
    RGBForeColor(&white);
    PaintRect(&gList);
    for (i = 0; i < kDestCount; i++) {
        const struct Destination *d = &kDemoDestinations[i];
        SetRect(&row, gList.left, gList.top + i * kRowHeight, gList.right,
                gList.top + (i + 1) * kRowHeight);
        if (i == gSelected) {
            RGBForeColor(&hilite);
            PaintRect(&row);
        }
        DrawDiskIcon(row.left + 8, row.top + 4, !d->usable);
        RGBForeColor(d->usable ? &black : &grey);
        TextFont(0);    /* system font */
        TextSize(12);
        MoveTo(row.left + 50, row.top + 17);
        DrawCString(d->name);
        TextFont(1);
        TextSize(10);
        MoveTo(row.left + 50, row.top + 32);
        DrawCString(d->detail);
    }
    RGBForeColor(&black);
}

static void DrawPane(void)
{
    Rect title, body;

    SetPort(gWin);
    EraseRect(&gWin->portRect);
    /* pane title, then a separator, as in Mac OS installers */
    TextFont(0);
    TextSize(12);
    TextFace(bold);
    MoveTo(gContent.left, gContent.top + 12);
    DrawCString(kPaneTitles[gPane]);
    TextFace(0);
    SetRect(&title, gContent.left, gContent.top + 20, gContent.right, gContent.top + 22);
    DrawThemeSeparator(&title, kThemeStateActive);

    body = gContent;
    body.top += 34;
    switch (gPane) {
    case kWelcome:
        DrawPaneText(kWelcomeText, &body);
        break;
    case kInfo:
        DrawPaneText(kInfoText, &body);
        break;
    case kDestination:
        body.bottom = body.top + 32;
        DrawPaneText("Select where to install EncoreOS. Disks with another "
                     "operating system are shown dimmed and are not changed.", &body);
        DrawDestinations();
        break;
    case kLicense:
        DrawPaneText(kLicenseText, &body);
        break;
    case kInstall:
        body.bottom = body.top + 40;
        DrawPaneText(gProgressValue < 100
                     ? "Copying EncoreOS to \xD2" "Free space on Disk 1\xD3" " (demonstration: "
                       "nothing is written)."
                     : "EncoreOS has been installed (demonstration).", &body);
        break;
    case kDone:
        DrawPaneText("EncoreOS is installed.\r\rClick Restart to start up from "
                     "it. Apple's Mac OS Setup Assistant will then ask a few "
                     "questions to finish setting up.", &body);
        break;
    default:
        break;
    }
    DrawControls(gWin);
}

static void ShowPane(enum Pane p)
{
    gPane = p;
    if (p == kWelcome || p == kDone) HideControl(gBack); else ShowControl(gBack);
    if (p == kInstall) {
        ShowControl(gProgress);
        HiliteControl(gContinue, gProgressValue < 100 ? 255 : 0);
        HiliteControl(gBack, 255);
    } else {
        HideControl(gProgress);
        HiliteControl(gContinue, 0);
        HiliteControl(gBack, 0);
    }
    SetButtonTitle(gContinue, p == kDestination ? "Select"
                              : p == kLicense ? "Agree..."
                              : p == kDone ? "Restart" : "Continue");
    if (p == kDestination && !kDemoDestinations[gSelected].usable)
        HiliteControl(gContinue, 255);
    SetPort(gWin);
    InvalRect(&gWin->portRect);
}

/* License: the classic Agree / Disagree alert */
static Boolean AskAgree(void)
{
    AlertStdAlertParamRec p;
    SInt16 item = 0;
    memset(&p, 0, sizeof p);
    p.movable = true;
    p.defaultText = (ConstStringPtr)"\pAgree";
    p.cancelText = (ConstStringPtr)"\pDisagree";
    p.defaultButton = kAlertStdAlertOKButton;
    p.cancelButton = kAlertStdAlertCancelButton;
    p.position = kWindowDefaultPosition;
    StandardAlert(kAlertNoteAlert,
        "\pTo continue installing EncoreOS, you must agree to the terms of the software license agreement.",
        "\pClick Agree to continue, or Disagree to cancel the installation.",
        &p, &item);
    return item == kAlertStdAlertOKButton;
}

static void Continue(void)
{
    switch (gPane) {
    case kWelcome: ShowPane(kInfo); break;
    case kInfo: ShowPane(kDestination); break;
    case kDestination:
        if (kDemoDestinations[gSelected].usable) ShowPane(kLicense);
        break;
    case kLicense:
        if (AskAgree()) { gProgressValue = 0; SetControlValue(gProgress, 0); ShowPane(kInstall); }
        break;
    case kInstall:
        if (gProgressValue >= 100) ShowPane(kDone);
        break;
    case kDone:
        gQuit = true;    /* the real installer asks encored to restart */
        break;
    default:
        break;
    }
}

static void GoBack(void)
{
    if (gPane > kWelcome && gPane != kInstall && gPane != kDone) ShowPane(gPane - 1);
}

static void ClickList(Point where)
{
    short row;
    if (!PtInRect(where, &gList)) return;
    row = (where.v - gList.top) / kRowHeight;
    if (row >= 0 && row < kDestCount) {
        gSelected = row;
        HiliteControl(gContinue, kDemoDestinations[row].usable ? 0 : 255);
        SetPort(gWin);
        InvalRect(&gList);
    }
}

static void SetupWindow(void)
{
    Rect r, b;
    short w = 560, h = 400;
    Rect screen = qd.screenBits.bounds;

    SetRect(&r, 0, 0, w, h);
    OffsetRect(&r, (screen.right - w) / 2, (screen.bottom - h) / 2 + 10);
    gWin = NewCWindow(NULL, &r, "\pInstall EncoreOS", true, kWindowMovableModalDialogProc,
                      (WindowPtr)-1, false, 0);
    SetPort(gWin);
    SetThemeWindowBackground(gWin, kThemeBrushDialogBackgroundActive, false);
    SetRect(&gContent, 24, 16, w - 24, h - 60);
    SetRect(&gList, gContent.left + 2, gContent.top + 80, gContent.right - 2,
            gContent.top + 80 + kDestCount * kRowHeight);

    SetRect(&b, w - 24 - 90, h - 40, w - 24, h - 20);
    gContinue = NewControl(gWin, &b, "\pContinue", true, 0, 0, 1, kProcPushButton, 0);
    {
        Boolean yes = true;    /* the default-button ring, as on every Mac dialog */
        SetControlData(gContinue, kControlEntireControl, kControlPushButtonDefaultTag,
                       sizeof yes, &yes);
    }
    OffsetRect(&b, -102, 0);
    gBack = NewControl(gWin, &b, "\pGo Back", false, 0, 0, 1, kProcPushButton, 0);
    SetRect(&b, gContent.left, gContent.top + 90, gContent.right, gContent.top + 106);
    gProgress = NewControl(gWin, &b, "\p", false, 0, 0, 100, kProcProgressBar, 0);
}

static void SetupMenus(void)
{
    MenuHandle apple = NewMenu(128, "\p\x14"), file = NewMenu(129, "\pFile");
    AppendMenu(apple, "\pAbout Install EncoreOS...");
    AppendResMenu(apple, 'DRVR');
    AppendMenu(file, "\pQuit/Q");
    InsertMenu(apple, 0);
    InsertMenu(file, 0);
    DrawMenuBar();
}

static void DoMenu(long choice)
{
    short menu = (short)(choice >> 16), item = (short)(choice & 0xFFFF);
    if (menu == 129 && item == 1) gQuit = true;
    if (menu == 128 && item > 1) {
        Str255 name;
        GetMenuItemText(GetMenuHandle(128), item, name);
        OpenDeskAcc(name);
    }
    HiliteMenu(0);
}

int main(void)
{
    EventRecord ev;

    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    RegisterAppearanceClient();
    SetupMenus();
    SetupWindow();
    ShowPane(kWelcome);

    while (!gQuit) {
        if (!WaitNextEvent(everyEvent, &ev, gPane == kInstall ? 6 : 30, NULL)) {
            /* demonstration install: advance the bar */
            if (gPane == kInstall && gProgressValue < 100) {
                gProgressValue += 1;
                SetControlValue(gProgress, gProgressValue);
                if (gProgressValue >= 100) ShowPane(kInstall);
            }
            continue;
        }
        switch (ev.what) {
        case updateEvt:
            BeginUpdate((WindowPtr)ev.message);
            DrawPane();
            EndUpdate((WindowPtr)ev.message);
            break;
        case mouseDown: {
            WindowPtr w;
            short part = FindWindow(ev.where, &w);
            if (part == inMenuBar) DoMenu(MenuSelect(ev.where));
            else if (part == inDrag) DragWindow(w, ev.where, &qd.screenBits.bounds);
            else if (part == inContent && w == gWin) {
                ControlHandle c;
                Point p = ev.where;
                SetPort(gWin);
                GlobalToLocal(&p);
                if (FindControl(p, gWin, &c) && TrackControl(c, p, NULL)) {
                    if (c == gContinue) Continue();
                    else if (c == gBack) GoBack();
                } else if (gPane == kDestination) ClickList(p);
            }
            break;
        }
        case keyDown: {
            char ch = ev.message & charCodeMask;
            if (ev.modifiers & cmdKey) {
                if (ch == '.') GoBack();
                else DoMenu(MenuKey(ch));
            } else if (ch == '\r' || ch == 3) {
                if ((**gContinue).contrlHilite != 255) Continue();
            } else if (ch == 27) {
                GoBack();
            } else if (gPane == kDestination && (ch == 30 || ch == 31)) {
                gSelected = (gSelected + (ch == 31 ? 1 : kDestCount - 1)) % kDestCount;
                HiliteControl(gContinue, kDemoDestinations[gSelected].usable ? 0 : 255);
                SetPort(gWin);
        InvalRect(&gList);
            }
            break;
        }
        default:
            break;
        }
    }
    return 0;
}
