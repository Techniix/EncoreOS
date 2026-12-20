/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Install EncoreOS: installs EncoreOS on the PC from inside the live Mac OS
 * (docs/design/live-session.md, "Installing from Mac OS"). A real Mac OS 9
 * application with the system's own Appearance, laid out like the
 * installers Mac users know: one window, a pane title, the pane's content,
 * Go Back / Continue at the bottom right.
 *
 * Panes: Welcome, Important Information, Select Destination (the PC's
 * disks and what can be done on the selected one), the licence (the
 * Agree/Disagree alert), Install Software (what will happen, in one
 * sentence from Setup, and the size of the Mac OS disk).
 *
 * Nothing here touches a disk. The PC side is EncoreOS Setup's
 * (tools/encoreos/setup.py), reached through encored's install service:
 *   install.disks     the disks and the choices Setup offers on each
 *   install.plan      Setup's plan for the choice, checked again there
 *   install.schedule  install it once Mac OS has stopped
 * Clicking Restart schedules the plan and asks the Finder to restart.
 * While Mac OS is stopped, Setup partitions the disk, copies EncoreOS and
 * then this very Mac OS disk onto it (so Apple's installer does not run
 * again), with its progress on screen; Mac OS then starts from the PC's
 * disk. The Mac OS disk is copied only while Mac OS is stopped, so the
 * copy is whole and consistent.
 *
 * Advanced partitioning (deleting partitions) is left to Setup at startup,
 * where the PC's disks are not in use by PC Disks.
 *
 * Documented Toolbox calls only (Inside Macintosh: Macintosh Toolbox
 * Essentials, Text; Mac OS 8 Toolbox Reference for Appearance controls).
 * Text and layout are EncoreOS's own.
 *
 * Keyboard: Return/Enter = default button, Cmd-. or Esc = Go Back,
 * arrow keys move in the disk list, Cmd-Q = Quit.
 */
#include "../sysapps/sysapp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../guest/bridge/eb_methods.h"

/* Appearance control definitions (Mac OS 8 Toolbox Reference) */
enum { kProcPushButton = 368, kProcRadio = 370, kProcPopup = 400, kPopupFixedWidth = 1 };
enum { kSizeMenu = 200 };

enum Pane { kWelcome, kInfo, kDestination, kReady, kUnavailable, kPaneCount };

static const char *const kPaneTitles[kPaneCount] = {
    "Welcome", "Important Information", "Select Destination", "Install Software", "Install EncoreOS"
};

static const char *const kWelcomeText =
    "Welcome to the EncoreOS Installer.\r\r"
    "This program installs EncoreOS on this computer, together with the Mac OS "
    "you are using now: your files, programs and settings come along, and "
    "Apple's installer does not need to run again.\r\r"
    "You will be asked where to install EncoreOS. Nothing is changed on any "
    "disk until you click Restart at the end.\r\r"
    "Click Continue to go on.";

static const char *const kInfoText =
    "Before you install:\r\r"
    "\xA5 EncoreOS needs a disk, or free space on one, of at least 8 GB.\r"
    "\xA5 Windows and Linux on this computer are kept. They appear in Startup "
    "System and in the computer's own boot menu.\r"
    "\xA5 To install, Mac OS restarts. While it is stopped, EncoreOS is copied "
    "onto the disk with this Mac OS; then Mac OS starts again from the disk.\r"
    "\xA5 Back up anything important first, as with any installation.";

static const char *const kLicenseText =
    "\pEncoreOS is free software under the GNU General Public License, version 2 or later. It comes with ABSOLUTELY NO WARRANTY.";

/* --- what Setup reported (install.disks) --------------------------------- */

enum { kMaxDisks = 8, kMaxOpts = 3, kMaxLosing = 3 };

typedef struct {
    char path[32], name[64], size_text[16], size[24], serial[64];
    char systems[64], contents[64], note[200];
    Boolean removable, bootMedia;
    short nopt;
    char optMode[kMaxOpts][8];
    char optText[kMaxOpts][120];
    short nlosing[kMaxOpts];
    char losing[kMaxOpts][kMaxLosing][80];
} Disk;

static Disk gDisks[kMaxDisks];
static short gDiskCount;
static Boolean gLive, gAnswered, gSecureBoot, gScheduled;
static char gGlobal[200];

/* the plan (install.plan) */
static char gSummary[300], gFailed[300];
static char gDeleting[4][90];
static short gDeletingCount;

