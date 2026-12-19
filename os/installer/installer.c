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
 * (with the Agree/Disagree alert), Install Software (with Customize...,
 * a checkbox list of components as in Apple's installers), Installing
 * (progress), Done (Restart).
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
#include "../../guest/bridge/eb_methods.h"

/* Appearance control definitions (Mac OS 8 Toolbox Reference) */
enum { kProcPushButton = 368, kProcProgressBar = 80 };
enum { kTagProgressIndeterminate = 'inde' };

enum Pane { kWelcome, kInfo, kDestination, kLicense, kReady, kInstall, kDone, kPaneCount };

static const char *const kPaneTitles[kPaneCount] = {
    "Welcome", "Important Information", "Select Destination",
    "Software License Agreement", "Install Software", "Installing EncoreOS",
    "Installation Complete"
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

/* Components, as in Apple's installers' Customize list. The first is
 * required. Until the Bridge exists only the choice is recorded. */
struct Component { const char *name; const char *about; Boolean on, required; ControlHandle box; };
static struct Component gComponents[] = {
    { "EncoreOS System", "Mac OS 9 on this PC: graphics, sound, network, disks", true, true, NULL },
    { "Linux Applications", "Run Linux applications in Mac OS windows", true, false, NULL },
    { "Repertoire", "Find and install applications from Flathub", true, false, NULL },
    { "Prompter", "A terminal for the Linux side of EncoreOS", false, false, NULL },
    { "ZeroTier Networking", "Play network games with friends over the Internet", false, false, NULL },
};
enum { kComponentCount = sizeof gComponents / sizeof gComponents[0] };

/* Destinations: the PC's disks from encored over the Bridge (disks.list,
 * disks.info). A disk that already holds another system (Windows, Linux,
 * Mac) is shown dimmed and cannot be chosen: EncoreOS never erases it.
 * Without the Bridge (running outside EncoreOS) a fixed demonstration list,
 * marked as such. Installing itself is still a demonstration. */
struct Destination {
    char name[64];        /* what the user sees */
    char detail[96];      /* size and what is on it */
    Boolean usable;       /* empty, not another OS's system */
};
enum { kMaxDest = 8 };
static struct Destination gDest[kMaxDest] = {
    { "Free space on Disk 1", "120 GB available (demonstration)", true },
    { "Windows (Disk 1)", "Windows is installed here and is kept (demonstration)", false },
    { "Disk 2", "500 GB, empty (demonstration)", true },
};
static short kDestCount = 3;
static Boolean gDemo = true;

/* --- the Encore Bridge (guest/bridge), as in the EncoreOS control panel --- */
static short gBridgeRef;

static int BridgeSend(void *ctx, const void *buf, uint32_t len)
{
    ParamBlockRec pb;
    (void)ctx;
    memset(&pb, 0, sizeof pb);
    pb.ioParam.ioRefNum = gBridgeRef;
    pb.ioParam.ioBuffer = (Ptr)buf;
    pb.ioParam.ioReqCount = (long)len;
    return PBWriteSync(&pb) || pb.ioParam.ioActCount != (long)len ? -1 : 0;
}

static int BridgeRecv(void *ctx, void *buf, uint32_t len)
{
    ParamBlockRec pb;
    (void)ctx;
    memset(&pb, 0, sizeof pb);
    pb.ioParam.ioRefNum = gBridgeRef;
    pb.ioParam.ioBuffer = (Ptr)buf;
    pb.ioParam.ioReqCount = (long)len;
    return PBReadSync(&pb) || pb.ioParam.ioActCount != (long)len ? -1 : 0;
}

static char gDiskNames[kMaxDest][32];
static short gDiskCount;
static char gSystems[64];

static void AddDisk(void *user, const char *name)
{
    (void)user;
    if (gDiskCount < kMaxDest && strlen(name) < sizeof gDiskNames[0])
        strcpy(gDiskNames[gDiskCount++], name);
}

static void AddSystem(void *user, const char *sys)
{
    (void)user;
    if (strcmp(sys, "EncoreOS") == 0) return;      /* an earlier EncoreOS: replaceable */
    if (gSystems[0] && strlen(gSystems) + 7 < sizeof gSystems) strcat(gSystems, " and ");
    if (strlen(gSystems) + strlen(sys) < sizeof gSystems) strcat(gSystems, sys);
}

/* sizes the way the Finder shows them */
static void SizeText(uint32_t mb, char *out)
{
    unsigned long v = mb >= 1024 ? (mb + 512) / 1024 : mb;
    char digits[12];
    short n = 0;
    do { digits[n++] = (char)('0' + v % 10); v /= 10; } while (v && n < 11);
    while (n) *out++ = digits[--n];
    strcpy(out, mb >= 1024 ? " GB" : " MB");
}

static void LoadDestinations(void)
{
    static uint8_t buf[4096];
    eb_conn c;
    short i, n = 0;
    if (OpenDriver("\p.EncoreBridge", &gBridgeRef) != noErr) return;
    eb_init(&c, (eb_transport){ BridgeSend, BridgeRecv, NULL }, buf, sizeof buf);
    c.next_id = (uint32_t)TickCount() << 8;      /* apart from other programs' ids (eb.h) */
    gDiskCount = 0;
    if (eb_disks_list(&c, AddDisk, NULL) != EB_OK || !gDiskCount) return;
    for (i = 0; i < gDiskCount && n < kMaxDest; i++) {
        uint32_t mb = 0, removable = 0, free_mb = 0;
        char model[48] = "", size[16], label[64];
        struct Destination *d = &gDest[n];
        gSystems[0] = 0;
        if (eb_disks_info(&c, gDiskNames[i], &mb, model, sizeof model, &removable,
                          AddSystem, NULL, &free_mb) != EB_OK)
            continue;
        if (mb < 1024) continue;            /* too small to show (EncoreOS needs a few GB) */
        strcpy(label, model[0] ? model : (removable ? "USB disk" : "Disk"));
        if (strlen(label) + strlen(gDiskNames[i]) + 4 < sizeof label) {
            strcat(label, " (");
            strcat(label, gDiskNames[i]);
            strcat(label, ")");
        }
        if (gSystems[0]) {
            /* another system: the disk itself is kept; its free space, if
               there is enough, is a destination of its own */
            Boolean two = strstr(gSystems, " and ") != NULL;
            strcpy(d->name, label);
            SizeText(mb, size);
            strcpy(d->detail, size);
            strcat(d->detail, two ? "; " : "; ");
            strcat(d->detail, gSystems);
            strcat(d->detail, two ? " are here and are kept" : " is here and is kept");
            d->usable = false;
            n++;
            if (free_mb >= 8192 && n < kMaxDest) {
                d = &gDest[n];
                strcpy(d->name, "Free space on ");
                if (strlen(d->name) + strlen(label) < sizeof d->name) strcat(d->name, label);
                SizeText(free_mb, size);
                strcpy(d->detail, size);
                strcat(d->detail, " available; ");
                strcat(d->detail, gSystems);
                strcat(d->detail, two ? " stay as they are" : " stays as it is");
                d->usable = true;
                n++;
            }
            continue;
        }
        strcpy(d->name, label);
        SizeText(mb, size);
        strcpy(d->detail, size);
        if (removable) strcat(d->detail, ", removable");
        strcat(d->detail, mb >= 8192 ? ", no other system found" : ", too small (8 GB needed)");
        d->usable = mb >= 8192;     /* room for Mac OS, apps and Linux apps */
        n++;
    }
    if (n) { kDestCount = n; gDemo = false; }
}

static WindowPtr gWin;
static ControlHandle gBack, gContinue, gProgress, gCustomize;
static enum Pane gPane = kWelcome;
static short gSelected = 0;
static short gTop = 0;      /* first row shown in the destination list */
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
    {   /* keep the selection in view; rows past the box scroll */
        short rows = (short)((gList.bottom - gList.top) / kRowHeight);
        if (gSelected < gTop) gTop = gSelected;
        if (gSelected >= gTop + rows) gTop = (short)(gSelected - rows + 1);
    }
    ClipRect(&gList);
    for (i = gTop; i < kDestCount; i++) {
        const struct Destination *d = &gDest[i];
        SetRect(&row, gList.left, gList.top + (i - gTop) * kRowHeight, gList.right,
                gList.top + (i - gTop + 1) * kRowHeight);
        if (row.top >= gList.bottom) break;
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
    {
        Rect all = { -32768, -32768, 32767, 32767 };
        ClipRect(&all);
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
    case kReady: {
        char line[200];
        short n = 0, i;
        body.bottom = body.top + 48;
        strcpy(line, "Click Start to install EncoreOS on \xD2");
        strcat(line, gDest[gSelected].name);
        strcat(line, "\xD3 (demonstration). Click Customize to choose what is installed.");
        DrawPaneText(line, &body);
        TextFont(1); TextSize(12);
        for (i = 0; i < kComponentCount; i++) {
            if (!gComponents[i].on) continue;
            MoveTo(gContent.left + 16, gContent.top + 100 + n * 18);
            strcpy(line, "\xA5 ");
            strcat(line, gComponents[i].name);
            DrawCString(line);
            n++;
        }
        break;
    }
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
    if (p == kReady) ShowControl(gCustomize); else HideControl(gCustomize);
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
                              : p == kReady ? "Start"
                              : p == kDone ? "Restart" : "Continue");
    if (p == kDestination && !gDest[gSelected].usable)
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
        if (gDest[gSelected].usable) ShowPane(kLicense);
        break;
    case kLicense:
        if (AskAgree()) ShowPane(kReady);
        break;
    case kReady:
        gProgressValue = 0;
        SetControlValue(gProgress, 0);
        ShowPane(kInstall);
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

/* Customize: a movable modal window with one checkbox per component */
static void Customize(void)
{
    Rect r, b;
    WindowPtr w;
    ControlHandle ok, cancel;
    short h = 70 + kComponentCount * 40, i;
    Boolean done = false, accept = false;
    Rect screen = qd.screenBits.bounds;

    SetRect(&r, 0, 0, 440, h);
    OffsetRect(&r, (screen.right - 440) / 2, (screen.bottom - h) / 2);
    w = NewCWindow(NULL, &r, "\pCustom Installation", true, kWindowMovableModalDialogProc,
                   (WindowPtr)-1, false, 0);
    SetPort(w);
    SetThemeWindowBackground(w, kThemeBrushDialogBackgroundActive, false);
    for (i = 0; i < kComponentCount; i++) {
        Str255 t;
        size_t n = strlen(gComponents[i].name);
        t[0] = (unsigned char)n;
        memcpy(t + 1, gComponents[i].name, n);
        SetRect(&b, 20, 16 + i * 40, 420, 34 + i * 40);
        gComponents[i].box = NewControl(w, &b, t, true, gComponents[i].on, 0, 1, 369, i);
        if (gComponents[i].required) HiliteControl(gComponents[i].box, 255);
    }
    SetRect(&b, 440 - 20 - 80, h - 36, 440 - 20, h - 16);
    ok = NewControl(w, &b, "\pOK", true, 0, 0, 1, kProcPushButton, 0);
    {
        Boolean yes = true;
        SetControlData(ok, kControlEntireControl, kControlPushButtonDefaultTag, sizeof yes, &yes);
    }
    OffsetRect(&b, -92, 0);
    cancel = NewControl(w, &b, "\pCancel", true, 0, 0, 1, kProcPushButton, 0);

    while (!done) {
        EventRecord ev;
        if (!WaitNextEvent(everyEvent, &ev, 30, NULL)) continue;
        if (ev.what == updateEvt && (WindowPtr)ev.message == w) {
            BeginUpdate(w);
            EraseRect(&w->portRect);
            DrawControls(w);
            TextFont(1); TextSize(10);
            for (i = 0; i < kComponentCount; i++) {
                MoveTo(38, 46 + i * 40);
                DrawCString(gComponents[i].about);
            }
            EndUpdate(w);
        } else if (ev.what == updateEvt) {
            BeginUpdate((WindowPtr)ev.message);
            DrawPane();
            EndUpdate((WindowPtr)ev.message);
            SetPort(w);
        } else if (ev.what == mouseDown) {
            WindowPtr hit;
            short part = FindWindow(ev.where, &hit);
            if (part == inDrag && hit == w) DragWindow(w, ev.where, &qd.screenBits.bounds);
            else if (part == inContent && hit == w) {
                ControlHandle c;
                Point p = ev.where;
                GlobalToLocal(&p);
                if (FindControl(p, w, &c) && TrackControl(c, p, NULL)) {
                    if (c == ok) { accept = true; done = true; }
                    else if (c == cancel) done = true;
                    else SetControlValue(c, !GetControlValue(c));
                }
            }
        } else if (ev.what == keyDown) {
            char ch = ev.message & charCodeMask;
            if (ch == '\r' || ch == 3) { accept = true; done = true; }
            else if (ch == 27 || ((ev.modifiers & cmdKey) && ch == '.')) done = true;
        }
    }
    if (accept)
        for (i = 0; i < kComponentCount; i++)
            gComponents[i].on = GetControlValue(gComponents[i].box) != 0;
    DisposeWindow(w);
    SetPort(gWin);
    InvalRect(&gWin->portRect);
}

static void GoBack(void)
{
    if (gPane > kWelcome && gPane != kInstall && gPane != kDone)
        ShowPane(gPane == kReady ? kLicense : gPane - 1);
}

static void ClickList(Point where)
{
    short row;
    if (!PtInRect(where, &gList)) return;
    row = (short)((where.v - gList.top) / kRowHeight + gTop);
    if (row >= 0 && row < kDestCount) {
        gSelected = row;
        HiliteControl(gContinue, gDest[row].usable ? 0 : 255);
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
    SetRect(&b, 24, h - 40, 24 + 100, h - 20);
    gCustomize = NewControl(gWin, &b, "\pCustomize...", false, 0, 0, 1, kProcPushButton, 0);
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
    LoadDestinations();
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
                    else if (c == gCustomize) Customize();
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
                HiliteControl(gContinue, gDest[gSelected].usable ? 0 : 255);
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