static WindowPtr gWin;
static ControlHandle gBack, gContinue, gSize, gRadio[kMaxOpts];
static enum Pane gPane = kWelcome;
static short gSelected = -1, gTop, gMode = -1;
static Rect gContent, gList;
enum { kRowHeight = 40, kListRows = 4 };

static const short kSizes[] = { 0, 16, 32, 64, 128 };

/* tab-separated fields of one line, in place */
static short Split(char *line, char **f, short max)
{
    short n = 0;
    while (n < max) {
        char *t = strchr(line, '\t');
        f[n++] = line;
        if (!t) break;
        *t = 0;
        line = t + 1;
    }
    return n;
}

static void Mac(const char *utf8, char *out, size_t cap)
{
    wc_utf8_to_mac(utf8, out, cap);
}

static void AddDiskLine(void *user, const char *item)
{
    static char line[600];
    char *f[14];
    short n;
    Disk *d = gDiskCount ? &gDisks[gDiskCount - 1] : NULL;
    (void)user;
    strncpy(line, item, sizeof line - 1);
    line[sizeof line - 1] = 0;
    n = Split(line, f, 14);
    if (!strcmp(f[0], "disk") && n >= 13) {
        if (gDiskCount >= kMaxDisks) return;
        d = &gDisks[gDiskCount++];
        memset(d, 0, sizeof *d);
        snprintf(d->path, sizeof d->path, "%s", f[1]);
        Mac(f[2], d->name, sizeof d->name);
        Mac(f[3], d->size_text, sizeof d->size_text);
        snprintf(d->size, sizeof d->size, "%s", f[4]);
        d->removable = f[5][0] == '1';
        Mac(f[6], d->systems, sizeof d->systems);
        Mac(f[9], d->contents, sizeof d->contents);
        snprintf(d->serial, sizeof d->serial, "%s", f[10]);
        d->bootMedia = f[12][0] == '1';
    } else if (!strcmp(f[0], "option") && n >= 3 && d && d->nopt < kMaxOpts) {
        snprintf(d->optMode[d->nopt], sizeof d->optMode[0], "%s", f[1]);
        Mac(f[2], d->optText[d->nopt], sizeof d->optText[0]);
        d->nopt++;
    } else if (!strcmp(f[0], "losing") && n >= 3 && d) {
        short i;
        for (i = 0; i < d->nopt; i++)
            if (!strcmp(d->optMode[i], f[1]) && d->nlosing[i] < kMaxLosing)
                Mac(f[2], d->losing[i][d->nlosing[i]++], sizeof d->losing[0][0]);
    } else if (!strcmp(f[0], "note") && n >= 2 && d && !d->note[0]) {
        Mac(f[1], d->note, sizeof d->note);
    } else if (!strcmp(f[0], "global") && n >= 2) {
        Mac(f[1], gGlobal, sizeof gGlobal);
    } else if (!strcmp(f[0], "secureboot")) {
        gSecureBoot = true;
    }
}

static void LoadDisks(void)
{
    eb_conn *c;
    uint32_t live = 0;
    short i;
    SetCursor(*GetCursor(watchCursor));
    gDiskCount = 0;
    gGlobal[0] = 0;
    gSecureBoot = false;
    gAnswered = false;
    if ((c = wm_conn(&gBridge)) && wm_done(&gBridge, eb_install_disks(c, &live, AddDiskLine, NULL)) == EB_OK)
        gAnswered = true;
    gLive = live != 0;
    /* the stick EncoreOS runs from is never a destination */
    for (i = 0; i < gDiskCount; i++)
        if (gDisks[i].bootMedia) gDisks[i].nopt = 0;
    gSelected = -1;
    for (i = 0; i < gDiskCount && gSelected < 0; i++)
        if (gDisks[i].nopt) gSelected = i;
    if (gSelected < 0 && gDiskCount) gSelected = 0;
    gMode = gSelected >= 0 && gDisks[gSelected].nopt ? 0 : -1;
    InitCursor();
}

static void AddPlanLine(void *user, const char *item)
{
    static char line[600];
    char *f[4];
    short n;
    (void)user;
    strncpy(line, item, sizeof line - 1);
    line[sizeof line - 1] = 0;
    n = Split(line, f, 4);
    if (!strcmp(f[0], "summary") && n >= 2) Mac(f[1], gSummary, sizeof gSummary);
    else if (!strcmp(f[0], "failed") && n >= 2) Mac(f[1], gFailed, sizeof gFailed);
    else if ((!strcmp(f[0], "deleting") || !strcmp(f[0], "deleting-system")) && n >= 2 && gDeletingCount < 4)
        Mac(f[1], gDeleting[gDeletingCount++], sizeof gDeleting[0]);
}

/* Setup's plan for the chosen disk and option; false with gFailed set */
static Boolean MakePlan(void)
{
    eb_conn *c;
    const Disk *d = &gDisks[gSelected];
    short size = gSize ? GetControlValue(gSize) : 1;
    int r;
    gSummary[0] = gFailed[0] = 0;
    gDeletingCount = 0;
    if (size < 1 || size > (short)(sizeof kSizes / sizeof kSizes[0])) size = 1;
    SetCursor(*GetCursor(watchCursor));
    c = wm_conn(&gBridge);
    r = c ? wm_done(&gBridge, eb_install_plan(c, d->path, d->optMode[gMode], d->serial, d->size,
                                               (uint32_t)kSizes[size - 1], "", AddPlanLine, NULL))
          : EB_ERR_TRANSPORT;
    InitCursor();
    if (r != EB_OK && !gFailed[0])
        strcpy(gFailed, r == EB_ERR_HOST && !strcmp(c->error, "installed")
               ? "EncoreOS is already installed on this computer."
               : "EncoreOS could not reach the PC side to plan the installation.");
    if (!gFailed[0] && !gSummary[0]) strcpy(gFailed, "The plan for this disk could not be made.");
    return gFailed[0] == 0;
}

/* --- drawing --------------------------------------------------------------- */

static void SetButtonTitle(ControlHandle c, const char *s)
{
    Str255 p;
    size_t n = strlen(s);
    p[0] = (unsigned char)n;
    memcpy(p + 1, s, n);
    SetControlTitle(c, p);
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

static void DiskDetail(const Disk *d, char *out, size_t cap)
{
    const char *what = d->bootMedia ? "EncoreOS is running from this disk"
                     : d->systems[0] ? d->systems : d->contents[0] ? d->contents : "Empty";
    snprintf(out, cap, "%s%s; %s", d->size_text, d->removable ? ", removable" : "", what);
}

static void DrawDisks(void)
{
    RGBColor white = { 0xFFFF, 0xFFFF, 0xFFFF }, hilite = { 0xCCCC, 0xCCCC, 0xFFFF },
             grey = { 0x7777, 0x7777, 0x7777 }, black = { 0, 0, 0 };
    Rect frame = gList, row;
    short i;
    char detail[160];

    InsetRect(&frame, -1, -1);
    DrawThemeListBoxFrame(&frame, kThemeStateActive);
    RGBForeColor(&white);
    PaintRect(&gList);
    if (gSelected >= 0) {   /* keep the selection in view */
        if (gSelected < gTop) gTop = gSelected;
        if (gSelected >= gTop + kListRows) gTop = (short)(gSelected - kListRows + 1);
    }
    ClipRect(&gList);
    for (i = gTop; i < gDiskCount; i++) {
        const Disk *d = &gDisks[i];
        SetRect(&row, gList.left, gList.top + (i - gTop) * kRowHeight, gList.right,
                gList.top + (i - gTop + 1) * kRowHeight);
        if (row.top >= gList.bottom) break;
        if (i == gSelected) {
            RGBForeColor(&hilite);
            PaintRect(&row);
        }
        DrawDiskIcon(row.left + 8, row.top + 4, d->nopt == 0);
        RGBForeColor(d->nopt ? &black : &grey);
        TextFont(0);    /* system font */
        TextSize(12);
        MoveTo(row.left + 50, row.top + 17);
        sa_draw(d->name);
        TextFont(1);
        TextSize(10);
        MoveTo(row.left + 50, row.top + 32);
        DiskDetail(d, detail, sizeof detail);
        sa_draw(detail);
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
    TextFont(0);
    TextSize(12);
    TextFace(bold);
    MoveTo(gContent.left, gContent.top + 12);
    sa_draw(kPaneTitles[gPane]);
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
    case kDestination: {
        body.bottom = body.top + 32;
        DrawPaneText("Select where to install EncoreOS. Disks with another operating system are "
                     "kept; only their free space can be used.", &body);
        DrawDisks();
        if (gSelected >= 0) {
            const Disk *d = &gDisks[gSelected];
            body.top = gList.bottom + 12 + (d->nopt ? d->nopt * 20 + 4 : 0);
            body.bottom = gContent.bottom;
            TextFont(1); TextSize(10);
            if (d->bootMedia)
            {
                static const char kRunning[] = "EncoreOS is running from this disk.";
                TETextBox((Ptr)kRunning, (long)strlen(kRunning), &body, teFlushDefault);
            }
            else if (d->note[0])
                TETextBox((Ptr)d->note, (long)strlen(d->note), &body, teFlushDefault);
        }
        if (gGlobal[0]) {
            body.top = gContent.bottom - 26;
            body.bottom = gContent.bottom;
            TextFont(1); TextSize(10);
            TETextBox((Ptr)gGlobal, (long)strlen(gGlobal), &body, teFlushDefault);
        }
        break;
    }
    case kReady: {
        short i, y;
        char line[160];
        body.bottom = body.top + 48;
        DrawPaneText(gSummary, &body);
        y = body.bottom + 6;
        for (i = 0; i < gDeletingCount; i++) {
            if (!i) {
                MoveTo(gContent.left, y + 10);
                TextFace(bold);
                sa_draw("Everything on these will be lost:");
                TextFace(0);
                y += 16;
            }
            snprintf(line, sizeof line, "\xA5 %s", gDeleting[i]);
            MoveTo(gContent.left + 12, y + 10);
            sa_draw(line);
            y += 16;
        }
        TextFont(0); TextSize(12);
        MoveTo(gContent.left, gContent.top + 186);
        sa_draw("Mac OS disk size:");
        body.top = gContent.top + 210;
        body.bottom = gContent.bottom;
        DrawPaneText("When you click Restart, Mac OS shuts down and EncoreOS is installed, with "
                     "the Mac OS you are using now. Then Mac OS starts again from this computer's "
                     "disk. Save your work in other programs first.", &body);
        break;
    }
    case kUnavailable:
        DrawPaneText(gFailed, &body);
        break;
    default:
        break;
    }
    DrawControls(gWin);
}

static void ShowRadios(void)
{
    short i;
    const Disk *d = gPane == kDestination && gSelected >= 0 ? &gDisks[gSelected] : NULL;
    for (i = 0; i < kMaxOpts; i++) {
        if (d && i < d->nopt) {
            Str255 t;
            size_t n = strlen(d->optText[i]);
            if (n > 250) n = 250;
            t[0] = (unsigned char)n;
            memcpy(t + 1, d->optText[i], n);
            SetControlTitle(gRadio[i], t);
            SetControlValue(gRadio[i], i == gMode);
            ShowControl(gRadio[i]);
        } else
            HideControl(gRadio[i]);
    }
}

static void ShowPane(enum Pane p)
{
    gPane = p;
    if (p == kWelcome || p == kUnavailable) HideControl(gBack); else ShowControl(gBack);
    if (p == kReady) ShowControl(gSize); else HideControl(gSize);
    ShowRadios();
    SetButtonTitle(gContinue, p == kDestination ? "Select" : p == kReady ? "Restart"
                              : p == kUnavailable ? "Quit" : "Continue");
    HiliteControl(gContinue, p == kDestination && (gSelected < 0 || gMode < 0) ? 255 : 0);
    SetPort(gWin);
    InvalRect(&gWin->portRect);
}

static void Unavailable(const char *why)
{
    snprintf(gFailed, sizeof gFailed, "%s", why);
    ShowPane(kUnavailable);
}

/* --- alerts ---------------------------------------------------------------- */

static Boolean Ask(AlertType type, ConstStr255Param msg, ConstStr255Param more,
                   ConstStr255Param ok, ConstStr255Param cancel, Boolean cancelDefault)
{
    AlertStdAlertParamRec p;
    SInt16 item = 0;
    memset(&p, 0, sizeof p);
    p.movable = true;
    p.defaultText = (ConstStringPtr)ok;
    p.cancelText = (ConstStringPtr)cancel;
    p.defaultButton = cancelDefault ? kAlertStdAlertCancelButton : kAlertStdAlertOKButton;
    p.cancelButton = cancelDefault ? kAlertStdAlertOKButton : kAlertStdAlertCancelButton;
    p.position = kWindowDefaultPosition;
    StandardAlert(type, msg, more, &p, &item);
    return item == kAlertStdAlertOKButton;
}

static void CToP(const char *c, Str255 p)
{
    size_t n = strlen(c);
    if (n > 255) n = 255;
    p[0] = (unsigned char)n;
    memcpy(p + 1, c, n);
}

static void Note(const char *msg)
{
    Str255 m;
    CToP(msg, m);
    Ask(kAlertCautionAlert, m, NULL, "\pOK", NULL, false);
}

/* --- actions --------------------------------------------------------------- */

static void RestartToInstall(void)
{
    AppleEvent ev, reply;
    AEAddressDesc finder;
    OSType sig = 'MACS';
    eb_conn *c = wm_conn(&gBridge);
    int r = c ? wm_done(&gBridge, eb_install_schedule(c)) : EB_ERR_TRANSPORT;
    if (r != EB_OK) {
        Note("EncoreOS could not be set to install. Choose the destination again.");
        ShowPane(kDestination);
        return;
    }
    gScheduled = true;
    /* the Finder restarts as the Special menu does: programs are asked to
       quit (and to save their documents) first */
    if (AECreateDesc(typeApplSignature, &sig, sizeof sig, &finder) == noErr) {
        if (AECreateAppleEvent('FNDR', 'rest', &finder, kAutoGenerateReturnID,
                               kAnyTransactionID, &ev) == noErr) {
            AESend(&ev, &reply, kAENoReply, kAENormalPriority, kAEDefaultTimeout, NULL, NULL);
            AEDisposeDesc(&ev);
        }
        AEDisposeDesc(&finder);
    }
    gQuit = true;
}

static void Continue(void)
{
    switch (gPane) {
    case kWelcome:
        ShowPane(kInfo);
        break;
    case kInfo:
        LoadDisks();
        if (!gAnswered) { Unavailable("EncoreOS could not reach the PC side to list the disks. Restart and try again."); break; }
        if (!gLive) { Unavailable("EncoreOS is already installed on this computer. To install it on another disk, start the computer from the EncoreOS stick."); break; }
        if (!gDiskCount) { Unavailable("No disk was found to install EncoreOS on. Connect the disk, then open Install EncoreOS again."); break; }
        if (gSecureBoot)
            Note("Secure Boot is on in this computer's firmware settings. EncoreOS may not start after "
                 "installing until it is turned off there.");
        ShowPane(kDestination);
        break;
    case kDestination: {
        if (gSelected < 0 || gMode < 0) break;
        if (!Ask(kAlertNoteAlert,
                 "\pTo continue installing EncoreOS, you must agree to the terms of the software license agreement.",
                 kLicenseText, "\pAgree", "\pDisagree", false))
            break;
        if (!MakePlan()) { Note(gFailed); LoadDisks(); ShowPane(kDestination); break; }
        ShowPane(kReady);
        break;
    }
    case kReady: {
        const Disk *d = &gDisks[gSelected];
        if (!strcmp(d->optMode[gMode], "erase")) {
            char msg[200];
            Str255 m;
            snprintf(msg, sizeof msg, "Erase \xD2%s\xD3? All files on it will be lost.", d->name);
            CToP(msg, m);
            if (!Ask(kAlertCautionAlert, m, "\pThis cannot be undone.", "\pErase", "\pCancel", true))
                break;
        }
        RestartToInstall();
        break;
    }
    case kUnavailable:
        gQuit = true;
        break;
    default:
        break;
    }
}

static void GoBack(void)
{
    switch (gPane) {
    case kInfo: ShowPane(kWelcome); break;
    case kDestination: ShowPane(kInfo); break;
    case kReady: ShowPane(kDestination); break;
    default: break;
    }
}

static void Select(short row)
{
    if (row < 0 || row >= gDiskCount) return;
    gSelected = row;
    gMode = gDisks[row].nopt ? 0 : -1;
    ShowPane(kDestination);
}

static void ClickList(Point where)
{
    if (!PtInRect(where, &gList)) return;
    Select((short)((where.v - gList.top) / kRowHeight + gTop));
}

static void SetupWindow(void)
{
    Rect r, b;
    short w = 560, h = 420, i;
    Rect screen = qd.screenBits.bounds;
    MenuHandle sizes;

    SetRect(&r, 0, 0, w, h);
    OffsetRect(&r, (screen.right - w) / 2, (screen.bottom - h) / 2 + 10);
    gWin = NewCWindow(NULL, &r, "\pInstall EncoreOS", true, kWindowMovableModalDialogProc,
                      (WindowPtr)-1, false, 0);
    SetPort(gWin);
    SetThemeWindowBackground(gWin, kThemeBrushDialogBackgroundActive, false);
    SetRect(&gContent, 24, 16, w - 24, h - 60);
    SetRect(&gList, gContent.left + 2, gContent.top + 74, gContent.right - 2,
            gContent.top + 74 + kListRows * kRowHeight);

    SetRect(&b, w - 24 - 90, h - 40, w - 24, h - 20);
    gContinue = NewControl(gWin, &b, "\pContinue", true, 0, 0, 1, kProcPushButton, 0);
    {
        Boolean yes = true;    /* the default-button ring, as on every Mac dialog */
        SetControlData(gContinue, kControlEntireControl, kControlPushButtonDefaultTag,
                       sizeof yes, &yes);
    }
    OffsetRect(&b, -102, 0);
    gBack = NewControl(gWin, &b, "\pGo Back", false, 0, 0, 1, kProcPushButton, 0);
    for (i = 0; i < kMaxOpts; i++) {
        SetRect(&b, gContent.left + 4, gList.bottom + 10 + i * 20, gContent.right, gList.bottom + 28 + i * 20);
        gRadio[i] = NewControl(gWin, &b, "\p", false, 0, 0, 1, kProcRadio, i);
    }
    sizes = NewMenu(kSizeMenu, "\pSize");
    AppendMenu(sizes, "\pAs large as the space allows;16 GB;32 GB;64 GB;128 GB");
    InsertMenu(sizes, -1);
    SetRect(&b, gContent.left + 130, gContent.top + 172, gContent.left + 360, gContent.top + 192);
    gSize = NewControl(gWin, &b, "\p", false, 0, kSizeMenu, 0, kProcPopup + kPopupFixedWidth, 0);
    SetControlMaximum(gSize, 5);
    SetControlValue(gSize, 1);
}

int main(void)
{
    EventRecord ev;

    sa_start("\pAbout Install EncoreOS\311");
    SetupWindow();
    ShowPane(kWelcome);

    while (!gQuit) {
        if (!WaitNextEvent(everyEvent, &ev, 30, NULL)) continue;
        switch (ev.what) {
        case updateEvt:
            BeginUpdate((WindowPtr)ev.message);
            DrawPane();
            EndUpdate((WindowPtr)ev.message);
            break;
        case kHighLevelEvent:
            AEProcessAppleEvent(&ev);
            break;
        case mouseDown: {
            WindowPtr w;
            short part = FindWindow(ev.where, &w);
            if (part == inMenuBar) {
                if (sa_menu(MenuSelect(ev.where), gWin))
                    Note("Install EncoreOS puts EncoreOS and the Mac OS you are using on this computer.");
            } else if (part == inDrag) DragWindow(w, ev.where, &qd.screenBits.bounds);
            else if (part == inContent && w == gWin) {
                ControlHandle c;
                Point p = ev.where;
                short i;
                SetPort(gWin);
                GlobalToLocal(&p);
                if (FindControl(p, gWin, &c)) {
                    short hit = TrackControl(c, p, (ControlActionUPP)-1);
                    if (!hit) break;
                    if (c == gContinue) Continue();
                    else if (c == gBack) GoBack();
                    else if (c == gSize) {
                        /* another size: Setup plans it again */
                        if (!MakePlan()) { Note(gFailed); ShowPane(kDestination); }
                        else InvalRect(&gWin->portRect);
                    } else
                        for (i = 0; i < kMaxOpts; i++)
                            if (c == gRadio[i]) { gMode = i; ShowPane(kDestination); }
                } else if (gPane == kDestination) ClickList(p);
            }
            break;
        }
        case keyDown: {
            char ch = ev.message & charCodeMask;
            if (ev.modifiers & cmdKey) {
                if (ch == '.') GoBack();
                else sa_menu(MenuKey(ch), gWin);
            } else if (ch == '\r' || ch == 3) {
                if ((**gContinue).contrlHilite != 255) Continue();
            } else if (ch == 27) {
                GoBack();
            } else if (gPane == kDestination && gDiskCount && (ch == 30 || ch == 31)) {
                Select((short)((gSelected + (ch == 31 ? 1 : gDiskCount - 1)) % gDiskCount));
            }
            break;
        }
        default:
            break;
        }
    }
    /* nothing stays planned when the person quits before Restart */
    if (!gScheduled) {
        eb_conn *c = wm_conn(&gBridge);
        if (c) wm_done(&gBridge, eb_install_cancel(c));
    }
    return 0;
}
