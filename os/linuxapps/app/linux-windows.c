/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Linux Windows: Linux apps' windows as Mac OS 9 windows.
 *
 * Stage 1 of docs/design/seamless-linux-apps.md. Every window of a Linux
 * app (encore-ws, host/windowserver) gets a real Mac window: Apple's own
 * Platinum frame, title, close box, zoom box, dragging, resizing,
 * layering and activation, all done by Mac OS. The content area is
 * painted in one reserved colour, the key; macrt draws the Linux pixels
 * under the Mac screen at the monitor's resolution and lets them through
 * wherever the key shows (macrt/patches, ui/sdl2-ws.c). So whatever Mac OS
 * puts over the window - menus, other windows, the Control Strip, alerts,
 * drag outlines - covers it exactly.
 *
 * This program: polls the window server's events over the Encore Bridge
 * (linux.poll), makes, titles, sizes and disposes the Mac windows, and
 * sends back where each content area is (place), size changes the user
 * makes (configure), focus, the close box, and mouse and keyboard input
 * in the active window (linux.send). Later stages give each Linux app its
 * own Mac process, menus and icon; for now all Linux windows belong to
 * this one application.
 */
#include <Multiverse.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <stdarg.h>
#include <stddef.h>

#include "../../installer/appearance_compat.h"
#include "../../wifi/core/wifimac.h"

/* Toolbox constants Multiversal lacks (Inside Macintosh: Macintosh
 * Toolbox Essentials, Window and Event Managers) */
#ifndef zoomDocProc
#define zoomDocProc 8
#endif
#ifndef controlKey
#define controlKey 0x1000
#endif
#ifndef suspendResumeMessage
#define suspendResumeMessage 1
#endif
/* Appearance Manager 1.1 theme cursors (AppearanceLib, Mac OS 8.5),
   missing from Multiversal */
pascal OSStatus SetThemeCursor(UInt32 inCursor);
enum {
    kThemeArrowCursor = 0, kThemeCopyArrowCursor = 1, kThemeAliasArrowCursor = 2,
    kThemeContextualMenuArrowCursor = 3, kThemeIBeamCursor = 4, kThemeCrossCursor = 5,
    kThemePlusCursor = 6, kThemeWatchCursor = 7, kThemeClosedHandCursor = 8,
    kThemeOpenHandCursor = 9, kThemePointingHandCursor = 10,
    kThemeResizeLeftRightCursor = 17
};
/* Process Manager (InterfaceLib), missing from Multiversal */
pascal OSErr GetFrontProcess(ProcessSerialNumber *psn);
#ifndef resumeFlag
#define resumeFlag 1
#endif
#include "../core/lacore.h"
#include "getapps.h"
#include "../../wifi/core/greydialog.h"
#include "appmenus.h"

/* StandardAlert, with the windows behind it kept painted */
static void ShowAlert(AlertType type, ConstStringPtr error, ConstStringPtr more, AlertStdAlertParamRec *p, short *hit);
/* Gestalt Manager, InterfaceLib; not in Multiversal */
pascal OSErr SetGestaltValue(OSType selector, long value);

#define kMaxWins     64
/* room for a Bridge message carrying the whole clipboard (64 KB of
   UTF-8, linux.clip_get / clip_set) */
#define kBufSize     (72L * 1024)
#define kClipMax     65536
#define kOutMax      32
#define kAppleMenu   128
#define kFileMenu    129
#define kAppsMenu    130
#define kEditMenu    131
/* File menu items */
enum { kFileNew = 1, kFileOpen, kFileSep1, kFileClose, kFileSave, kFileSaveAs, kFileSep2, kFilePrint,
       kFileSep3, kFileGetApps, kFileSep4, kFileQuit };
#define kMaxApps     60
#define kBTN_LEFT    272
#define kBTN_RIGHT   273

typedef struct {
    Boolean used;
    unsigned id;
    WindowPtr w;
    Boolean popup;
    unsigned parent;
    short px, py;          /* popup: offset in the parent's content */
    short cw, ch;          /* the Linux size, points */
    Boolean shown;
    Boolean dialog;        /* a toplevel's dialog: a movable modal window */
    char app[64];          /* the app's own name for itself (Wayland app_id, X11 class) */
    Point placed;          /* content origin last sent */
} Win;

static wm_bridge gBridge;
static uint8_t gBuf[kBufSize];
static Win gWins[kMaxWins];
static Boolean gQuit, gUp, gInFront = true;
static char gOut[kOutMax][96];
static int gOutN;
static unsigned gMods;
static unsigned gPointerWin;
static int gShape = kThemeArrowCursor;   /* the app's cursor; -1 hidden */
static int gShown = kThemeArrowCursor;   /* what is on screen */

/* Pointers beside the Appearance Manager's: Linux ones Mac OS has none for
 * (our own drawings, kOwnPointer and up), and the app's own picture. */
enum { kOwnPointer = 100, kPictureA = 200, kPictureB = 201 };
static la_pointer gPointer;
static CCrsrHandle gPicture;
static short gStagger;
static MenuHandle gApps, gFile, gEdit;
static char gAppIds[kMaxApps][96];
static int gAppCount;
/* the clipboard (see Clipboard below) */
static unsigned long gClipWanted, gClipHave;
static Boolean gClipPicture;             /* what is wanted is a picture */
static short gScrapSeen = -1;
static Boolean gGiveClip;
static Boolean gLoadApps;
static char gLink[1024];   /* a link clicked in a Linux app, to open after the poll */
static char gDocument[1024];    /* a document for its Mac program, likewise: "TYPE PATH" */
/* files Linux apps threw away, for the Finder (host/encored/src/trash.rs
   hands over so many at a time) */
enum { kTrash = 8 };
static char gTrash[kTrash][1024];
static short gTrashed;
/* folders that changed without the Finder, likewise; more than these come with the next poll */
enum { kChanged = 8 };
static char gChanged[kChanged][1024];
static short gChangedCount;
static char gAlert[320];   /* a launch failure to report after the poll */
static char gCrash[320];   /* a crash, likewise */
/* sudo in the Terminal: questions to ask after the poll (AskRoot) */
enum { kAsks = 4 };
static struct { unsigned long id, when; char command[256]; Boolean told; } gAsk[kAsks];
static short gAsked;

/* Open and Save in Linux apps: questions to answer after the poll (Choose) */
enum { kChooses = 8 };
static unsigned long gChoose[kChooses];
static short gChooses;
static unsigned long gGiveAt; /* not before this tick */
static short gGiveTries;
static char gClipU[kClipMax + 1], gClipM[kClipMax + 1];
static unsigned char gRuns[LA_RUNS_MAX * LA_RUN];   /* how that text is styled */
static char gRunFonts[4096];                        /* and its fonts, a line each */

/* --- notifications ------------------------------------------------------------ */

/* A Linux app's notification (notifyd.py in its D-Bus session, through
   encored) as Mac OS shows an application's: a Notification Manager alert
   with the app's name and the message, the Application menu marked until
   it is seen. Silent: Linux apps notify often. The records stay ours
   until the Notification Manager is done with them (nmResp -1 removes
   each once shown), so a few are kept in turn. */
enum { kNotes = 6 };
static NMRec gNote[kNotes];
static Str255 gNoteText[kNotes];
static short gNoteNext;

static void Notify(const char *fields)
{
    char mac[256];
    NMRec *n = &gNote[gNoteNext];
    size_t len = la_notice(fields, mac, sizeof mac);
    if (!len) return;
    if (n->qType == 8) NMRemove(n);        /* nmType: the oldest, if still waiting */
    memset(n, 0, sizeof *n);
    gNoteText[gNoteNext][0] = (unsigned char)len;
    memcpy(gNoteText[gNoteNext] + 1, mac, len);
    n->qType = 8;                          /* nmType */
    n->nmMark = 1;
    n->nmIcon = NULL;
    n->nmSound = NULL;
    n->nmStr = gNoteText[gNoteNext];
    n->nmResp = (ProcPtr)-1;
    if (NMInstall(n) != noErr) n->qType = 0;
    gNoteNext = (short)((gNoteNext + 1) % kNotes);
}

/* One with buttons: APP TAB SUMMARY TAB BODY TAB TAG TAB BUTTON [TAB BUTTON];
   a BUTTON that begins with > is for a reply, typed in a dialog.
   Kept until the person is here to answer; told: Mac OS has said so. */
enum { kQuestions = 4 };
static struct { char text[1000]; Boolean told; } gQuestions[kQuestions];
static short gQuestionCount;

static char *Field3(char *line, short n)
{
    while (n-- && line) if ((line = strchr(line, '\t')) != NULL) line++;
    return line;
}

static void NewNotice(const char *fields)
{
    char *tag;
    if (gQuestionCount == kQuestions) {         /* the oldest counts as closed unseen */
        gQuestionCount--;
        memmove(gQuestions, gQuestions + 1, gQuestionCount * sizeof gQuestions[0]);
    }
    snprintf(gQuestions[gQuestionCount].text, sizeof gQuestions[0].text, "%s", fields);
    gQuestions[gQuestionCount].told = false;
    tag = Field3(gQuestions[gQuestionCount].text, 3);
    if (!tag || !strchr(tag, '\t')) Notify(fields);
    else gQuestionCount++;
}

static void Button3(unsigned char *out, const char *utf8)
{
    if (*utf8 == '>') utf8++;
    char mac[64];
    wc_utf8_to_mac(utf8, mac, sizeof mac);
    wm_pstr(out, mac);
}

static pascal Boolean ReplyFilter(DialogPtr d, EventRecord *e, short *item)
{
    char ch = (char)(e->message & charCodeMask);
    PaintUnder(e);
    if (e->what != keyDown) return false;
    if (ch == 0x0D || ch == 0x03) *item = 1;
    else if (ch == 0x1B || (ch == '.' && (e->modifiers & cmdKey))) *item = 2;
    else if (e->modifiers & cmdKey) {
        if (ch == 'x') DialogCut(d);
        else if (ch == 'c') DialogCopy(d);
        else if (ch == 'v') DialogPaste(d);
        *item = 4;
    } else return false;
    return true;
}

/* The person's words to answer the message above with; false: not sent. */
static Boolean AskReply(ConstStringPtr from, ConstStringPtr message, const unsigned char *button, char *utf8, size_t cap)
{
    static ModalFilterUPP filter;
    Handle items = NewHandle(2), h;
    DialogPtr d;
    Rect r, sc = (*GetMainDevice())->gdRect;
    Str255 s;
    char name[64];
    short hit, kind;
    if (!filter) filter = NewModalFilterUPP(ReplyFilter);
    utf8[0] = 0;
    if (!items) return false;
    *(short *)*items = -1;
    BlockMoveData(button + 1, name, button[0] < 63 ? button[0] : 63);
    name[button[0] < 63 ? button[0] : 63] = 0;
    DlgAddItem(items, 150, 302, 170, 382, 4, name);
    DlgAddItem(items, 150, 210, 170, 290, 4, "Cancel");
    DlgAddItem(items, 13, 16, 77, 382, 8 | 128, "");
    DlgAddItem(items, 90, 19, 138, 379, 16, "");
    SetRect(&r, 0, 0, 398, 182);
    OffsetRect(&r, (short)((sc.right - 398) / 2), (short)((sc.bottom - 182) / 3));
    d = GreyDialog(&r, from, items);
    if (!d) return false;
    GetDialogItem(d, 3, &kind, &h, &r);
    SetDialogItemText(h, message);
    SetDialogDefaultItem(d, 1);
    SelectDialogItemText(d, 4, 0, 32767);
    ShowWindow(d);
    do ModalDialog(filter, &hit); while (hit != 1 && hit != 2);
    GetDialogItem(d, 4, &kind, &h, &r);
    GetDialogItemText(h, s);
    DisposeDialog(d);
    if (hit == 1) wc_mac_to_utf8((char *)s + 1, s[0], utf8, cap);
    return utf8[0] != 0;
}

static void AskNotice(void)
{
    static char line[1000], reply[800];
    static Str255 a, b;
    Str255 one, two;
    char mac[256], tag[48];
    char *f[6];
    short i, hit = 0;
    eb_conn *c;
    uint32_t choice;
    AlertStdAlertParamRec p;
    if (!gQuestionCount) return;
    if (!gInFront) {
        for (i = 0; i < gQuestionCount; i++) {
            if (gQuestions[i].told) continue;
            gQuestions[i].told = true;
            /* as any other, and where to answer it */
            snprintf(line, sizeof line, "%s", gQuestions[i].text);
            f[3] = Field3(line, 3);
            f[3][-1] = 0;
            {
                size_t n = strlen(line);
                snprintf(line + n, sizeof line - n, " (To answer, choose Linux Windows from the Application menu.)");
            }
            Notify(line);
        }
        return;
    }
    snprintf(line, sizeof line, "%s", gQuestions[0].text);
    gQuestionCount--;
    memmove(gQuestions, gQuestions + 1, gQuestionCount * sizeof gQuestions[0]);
    for (i = 0; i < 6; i++) f[i] = Field3(line, i);
    for (i = 1; i < 6; i++) if (f[i]) f[i][-1] = 0;
    snprintf(tag, sizeof tag, "%s", f[3]);
    wc_utf8_to_mac(f[1][0] ? f[1] : f[0], mac, sizeof mac);
    wm_pstr(a, mac);
    wc_utf8_to_mac(f[2], mac, sizeof mac);
    wm_pstr(b, mac);
    Button3(one, f[4]);
    if (f[5]) Button3(two, f[5]);
    memset(&p, 0, sizeof p);
    p.movable = true;
    p.defaultText = "\pClose";                  /* Return does nothing but close */
    p.cancelText = one;
    p.otherText = f[5] ? two : NULL;
    p.defaultButton = kAlertStdAlertOKButton;
    p.cancelButton = 0;
    ShowAlert(kAlertNoteAlert, a, b, &p, &hit);
    choice = hit == kAlertStdAlertCancelButton ? 1 : hit == 3 /* kAlertStdAlertOtherButton */ ? 2 : 0;
    reply[0] = 0;
    if (choice && f[3 + choice][0] == '>' && !AskReply(a, b, choice == 1 ? one : two, reply, sizeof reply)) choice = 0;
    if ((c = wm_conn(&gBridge))) wm_done(&gBridge, eb_linux_notified(c, tag, choice, reply));
}

/* --- Finder icons for Linux apps --------------------------------------------- */

/* Each installed Linux app gets an application icon in "Applications
   (Linux)" on the startup disk: a small program (os/linuxapps/stub, kept
   here as 'STUB' 128) with the app's name, its classic icon as a custom
   icon ('icns' -16455 from encored icons.for_app) and its desktop ID in
   'STR ' 128. Opened, it sends Linux Windows 'EnLW'/'lnch' with the ID
   (LaunchEvent), so the app starts from a double-click, an alias, the
   Apple menu or Startup Items. One is written per pass of the event loop
   (converting an icon can take a moment); existing ones are left as the
   person arranged them. */
#define kStubFolder "\pApplications (Linux)"
static short gStubNext = -1, gOwnRes;
static Boolean gAppsKnown;   /* the last app list came from the PC */
static uint8_t gIcns[32768];

static OSErr StubFolder(short *vRef, long *dirID)
{
    long sysDir;
    CInfoPBRec pb;
    Str255 name;
    OSErr e = FindFolder(kOnSystemDisk, kSystemFolderType, false, vRef, &sysDir);
    if (e) return e;
    memcpy(name, kStubFolder, kStubFolder[0] + 1);
    memset(&pb, 0, sizeof pb);
    pb.dirInfo.ioNamePtr = name;
    pb.dirInfo.ioVRefNum = *vRef;
    pb.dirInfo.ioDrDirID = 2;             /* the disk's top level */
    if (PBGetCatInfoSync(&pb) == noErr) {
        *dirID = pb.dirInfo.ioDrDirID;
        return (pb.dirInfo.ioFlAttrib & 0x10) ? noErr : dupFNErr;
    }
    {
        FSSpec f;
        FSMakeFSSpec(*vRef, 2, name, &f);
        return FSpDirCreate(&f, smSystemScript, dirID);
    }
}

static Handle OwnResource(ResType t, short id)
{
    short cur = CurResFile();
    Handle h, copy = NULL;
    UseResFile(gOwnRes);
    h = Get1Resource(t, id);
    UseResFile(cur);
    if (h) {
        copy = h;
        if (HandToHand(&copy) != noErr) copy = NULL;
    }
    return copy;
}

static void AddCopy(Handle h, ResType t, short id, const char *name)
{
    Str255 n;
    if (!h) return;
    wm_pstr(n, name);
    AddResource(h, t, id, n);
}

/* The desktop ID an app's icon carries: is it this one? */
static Boolean IsStubFor(FSSpec *spec, const char *id)
{
    Handle h;
    Boolean yes = false;
    short res = FSpOpenResFile(spec, fsRdPerm);
    if (res == -1) return false;
    if ((h = Get1Resource('STR ', 128)) && **(unsigned char **)h == strlen(id) &&
        !memcmp(*h + 1, id, strlen(id)))
        yes = true;
    CloseResFile(res);
    UseResFile(gOwnRes);
    return yes;
}

/* The icon for a desktop ID, whatever the person renamed it to: in
   "Applications (Linux)", or wherever it was moved on the startup disk,
   which the Desktop database knows (every program with the creator
   'EnLA'). */
static Boolean FindStub(short vRef, long dir, const char *id, FSSpec *out)
{
    CInfoPBRec pb;
    DTPBRec dt;
    Str63 name;
    short idx;
    for (idx = 1; ; idx++) {
        memset(&pb, 0, sizeof pb);
        name[0] = 0;
        pb.hFileInfo.ioNamePtr = name;
        pb.hFileInfo.ioVRefNum = vRef;
        pb.hFileInfo.ioDirID = dir;
        pb.hFileInfo.ioFDirIndex = idx;
        if (PBGetCatInfoSync(&pb) != noErr) break;
        if ((pb.hFileInfo.ioFlAttrib & 0x10) || pb.hFileInfo.ioFlFndrInfo.fdCreator != 'EnLA' ||
            FSMakeFSSpec(vRef, dir, name, out) != noErr)
            continue;
        if (IsStubFor(out, id)) return true;
    }
    memset(&dt, 0, sizeof dt);
    dt.ioVRefNum = vRef;
    if (PBDTGetPath(&dt) != noErr) return false;
    for (idx = 1; idx < 500; idx++) {
        FInfo fi;
        name[0] = 0;
        dt.ioNamePtr = name;
        dt.ioIndex = idx;
        dt.ioFileCreator = 'EnLA';
        if (PBDTGetAPPLSync(&dt) != noErr) break;
        if (dt.ioAPPLParID == dir || FSMakeFSSpec(vRef, dt.ioAPPLParID, name, out) != noErr ||
            FSpGetFInfo(out, &fi) != noErr || fi.fdCreator != 'EnLA')
            continue;                           /* seen above, or no longer there */
        if (IsStubFor(out, id)) return true;
    }
    return false;
}

/* How icons look now ("classic-linux-icons", "linux-badge") and what they
   are made of (kStubMake): kept in each app's 'STR ' 129, so that a change
   is found whenever it was made. */
#define kStubMake '4'
static char gLook[4];

static void LookSetting(void *user, const char *key, const char *value)
{
    (void)user;
    if (!strcmp(key, "classic-linux-icons")) gLook[0] = value[0];
    if (!strcmp(key, "linux-badge")) gLook[1] = value[0];
}

static void ReadLook(void)
{
    eb_conn *c = wm_conn(&gBridge);
    strcpy(gLook, "11");
    gLook[2] = kStubMake;
    if (!c || wm_done(&gBridge, eb_prefs_get(c, LookSetting, NULL)) != EB_OK) gLook[0] = 0;  /* leave them */
}

/* What Get Info says under the name and as the version ('vers' 2 and 1):
   the Finder's own Kind is "application program" for every program. */
static void PutInfo(void)
{
    static const char *const kText[2] = { "Runs in Linux on this PC", "Linux application" };
    short id;
    for (id = 1; id <= 2; id++) {
        const char *t = kText[id - 1];
        long n = (long)strlen(t);
        Handle h = Get1Resource('vers', id);
        if (h || !(h = NewHandleClear(6 + 1 + 1 + n))) continue;
        (*h)[0] = 1;                    /* 1.0, released, US */
        (*h)[2] = (char)0x80;
        (*h)[7] = (char)n;              /* no short text; the long one */
        memcpy(*h + 8, t, (size_t)n);
        AddResource(h, 'vers', id, "\p");
    }
}

static void PutBytes(const void *p, long n, ResType t, short id)
{
    Handle h = Get1Resource(t, id);
    if (h) { RemoveResource(h); DisposeHandle(h); }
    if (PtrToHand((Ptr)p, &h, n) != noErr) return;
    AddResource(h, t, id, "\p");
}

/* The bundle: every kind of document may be dropped on the icon ('****').
   And its memory: the copy of our own 'SIZE' asks for ours. */
static void PutBundle(size_t len)
{
    size_t at, size;
    static const unsigned char sig[] = { 0 };
    static const unsigned char appl[] = { 'A', 'P', 'P', 'L', 0, 0, 0 };
    static const unsigned char any[] = { '*', '*', '*', '*', 0, 0, 0 };
    static const unsigned char bndl[] = {
        'E', 'n', 'L', 'A', 0, 0, 0, 1,                 /* signature, two types of resources */
        'I', 'C', 'N', '#', 0, 0, 0, 0, 0, 128,         /* the Finder wants an icon in it */
        'F', 'R', 'E', 'F', 0, 1, 0, 0, 0, 128, 0, 1, 0, 129
    };
    Handle h;
    PutBytes(sig, sizeof sig, 'EnLA', 0);
    PutBytes(appl, sizeof appl, 'FREF', 128);
    PutBytes(any, sizeof any, 'FREF', 129);
    PutBytes(bndl, sizeof bndl, 'BNDL', 128);
    for (at = 8; at + 8 <= len; at += size) {
        size = la_get(gIcns + at + 4, 4);
        if (size < 8 || at + size > len) break;
        if (!memcmp(gIcns + at, "ICN#", 4) && size == 264) PutBytes(gIcns + at + 8, 256, 'ICN#', 128);
    }
    if ((h = Get1Resource('SIZE', -1)) && GetHandleSize(h) >= 10) {
        long want = 512L * 1024, least = 384L * 1024;
        memcpy(*h + 2, &want, 4);
        memcpy(*h + 6, &least, 4);
        ChangedResource(h);
    }
}

/* The app's icon into the stub's open resource file, with its look */
static Boolean PutIcon(const char *id)
{
    eb_conn *c;
    Handle h, look;
    size_t len = 0;
    char source[32];
    if (!(c = wm_conn(&gBridge)) ||
        wm_done(&gBridge, eb_icons_for_app(c, id, gIcns, sizeof gIcns, &len, source, sizeof source)) != EB_OK ||
        len <= 8 || PtrToHand(gIcns, &h, (long)len) != noErr)
        return false;
    {
        Handle old = Get1Resource('icns', -16455);
        if (old) { RemoveResource(old); DisposeHandle(old); }
        old = Get1Resource('STR ', 129);
        if (old) { RemoveResource(old); DisposeHandle(old); }
    }
    AddResource(h, 'icns', -16455, "\p");
    PutInfo();
    PutBundle(len);
    if (gLook[0] && (look = NewHandle(4))) {
        (*look)[0] = 3;
        memcpy(*look + 1, gLook, 3);
        AddResource(look, 'STR ', 129, "\plook");
    }
    return true;
}

static void SetIconFlag(FSSpec *spec)
{
    FInfo fi;
    if (FSpGetFInfo(spec, &fi) != noErr) return;
    fi.fdFlags |= 0x2400;                     /* kHasBundle, kHasCustomIcon */
    FSpSetFInfo(spec, &fi);
}

/* The Finder looks at a file again when told to (kAESync) */
static void TellFinder(FSSpec *spec)
{
    AliasHandle alias = NULL;
    AEAddressDesc finder;
    AppleEvent ev, reply;
    OSType sig = 'MACS';
    if (NewAliasMinimal(spec, &alias) != noErr) return;
    if (AECreateDesc(typeApplSignature, &sig, sizeof sig, &finder) == noErr) {
        if (AECreateAppleEvent('FNDR', 'fupd', &finder, kAutoGenerateReturnID, kAnyTransactionID, &ev) == noErr) {
            HLock((Handle)alias);
            AEPutParamPtr(&ev, keyDirectObject, typeAlias, *alias, GetHandleSize((Handle)alias));
            AESend(&ev, &reply, kAENoReply, kAENormalPriority, kAEDefaultTimeout, NULL, NULL);
            AEDisposeDesc(&ev);
        }
        AEDisposeDesc(&finder);
    }
    DisposeHandle((Handle)alias);
}

/* The Finder learns what may be dropped on our icons (their bundle) from a
   file it has not seen before. New icons are such files; on a disk that has
   icons from before, the first of them is replaced by a new one with its
   name, label and place. (Clearing kHasBeenInited of the old one is not
   enough, 9.2.2.) The Finder finds a new file a place of its own, so it is
   put where the old one was as soon as that is done. */
static struct { Boolean on, told; FSSpec spec; Point at; unsigned short label; unsigned long since; } gSeen;

static Boolean FromBefore(FSSpec *spec)
{
    short res = FSpOpenResFile(spec, fsRdPerm);
    Handle h;
    Boolean old;
    if (res == -1) return false;
    h = Get1Resource('STR ', 129);
    old = !h || GetHandleSize(h) != 4 || (*h)[3] != kStubMake;
    CloseResFile(res);
    UseResFile(gOwnRes);
    return old;
}

static Boolean MakeRoomForNew(FSSpec *spec)
{
    FInfo fi;
    if (gSeen.told || !gLook[0] || !FromBefore(spec) || FSpGetFInfo(spec, &fi) != noErr) return false;
    gSeen.told = true;
    if (FSpDelete(spec) != noErr) return false;       /* running, say */
    gSeen.on = true;
    gSeen.spec = *spec;
    gSeen.at = fi.fdLocation;
    gSeen.label = fi.fdFlags & 0x000E;
    gSeen.since = TickCount();
    return true;
}

static void PutBackSeen(void)
{
    FInfo fi;
    if (!gSeen.on) return;
    if (FSpGetFInfo(&gSeen.spec, &fi) != noErr || TickCount() - gSeen.since > 60 * 60) gSeen.on = false;
    else if (fi.fdFlags & 0x0100) {
        gSeen.on = false;
        fi.fdLocation = gSeen.at;
        fi.fdFlags |= gSeen.label;
        FSpSetFInfo(&gSeen.spec, &fi);
        TellFinder(&gSeen.spec);
    }
}

/* An icon made while the settings were others is made again. */
static void RefreshIcon(FSSpec *spec, const char *id)
{
    short res;
    Handle h;
    Boolean done = false;
    if (!gLook[0] || (res = FSpOpenResFile(spec, fsRdPerm)) == -1) return;
    h = Get1Resource('STR ', 129);
    if (h && GetHandleSize(h) == 4 && !memcmp(*h + 1, gLook, 3)) done = true;
    CloseResFile(res);
    if (!done && (res = FSpOpenResFile(spec, fsRdWrPerm)) != -1) {
        UseResFile(res);
        done = PutIcon(id);
        CloseResFile(res);
        if (done) {
            SetIconFlag(spec);
            TellFinder(spec);
        }
    }
    UseResFile(gOwnRes);
}

static void WriteStub(const char *id, const unsigned char *menuName)
{
    short vRef, ref, res;
    long dir, len;
    FSSpec spec;
    Str63 name;
    Handle code, h;
    Boolean icon, fresh = false;
    int i, n = menuName[0] > 31 ? 31 : menuName[0];
    if (StubFolder(&vRef, &dir) != noErr) return;
    name[0] = (unsigned char)n;
    for (i = 1; i <= n; i++) name[i] = menuName[i] == ':' ? '-' : menuName[i];
    if (FindStub(vRef, dir, id, &spec) || FSMakeFSSpec(vRef, dir, name, &spec) == noErr) {
        /* there already (perhaps renamed): its code brought up to date (a newer Linux
           Windows carries a newer stub), its name, icon and place kept */
        FInfo old;
        if (FSpGetFInfo(&spec, &old) != noErr || old.fdCreator != 'EnLA') return;
        fresh = MakeRoomForNew(&spec);
        if (!fresh && (code = OwnResource('STUB', 128))) {
            long want = GetHandleSize(code), have = 0;
            Boolean same = false;
            if (FSpOpenDF(&spec, fsRdWrPerm, &ref) == noErr) {
                GetEOF(ref, &have);
                if (have == want) {
                    Handle cur = NewHandle(have);
                    if (cur) {
                        SetFPos(ref, fsFromStart, 0);
                        FSRead(ref, &have, *cur);
                        same = !memcmp(*cur, *code, (size_t)want);
                        DisposeHandle(cur);
                    }
                }
                if (!same) {
                    SetFPos(ref, fsFromStart, 0);
                    HLock(code);
                    FSWrite(ref, &want, *code);
                    HUnlock(code);
                    SetEOF(ref, want);
                }
                FSClose(ref);
            }
            DisposeHandle(code);
            RefreshIcon(&spec, id);
        }
        if (!fresh) return;
    }
    if (!(code = OwnResource('STUB', 128))) return;
    if (FSpCreate(&spec, 'EnLA', 'APPL', smSystemScript) != noErr) { DisposeHandle(code); return; }
    if (FSpOpenDF(&spec, fsWrPerm, &ref) == noErr) {
        len = GetHandleSize(code);
        HLock(code);
        FSWrite(ref, &len, *code);
        HUnlock(code);
        FSClose(ref);
    }
    DisposeHandle(code);
    FSpCreateResFile(&spec, 'EnLA', 'APPL', smSystemScript);
    if ((res = FSpOpenResFile(&spec, fsWrPerm)) == -1) return;
    UseResFile(res);
    AddCopy(OwnResource('cfrg', 0), 'cfrg', 0, "");
    AddCopy(OwnResource('SIZE', -1), 'SIZE', -1, "");
    if ((h = NewHandle(strlen(id) + 1))) {
        (*h)[0] = (char)strlen(id);
        memcpy(*h + 1, id, strlen(id));
        AddResource(h, 'STR ', 128, "\pdesktop ID");
    }
    /* the classic icon, when the PC can make one */
    icon = PutIcon(id);
    CloseResFile(res);
    UseResFile(gOwnRes);
    if (icon) SetIconFlag(&spec);
}

static void Out(const char *fmt, ...);

/* Icons of apps that are no longer installed (removed with Get Linux
   Apps) are deleted from "Applications (Linux)"; anything else there, and
   stubs the person moved elsewhere, are left alone. Only when the app
   list came from the PC (a PC that did not answer must not cost every
   icon). */
static void RemoveOldStubs(void)
{
    short vRef, i, idx;
    long dir;
    CInfoPBRec pb;
    Str63 name;
    if (!gAppsKnown || StubFolder(&vRef, &dir) != noErr) return;
    for (idx = 1; ; ) {
        FSSpec spec;
        short res;
        Handle h;
        char id[128];
        Boolean keep = true;
        memset(&pb, 0, sizeof pb);
        name[0] = 0;
        pb.hFileInfo.ioNamePtr = name;
        pb.hFileInfo.ioVRefNum = vRef;
        pb.hFileInfo.ioDirID = dir;
        pb.hFileInfo.ioFDirIndex = idx;
        if (PBGetCatInfoSync(&pb) != noErr) break;
        if ((pb.hFileInfo.ioFlAttrib & 0x10) || pb.hFileInfo.ioFlFndrInfo.fdCreator != 'EnLA' ||
            FSMakeFSSpec(vRef, dir, name, &spec) != noErr) { idx++; continue; }
        if ((res = FSpOpenResFile(&spec, fsRdPerm)) != -1) {
            if ((h = Get1Resource('STR ', 128)) && **(unsigned char **)h < sizeof id) {
                memcpy(id, *h + 1, **(unsigned char **)h);
                id[**(unsigned char **)h] = 0;
                keep = false;
                for (i = 0; i < gAppCount; i++)
                    if (!strcmp(gAppIds[i], id)) keep = true;
            }
            CloseResFile(res);
            UseResFile(gOwnRes);
        }
        if (!keep && FSpDelete(&spec) == noErr) continue;   /* the next one moved up */
        idx++;
    }
}

/* The Finder does this with a file: 'odoc' opens it, exactly as a
   double-click does; 'delo' moves it to the Trash; 'fupd' looks at a
   folder again */
static OSErr FinderDoes(AEEventClass class, AEEventID what, FSSpec *spec)
{
    AliasHandle alias = NULL;
    AEAddressDesc finder;
    AEDescList list;
    AppleEvent ev, reply;
    OSType sig = 'MACS';
    OSErr e = NewAliasMinimal(spec, &alias);
    if (e == noErr) e = AECreateDesc(typeApplSignature, &sig, sizeof sig, &finder);
    if (e == noErr) {
        if ((e = AECreateList(NULL, 0, false, &list)) == noErr) {
            HLock((Handle)alias);
            AEPutPtr(&list, 1, typeAlias, *alias, GetHandleSize((Handle)alias));
            HUnlock((Handle)alias);
            if ((e = AECreateAppleEvent(class, what, &finder, kAutoGenerateReturnID,
                                        kAnyTransactionID, &ev)) == noErr) {
                AEPutParamDesc(&ev, keyDirectObject, &list);
                e = AESend(&ev, &reply, kAENoReply, kAENormalPriority, kAEDefaultTimeout, NULL, NULL);
                AEDisposeDesc(&ev);
            }
            AEDisposeDesc(&list);
        }
        AEDisposeDesc(&finder);
    }
    if (alias) DisposeHandle((Handle)alias);
    return e;
}

/* An app chosen from the Applications menu is opened through its Finder
   icon when it has one, so it gets its own process (Application menu,
   Command-Tab) as when opened from the Finder. */
static Boolean OpenStub(short item) __attribute__((unused));
static Boolean OpenStub(short item)
{
    short vRef;
    long dir;
    Str255 menuName;
    Str63 name;
    FSSpec spec;
    FInfo fi;
    int i, n;
    /* by name: an icon looked up by ID (FindStub, which opens its resource
       fork) launched but did not start its app in tests on 9.2.2; a
       renamed icon falls back to starting the app directly */
    GetMenuItemText(gApps, item, menuName);
    n = menuName[0] > 31 ? 31 : menuName[0];
    name[0] = (unsigned char)n;
    for (i = 1; i <= n; i++) name[i] = menuName[i] == ':' ? '-' : menuName[i];
    if (StubFolder(&vRef, &dir) != noErr || FSMakeFSSpec(vRef, dir, name, &spec) != noErr ||
        FSpGetFInfo(&spec, &fi) != noErr || fi.fdCreator != 'EnLA')
        return false;
    /* the Finder opens it, exactly as a double-click does (launching it
       from here with LaunchApplication left its first Apple event to us
       failing with memFullErr) */
    return FinderDoes(kCoreEventClass, kAEOpenDocuments, &spec) == noErr;
}

static void MakeNextStub(void)
{
    Str255 menuName;
    if (gStubNext < 0) return;
    if (gStubNext == 0) ReadLook();
    if (gStubNext >= gAppCount) { gStubNext = -1; RemoveOldStubs(); return; }
    GetMenuItemText(gApps, (short)(gStubNext + 1), menuName);
    WriteStub(gAppIds[gStubNext], menuName);
    gStubNext++;
}

/* A stub was opened: start its app. */
static pascal OSErr LaunchEvent(const AppleEvent *e, AppleEvent *r, long refcon)
{
    char id[128];
    DescType t;
    Size got = 0;
    (void)r; (void)refcon;
    if (AEGetParamPtr((AppleEvent *)e, keyDirectObject, typeChar, &t, id, sizeof id - 1, &got) != noErr) return errAEDescNotFound;
    if (got >= (Size)sizeof id) got = sizeof id - 1;
    id[got] = 0;
    Out("launch %s", id);
    return noErr;
}

static void SelfToFront(void);
static void LaunchAlert(const char *msg, const char *why);

/* --- documents dropped on an app's icon ------------------------------------ */

/* 'docs': noted here and opened from the event loop, which may have to ask */
#define kMaxDocs 32
static char gDocsFor[128];
static FSSpec gDocs[kMaxDocs];
static short gDocCount;
static unsigned gDocsWin;       /* dropped on this window, there; 0: to open */
static Point gDocsAt;

static pascal OSErr DocsEvent(const AppleEvent *e, AppleEvent *r, long refcon)
{
    AEDescList list;
    long n = 0, i;
    DescType t;
    AEKeyword k;
    Size got = 0;
    (void)r; (void)refcon;
    if (gDocCount) return errAEEventNotHandled;
    if (AEGetParamPtr((AppleEvent *)e, keyDirectObject, typeChar, &t, gDocsFor, sizeof gDocsFor - 1, &got) != noErr ||
        AEGetParamDesc((AppleEvent *)e, 'Docs', typeAEList, &list) != noErr)
        return errAEDescNotFound;
    gDocsFor[got < (Size)sizeof gDocsFor ? got : (Size)sizeof gDocsFor - 1] = 0;
    AECountItems(&list, &n);
    for (i = 1; i <= n && gDocCount < kMaxDocs; i++)
        if (AEGetNthPtr(&list, i, typeFSS, &k, &t, &gDocs[gDocCount], sizeof(FSSpec), &got) == noErr) gDocCount++;
    AEDisposeDesc(&list);
    gDocsWin = 0;
    return noErr;
}

/* Documents of ours (creator 'EnLW', which the PC's file server gives to
   kinds only Linux has programs for) double-clicked in the Finder: the PC
   picks the Linux application for each (an empty gDocsFor) */
static pascal OSErr OpenEvent(const AppleEvent *e, AppleEvent *r, long refcon)
{
    AEDescList list;
    long n = 0, i;
    DescType t;
    AEKeyword k;
    Size got;
    (void)r; (void)refcon;
    if (gDocCount) return errAEEventNotHandled;
    if (AEGetParamDesc((AppleEvent *)e, keyDirectObject, typeAEList, &list) != noErr) return errAEDescNotFound;
    gDocsFor[0] = 0;
    AECountItems(&list, &n);
    for (i = 1; i <= n && gDocCount < kMaxDocs; i++)
        if (AEGetNthPtr(&list, i, typeFSS, &k, &t, &gDocs[gDocCount], sizeof(FSSpec), &got) == noErr) gDocCount++;
    AEDisposeDesc(&list);
    gDocsWin = 0;
    return noErr;
}

/* Dragged onto a Linux window from the Finder or a Mac program: files, or
   text. Taken here, handed on from the event loop (OpenDocs, DropText). */
#define kMaxDropText 32000
static Handle gDropText;
static DragReceiveHandlerUPP gDropProc;
static Boolean gDrags;          /* the Drag Manager is there */

static pascal OSErr DropHandler(WindowRef w, void *refcon, DragRef drag)
{
    UInt16 n = 0, i;
    Point at;
    GrafPtr port;
    Boolean text = false;
    if (gDocCount || gDropText) return dragNotAcceptedErr;
    GetDragMouse(drag, &at, NULL);
    GetPort(&port);
    SetPort(w);
    GlobalToLocal(&at);
    SetPort(port);
    if (at.h < 0 || at.v < 0) return dragNotAcceptedErr;
    CountDragItems(drag, &n);
    for (i = 1; i <= n; i++) {
        DragItemRef item;
        HFSFlavor f;
        Size size = sizeof f;
        if (GetDragItemReferenceNumber(drag, i, &item) != noErr) continue;
        if (GetFlavorData(drag, item, flavorTypeHFS, &f, &size, 0) == noErr) {
            if (gDocCount < kMaxDocs) gDocs[gDocCount++] = f.fileSpec;
        } else if (!gDocCount && !text && GetFlavorDataSize(drag, item, 'TEXT', &size) == noErr && size > 0) {
            if (size > kMaxDropText) size = kMaxDropText;
            if ((gDropText = NewHandle(size))) {
                HLock(gDropText);
                text = GetFlavorData(drag, item, 'TEXT', *gDropText, &size, 0) == noErr;
                HUnlock(gDropText);
                if (!text) { DisposeHandle(gDropText); gDropText = NULL; }
            }
        }
    }
    if (!gDocCount && !gDropText) return dragNotAcceptedErr;
    gDocsWin = (unsigned)(unsigned long)refcon;
    gDocsAt = at;
    return noErr;
}

static void TakeDrops(const Win *x)
{
    if (gDrags && x->w) InstallReceiveHandler(gDropProc, x->w, (void *)(unsigned long)x->id);
}

static void CloseWin(const Win *x)
{
    if (gDrags && !x->popup) RemoveReceiveHandler(gDropProc, x->w);
    DisposeWindow(x->w);
}

static void DropText(void)
{
    static char utf8[kMaxDropText * 3 + 1];
    uint32_t dropped;
    eb_conn *c;
    long n = GetHandleSize(gDropText);
    HLock(gDropText);
    la_clip_to_linux(*gDropText, (size_t)n, utf8, sizeof utf8);
    DisposeHandle(gDropText);
    gDropText = NULL;
    if ((c = wm_conn(&gBridge)))
        wm_done(&gBridge, eb_linux_drop(c, gDocsWin, (uint32_t)gDocsAt.h, (uint32_t)gDocsAt.v, NULL, 0, utf8, &dropped));
}

/* "VOLUME:FOLDER:NAME" in UTF-8 */
static Boolean MacPath(const FSSpec *f, char *utf8, size_t cap)
{
    char path[1024];
    size_t at = sizeof path - 1;
    long dir = f->parID;
    CInfoPBRec pb;
    Str63 name;
    path[at] = 0;
    if (f->name[0] > at) return false;
    at -= f->name[0];
    memcpy(path + at, f->name + 1, f->name[0]);
    while (dir != 1) {                          /* fsRtParID */
        memset(&pb, 0, sizeof pb);
        name[0] = 0;
        pb.dirInfo.ioNamePtr = name;
        pb.dirInfo.ioVRefNum = f->vRefNum;
        pb.dirInfo.ioFDirIndex = -1;
        pb.dirInfo.ioDrDirID = dir;
        if (PBGetCatInfoSync(&pb) != noErr || (size_t)name[0] + 1 > at) return false;
        path[--at] = ':';
        at -= name[0];
        memcpy(path + at, name + 1, name[0]);
        dir = pb.dirInfo.ioDrParID;
    }
    wc_mac_to_utf8(path + at, sizeof path - 1 - at, utf8, cap);
    return true;
}

/* The contents (data fork) of one file into another that is there */
static OSErr CopyData(FSSpec *src, FSSpec *dst)
{
    short from, to;
    Handle buf;
    OSErr e;
    if ((e = FSpOpenDF(src, fsRdPerm, &from)) != noErr) return e;
    if ((e = FSpOpenDF(dst, fsWrPerm, &to)) == noErr) {
        if (!(buf = NewHandle(65536))) e = memFullErr;
        while (e == noErr) {
            long got = 65536;
            HLock(buf);
            e = FSRead(from, &got, *buf);
            if ((e == noErr || e == eofErr) && got) {
                OSErr w = FSWrite(to, &got, *buf);
                if (w != noErr) e = w;
            }
        }
        if (e == eofErr) e = noErr;
        if (buf) DisposeHandle(buf);
        FSClose(to);
    }
    FSClose(from);
    return e;
}

/* Copies and their originals, so that what a Linux app saves in the copy
   comes to the original. Kept in "Linux Document Copies" (Preferences), as
   people close and open documents over days. */
#define kMaxCopies 64
typedef struct {
    Str31 volume;               /* the original's disk; "" for a free entry */
    long parID;
    Str63 name;
    unsigned long mod;          /* when it was changed last, as we know it */
    Str63 copy;                 /* the copy's name in Documents on Linux Home */
    unsigned long copyMod, copySize;
    unsigned long seen;         /* a change seen once: brought back when it has
                                   stayed the same till the next look */
} CopyRec;
static CopyRec gCopies[kMaxCopies];
static Boolean gCopiesRead;

static OSErr CopiesFile(FSSpec *f)
{
    short vRef;
    long dir;
    OSErr e = FindFolder(kOnSystemDisk, kPreferencesFolderType, kCreateFolder, &vRef, &dir);
    return e ? e : FSMakeFSSpec(vRef, dir, "\pLinux Document Copies", f);
}

static void ReadCopies(void)
{
    FSSpec f;
    short ref;
    long n = sizeof gCopies;
    if (gCopiesRead) return;
    gCopiesRead = true;
    if (CopiesFile(&f) != noErr || FSpOpenDF(&f, fsRdPerm, &ref) != noErr) return;
    FSRead(ref, &n, gCopies);
    if (n % (long)sizeof gCopies[0]) memset(gCopies, 0, sizeof gCopies);     /* another version's */
    FSClose(ref);
}

static void WriteCopies(void)
{
    FSSpec f;
    short ref;
    long n = sizeof gCopies;
    OSErr e = CopiesFile(&f);
    if (e == fnfErr) e = FSpCreate(&f, 'EnLW', 'pref', smSystemScript);
    if (e != noErr || FSpOpenDF(&f, fsRdWrPerm, &ref) != noErr) return;
    FSWrite(ref, &n, gCopies);
    SetEOF(ref, n);
    FSClose(ref);
}

/* A file's last change and sizes; false when it is not there */
static Boolean FileState(const FSSpec *f, unsigned long *mod, unsigned long *size, unsigned long *rsrc)
{
    CInfoPBRec pb;
    Str63 name;
    memcpy(name, f->name, f->name[0] + 1);
    memset(&pb, 0, sizeof pb);
    pb.hFileInfo.ioNamePtr = name;
    pb.hFileInfo.ioVRefNum = f->vRefNum;
    pb.hFileInfo.ioDirID = f->parID;
    if (PBGetCatInfoSync(&pb) != noErr || (pb.hFileInfo.ioFlAttrib & 0x10)) return false;
    *mod = pb.hFileInfo.ioFlMdDat;
    *size = (unsigned long)pb.hFileInfo.ioFlLgLen;
    if (rsrc) *rsrc = (unsigned long)pb.hFileInfo.ioFlRLgLen;
    return true;
}

static short VolumeNamed(ConstStr255Param want)
{
    short i;
    HParamBlockRec pb;
    Str63 name;
    for (i = 1; ; i++) {
        memset(&pb, 0, sizeof pb);
        name[0] = 0;
        pb.volumeParam.ioNamePtr = name;
        pb.volumeParam.ioVolIndex = i;
        if (PBHGetVInfoSync(&pb) != noErr) return 0;
        if (EqualString(name, want, true, true)) return pb.volumeParam.ioVRefNum;
    }
}

static Boolean VolumeName(short vRef, Str63 name)
{
    HParamBlockRec pb;
    memset(&pb, 0, sizeof pb);
    name[0] = 0;
    pb.volumeParam.ioNamePtr = name;
    pb.volumeParam.ioVRefNum = vRef;
    return PBHGetVInfoSync(&pb) == noErr && name[0] <= 31;
}

/* Documents on Linux Home, made when it is not there */
static OSErr CopiesFolder(short *vRef, long *dir)
{
    static Str63 kDocs = "\pDocuments";
    CInfoPBRec pb;
    FSSpec spec;
    OSErr e;
    if (!(*vRef = VolumeNamed("\pLinux Home"))) return nsvErr;
    memset(&pb, 0, sizeof pb);
    pb.dirInfo.ioNamePtr = kDocs;
    pb.dirInfo.ioVRefNum = *vRef;
    pb.dirInfo.ioDrDirID = 2;
    if (PBGetCatInfoSync(&pb) == noErr) {
        *dir = pb.dirInfo.ioDrDirID;
        return noErr;
    }
    if ((e = FSMakeFSSpec(*vRef, 2, kDocs, &spec)) != fnfErr && e != noErr) return e;
    return FSpDirCreate(&spec, smSystemScript, dir);
}

/* The entry of a document that was copied before, or NULL */
static CopyRec *CopyOf(const FSSpec *f)
{
    Str63 vol;
    int i;
    ReadCopies();
    if (!VolumeName(f->vRefNum, vol)) return NULL;
    for (i = 0; i < kMaxCopies; i++)
        if (gCopies[i].volume[0] && gCopies[i].parID == f->parID && EqualString(gCopies[i].volume, vol, true, true) &&
            EqualString(gCopies[i].name, f->name, false, true))
            return &gCopies[i];
    return NULL;
}

/* The copy made before, when both are as they were left: opened again
   instead of making another */
static Boolean SameCopy(const FSSpec *f, FSSpec *copy)
{
    CopyRec *c = CopyOf(f);
    unsigned long mod, size;
    long dir;
    short vRef;
    return c && FileState(f, &mod, &size, NULL) && mod == c->mod && CopiesFolder(&vRef, &dir) == noErr &&
           FSMakeFSSpec(vRef, dir, c->copy, copy) == noErr && FileState(copy, &mod, &size, NULL);
}

static void Remember(const FSSpec *f, const FSSpec *copy)
{
    CopyRec *c = CopyOf(f);
    unsigned long mod, size, rsrc, cmod, csize;
    Str63 vol;
    int i;
    if (!FileState(f, &mod, &size, &rsrc) || !FileState(copy, &cmod, &csize, NULL) || !VolumeName(f->vRefNum, vol))
        return;
    if (rsrc) {                 /* see BringBack */
        if (c) { c->volume[0] = 0; WriteCopies(); }
        return;
    }
    for (i = 0; !c && i < kMaxCopies; i++)
        if (!gCopies[i].volume[0]) c = &gCopies[i];
    if (!c) {                   /* the one that has rested longest goes */
        c = &gCopies[0];
        for (i = 1; i < kMaxCopies; i++)
            if (gCopies[i].copyMod < c->copyMod) c = &gCopies[i];
    }
    memset(c, 0, sizeof *c);
    memcpy(c->volume, vol, vol[0] + 1);
    memcpy(c->name, f->name, f->name[0] + 1);
    memcpy(c->copy, copy->name, copy->name[0] + 1);
    c->parID = f->parID;
    c->mod = mod;
    c->copyMod = cmod;
    c->copySize = csize;
    WriteCopies();
}

/* The copy was saved: its contents into the original. Written beside it
   first and exchanged with it when all is there, so that the original is
   whole at any moment and stays the same file (its aliases hold). Only for
   originals without a resource fork: what is in one (styles, pictures)
   belongs to the old contents. */
static OSErr BringBack(CopyRec *c, FSSpec *orig, FSSpec *copy)
{
    FSSpec tmp;
    FInfo fi;
    OSErr e;
    unsigned long size;
    if ((e = FSpGetFInfo(orig, &fi)) != noErr) return e;
    e = FSMakeFSSpec(orig->vRefNum, orig->parID, "\pLinux Copy (temporary)", &tmp);
    if (e == noErr) e = FSpDelete(&tmp);
    if (e != noErr && e != fnfErr) return e;
    if ((e = FSpCreate(&tmp, fi.fdCreator, fi.fdType, smSystemScript)) != noErr) return e;
    if ((e = CopyData(copy, &tmp)) == noErr) e = FSpExchangeFiles(orig, &tmp);
    FSpDelete(&tmp);
    if (e == noErr) {
        FlushVol(NULL, orig->vRefNum);
        FileState(orig, &c->mod, &size, NULL);
    }
    return e;
}

static void Notice(const char *mac);

/* Every few seconds, one entry at a time: a look at a file on Linux Home
   goes over the network. */
static void WatchCopies(void)
{
    static unsigned long next;
    static int at;
    static short vRef;
    static long dir;
    CopyRec *c;
    FSSpec orig, copy;
    unsigned long mod, size, omod, osize, rsrc;
    short v;
    int i;
    char msg[200];
    OSErr e;
    if (TickCount() < next) return;
    next = TickCount() + 40;
    ReadCopies();
    for (i = 0; i < kMaxCopies && !gCopies[at].volume[0]; i++) at = (at + 1) % kMaxCopies;
    c = &gCopies[at];
    at = (at + 1) % kMaxCopies;
    if (!c->volume[0]) { next = TickCount() + 300; return; }
    if ((!vRef || VolumeNamed("\pLinux Home") != vRef) && CopiesFolder(&vRef, &dir) != noErr) {
        vRef = 0;
        next = TickCount() + 600;               /* not on the desktop at the moment */
        return;
    }
    if (FSMakeFSSpec(vRef, dir, c->copy, &copy) != noErr || !FileState(&copy, &mod, &size, NULL)) {
        /* an app may be putting a new version in its place: gone twice is gone */
        if (c->seen == 1) { c->volume[0] = 0; WriteCopies(); }
        else c->seen = 1;
        return;
    }
    if (mod == c->copyMod && size == c->copySize) { c->seen = 0; return; }
    if (c->seen != mod + size) { c->seen = mod + size; return; }                /* still being written? */
    c->seen = 0;
    if (!(v = VolumeNamed(c->volume))) return;  /* its disk is not here now */
    if (FSMakeFSSpec(v, c->parID, c->name, &orig) != noErr ||
        !FileState(&orig, &omod, &osize, &rsrc)) {
        c->volume[0] = 0;                       /* the original is gone: the copy is the document now */
        WriteCopies();
        return;
    }
    if (omod != c->mod || rsrc) {
        snprintf(msg, sizeof msg, "\322%.*s\323 was changed in Mac OS and in a Linux application. "
                 "The Linux version is in Documents on Linux Home.", c->name[0], (char *)c->name + 1);
        Notice(msg);
        c->volume[0] = 0;
    } else if ((e = BringBack(c, &orig, &copy)) == noErr) {
        c->copyMod = mod;
        c->copySize = size;
    } else if (e != opWrErr && e != fBsyErr) {  /* open in a Mac program: later */
        snprintf(msg, sizeof msg, "What a Linux application saved could not be put into \322%.*s\323 (error %d). "
                 "It is in Documents on Linux Home.", c->name[0], (char *)c->name + 1, e);
        Notice(msg);
        c->copyMod = mod;
        c->copySize = size;
    }
    WriteCopies();
}

/* A copy of the document's contents in Documents on Linux Home; the spec
   becomes the copy's */
static OSErr CopyOver(FSSpec *f)
{
    short home, n;
    FSSpec spec;
    FInfo fi;
    long dir;
    OSErr e;
    if (SameCopy(f, &spec)) { *f = spec; return noErr; }
    if ((e = CopiesFolder(&home, &dir)) != noErr) return e;
    for (n = 1; ; n++) {                        /* "Letter", "2 Letter", ...: the ending stays */
        Str63 name;
        if (n == 1) memcpy(name, f->name, f->name[0] + 1);
        else {
            char c[40];
            int len = f->name[0] > 27 ? 27 : f->name[0];
            snprintf(c, sizeof c, "%d ", n);
            name[0] = (unsigned char)(strlen(c) + len);
            memcpy(name + 1, c, strlen(c));
            memcpy(name + 1 + strlen(c), f->name + 1 + f->name[0] - len, (size_t)len);
        }
        e = FSMakeFSSpec(home, dir, name, &spec);
        if (e == fnfErr) break;
        if (e != noErr || n > 99) return e ? e : dupFNErr;
    }
    if ((e = FSpGetFInfo(f, &fi)) != noErr) return e;
    if ((e = FSpCreate(&spec, fi.fdCreator, fi.fdType, smSystemScript)) != noErr) return e;
    if ((e = CopyData(f, &spec)) != noErr) {
        FSpDelete(&spec);
        return e;
    }
    Remember(f, &spec);
    *f = spec;
    return noErr;
}

/* Whether these are open as copies already, or have a resource fork */
static Boolean AllCopied(void)
{
    FSSpec copy;
    short i;
    for (i = 0; i < gDocCount; i++)
        if (!SameCopy(&gDocs[i], &copy)) return false;
    return gDocCount > 0;
}

static Boolean AnyResources(void)
{
    unsigned long mod, size, rsrc;
    short i;
    for (i = 0; i < gDocCount; i++)
        if (FileState(&gDocs[i], &mod, &size, &rsrc) && rsrc) return true;
    return false;
}

static void OpenDocs(void)
{
    static char paths[kMaxDocs][768];
    const char *list[kMaxDocs];
    short i, n = 0;
    Boolean copied = false;
    uint32_t opened;
    eb_conn *c;
    int r;
    for (i = 0; i < gDocCount; i++)
        if (MacPath(&gDocs[i], paths[n], sizeof paths[n])) list[n] = paths[n], n++;
    while (n) {
        if (!(c = wm_conn(&gBridge))) break;
        r = wm_done(&gBridge, gDocsWin
                    ? eb_linux_drop(c, gDocsWin, (uint32_t)gDocsAt.h, (uint32_t)gDocsAt.v, list, n, "", &opened)
                    : eb_linux_open(c, gDocsFor, list, n, &opened));
        if (r != EB_ERR_HOST) break;
        if (!strcmp(c->error, "private")) {
            LaunchAlert("This application may open only what is in its own folder.",
                        "The folder is in Private on Linux Home. To let it open every document, choose Linux App Settings in the Applications menu of Linux Windows.");
            break;
        }
        if (!strcmp(c->error, "not-on-pc") && !copied) {
            Str255 a, b;
            char mac[64], msg[256];
            AlertStdAlertParamRec p;
            short hit;
            snprintf(mac, sizeof mac, "%.*s", gDocs[0].name[0], (char *)gDocs[0].name + 1);
            if (gDocCount == 1)
                snprintf(msg, sizeof msg, "Linux applications cannot see the disk that \322%s\323 is on. Open a copy?", mac);
            else
                snprintf(msg, sizeof msg, "Linux applications cannot see the disk that these documents are on. Open copies?");
            wm_pstr(a, msg);
            wm_pstr(b, AnyResources()
                    ? "The copy goes into Documents on Linux Home, and what you change is changed there."
                    : "The copy goes into Documents on Linux Home. When you save it there, the original is changed, too.");
            memset(&p, 0, sizeof p);
            p.movable = true;
            p.defaultText = "\pOpen Copy";
            p.cancelText = (StringPtr)-1L;                /* the system's Cancel */
            p.defaultButton = kAlertStdAlertOKButton;
            p.cancelButton = kAlertStdAlertCancelButton;
            hit = kAlertStdAlertOKButton;
            if (!AllCopied()) {                 /* asked before, for these */
                SelfToFront();
                ShowAlert(kAlertNoteAlert, a, b, &p, &hit);
            }
            if (hit != kAlertStdAlertOKButton) break;
            copied = true;
            for (i = n = 0; i < gDocCount; i++) {
                OSErr e = CopyOver(&gDocs[i]);
                if (e != noErr) {
                    snprintf(msg, sizeof msg, "The document could not be copied to Linux Home (error %d).", e);
                    LaunchAlert(e == nsvErr ? "The document could not be copied, because Linux Home is not on the desktop." : msg, "");
                    continue;
                }
                if (MacPath(&gDocs[i], paths[n], sizeof paths[n])) list[n] = paths[n], n++;
            }
            continue;
        }
        if (!strcmp(c->error, "no-app")) {
            LaunchAlert("No Linux application that opens this kind of document is installed.",
                        "Choose Get Linux Apps in the Applications menu to install one.");
            break;
        }
        LaunchAlert("The document could not be opened.",
                    !strcmp(c->error, "not-found") ? "It was not found on the PC." : "Linux applications are not running.");
        break;
    }
    gDocCount = 0;
}

/* Whether window x belongs to the app with this desktop ID: its app_id or
   class is the ID itself (Flatpak apps), or the ID's last part
   ("org.gnome.TextEditor" and "TextEditor", "xterm" and "XTerm"), case
   ignored. */
static Boolean OfApp(const Win *x, const char *id)
{
    const char *last = strrchr(id, '.');
    if (!x->used || !x->app[0]) return false;
    if (!strcasecmp(x->app, id)) return true;
    return last && !strcasecmp(x->app, last + 1);
}

static Boolean StubID(const AppleEvent *e, char *id, size_t cap)
{
    DescType t;
    Size got = 0;
    if (AEGetParamPtr((AppleEvent *)e, keyDirectObject, typeChar, &t, id, (Size)cap - 1, &got) != noErr) return false;
    if (got >= (Size)cap) got = (Size)cap - 1;
    id[got] = 0;
    return true;
}

/* --- Force Quit ------------------------------------------------------------ */

/* The apps' own processes (stubs), by the 'runs' they ask every second. One
   that is gone without 'quit' while its app has windows was forced to quit,
   and so is the app. */
#define kMaxStubs 32
static struct { ProcessSerialNumber psn; char id[128]; Boolean told; } gStubs[kMaxStubs];

static int StubEntry(const char *id)
{
    int i, free = -1;
    for (i = 0; i < kMaxStubs; i++) {
        if (gStubs[i].id[0] && !strcmp(gStubs[i].id, id)) return i;
        if (!gStubs[i].id[0] && free < 0) free = i;
    }
    return free;
}

static void NoteStub(const AppleEvent *e, const char *id, Boolean quitting)
{
    ProcessSerialNumber psn;
    DescType t;
    Size got;
    int i = StubEntry(id);
    if (i < 0 || AEGetAttributePtr((AppleEvent *)e, keyAddressAttr, typeProcessSerialNumber, &t, &psn, sizeof psn,
                                   &got) != noErr)
        return;
    gStubs[i].psn = psn;
    gStubs[i].told = quitting;
    snprintf(gStubs[i].id, sizeof gStubs[i].id, "%s", id);
}

static Win *Find(unsigned id);

static void KillApp(const char *id)
{
    int i;
    for (i = 0; i < kMaxWins; i++)
        if (!gWins[i].popup && OfApp(&gWins[i], id)) Out("kill %u", gWins[i].id);
}

static void WatchStubs(void)
{
    static unsigned long next;
    int i;
    if (TickCount() < next) return;
    next = TickCount() + 60;
    for (i = 0; i < kMaxStubs; i++) {
        ProcessInfoRec info;
        if (!gStubs[i].id[0]) continue;
        memset(&info, 0, sizeof info);
        info.processInfoLength = sizeof info;
        if (GetProcessInformation(&gStubs[i].psn, &info) == noErr) continue;
        if (!gStubs[i].told) KillApp(gStubs[i].id);
        gStubs[i].id[0] = 0;
    }
}

/* Linux Windows itself forced to quit (it is the program in front while a
   Linux window is): EncoreOS Disks starts it again, and it asks whether the
   app that was in front is to go, too. "Linux Windows Running"
   (Preferences) is there while it runs, with the time Mac OS started, so
   that a power failure is not taken for it. */
static Boolean gForced;
static unsigned gFocused;       /* the window that was in front then */

static OSErr RunningMark(FSSpec *f)
{
    short vRef;
    long dir;
    OSErr e = FindFolder(kOnSystemDisk, kPreferencesFolderType, kCreateFolder, &vRef, &dir);
    return e ? e : FSMakeFSSpec(vRef, dir, "\pLinux Windows Running", f);
}

static void MarkRunning(void)
{
    FSSpec f;
    FInfo fi;
    short ref;
    long n = 4;
    unsigned long now, started, before = 0;
    OSErr e = RunningMark(&f);
    GetDateTime(&now);
    started = now - TickCount() / 60;
    if (e == fnfErr) e = FSpCreate(&f, 'EnLW', 'pref', smSystemScript);
    if (e != noErr || FSpOpenDF(&f, fsRdWrPerm, &ref) != noErr) return;
    if (FSRead(ref, &n, &before) == noErr && n == 4)
        gForced = before > started - 20 && before < started + 20;
    if (FSpGetFInfo(&f, &fi) == noErr && fi.fdType != 'pref') {
        gForced = false;                        /* MarkWaiting */
        fi.fdType = 'pref';
        FSpSetFInfo(&f, &fi);
    }
    n = 4;
    SetFPos(ref, fsFromStart, 0);
    FSWrite(ref, &n, &started);
    FSClose(ref);
}

/* Told to quit by Mac OS: if it does not shut down after all, EncoreOS Disks
   starts us again after a while */
static void MarkWaiting(void)
{
    FSSpec f;
    FInfo fi;
    if (RunningMark(&f) != noErr || FSpGetFInfo(&f, &fi) != noErr) return;
    fi.fdType = 'wait';
    FSpSetFInfo(&f, &fi);
}

static void UnmarkRunning(void)
{
    FSSpec f;
    if (RunningMark(&f) == noErr) FSpDelete(&f);
}

static void AskForced(void)
{
    Win *x = gFocused ? Find(gFocused) : NULL;
    Str255 a, b, t;
    char msg[256];
    AlertStdAlertParamRec p;
    short hit;
    gForced = false;
    gFocused = 0;
    if (!x || !x->used) return;
    GetWTitle(x->w, t);
    snprintf(msg, sizeof msg, "Linux Windows was forced to quit. Force the Linux application with the window "
             "\322%.*s\323 to quit, too?", t[0] > 80 ? 80 : t[0], (char *)t + 1);
    wm_pstr(a, msg);
    wm_pstr(b, "Its unsaved work is lost then. The other Linux applications go on.");
    memset(&p, 0, sizeof p);
    p.movable = true;
    p.defaultText = "\pLeave It Open";
    p.cancelText = "\pForce Quit";
    p.defaultButton = kAlertStdAlertOKButton;
    p.cancelButton = 0;
    SelfToFront();
    ShowAlert(kAlertCautionAlert, a, b, &p, &hit);
    if (hit == kAlertStdAlertCancelButton) Out("kill %u", x->id);
}

/* 'runs': does the app have windows? (the stub stays while it does) */
static pascal OSErr RunsEvent(const AppleEvent *e, AppleEvent *r, long refcon)
{
    char id[128];
    Boolean yes = false;
    int i;
    (void)refcon;
    if (!StubID(e, id, sizeof id)) return errAEDescNotFound;
    for (i = 0; i < kMaxWins; i++)
        if (!gWins[i].popup && OfApp(&gWins[i], id)) yes = true;
    NoteStub(e, id, false);
    return AEPutParamPtr(r, keyDirectObject, typeBoolean, &yes, sizeof yes);
}

/* An app's windows come forward, with this program in front (it draws them) */
static void AppToFront(const char *id)
{
    Boolean any = false;
    int i;
    for (i = 0; i < kMaxWins; i++)
        if (!gWins[i].popup && gWins[i].shown && OfApp(&gWins[i], id)) { SelectWindow(gWins[i].w); any = true; }
    if (any) SelfToFront();
}

/* 'frnt': the person chose the app in the Application menu */
static pascal OSErr FrontEvent(const AppleEvent *e, AppleEvent *r, long refcon)
{
    char id[128];
    (void)r; (void)refcon;
    if (!StubID(e, id, sizeof id)) return errAEDescNotFound;
    AppToFront(id);
    SelfToFront();
    return noErr;
}

/* 'quit': Quit from the app's own entry: its windows are asked to close */
static pascal OSErr AppQuitEvent(const AppleEvent *e, AppleEvent *r, long refcon)
{
    char id[128];
    int i;
    (void)r; (void)refcon;
    if (!StubID(e, id, sizeof id)) return errAEDescNotFound;
    for (i = 0; i < kMaxWins; i++)
        if (!gWins[i].popup && OfApp(&gWins[i], id)) Out("close %u", gWins[i].id);
    NoteStub(e, id, true);
    return noErr;
}

/* --- talking to the window server ------------------------------------------ */

/* Script Manager (Inside Macintosh: Text); not in Retro68's interfaces,
   declared from the documented API (InterfaceLib). */
extern pascal long GetScriptVariable(short script, short selector);
extern pascal long GetScriptManagerVariable(short selector);
enum { kSmKeyScript = 22, kSmScriptKeys = 32 };
static long gKchr = -99999;   /* the layout last given to Linux apps */
static short gRepThresh = -1, gKeyThresh = -1;   /* and the key repeat */

static void Send(void)
{
    const char *lines[kOutMax];
    uint32_t sent;
    eb_conn *c;
    int i;
    if (!gOutN) return;
    for (i = 0; i < gOutN; i++) lines[i] = gOut[i];
    if ((c = wm_conn(&gBridge))) wm_done(&gBridge, eb_linux_send(c, lines, gOutN, &sent));
    gOutN = 0;
}

static void Out(const char *fmt, ...)
{
    va_list ap;
    if (gOutN == kOutMax) Send();
    va_start(ap, fmt);
    vsnprintf(gOut[gOutN++], sizeof gOut[0], fmt, ap);
    va_end(ap);
}

static void SelfToFront(void);

static Win *ForWindow(WindowPtr w);

/* The front window that is not a popup: popups lie above their window
 * without being activated, so it stays the one with the keyboard. */
static WindowPtr FrontDoc(void)
{
    WindowPtr w = FrontWindow();
    Win *x;
    while (w && (x = ForWindow(w)) && x->popup)
        w = (WindowPtr)((WindowPeek)w)->nextWindow;
    return w;
}

static Win *Find(unsigned id)
{
    int i;
    for (i = 0; i < kMaxWins; i++)
        if (gWins[i].used && gWins[i].id == id) return &gWins[i];
    return NULL;
}

static Win *ForWindow(WindowPtr w)
{
    int i;
    if (!w) return NULL;
    for (i = 0; i < kMaxWins; i++)
        if (gWins[i].used && gWins[i].w == w) return &gWins[i];
    return NULL;
}

static Point ContentOrigin(WindowPtr w)
{
    Point p = { 0, 0 };
    GrafPtr save;
    GetPort(&save);
    SetPort(w);
    LocalToGlobal(&p);
    SetPort(save);
    return p;
}

/* Tells the window server (and through it the compositor) where the
 * content is, when it has moved. */
static void Place(Win *x, Boolean force)
{
    Point p;
    if (!x->shown) return;
    p = ContentOrigin(x->w);
    if (!force && p.h == x->placed.h && p.v == x->placed.v) return;
    x->placed = p;
    Out("place %u %d %d", x->id, p.h, p.v);
    /* its open popups (a menu, a list) move with it, at the same offset */
    if (!x->popup) {
        int i;
        for (i = 0; i < kMaxWins; i++) {
            Win *c = &gWins[i];
            if (c->used && c->popup && c->parent == x->id && c->shown) {
                MoveWindow(c->w, (short)(p.h + c->px), (short)(p.v + c->py), false);
                Place(c, false);
            }
        }
    }
}

static void Forget(Win *x)
{
    if (x->w) CloseWin(x);
    memset(x, 0, sizeof *x);
}

static void ForgetAll(void)
{
    int i;
    for (i = 0; i < kMaxWins; i++)
        if (gWins[i].used) Forget(&gWins[i]);
}

static void SetTitleUtf8(WindowPtr w, const char *utf8)
{
    char mac[256];
    Str255 s;
    wc_utf8_to_mac(utf8, mac, sizeof mac);
    wm_pstr(s, mac);
    SetWTitle(w, s);
}

/* Linux pixels show through one reserved colour (the key). macrt knows it
 * on screens of millions and of thousands of colours (patch 0056); with a
 * palette it depends on the one in use, and with 16 colours or fewer there
 * is nothing like it. Then the main screen is switched to millions, as a
 * game switches depth, when a Linux window opens. Thousands stays as it is:
 * it may be a game's, or what somebody chose. */
static void NeedMillions(void)
{
    GDHandle dev = GetMainDevice();
    if (!dev || (*(*dev)->gdPMap)->pixelSize >= 16) return;
    if (HasDepth(dev, 32, 1, 1)) SetDepth(dev, 32, 1, 1);
}

static void NewWin(const la_event *e)
{
    Rect r;
    int i;
    Win *x = NULL;
    if (Find(e->id)) return;
    NeedMillions();
    for (i = 0; i < kMaxWins; i++)
        if (!gWins[i].used) { x = &gWins[i]; break; }
    if (!x) return;
    memset(x, 0, sizeof *x);
    x->used = true;
    x->id = e->id;
    x->popup = e->popup;
    x->parent = e->parent;
    x->px = (short)e->x;
    x->py = (short)e->y;
    SetRect(&r, 0, 0, 100, 100);
    /* toplevels: a Platinum document window with close and zoom boxes;
       popups (menus, tooltips, lists): a plain box, shown without being
       activated (SizeWin) */
    x->w = NewCWindow(NULL, &r, "\p", false, x->popup ? plainDBox : zoomDocProc, (WindowPtr)-1,
                      !x->popup, (long)e->id);
    if (!x->w) { memset(x, 0, sizeof *x); return; }
    if (!x->popup) TakeDrops(x);
}

/* A dialog of another Linux window (GTK and Qt dialogs, X11 transient
 * windows): a movable modal window, as Mac OS 9 shows an application's
 * dialogs, centred over its window. The window is made again with that
 * frame if it is not shown yet (it is reported just after "new"). */
static void MakeDialog(const la_event *e)
{
    Win *x = Find(e->id);
    Rect r;
    if (!x || x->popup || x->dialog || x->shown) return;
    x->dialog = true;
    x->parent = e->parent;
    SetRect(&r, 0, 0, 100, 100);
    CloseWin(x);
    x->w = NewCWindow(NULL, &r, "\p", false, movableDBoxProc, (WindowPtr)-1, false, (long)e->id);
    if (!x->w) memset(x, 0, sizeof *x);
    else TakeDrops(x);
}

/* The Linux window has a size: match it, and show the window the first
 * time, where the Mac would put a new window (or at its popup position). */
static void SizeWin(const la_event *e)
{
    Win *x = Find(e->id);
    Rect cur;
    if (!x) return;
    cur = x->w->portRect;
    if (cur.right - cur.left != e->w || cur.bottom - cur.top != e->h)
        SizeWindow(x->w, (short)e->w, (short)e->h, true);
    x->cw = (short)e->w;
    x->ch = (short)e->h;
    if (!x->shown) {
        if (x->popup) {
            Win *p = Find(x->parent);
            Point o = p ? ContentOrigin(p->w) : (Point){ 60, 60 };
            MoveWindow(x->w, (short)(o.h + x->px), (short)(o.v + x->py), false);
        } else if (x->dialog && Find(x->parent)) {
            /* centred over its window, a little down, like a Mac sheet of
               questions; kept on the screen */
            Win *p = Find(x->parent);
            Point o = ContentOrigin(p->w);
            short l = (short)(o.h + (p->cw - e->w) / 2), t = (short)(o.v + 40);
            if (l + e->w > qd.screenBits.bounds.right) l = (short)(qd.screenBits.bounds.right - e->w - 4);
            if (l < 4) l = 4;
            if (t + 20 > qd.screenBits.bounds.bottom) t = 44;
            MoveWindow(x->w, l, t, false);
        } else {
            /* below the menu bar, cascading like the Finder's new windows */
            short l = (short)(40 + gStagger * 20), t = (short)(60 + gStagger * 20);
            gStagger = (short)((gStagger + 1) % 8);
            if (l + e->w > qd.screenBits.bounds.right) l = 4;
            if (t + 20 > qd.screenBits.bounds.bottom) t = 44;
            MoveWindow(x->w, l, t, false);
        }
        /* a popup is shown without activating it, so its window keeps
           an active title bar and the keyboard while a menu is open, as
           with Mac menus (ShowHide leaves the highlighting alone) */
        if (x->popup) ShowHide(x->w, true);
        else ShowWindow(x->w);
        if (!x->popup) {
            SelectWindow(x->w);
            if (!gInFront) SelfToFront();
        }
        x->shown = true;
    }
    Place(x, true);
}

/* --- staying out of the way ----------------------------------------------- */

/* Started from Startup Items, this program would come up in front of the
 * Finder with no windows; it hands the front to the Finder and comes
 * forward itself when a Linux app opens a window. */
static void FinderToFront(void)
{
    ProcessSerialNumber psn = { 0, kNoProcess };
    ProcessInfoRec info;
    while (GetNextProcess(&psn) == noErr) {
        memset(&info, 0, sizeof info);
        info.processInfoLength = sizeof info;
        if (GetProcessInformation(&psn, &info) == noErr && info.processSignature == 'MACS') {
            SetFrontProcess(&psn);
            return;
        }
    }
}

static void SelfToFront(void)
{
    ProcessSerialNumber me;
    if (GetCurrentProcess(&me) == noErr) SetFrontProcess(&me);
}

static NMRec gNm;
static Str255 gNmText;
static Boolean gNmUp;

/* A notice over whatever is in front (Mac OS Roman) */
static void Notice(const char *mac)
{
    size_t n = strlen(mac);
    if (n > 255) n = 255;
    if (gNmUp) NMRemove(&gNm);
    gNmText[0] = (unsigned char)n;
    memcpy(gNmText + 1, mac, n);
    memset(&gNm, 0, sizeof gNm);
    gNm.qType = 8;
    gNm.nmStr = gNmText;
    gNm.nmResp = (ProcPtr)-1;
    gNmUp = NMInstall(&gNm) == noErr;
}

static void InstallNotice(const char *utf8)
{
    char mac[256];
    wc_utf8_to_mac(utf8, mac, sizeof mac);
    Notice(mac);
}

/* --- the Applications menu: installed Linux apps -------------------------- */

/* The new list, taken over only when it came whole: an answer that does not
   come must not empty the menu (and the stubs' icons with it). */
static char gNewIds[kMaxApps][96], gNewNames[kMaxApps][64];
static int gNewCount;
static unsigned long gLoadAt;       /* not before this tick */

static void AddApp(void *user, const char *line)
{
    char name[160], mac[160];
    (void)user;
    if (gNewCount >= kMaxApps || la_parse_app(line, gNewIds[gNewCount], sizeof gNewIds[0], name, sizeof name)) return;
    wc_utf8_to_mac(name, mac, sizeof mac);
    snprintf(gNewNames[gNewCount++], sizeof gNewNames[0], "%.63s", mac);
}

static void LoadApps(void)
{
    eb_conn *c;
    int i;
    Boolean ok;
    gNewCount = 0;
    ok = (c = wm_conn(&gBridge)) && wm_done(&gBridge, eb_linux_apps(c, AddApp, NULL)) == EB_OK;
    if (!ok) {
        gLoadApps = true;               /* again in five seconds */
        gLoadAt = TickCount() + 300;
        if (CountMItems(gApps)) return;
        gNewCount = 0;
    } else {
        gAppsKnown = true;
    }
    while (CountMItems(gApps)) DeleteMenuItem(gApps, 1);
    gAppCount = 0;
    for (i = 0; i < gNewCount; i++) {
        Str255 s;
        AppendMenu(gApps, "\px");           /* text set below: no metacharacters */
        wm_pstr(s, gNewNames[i]);
        SetMenuItemText(gApps, (short)(i + 1), s);
        strcpy(gAppIds[gAppCount++], gNewIds[i]);
    }
    if (!gAppCount) {
        AppendMenu(gApps, "\pNo Linux Applications");
        DisableItem(gApps, 1);
    }
    AppendMenu(gApps, "\p(-");
    AppendMenu(gApps, "\pGet Linux Apps\311;Linux App Settings\311");
    if (!gAppCount) DisableItem(gApps, CountMItems(gApps));
}

static void LaunchAlert(const char *title, const char *text)
{
    Str255 a, b;
    AlertStdAlertParamRec p;
    short hit;
    wm_pstr(a, title);
    wm_pstr(b, text);
    memset(&p, 0, sizeof p);
    p.movable = true;
    p.defaultText = (ConstStringPtr)-1;
    p.defaultButton = kAlertStdAlertOKButton;
    ShowAlert(kAlertStopAlert, a, b, &p, &hit);
}

/* A Linux command wants to run as root of the Linux system (sudo in the
   Terminal; host/encored/src/linuxroot.rs): the person decides, as for
   anything that changes what is installed. Return means no: it may be the
   Return that ended the command. */
static void AskRoot(void)
{
    Str255 a, b;
    char msg[256], mac[200];
    AlertStdAlertParamRec p;
    short hit = 0;
    unsigned long id;
    uint32_t open;
    eb_conn *c;
    if (!gAsked) return;
    if (TickCount() - gAsk[0].when > 7200) {   /* two minutes: encored has given up */
        gAsked--;
        memmove(gAsk, gAsk + 1, (size_t)gAsked * sizeof gAsk[0]);
        return;
    }
    if (!gInFront) {
        /* the Terminal was left meanwhile: say so, ask when the person comes */
        if (!gAsk[0].told) {
            gAsk[0].told = true;
            Notify("Linux Windows\tA Linux command asks for your permission."
                   "\tChoose Linux Windows from the Application menu to answer.");
        }
        return;
    }
    if (gAsk[0].told) {                        /* the note has done its work */
        NMRec *n = &gNote[(gNoteNext + kNotes - 1) % kNotes];
        if (n->qType == 8) NMRemove(n);
        n->qType = 0;
    }
    id = gAsk[0].id;
    wc_utf8_to_mac(gAsk[0].command, mac, sizeof mac);
    gAsked--;
    memmove(gAsk, gAsk + 1, (size_t)gAsked * sizeof gAsk[0]);
    snprintf(msg, sizeof msg, "Allow the Linux command \322%.180s\323 to run as administrator?", mac);
    wm_pstr(a, msg);
    wm_pstr(b, "It can then install and remove Linux software and change any Linux file. "
               "Mac OS and your disks are out of its reach.");
    memset(&p, 0, sizeof p);
    p.movable = true;
    p.defaultText = "\pDon\325t Allow";
    p.cancelText = "\pAllow";
    p.defaultButton = kAlertStdAlertOKButton;
    p.cancelButton = 0;
    ShowAlert(kAlertCautionAlert, a, b, &p, &hit);
    if (!(c = wm_conn(&gBridge))) return;      /* no answer is a no */
    wm_done(&gBridge, eb_linux_allow(c, id, hit == kAlertStdAlertCancelButton, &open));
}

/* One event from the window server. */
static int ShapeFor(const char *n);
static unsigned gDragging;
static void ApplyCursor(void);
static Boolean AppPointer(const la_pointer *p, Point hot);

static void Event(void *user, const char *line)
{
    la_event e;
    Win *x;
    (void)user;
    switch (la_parse(line, &e)) {
    case LA_HELLO:
        /* a fresh window server: start afresh */
        ForgetAll();
        gUp = true;
        gLoadApps = true; /* after the poll: its reply is still being read from the shared buffer */
        Out("screen %d %d", qd.screenBits.bounds.right, qd.screenBits.bounds.bottom);
        gGiveClip = true; /* a new server has an empty clipboard */
        gKchr = -99999;   /* and the default keyboard layout and repeat */
        gRepThresh = gKeyThresh = -1;
        gGiveTries = 0;
        gScrapSeen = -1;
        gClipWanted = gClipHave = 0;    /* a new encored counts copies from 1 again */
        break;
    case LA_DOWN:
        if (gUp) ForgetAll();
        gUp = false;
        break;
    case LA_NEW:
        NewWin(&e);
        break;
    case LA_TITLE:
        if ((x = Find(e.id)) && !x->popup) SetTitleUtf8(x->w, e.text);
        break;
    case LA_SIZE:
        SizeWin(&e);
        break;
    case LA_DIALOG:
        MakeDialog(&e);
        break;
    case LA_APP:
        if ((x = Find(e.id))) snprintf(x->app, sizeof x->app, "%.63s", e.text);
        break;
    case LA_FAILED: {
        int i;
        char msg[320];
        const char *name = e.text;
        for (i = 0; i < gAppCount; i++)
            if (!strcmp(gAppIds[i], e.text)) {
                Str255 s;
                static char n[64];
                GetMenuItemText(gApps, (short)(i + 1), s);
                memcpy(n, s + 1, s[0]);
                n[s[0]] = 0;
                name = n;
            }
        snprintf(msg, sizeof msg, "The application \322%s\323 could not be opened.", name);
        /* shown after the poll: a modal alert inside the poll's callback
           left its own clicks unanswered (found on 9.2.2) */
        snprintf(gAlert, sizeof gAlert, "%s", msg);
        break;
    }
    case LA_CRASHED: {
        /* as Mac OS says it of its own applications */
        int i;
        const char *name = e.text;
        static char n[64];
        for (i = 0; i < gAppCount; i++)
            if (!strcmp(gAppIds[i], e.text)) {
                Str255 s;
                GetMenuItemText(gApps, (short)(i + 1), s);
                memcpy(n, s + 1, s[0]);
                n[s[0]] = 0;
                name = n;
            }
        snprintf(gCrash, sizeof gCrash, "The application \322%.150s\323 has unexpectedly quit, "
                 "because an error of type %d occurred.", name, la_crash_type(e.x));
        break;
    }
    case LA_CURSOR:
        /* for the window under the pointer (the event names it) */
        if (e.image) {
            /* A and B take turns, so that a new picture is a new shape */
            Point hot;
            hot.h = (short)e.x;
            hot.v = (short)e.y;
            if (la_parse_pointer(e.image, &gPointer) || !AppPointer(&gPointer, hot)) gShape = kThemeArrowCursor;
            else gShape = gShape == kPictureA ? kPictureB : kPictureA;
        } else {
            gShape = ShapeFor(e.text);
        }
        ApplyCursor();
        break;
    case LA_DRAGGING:
        gDragging = e.id;
        break;
    case LA_OPENED:
        AppToFront(e.text);
        break;
    case LA_LINK:
        snprintf(gLink, sizeof gLink, "%s", e.image);
        break;
    case LA_DOCUMENT:
        snprintf(gDocument, sizeof gDocument, "%s", e.image);
        break;
    case LA_MENUS:
        am_changed(e.text);             /* fetched after the poll (AppMenus) */
        break;
    case LA_CHANGED:
        if (gChangedCount < kChanged) snprintf(gChanged[gChangedCount++], sizeof gChanged[0], "%s", e.image);
        break;
    case LA_TRASH:
        if (gTrashed < kTrash) snprintf(gTrash[gTrashed++], sizeof gTrash[0], "%s", e.image);
        break;
    case LA_FOCUSED:
        gFocused = e.id;
        break;
    case LA_REFUSED:
        SysBeep(10);
        break;
    case LA_CLIP:
        /* fetched after the poll: no Bridge call inside its callback */
        gClipWanted = e.id;
        gClipPicture = false;
        break;
    case LA_PICTURE:
        gClipWanted = e.id;
        gClipPicture = true;
        break;
    case LA_APPS:
        gLoadApps = true;       /* after the poll, as for LA_HELLO */
        break;
    case LA_ASK:
        if (gAsked < kAsks) {
            gAsk[gAsked].id = e.id;
            gAsk[gAsked].when = TickCount();
            gAsk[gAsked].told = false;
            snprintf(gAsk[gAsked].command, sizeof gAsk[0].command, "%s", e.text);
            gAsked++;
        }
        break;
    case LA_CHOOSE: {
        short i;
        for (i = 0; i < gChooses && gChoose[i] != e.id; i++) {}
        if (i == gChooses && i < kChooses) gChoose[gChooses++] = e.id;
        break;
    }
    case LA_NOTIFY:
        NewNotice(e.image);
        break;
    case LA_INUSE:          /* the sign in the Control Strip (os/sound/strip) reads it there */
        SetGestaltValue('EnIU', (long)e.id);
        break;
    case LA_GONE:
        if ((x = Find(e.id))) Forget(x);
        if (gPointerWin == e.id) { gPointerWin = 0; ApplyCursor(); }
        break;
    default:
        break;
    }
}

static int gPollCount;

static void CountEvent(void *user, const char *line)
{
    gPollCount++;
    Event(user, line);
}

/* Every question to encored stops all of Mac OS for a moment, so it is asked
   every tick only for a while after something happened (an event from either
   side); after that 15 times a second with Linux windows open, for what
   they do by themselves, and for half a minute without, as an app may be
   on its way; otherwise 4 times. (Every tick, always, took a
   sixth of a processor core with no Linux app open; 2027-01-01.) */
static unsigned long gBusyUntil;
static void Busy(void) { gBusyUntil = TickCount() + 90; }

static int OpenToplevels(void);
static short Pace(void)
{
    return !gUp ? 30 : TickCount() < gBusyUntil ? 1
         : TickCount() < gBusyUntil + 1800 || OpenToplevels() ? 4 : 15;
}

static void PollEvents(void)
{
    eb_conn *c;
    int rounds;
    /* a few batches at a time, so a burst (an app opening many windows)
       is taken in quickly without starving Mac events */
    for (rounds = 0; rounds < 4; rounds++) {
        if (!(c = wm_conn(&gBridge))) return;
        gPollCount = 0;
        if (wm_done(&gBridge, eb_linux_poll(c, CountEvent, NULL)) != EB_OK) return;
        if (gPollCount) Busy();
        if (gPollCount < 64) break;
    }
}

/* --- drawing ------------------------------------------------------------- */

/* The key colour the compositor lets Linux pixels through (macrt,
 * ui/sdl2-ws.c, WS_KEY): Mac RGB 0x0202 0xFDFD 0x0303. */
/* The size box in the content's bottom-right corner, as Mac document
 * windows have it, drawn over the Linux pixels so people can see where to
 * resize (FindWindow already answers inGrow there). Only the box: the
 * scroll-bar lines DrawGrowIcon also draws would cross the app. */
static void PaintGrow(WindowPtr w)
{
    RgnHandle save = NewRgn();
    Rect box = w->portRect;
    Win *x = ForWindow(w);
    if (!save || !x || x->popup || x->dialog) { if (save) DisposeRgn(save); return; }
    SetPort(w);
    box.left = (short)(box.right - 15);
    box.top = (short)(box.bottom - 15);
    GetClip(save);
    ClipRect(&box);
    DrawGrowIcon(w);
    SetClip(save);
    DisposeRgn(save);
}

static void PaintKey(WindowPtr w)
{
    RGBColor key = { 0x0202, 0xFDFD, 0x0303 }, black = { 0, 0, 0 };
    SetPort(w);
    RGBForeColor(&key);
    PaintRect(&w->portRect);
    RGBForeColor(&black);
    PaintGrow(w);
}

/* An alert or dialog in front gets the events; without this, the windows it
   uncovers as it moves or goes stay white until it is answered. */
Boolean PaintUnder(const EventRecord *e)
{
    WindowPtr w = (WindowPtr)e->message;
    GrafPtr port;
    if (e->what != updateEvt || !ForWindow(w)) return false;
    GetPort(&port);
    BeginUpdate(w);
    PaintKey(w);
    EndUpdate(w);
    SetPort(port);
    return true;
}

static const AlertStdAlertParamRec *gAsking;

static pascal Boolean AlertFilter(DialogPtr d, EventRecord *e, short *item)
{
    (void)d;
    PaintUnder(e);
    /* with a filter given, the alert leaves the keys to it */
    if (e->what == keyDown) {
        char ch = (char)(e->message & charCodeMask);
        short n = ch == 0x0D || ch == 0x03 ? gAsking->defaultButton
                : ch == 0x1B || (ch == '.' && (e->modifiers & cmdKey)) ? gAsking->cancelButton : 0;
        if (n) { *item = n; return true; }
    }
    return false;
}

static void ShowAlert(AlertType type, ConstStringPtr error, ConstStringPtr more, AlertStdAlertParamRec *p, short *hit)
{
    static ModalFilterUPP filter;
    const AlertStdAlertParamRec *before = gAsking;
    if (!filter) filter = NewModalFilterUPP(AlertFilter);
    p->filterProc = filter;
    gAsking = p;
    StandardAlert(type, error, more, p, hit);
    gAsking = before;
}

/* --- input --------------------------------------------------------------- */

static Point Local(WindowPtr w, Point g)
{
    GrafPtr save;
    GetPort(&save);
    SetPort(w);
    GlobalToLocal(&g);
    SetPort(save);
    return g;
}

static void Modifiers(unsigned mods)
{
    int k[4], d[4], n, i;
    mods &= LA_MOD_CMD | LA_MOD_SHIFT | LA_MOD_OPTION | LA_MOD_CONTROL;
    n = la_mod_changes(gMods, mods, k, d);
    for (i = 0; i < n; i++) Out("key %d %d", k[i], d[i]);
    gMods = mods;
}

/* The pointer over a Linux window's content, as Mac OS sees it: only
 * where that window is frontmost at the point (FindWindow), so a Mac
 * window or menu on top keeps the pointer to itself. */
/* Drawings for Linux pointers Mac OS has no like of: 16 x 16, one bit a
 * pixel, and the hot spot. The white edge is worked out (Own). */
static const struct { unsigned short row[16]; Point hot; } kOwn[] = {
    { { 0x0000, 0x0100, 0x0380, 0x07C0, 0x0FE0, 0x0100, 0x0100, 0x0100,
        0x0100, 0x0100, 0x0FE0, 0x07C0, 0x0380, 0x0100, 0x0000, 0x0000 }, { 7, 7 } },  /* up and down */
    { { 0x0000, 0x0000, 0x3F00, 0x3E00, 0x3C00, 0x3E00, 0x3700, 0x2380,
        0x01C4, 0x00EC, 0x007C, 0x003C, 0x007C, 0x00FC, 0x0000, 0x0000 }, { 7, 7 } },  /* the two diagonals */
    { { 0x0000, 0x0000, 0x00FC, 0x007C, 0x003C, 0x007C, 0x00EC, 0x01C4,
        0x2380, 0x3700, 0x3E00, 0x3C00, 0x3E00, 0x3F00, 0x0000, 0x0000 }, { 7, 8 } },
    { { 0x0000, 0x07C0, 0x1830, 0x2038, 0x2048, 0x4084, 0x4104, 0x4204,
        0x4404, 0x4804, 0x3008, 0x3008, 0x1830, 0x07C0, 0x0000, 0x0000 }, { 7, 7 } },  /* not here */
    { { 0x0000, 0x0F00, 0x30C0, 0x2040, 0x4420, 0x4420, 0x5F20, 0x4420,
        0x2440, 0x30C0, 0x0FC0, 0x0070, 0x0038, 0x001C, 0x000C, 0x0000 }, { 6, 5 } },  /* zoom in */
    { { 0x0000, 0x0F00, 0x30C0, 0x2040, 0x4020, 0x4020, 0x5F20, 0x4020,
        0x2040, 0x30C0, 0x0FC0, 0x0070, 0x0038, 0x001C, 0x000C, 0x0000 }, { 6, 5 } },  /* zoom out */
};

static void Own(int i)
{
    Cursor c;
    int y;
    for (y = 0; y < 16; y++) {
        unsigned short r = kOwn[i].row[y], near = r;
        if (y > 0) near |= kOwn[i].row[y - 1];
        if (y < 15) near |= kOwn[i].row[y + 1];
        c.data[y] = (short)r;
        c.mask[y] = (short)(near | near << 1 | near >> 1);
    }
    c.hotSpot = kOwn[i].hot;
    SetCursor(&c);
}

/* The app's own picture as a colour cursor (Inside Macintosh: Imaging With
 * QuickDraw, CCrsr), one byte a pixel with a colour table of its own.
 * Built once and changed in place: a new crsrID and crsrXValid 0 have
 * QuickDraw look at it again. */
static Boolean AppPointer(const la_pointer *p, Point hot)
{
    CCrsrPtr c;
    PixMapPtr m;
    CTabPtr t;
    long seed, id;
    int i;
    if (!gPicture) {
        CCrsrHandle h = (CCrsrHandle)NewHandleClear(sizeof(CCrsr));
        Handle map = NewHandleClear(sizeof(PixMap)), data = NewHandleClear(256);
        Handle x = NewHandleClear(2);
        Handle tab = NewHandleClear((long)(sizeof(ColorTable) + 255 * sizeof(ColorSpec)));
        if (!h || !map || !data || !x || !tab) {
            if (h) DisposeHandle((Handle)h);
            if (map) DisposeHandle(map);
            if (data) DisposeHandle(data);
            if (x) DisposeHandle(x);
            if (tab) DisposeHandle(tab);
            return false;
        }
        (**h).crsrType = (short)0x8001;
        (**h).crsrMap = (PixMapHandle)map;
        (**h).crsrData = data;
        (**h).crsrXData = x;
        m = *(PixMapHandle)map;
        m->rowBytes = (short)(0x8000 | 16);
        SetRect(&m->bounds, 0, 0, 16, 16);
        m->hRes = m->vRes = 72L << 16;
        m->pixelSize = 8;
        m->cmpCount = 1;
        m->cmpSize = 8;
        m->pmTable = (CTabHandle)tab;
        gPicture = h;
    }
    seed = GetCTSeed();                 /* these may move memory */
    id = GetCTSeed();
    c = *gPicture;
    for (i = 0; i < 16; i++) {
        c->crsr1Data[i] = (short)p->black[i];
        c->crsrMask[i] = (short)p->mask[i];
    }
    c->crsrHotSpot = hot;
    c->crsrXValid = 0;
    c->crsrID = id;
    BlockMoveData(p->pixel, *c->crsrData, 256);
    t = *(**c->crsrMap).pmTable;
    t->ctSeed = seed;
    t->ctSize = (short)(p->colours - 1);
    for (i = 0; i < p->colours; i++) {
        t->ctTable[i].value = (short)i;
        t->ctTable[i].rgb.red = (unsigned short)(p->colour[i][0] * 257);
        t->ctTable[i].rgb.green = (unsigned short)(p->colour[i][1] * 257);
        t->ctTable[i].rgb.blue = (unsigned short)(p->colour[i][2] * 257);
    }
    return true;
}

/* A Linux cursor name (CSS cursor names, from the app through
 * cursor-shape-v1; "none" for none) as the nearest Mac OS theme cursor or
 * a drawing of ours. */
static int ShapeFor(const char *n)
{
    static const struct { const char *name; int shape; } map[] = {
        { "text", kThemeIBeamCursor }, { "vertical-text", kThemeIBeamCursor },
        { "pointer", kThemePointingHandCursor },
        { "grab", kThemeOpenHandCursor }, { "grabbing", kThemeClosedHandCursor },
        { "move", kThemeClosedHandCursor }, { "all-scroll", kThemeOpenHandCursor },
        { "wait", kThemeWatchCursor }, { "progress", kThemeWatchCursor },
        { "crosshair", kThemeCrossCursor }, { "cell", kThemePlusCursor },
        { "ew-resize", kThemeResizeLeftRightCursor },
        { "col-resize", kThemeResizeLeftRightCursor },
        { "e-resize", kThemeResizeLeftRightCursor },
        { "w-resize", kThemeResizeLeftRightCursor },
        { "copy", kThemeCopyArrowCursor }, { "alias", kThemeAliasArrowCursor },
        { "context-menu", kThemeContextualMenuArrowCursor },
        { "ns-resize", kOwnPointer }, { "row-resize", kOwnPointer },
        { "n-resize", kOwnPointer }, { "s-resize", kOwnPointer },
        { "nwse-resize", kOwnPointer + 1 }, { "nw-resize", kOwnPointer + 1 },
        { "se-resize", kOwnPointer + 1 }, { "nesw-resize", kOwnPointer + 2 },
        { "ne-resize", kOwnPointer + 2 }, { "sw-resize", kOwnPointer + 2 },
        { "not-allowed", kOwnPointer + 3 }, { "no-drop", kOwnPointer + 3 },
        { "zoom-in", kOwnPointer + 4 }, { "zoom-out", kOwnPointer + 5 },
        { "none", -1 },
    };
    unsigned i;
    for (i = 0; i < sizeof map / sizeof map[0]; i++)
        if (!strcmp(n, map[i].name)) return map[i].shape;
    return kThemeArrowCursor;   /* default and the rest */
}

/* The app's cursor while the pointer is over its content and we are in
 * front; the arrow everywhere else (title bars, other programs). */
static void ApplyCursor(void)
{
    int want = (gInFront && gPointerWin) ? gShape : kThemeArrowCursor;
    if (want == gShown) return;
    if (gShown == -1) ShowCursor();
    if (want == -1) HideCursor();
    else if (want >= kPictureA) SetCCursor(gPicture);
    else if (want >= kOwnPointer) Own(want - kOwnPointer);
    else SetThemeCursor((UInt32)want);
    gShown = want;
}

/* The arrow, whatever the app shows: a drag of Mac OS's begins. */
static void ApplyArrow(void)
{
    if (gShown == -1) ShowCursor();
    SetThemeCursor(kThemeArrowCursor);
    gShown = kThemeArrowCursor;
}

static void Motion(Point g)
{
    WindowPtr w;
    Win *x;
    short part = FindWindow(g, &w);
    if (part == inContent && (x = ForWindow(w))) {
        Point l = Local(w, g);
        Out("motion %u %d %d", x->id, l.h, l.v);
        gPointerWin = x->id;
    } else if (gPointerWin) {
        Out("leave");
        gPointerWin = 0;
    }
    ApplyCursor();
}

/* --- dragging out of a Linux window ---------------------------------------- */

static unsigned gDragging;      /* what an app drags at the moment, 0: nothing */

typedef struct { DragRef drag; short items; RgnHandle rgn; Point at; } Outgoing;

/* "VOLUME:FOLDER:NAME", full names, as the file Mac OS knows. A name that
   is too long for Mac OS is the one entry that begins the same and has "#"
   (netatalk's way of cutting it). */
static Boolean SpecFor(const char *utf8, FSSpec *out)
{
    char mac[1024];
    char *part, *next;
    HParamBlockRec v;
    Str255 name;
    short vRef;
    long dir = 2;
    wc_utf8_to_mac(utf8, mac, sizeof mac);
    if (!(next = strchr(mac, ':'))) return false;
    *next++ = 0;
    wm_pstr(name, mac);
    name[++name[0]] = ':';
    memset(&v, 0, sizeof v);
    v.volumeParam.ioNamePtr = name;
    v.volumeParam.ioVolIndex = -1;
    if (PBHGetVInfoSync(&v) != noErr) return false;
    vRef = v.volumeParam.ioVRefNum;
    for (part = next; part; part = next) {
        CInfoPBRec pb;
        size_t n;
        if ((next = strchr(part, ':'))) *next++ = 0;
        n = strlen(part);
        if (!n) return false;
        memset(&pb, 0, sizeof pb);
        pb.hFileInfo.ioNamePtr = name;
        pb.hFileInfo.ioVRefNum = vRef;
        if (n <= 31) {
            wm_pstr(name, part);
            pb.hFileInfo.ioDirID = dir;
            if (PBGetCatInfoSync(&pb) != noErr) return false;
        } else {
            short idx, fits = 0, which = 0;
            for (idx = 1; ; idx++) {
                int hash;
                name[0] = 0;
                pb.hFileInfo.ioFDirIndex = idx;
                pb.hFileInfo.ioDirID = dir;
                if (PBGetCatInfoSync(&pb) != noErr) break;
                for (hash = name[0]; hash > 0 && name[hash] != '#'; hash--) {}
                if (hash > 1 && !memcmp(name + 1, part, (size_t)hash - 1)) fits++, which = idx;
            }
            if (fits != 1) return false;
            pb.hFileInfo.ioFDirIndex = which;
            pb.hFileInfo.ioDirID = dir;
            if (PBGetCatInfoSync(&pb) != noErr) return false;
        }
        if (next) {
            if (!(pb.hFileInfo.ioFlAttrib & 0x10)) return false;
            dir = pb.dirInfo.ioDrDirID;
        } else {
            return FSMakeFSSpec(vRef, dir, name, out) == noErr;
        }
    }
    return false;
}

/* A document a Linux app wants opened whose kind a Mac program opens: the
   Finder opens it, as by a double-click, so a program the person chose for
   it counts. Only if it is of the type that kind has (the PC says which):
   a Linux app must not start Mac programs this way. */
static void OpenInMac(void)
{
    char type[8], path[1024], name[256], msg[320];
    char *rest = strchr(gDocument, ' ');
    FSSpec spec;
    FInfo fi;
    OSErr e = fnfErr;
    path[0] = 0;
    if (rest) {
        *rest++ = 0;
        la_decode(gDocument, type, sizeof type);
        la_decode(rest, path, sizeof path);
        if (strlen(type) == 4 && SpecFor(path, &spec) && (e = FSpGetFInfo(&spec, &fi)) == noErr)
            e = memcmp(&fi.fdType, type, 4) || (fi.fdFlags & 0x8000) ? paramErr
                : FinderDoes(kCoreEventClass, kAEOpenDocuments, &spec);
    }
    gDocument[0] = 0;
    if (e == noErr) return;
    rest = strrchr(path, ':');
    wc_utf8_to_mac(rest ? rest + 1 : path, name, sizeof name);
    snprintf(msg, sizeof msg, "\322%.200s\323 could not be opened in Mac OS.", name);
    SelfToFront();
    LaunchAlert(msg, e == paramErr ? "It is not the kind of document that its name says." :
                     "It was not found on the disks of Mac OS.");
}

/* The Finder moves what Linux apps threw away to the Trash. What it does
   not take goes back to the Linux trash by itself. */
static void ThrowAway(void)
{
    char path[1024];
    FSSpec spec;
    short i;
    for (i = 0; i < gTrashed; i++) {
        la_decode(gTrash[i], path, sizeof path);
        if (SpecFor(path, &spec)) FinderDoes('core', 'delo', &spec);
    }
    gTrashed = 0;
}

/* The Finder looks again at folders of the PC's disks that changed without
   it, in which it may have a window open. */
static void UpdateFolders(void)
{
    char path[1024];
    FSSpec spec;
    short i;
    for (i = 0; i < gChangedCount; i++) {
        la_decode(gChanged[i], path, sizeof path);
        if (SpecFor(path, &spec)) FinderDoes('fndr', 'fupd', &spec);
    }
    gChangedCount = 0;
}

/* An outline to drag: a file's icon and name, or a line of text */
static void Outline(Outgoing *o, DragItemRef item, short w, short h)
{
    Rect r;
    RgnHandle a = NewRgn(), b = NewRgn();
    SetRect(&r, (short)(o->at.h - w / 2), (short)(o->at.v - h / 2 + 18 * (o->items - 1)),
            (short)(o->at.h + w / 2), (short)(o->at.v + h / 2 + 18 * (o->items - 1)));
    SetDragItemBounds(o->drag, item, &r);
    if (a && b) {
        RectRgn(a, &r);
        CopyRgn(a, b);
        InsetRgn(b, 1, 1);
        DiffRgn(a, b, a);
        UnionRgn(o->rgn, a, o->rgn);
    }
    if (a) DisposeRgn(a);
    if (b) DisposeRgn(b);
}

static void DragFile(void *user, const char *path)
{
    Outgoing *o = (Outgoing *)user;
    HFSFlavor f;
    FInfo fi;
    CInfoPBRec pb;
    memset(&f, 0, sizeof f);
    if (o->items >= kMaxDocs || !SpecFor(path, &f.fileSpec)) return;
    memset(&pb, 0, sizeof pb);
    pb.hFileInfo.ioNamePtr = f.fileSpec.name;
    pb.hFileInfo.ioVRefNum = f.fileSpec.vRefNum;
    pb.hFileInfo.ioDirID = f.fileSpec.parID;
    if (PBGetCatInfoSync(&pb) == noErr && (pb.hFileInfo.ioFlAttrib & 0x10)) {
        f.fileType = 'fold';
        f.fileCreator = 'MACS';
    } else if (FSpGetFInfo(&f.fileSpec, &fi) == noErr) {
        f.fileType = fi.fdType;
        f.fileCreator = fi.fdCreator;
        f.fdFlags = fi.fdFlags;
    }
    if (AddDragItemFlavor(o->drag, (DragItemRef)(o->items + 1), flavorTypeHFS, &f, sizeof f, 0) != noErr) return;
    o->items++;
    Outline(o, (DragItemRef)o->items, 32, 32);
}

/* The pointer has left the Linux windows with something of an app's: from
   here on it is a drag of Mac OS's. True when there was one; the button is
   up again then. The event stays the click in our window: the Drag Manager
   finds the sender by it (with the place outside it answered procNotFound,
   and SimpleText crashed). */
static Boolean DragOut(const EventRecord *ev)
{
    static char utf8[65536 + 1], mac[65536 + 1];
    Outgoing o;
    eb_conn *c;
    unsigned serial = gDragging;
    Boolean done = false;
    gDragging = 0;
    if (!gDrags || !(c = wm_conn(&gBridge)) || NewDrag(&o.drag) != noErr) return false;
    o.items = 0;
    o.at = ev->where;           /* the outline moves from there to the pointer */
    o.rgn = NewRgn();
    if (o.rgn && wm_done(&gBridge, eb_linux_drag_get(c, serial, DragFile, &o, utf8, sizeof utf8)) == EB_OK) {
        if (!o.items && utf8[0]) {
            size_t n = la_clip_to_mac(utf8, mac, sizeof mac);
            if (AddDragItemFlavor(o.drag, 1, 'TEXT', mac, (Size)n, 0) == noErr) {
                o.items = 1;
                Outline(&o, 1, 80, 14);
            }
        }
        if (o.items) {
            ApplyArrow();
            TrackDrag(o.drag, ev, o.rgn);
            done = true;
        }
    }
    if (o.rgn) DisposeRgn(o.rgn);
    DisposeDrag(o.drag);
    return done;
}

/* A click in a Linux window's content: pressed, followed while held (the
 * app sees drags), released. Control-click is the right button. What an app
 * drags out of the Linux windows goes on as a drag of Mac OS's. */
static void ContentClick(Win *x, const EventRecord *ev)
{
    int btn = (ev->modifiers & controlKey) ? kBTN_RIGHT : kBTN_LEFT;
    unsigned id = x->id;
    unsigned long poll = 0;
    Point last = ev->where, now;
    Modifiers(ev->modifiers & ~controlKey);
    Motion(ev->where);
    Out("button %d 1", btn);
    Send();
    gDragging = 0;
    while (StillDown()) {
        GetMouse(&now);
        SetPort(x->w);
        LocalToGlobal(&now);
        if (now.h != last.h || now.v != last.v) {
            Point l = Local(x->w, now);
            Out("motion %u %d %d", x->id, l.h, l.v);
            Send();
            last = now;
        }
        if (gDragging) {
            WindowPtr w;
            if (FindWindow(now, &w) != inContent || !ForWindow(w)) {
                if (DragOut(ev)) break;
            }
        } else if (TickCount() >= poll) {
            /* has a drag begun? (and whatever else happens meanwhile) */
            poll = TickCount() + 6;
            PollEvents();
            if (!(x = Find(id))) break;         /* the window is gone */
        }
    }
    Out("button %d 0", btn);
    Send();
    gDragging = 0;
}

/* Whether this program is the frontmost process. Asked rather than
 * followed through suspend/resume events, which only arrive with the
 * right SIZE flags. */
static Boolean IsFront(void)
{
    ProcessSerialNumber me, front;
    Boolean same = false;
    if (GetCurrentProcess(&me) || GetFrontProcess(&front)) return gInFront;
    SameProcess(&me, &front, &same);
    return same;
}

/* --- the clipboard -----------------------------------------------------------
 *
 * One clipboard for Mac OS and the Linux apps: text, styled text and
 * pictures. Text a
 * Linux app copies is put on the Mac clipboard straight away (encore-ws
 * reads it the moment it is copied and says "clip N"), so it is there to
 * paste in any Mac program, even after the Linux app quits. Text copied
 * in Mac OS goes to the Linux apps when this program comes to the front,
 * the moment Mac programs hand over their clipboards too (Inside
 * Macintosh: Macintosh Toolbox Essentials, Scrap Manager). The scrap
 * count tells whether the Mac clipboard changed since we last synced.
 * Pictures go the same ways: from Linux as a finished PICT, to Linux as the
 * pixels of whatever the Mac's PICT draws (encored turns them into PNG). A
 * clipboard with both is taken at its text. */

/* The watch, whatever cursor is up; ApplyCursor() ends it */
static void Watch(void)
{
    if (gShown == -1) ShowCursor();
    SetCursor(*GetCursor(watchCursor));
    gShown = -2;
}

/* The PICT at this scale in temporary memory, or NULL */
static Handle FetchPicture(uint32_t scale)
{
    eb_conn *c;
    Handle h = NULL;
    uint32_t size = 0, at = 0;
    OSErr err;
    do {
        size_t n = 0;
        uint32_t whole = 0;
        if (!(c = wm_conn(&gBridge)) ||
            wm_done(&gBridge, eb_linux_picture_get(c, scale, at, gClipU, sizeof gClipU, &n, &whole)) != EB_OK || !n ||
            (h && whole != size)) {         /* another was copied meanwhile */
            if (h) DisposeHandle(h);
            return NULL;
        }
        if (!h) {
            size = whole;
            if (!(h = TempNewHandle((long)size, &err)) || err != noErr) return NULL;
        }
        if (n > size - at) n = size - at;
        BlockMoveData(gClipU, *h + at, (long)n);
        at += (uint32_t)n;
    } while (at < size);
    return h;
}

static void TakeLinuxPicture(void)
{
    uint32_t scale;
    gClipHave = gClipWanted;
    Watch();
    /* the clipboard is kept in this program's own memory: when a picture is
       too much for it, one of half the size is better than none */
    for (scale = 1; scale <= 8; scale *= 2) {
        Handle h = FetchPicture(scale);
        long err;
        if (!h) break;
        ZeroScrap();
        HLock(h);
        err = PutScrap(GetHandleSize(h), 'PICT', *h);
        DisposeHandle(h);
        if (err == noErr) break;
    }
    gScrapSeen = InfoScrap()->scrapCount;
    ApplyCursor();
}

/* The font a line of gRunFonts names: the first of its names this Mac has */
static short RunFont(short line)
{
    const char *p = gRunFonts, *e;
    Str255 s, zero;
    short id;
    while (line-- > 0) {
        if (!(p = strchr(p, '\n'))) return kFontIDGeneva;
        p++;
    }
    for (; *p && *p != '\n'; p = *e == '\t' ? e + 1 : e) {
        char name[256], mac[256];
        size_t n = 0;
        for (e = p; *e && *e != '\t' && *e != '\n'; e++)
            if (n + 1 < sizeof name) name[n++] = *e;
        name[n] = 0;
        n = la_clip_to_mac(name, mac, sizeof mac);
        s[0] = (unsigned char)n;
        BlockMoveData(mac, s + 1, (long)n);
        GetFNum(s, &id);
        /* 0 is the system font's number and the answer for "no such font" */
        if (!id) { GetFontName(0, zero); if (!EqualString(s, zero, false, false)) continue; }
        return id;
    }
    return kFontIDGeneva;
}

/* gRuns as TextEdit's 'styl' (Inside Macintosh: Text, StScrpRec): a count,
   then 20 bytes for each run, its line height and ascent among them */
static Handle MakeStyl(size_t n)
{
    Handle h = NewHandle(2 + 20L * (long)n);
    GrafPtr port, was;
    short font, size, face;
    size_t i;
    if (!h) return NULL;
    GetPort(&was);
    GetWMgrPort(&port);
    SetPort(port);
    font = qd.thePort->txFont; size = qd.thePort->txSize; face = qd.thePort->txFace;
    HLock(h);
    la_put((unsigned char *)*h, 2, n);
    for (i = 0; i < n; i++) {
        const unsigned char *r = gRuns + i * LA_RUN;
        unsigned char *d = (unsigned char *)*h + 2 + i * 20;
        short id = RunFont((short)la_get(r + 4, 2)), pt = (short)la_get(r + 6, 2);
        FontInfo f;
        TextFont(id);
        TextSize(pt);
        TextFace(r[8] & 0x7F);
        GetFontInfo(&f);
        BlockMoveData(r, d, 4);
        la_put(d + 4, 2, (unsigned long)(f.ascent + f.descent + f.leading));
        la_put(d + 6, 2, (unsigned long)f.ascent);
        la_put(d + 8, 2, (unsigned long)(unsigned short)id);
        d[10] = r[8] & 0x7F;
        d[11] = 0;
        BlockMoveData(r + 6, d + 12, 2);
        BlockMoveData(r + 10, d + 14, 6);
    }
    HUnlock(h);
    TextFont(font); TextSize(size); TextFace(face);
    SetPort(was);
    return h;
}

/* The Mac clipboard's 'styl' as gRuns and gRunFonts; how many runs */
static size_t TakeStyl(void)
{
    Handle h = NewHandle(0);
    long off, len = h ? GetScrap(h, 'styl', &off) : 0;
    size_t n = 0, i, used = 0;
    short ids[64], fonts = 0;
    gRunFonts[0] = 0;
    if (len >= 22) {
        n = (size_t)la_get((unsigned char *)*h, 2);
        if (n > LA_RUNS_MAX || (long)n * 20 + 2 > len) n = 0;
    }
    for (i = 0; i < n; i++) {
        const unsigned char *d;
        unsigned char *r = gRuns + i * LA_RUN;
        short id, k;
        id = (short)la_get((unsigned char *)*h + 2 + i * 20 + 8, 2);
        for (k = 0; k < fonts && ids[k] != id; k++) {}
        if (k == fonts) {
            Str255 s;
            char mac[256], u[800];
            size_t m;
            GetFontName(id, s);
            BlockMoveData(s + 1, mac, s[0]);
            m = la_clip_to_linux(mac, s[0], u, sizeof u);
            if (fonts == 64 || used + m + 2 > sizeof gRunFonts) { k = 0; }
            else {
                if (fonts) gRunFonts[used++] = '\n';
                BlockMoveData(u, gRunFonts + used, (long)m);
                used += m;
                gRunFonts[used] = 0;
                ids[fonts++] = id;
            }
        }
        d = (unsigned char *)*h + 2 + i * 20;   /* GetFontName may have moved it */
        BlockMoveData(d, r, 4);
        la_put(r + 4, 2, (unsigned long)k);
        BlockMoveData(d + 12, r + 6, 2);
        r[8] = d[10];
        r[9] = 0;
        BlockMoveData(d + 14, r + 10, 6);
    }
    if (h) DisposeHandle(h);
    return n;
}

static void TakeLinuxClip(void)
{
    eb_conn *c;
    uint32_t serial = 0, styled = 0;
    size_t n, runs = 0;
    Handle styl;
    if (gClipWanted == gClipHave) return;
    if (gClipPicture) { TakeLinuxPicture(); return; }
    if (!(c = wm_conn(&gBridge))) return;
    if (wm_done(&gBridge, eb_linux_clip_get(c, gClipU, sizeof gClipU, &serial)) != EB_OK) return;
    gClipHave = gClipWanted;
    if (!(c = wm_conn(&gBridge)) ||
        wm_done(&gBridge, eb_linux_clip_style(c, gRuns, sizeof gRuns, &runs, gRunFonts, sizeof gRunFonts, &styled)) != EB_OK ||
        styled != serial) runs = 0;
    runs /= LA_RUN;
    n = la_styled_to_mac(gClipU, gClipM, sizeof gClipM, gRuns, &runs);
    ZeroScrap();
    PutScrap((long)n, 'TEXT', gClipM);
    if (runs && (styl = MakeStyl(runs)) != NULL) {
        HLock(styl);
        PutScrap(GetHandleSize(styl), 'styl', *styl);
        DisposeHandle(styl);
    }
    gScrapSeen = InfoScrap()->scrapCount;
}

static Boolean IsFront(void);

/* Draws the Mac's picture and sends its pixels. */
static void GivePicture(PicHandle pic)
{
    Rect r = (*pic)->picFrame;
    long w = r.right - r.left, h = r.bottom - r.top, x, y = 0, at = 0;
    GWorldPtr gw, port;
    GDHandle dev;
    PixMapHandle pm;
    if (w <= 0 || h <= 0) return;
    while (w > 4096 || h > 4096 || w * h > 4L << 20) { w = (w + 1) / 2; h = (h + 1) / 2; }
    SetRect(&r, 0, 0, (short)w, (short)h);
    if (NewGWorld(&gw, 32, &r, NULL, NULL, useTempMem) != noErr) return;
    Watch();
    GetGWorld(&port, &dev);
    SetGWorld(gw, NULL);
    pm = GetGWorldPixMap(gw);
    if (LockPixels(pm)) {
        long rowBytes = (*pm)->rowBytes & 0x3FFF;
        RGBColor black = { 0, 0, 0 }, white = { 0xFFFF, 0xFFFF, 0xFFFF };
        RGBForeColor(&black);
        RGBBackColor(&white);
        EraseRect(&r);
        DrawPicture(pic, &r);
        while (y < h) {
            unsigned char *out = (unsigned char *)gClipU;
            uint32_t done = 0;
            eb_conn *c;
            while (y < h && (char *)out - gClipU + 3 * w <= 54000) {
                const unsigned char *p = (const unsigned char *)GetPixBaseAddr(pm) + y * rowBytes;
                for (x = 0; x < w; x++, p += 4) { *out++ = p[1]; *out++ = p[2]; *out++ = p[3]; }
                y++;
            }
            if (!(c = wm_conn(&gBridge)) ||
                wm_done(&gBridge, eb_linux_picture_put(c, (uint32_t)w, (uint32_t)h, (uint32_t)at, gClipU,
                                                       (size_t)((char *)out - gClipU), &done)) != EB_OK) break;
            at += (char *)out - gClipU;
        }
        UnlockPixels(pm);
    }
    SetGWorld(port, dev);
    DisposeGWorld(gw);
    ApplyCursor();
}

static void GiveMacClip(void)
{
    eb_conn *c;
    Handle h;
    long off, len;
    short count = InfoScrap()->scrapCount;
    gGiveClip = false;
    /* only the frontmost program can read another's clipboard (the
       Scrap Manager answers memFullErr in the background) */
    if (count == gScrapSeen || !gUp || !IsFront()) return;
    if (!(h = NewHandle(0))) return;
    len = GetScrap(h, 'TEXT', &off);
    if (len == memFullErr && ++gGiveTries < 5) {
        /* not handed over yet: again in half a second */
        gGiveClip = true;
        gGiveAt = TickCount() + 30;
    } else if (len > 0) {
        size_t runs = TakeStyl();
        while (runs && la_get(gRuns + (runs - 1) * LA_RUN, 4) >= kClipMax) runs--;  /* cut off with the text */
        HLock(h);
        /* at most kClipMax bytes of UTF-8 come out of it */
        la_styled_to_linux(*h, (size_t)(len > kClipMax ? kClipMax : len), gClipU, sizeof gClipU, gRuns, &runs);
        HUnlock(h);
        /* always sent: no runs take back those of a text that never came */
        if ((c = wm_conn(&gBridge)) != NULL)
            wm_done(&gBridge, eb_linux_clip_style_put(c, gRuns, runs * LA_RUN, gRunFonts));
        if ((c = wm_conn(&gBridge)) && wm_done(&gBridge, eb_linux_clip_set(c, gClipU)) == EB_OK)
            gScrapSeen = count;
    } else {
        gScrapSeen = count; /* neither text nor a picture: leave Linux's alone */
        if (GetScrap(h, 'PICT', &off) > (long)sizeof(Picture) && MemError() == noErr) GivePicture((PicHandle)h);
    }
    DisposeHandle(h);
}

static void Focus(void)
{
    Win *x;
    Boolean was = gInFront;
    gInFront = IsFront();
    if (gInFront && !was) {
        /* the program that was in front hands its clipboard to the
           Scrap Manager as it is switched out; until that is done the
           Scrap Manager answers memFullErr, so ask a moment later */
        gGiveClip = true;
        gGiveAt = TickCount() + 10;
        gGiveTries = 0;
    }
    x = gInFront ? ForWindow(FrontDoc()) : NULL;
    Out("focus %u", x && !x->popup ? x->id : 0);
    ApplyCursor();
}

/* The character a key event brings when it is not simply its key's: Mac OS
 * composes accents itself (Option-e, or the circumflex key of a French
 * keyboard, sends nothing; the "e" after it comes as an accented one), and
 * Option gives the layout's special characters. 0 for everything the app
 * should see as the key it is. */
static long Composed(const EventRecord *ev)
{
    static UInt32 none;
    unsigned char c = (unsigned char)(ev->message & charCodeMask);
    long own;
    char u[8];
    if ((ev->modifiers & (cmdKey | controlKey)) || c < 0x20 || c == 0x7F) return 0;
    none = 0;                               /* no dead key before it */
    own = KeyTranslate((void *)GetScriptManagerVariable(smKCHRCache),
                       (UInt16)((ev->modifiers & 0xFF00 & ~btnState) | ((ev->message & keyCodeMask) >> 8)), &none);
    own = own & 0xFF ? own & 0xFF : (own >> 16) & 0xFF;
    if (own == c && !(ev->modifiers & optionKey)) return 0;
    wc_mac_to_utf8((const char *)&c, 1, u, sizeof u);
    return la_code_point(u);
}

/* The keys the app knows are down: only their release is sent, not that of a
   dead key, which brought no key down, or of one that became a character */
static unsigned char gDown[16];

static void Key(const EventRecord *ev, int down)
{
    int mac = (int)((ev->message & keyCodeMask) >> 8) & 127, code = la_linux_key(mac);
    unsigned char bit = (unsigned char)(1 << (mac & 7)), *held = &gDown[mac >> 3];
    Win *x = ForWindow(FrontDoc());
    long c;
    if (!x || !code) return;
    if (down && (c = Composed(ev)) != 0) {
        Modifiers(ev->modifiers & ~optionKey);
        Out("char %ld", c);
        return;
    }
    if (down && (ev->modifiers & cmdKey) && (ev->message & charCodeMask) > ' ' && (ev->message & charCodeMask) < 0x7F) {
        /* A shortcut, once: apps repeat a key until they hear that it is up,
           and with the Mac busy opening a window that can take a while
           (Command-O opened dialog upon dialog, 2027-01-01). */
        Modifiers(ev->modifiers);
        Out("key %d 1", code);
        Out("key %d 0", code);
        return;
    }
    if (down) *held |= bit;
    else if (*held & bit) *held &= (unsigned char)~bit;
    else return;
    Modifiers(ev->modifiers);
    Out("key %d %d", code, down);
}

/* --- menus --------------------------------------------------------------- */

static MenuHandle gApple;

static void About(void)
{
    Str255 a, b;
    AlertStdAlertParamRec p;
    short hit;
    wm_pstr(a, "Linux Windows 0.1");
    wm_pstr(b, "Linux applications in Mac OS windows, from EncoreOS. By Techniix.");
    memset(&p, 0, sizeof p);
    p.movable = true;
    p.defaultText = (ConstStringPtr)-1;
    p.defaultButton = kAlertStdAlertOKButton;
    ShowAlert(kAlertNoteAlert, a, b, &p, &hit);
}

/* The app's own menus while its window is in front, else File and Edit */
static void AppMenus(void)
{
    Win *x = gInFront ? ForWindow(FrontDoc()) : NULL;
    const char *app = x ? x->app : "";
    Boolean was = am_shown(), is;
    Str255 name;
    short i;
    if (!am_wanted(app)) return;
    name[0] = 0;
    for (i = 0; i < gAppCount; i++) if (!strcmp(gAppIds[i], app)) GetMenuItemText(gApps, (short)(i + 1), name);
    am_name(name);
    is = am_show(app, kAppsMenu);
    if (is && !was) {
        DeleteMenu(kFileMenu);
        DeleteMenu(kEditMenu);
    } else if (!is && was) {
        InsertMenu(gFile, kAppsMenu);
        InsertMenu(gEdit, kAppsMenu);
    }
    if (is || was) DrawMenuBar();
}

static void CloseFront(void)
{
    Win *x = ForWindow(FrontDoc());
    if (x && !x->popup) Out("close %u", x->id);
}

static void Menu(long m)
{
    short menu = (short)(m >> 16), item = (short)(m & 0xFFFF);
    if (menu == kAppleMenu) {
        if (item == 1) { if (!am_about()) About(); }
        else {
            Str255 name;
            GetMenuItemText(gApple, item, name);
            OpenDeskAcc(name);
        }
    } else if (am_choose(menu, item)) {
    } else if (menu == kAppsMenu) {
        /* started directly: opening its icon from here (OpenStub, through
           the Finder or LaunchApplication) starts the app, but the icon's
           process then leaves at once (tests on 9.2.2, 2026-12-20); opened
           from the Finder by the person it stays. To find out why. */
        if (item >= 1 && item <= gAppCount) Out("launch %s", gAppIds[item - 1]);
        else if (item == CountMItems(gApps) - 1) {
            GetLinuxApps(&gBridge);
            LoadApps();
        } else if (item == CountMItems(gApps)) {
            Win *x = ForWindow(FrontDoc());
            LinuxAppSettings(&gBridge, x ? x->app : "");
        }
    } else if (menu == kEditMenu) {
        /* Linux key codes: Z 44, X 45, C 46, V 47, A 30, Delete 111 */
        static const short keys[] = { 0, 44, 0, 45, 46, 47, 111, 0, 30 };
        Win *x = ForWindow(FrontDoc());
        if (x && item > 0 && item < (short)(sizeof keys / sizeof keys[0]) && keys[item]) {
            Boolean ctrl = keys[item] != 111;
            if (ctrl) Out("key 29 1");
            Out("key %d 1", keys[item]);
            Out("key %d 0", keys[item]);
            if (ctrl) Out("key 29 0");
        }
    } else if (menu == kFileMenu) {
        /* New, Open..., Save, Save As..., Print... are the app's own
           shortcuts (Control-N, O, S, Shift-Control-S, P); Close closes
           the window as its close box does */
        static const short keys[] = { 0, 49, 24, 0, 0, 31, 31, 0, 25 };
        Win *x = ForWindow(FrontDoc());
        if (item == kFileClose) CloseFront();
        else if (item == kFileGetApps) {
            GetLinuxApps(&gBridge);
            LoadApps();
        } else if (item == kFileQuit) gQuit = true;
        else if (x && item > 0 && item < (short)(sizeof keys / sizeof keys[0]) && keys[item]) {
            Boolean shift = item == kFileSaveAs;
            Out("key 29 1");
            if (shift) Out("key 42 1");
            Out("key %d 1", keys[item]);
            Out("key %d 0", keys[item]);
            if (shift) Out("key 42 0");
            Out("key 29 0");
        }
    }
    HiliteMenu(0);
}

/* Quit (Shut Down and Restart send it to every application): Linux apps
 * are asked to close their windows, as their close boxes do, and the Quit
 * is answered only once they have, so an app that asks whether to save a
 * document can do so in its Mac window while Mac OS waits, as a Mac app
 * would. If windows are still open after 30 seconds (the person is still
 * answering, or an app does not close), Quit is answered "cancelled": the
 * shut-down stops and the apps stay, as when a Mac app's Save dialog is
 * cancelled (AESuspendTheCurrentEvent / AEResumeTheCurrentEvent). */
#define kQuitWait (30L * 60)
static AppleEvent gQuitEvt, gQuitReply;
static Boolean gQuitPending, gQuitTold;     /* told by another program, not by the person */
static unsigned long gQuitGiveUp;

static int OpenToplevels(void)
{
    int i, n = 0;
    for (i = 0; i < kMaxWins; i++)
        if (gWins[i].used && !gWins[i].popup) n++;
    return n;
}

/* To Mac OS the PC's disks and Linux Home are file servers, and when it
   restarts or shuts down the Finder deletes what is in the Trash from a file
   server. Nobody expects that of a disk in the PC, so the PC keeps those
   files meanwhile and has the Finder put them into the Trash again after the
   start (host/encored/src/trash.rs). Mac OS tells programs to quit before
   the Finder does this, and waits for them; here and not in EncoreOS Disks,
   as background programs are not told. */
static void KeepTrash(void)
{
    short vol;
    for (vol = 1; vol < 64; vol++) {
        HParamBlockRec v;
        Str255 name;
        CInfoPBRec pb;
        short vRefNum, idx, went = 0;
        Boolean some = false;
        long dir;
        memset(&v, 0, sizeof v);
        name[0] = 0;
        v.volumeParam.ioNamePtr = name;
        v.volumeParam.ioVolIndex = vol;
        if (PBHGetVInfoSync(&v) != noErr) break;
        if (FindFolder(v.volumeParam.ioVRefNum, kTrashFolderType, false, &vRefNum, &dir) != noErr ||
            vRefNum != v.volumeParam.ioVRefNum) continue;
        /* "Trash Can #N" on a file server, "Trash" on a disk of Mac OS's */
        memset(&pb, 0, sizeof pb);
        pb.dirInfo.ioNamePtr = name;
        pb.dirInfo.ioVRefNum = vRefNum;
        pb.dirInfo.ioFDirIndex = -1;
        pb.dirInfo.ioDrDirID = dir;
        if (PBGetCatInfoSync(&pb) != noErr || name[0] < 11 || memcmp(name + 1, "Trash Can #", 11)) continue;
        for (idx = 1; idx < 2000 && went < 5000; ) {
            static char item[3072], folder[3072];
            FSSpec f;
            long from;
            eb_conn *c;
            int r;
            memset(&pb, 0, sizeof pb);
            f.name[0] = 0;
            pb.hFileInfo.ioNamePtr = f.name;
            pb.hFileInfo.ioVRefNum = f.vRefNum = vRefNum;
            pb.hFileInfo.ioDirID = f.parID = dir;
            pb.hFileInfo.ioFDirIndex = idx;
            if (PBGetCatInfoSync(&pb) != noErr) {
                /* once more if some went: the list may have been an old one,
                   and one may have moved up past us */
                if (!some) break;
                some = false;
                idx = 1;
                continue;
            }
            /* where Put Away would bring it */
            from = pb.hFileInfo.ioFlAttrib & 0x10 ? pb.dirInfo.ioDrFndrInfo.frPutAway : pb.hFileInfo.ioFlXFndrInfo.fdPutAway;
            if (!MacPath(&f, item, sizeof item)) { idx++; continue; }
            folder[0] = 0;
            f.parID = from;
            f.name[0] = 0;
            /* "VOLUME:FOLDER:" */
            if (from >= 2 && MacPath(&f, folder, sizeof folder) && folder[0]) folder[strlen(folder) - 1] = 0;
            if (!(c = wm_conn(&gBridge))) return;
            r = wm_done(&gBridge, eb_disks_keep_trash(c, item, folder));
            if (r == EB_ERR_HOST && !strcmp(c->error, "not-on-pc")) break;     /* another server's */
            if (r != EB_OK) idx++;
            else some = true, went++;           /* and the next one moves up */
        }
    }
}

static pascal OSErr QuitEvent(const AppleEvent *e, AppleEvent *r, long refcon)
{
    int i;
    (void)refcon;
    if (gQuitPending) return noErr;
    if (!gUp || !OpenToplevels() || AESuspendTheCurrentEvent((AppleEvent *)e) != noErr) {
        gQuit = gQuitTold = true;
        return noErr;
    }
    for (i = 0; i < kMaxWins; i++)
        if (gWins[i].used && !gWins[i].popup) Out("close %u", gWins[i].id);
    Send();
    gQuitEvt = *e;
    gQuitReply = *r;
    gQuitPending = true;
    gQuitGiveUp = TickCount() + kQuitWait;
    return noErr;
}

/* The suspended Quit, once the Linux windows are gone or the wait is over. */
static void FinishQuit(void)
{
    if (!gQuitPending) return;
    if (OpenToplevels() && gUp && TickCount() < gQuitGiveUp) return;
    if (OpenToplevels() && gUp) {
        short err = userCanceledErr;
        AEPutParamPtr(&gQuitReply, keyErrorNumber, 'shor', &err, sizeof err);   /* typeShortInteger */
    } else {
        gQuit = gQuitTold = true;
    }
    AEResumeTheCurrentEvent(&gQuitEvt, &gQuitReply, (AEEventHandlerUPP)0, 0);   /* kAENoDispatch */
    gQuitPending = false;
}

/* --- the event loop -------------------------------------------------------- */

static void MouseDown(EventRecord *ev)
{
    WindowPtr w;
    Win *x;
    short part = FindWindow(ev->where, &w);
    x = ForWindow(w);
    switch (part) {
    case inMenuBar:
        LoadApps();          /* apps installed or removed since */
        if (am_refresh(kAppsMenu)) {
            if (!am_shown()) {          /* it has none any more */
                InsertMenu(gFile, kAppsMenu);
                InsertMenu(gEdit, kAppsMenu);
            }
            DrawMenuBar();
        }
        Menu(MenuSelect(ev->where));
        break;
    case inSysWindow:
        SystemClick(ev, w);
        break;
    case inDrag:
        DragWindow(w, ev->where, &qd.screenBits.bounds);
        if (x) Place(x, false);
        break;
    case inGrow:
        if (x && !x->popup) {
            Rect lim;
            long sz;
            SetRect(&lim, 80, 60, 32000, 32000);
            if ((sz = GrowWindow(w, ev->where, &lim))) {
                SizeWindow(w, (short)(sz & 0xFFFF), (short)(sz >> 16), true);
                Out("configure %u %d %d", x->id, (short)(sz & 0xFFFF), (short)(sz >> 16));
            }
        }
        break;
    case inGoAway:
        if (x && TrackGoAway(w, ev->where)) Out("close %u", x->id);
        break;
    case inZoomIn:
    case inZoomOut:
        if (x && TrackBox(w, ev->where, part)) {
            SetPort(w);
            ZoomWindow(w, part, false);
            Place(x, false);
            Out("configure %u %d %d", x->id, w->portRect.right - w->portRect.left,
                w->portRect.bottom - w->portRect.top);
        }
        break;
    case inContent:
        if (!x) break;
        if (!x->popup && w != FrontDoc()) {
            SelectWindow(w);   /* the first click brings it forward, as on a Mac */
            break;
        }
        ContentClick(x, ev);
        break;
    }
}

/* Linux apps type with the layout chosen in the Keyboard control panel
   (or the keyboard menu): the Mac sends key positions, so the window
   server must turn them into the same characters Mac OS would. */
static void FollowKeyboard(void)
{
    long kchr;
    short keyThresh, repThresh;
    if (!gUp) return;
    kchr = GetScriptVariable((short)GetScriptManagerVariable(kSmKeyScript), kSmScriptKeys);
    if (kchr != gKchr) {
        gKchr = kchr;
        Out("keymap %s", la_xkb_layout(kchr));
    }
    /* Key Repeat Rate and Delay Until Repeat: the low-memory globals
       KeyRepThresh (ticks between repeats) and KeyThresh (ticks before the
       first; "Off" is a very long delay) */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Warray-bounds"
    keyThresh = *(volatile short *)0x18E;
    repThresh = *(volatile short *)0x190;
#pragma GCC diagnostic pop
    if (keyThresh != gKeyThresh || repThresh != gRepThresh) {
        int rate = repThresh > 0 ? 60 / repThresh : 0;
        long delay = (long)keyThresh * 1000 / 60;
        gKeyThresh = keyThresh;
        gRepThresh = repThresh;
        if (keyThresh <= 0 || delay > 5000) rate = 0, delay = 0;
        if (rate > 100) rate = 100;
        Out("repeat %d %ld", rate, delay);
    }
}

#define kMoreStack (192L * 1024)


/* --- Open and Save in Linux apps --------------------------------------------- */

/* A Linux app's Open or Save dialog is Navigation Services' (host/encored/
   src/filedialog.rs). The person may choose files anywhere: what is on a
   disk Linux apps cannot see is opened as a copy on Linux Home, and what is
   saved there is brought to its place by WatchCopies, as for documents
   opened from the Finder. */

/* Navigation.h's records end in reserved bytes that Multiversal leaves out,
   and Navigation Services writes to them. */
pascal OSErr NavGetDefaultDialogOptions(NavDialogOptions *options);      /* missing there, too */
typedef union { NavReplyRecord r; char room[512]; } Reply;
typedef union { NavDialogOptions o; char room[2560]; } Options;
_Static_assert(offsetof(NavDialogOptions, dialogOptionFlags) == 2 && offsetof(NavDialogOptions, clientName) == 10 &&
               offsetof(NavReplyRecord, selection) == 6 && offsetof(NavCBRec, eventData) == 26, "Mac alignment");

enum { kOptNoTypePopup = 0x1, kOptDontTranslate = 0x2 | 0x4, kOptMultiple = 0x80, kOptStationery = 0x20 };
enum { kAskMenu = 260 };                /* menus of the app's questions */
enum { kMaxTypes = 300, kMaxFilters = 120, kMaxAsks = 8, kMaxAnswers = 16 };
/* Appearance Manager's controls; NavCustomControl's messages: missing from Multiverse.h */
enum { kCtlAddControl = 18, kCtlSelectCustomType = 21, kCtlGetEditFileName = 23, kCtlSetEditFileName = 24 };
enum { kCheckBox = 369, kPopupButton = 400, kFixedWidth = 1 };
extern pascal short HandleControlClick(ControlHandle c, Point where, short modifiers, ControlActionUPP action);
/* an item of the Show (Open) or Format (Save) menu, with Apple's reserved end */
typedef struct __attribute__((packed)) { UInt16 version; OSType creator, type; Str255 name; char reserved[246]; } ShowItem;
_Static_assert(sizeof(ShowItem) == 512, "as Navigation Services has it");

static struct {
    char kind[16], app[128], title[256], button[128], name[1024], folder[1024], shown[128];
    uint32_t multiple;
    char types[kMaxTypes][12];          /* extensions, in Mac OS Roman, of the filter that is on */
    short count;
    short filters, filter;              /* the app's, and which is on; filters itself: all files */
    uint32_t first;
    short asks;                         /* the app's own questions, below the files */
    struct { char text[80]; short now, answers; ControlHandle c; } ask[kMaxAsks];
    Handle show;                        /* of ShowItem */
    MenuHandle menu[kMaxAsks];
} gQ;

static void AddType(void *user, const char *item)
{
    (void)user;
    if (gQ.count < kMaxTypes && strlen(item) < sizeof gQ.types[0]) strcpy(gQ.types[gQ.count++], item);
}

static void AddFilter(void *user, const char *name)
{
    ShowItem i;
    char mac[256];
    (void)user;
    if (gQ.filters >= kMaxFilters) return;
    memset(&i, 0, sizeof i);
    i.creator = 'EnLW';
    i.type = 'F000' + gQ.filters;
    wc_utf8_to_mac(name, mac, sizeof mac);
    wm_pstr(i.name, mac[0] ? mac : "Documents");
    if (PtrAndHand(&i, gQ.show, sizeof i) == noErr) gQ.filters++;
}

/* TEXT TAB NUMBER TAB ANSWER... */
static void AddAsk(void *user, const char *line)
{
    char copy[600], *at, *next;
    short n = gQ.asks;
    (void)user;
    if (n >= kMaxAsks) return;
    snprintf(copy, sizeof copy, "%s", line);
    if (!(at = strchr(copy, '\t'))) return;
    *at++ = 0;
    wc_utf8_to_mac(copy, gQ.ask[n].text, sizeof gQ.ask[n].text);
    gQ.ask[n].now = (short)atoi(at);
    if ((next = strchr(at, '\t')) && (gQ.menu[n] = NewMenu((short)(kAskMenu + n), "\p"))) {
        while (next && gQ.ask[n].answers < kMaxAnswers) {
            char mac[80];
            Str255 p;
            at = next + 1;
            if ((next = strchr(at, '\t'))) *next = 0;
            wc_utf8_to_mac(at, mac, sizeof mac);
            AppendMenu(gQ.menu[n], "\px");
            wm_pstr(p, mac[0] ? mac : " ");
            SetMenuItemText(gQ.menu[n], ++gQ.ask[n].answers, p);
        }
        InsertMenu(gQ.menu[n], -1);
    }
    gQ.asks++;
}

/* The kind of documents the person wants to see, or to save as */
static void UseFilter(unsigned long id, short n)
{
    eb_conn *c;
    gQ.count = 0;
    gQ.filter = n;
    if (n < gQ.filters && (c = wm_conn(&gBridge))) wm_done(&gBridge, eb_linux_choice_types(c, id, (uint32_t)n, AddType, NULL));
}

static Boolean Takes(const char *ext)
{
    short i;
    for (i = 0; i < gQ.count; i++) if (!strcasecmp(gQ.types[i], ext)) return true;
    return false;
}

/* Files the app opens: by the ending of their names, and a Mac file without
   one by its type. Folders always. */
static pascal Boolean ShowFile(AEDesc *item, void *info, void *user, short mode)
{
    static const struct { OSType type; const char *ext; } known[] = {
        { 'TEXT', "txt" }, { 'JPEG', "jpg" }, { 'GIFf', "gif" }, { 'PNGf', "png" }, { 'TIFF', "tif" }, { 'PDF ', "pdf" },
        { 'RTF ', "rtf" }, { 'W8BN', "doc" }, { 'WDBN', "doc" }, { 'XLS8', "xls" }, { 'SLD8', "ppt" }, { 'AIFF', "aif" },
        { 'AIFC', "aif" }, { 'WAVE', "wav" }, { 'MPG3', "mp3" }, { 'Mp3 ', "mp3" }, { 'MooV', "mov" }, { 'Midi', "mid" },
        { 'ZIP ', "zip" }, { 'BMPf', "bmp" }, { 'PICT', "pict" }, { 'SVG ', "svg" } };
    const NavFileOrFolderInfo *f = info;
    FSSpec *spec;
    char name[65], *dot;
    size_t i;
    (void)user; (void)mode;
    if (!item || item->descriptorType != typeFSS || !f || f->isFolder || !gQ.count) return true;
    spec = (FSSpec *)*item->dataHandle;
    memcpy(name, spec->name + 1, spec->name[0]);
    name[spec->name[0]] = 0;
    dot = strrchr(name, '.');
    if (dot && dot != name && Takes(dot + 1)) return true;
    for (i = 0; i < sizeof known / sizeof known[0]; i++)
        if (f->fileAndFolder.fileInfo.finderInfo.fdType == known[i].type && Takes(known[i].ext)) return true;
    return false;
}

/* Where the app's questions are in room, the dialog's part for them. Navigation
   Services wants to be given them as if that part began at 0, 0. */
static void AskRect(short n, const Rect *room, Rect *r)
{
    SetRect(r, (short)(room->left + 12), (short)(room->top + 6 + n * 24), (short)(room->left + 372), (short)(room->top + 24 + n * 24));
}

static void AddAsks(NavCBRecPtr parms)
{
    static const Rect none;
    short i;
    for (i = 0; i < gQ.asks; i++) {
        Rect r;
        Str255 p;
        AskRect(i, &none, &r);
        wm_pstr(p, gQ.ask[i].text);
        if (gQ.menu[i])
            gQ.ask[i].c = NewControl(parms->window, &r, p, false, 0, (short)(kAskMenu + i), (short)(StringWidth(p) + 8), kPopupButton + kFixedWidth, 0);
        else gQ.ask[i].c = NewControl(parms->window, &r, p, false, gQ.ask[i].now ? 1 : 0, 0, 1, kCheckBox, 0);
        if (!gQ.ask[i].c) continue;
        if (gQ.menu[i]) SetControlValue(gQ.ask[i].c, (short)(gQ.ask[i].now + 1));
        ShowControl(gQ.ask[i].c);
        NavCustomControl(parms->context, kCtlAddControl, gQ.ask[i].c);
    }
}

/* A click on one of them: Navigation Services hands it over untracked */
static void ClickAsk(WindowPtr w, Point where)
{
    GrafPtr was;
    short i;
    GetPort(&was);
    SetPort(w);
    GlobalToLocal(&where);
    for (i = 0; i < gQ.asks; i++) {
        ControlHandle c = gQ.ask[i].c;
        if (!c || !PtInRect(where, &(*c)->contrlRect)) continue;
        if (HandleControlClick(c, where, 0, (ControlActionUPP)-1) && !gQ.menu[i]) SetControlValue(c, !GetControlValue(c));
        gQ.ask[i].now = (short)(GetControlValue(c) - (gQ.menu[i] ? 1 : 0));
    }
    SetPort(was);
}

/* The name to save as gets the ending of the kind just chosen, if it had one
   and the app makes the kind with that ending. */
static void NewEnding(NavCBRecPtr parms)
{
    Str255 name;
    short i, dot = 0;
    size_t n;
    if (!gQ.count || NavCustomControl(parms->context, kCtlGetEditFileName, name) != noErr) return;
    for (i = name[0]; i > 1 && !dot; i--) if (name[i] == '.') dot = i;
    if (!dot || name[0] - dot > 8) return;
    name[name[0] + 1] = 0;
    if (Takes((char *)name + dot + 1)) return;
    n = strlen(gQ.types[0]);
    if (dot + n > 31) return;
    memcpy(name + dot + 1, gQ.types[0], n);
    name[0] = (unsigned char)(dot + n);
    NavCustomControl(parms->context, kCtlSetEditFileName, name);
}

static unsigned long gQuestion;         /* the question the dialog is for */

/* Linux windows go on behind the dialog. */
static pascal void Behind(NavEventCallbackMessage what, NavCBRecPtr parms, void *user)
{
    static unsigned long next;
    EventRecord *e;
    (void)user;
    if (what == kNavCBCustomize && gQ.asks) {
        /* asked again with what it can give, until both agree */
        Rect *r = &parms->customRect;
        if (r->right < r->left + 384) r->right = (short)(r->left + 384);
        if (r->bottom < r->top + 10 + 24 * gQ.asks) r->bottom = (short)(r->top + 10 + 24 * gQ.asks);
    } else if (what == kNavCBStart) {
        AddAsks(parms);
        if (gQ.filters) NavCustomControl(parms->context, kCtlSelectCustomType, *gQ.show + (long)gQ.filter * sizeof(ShowItem));
    } else if (what == kNavCBTerminate) {
        short i;
        for (i = 0; i < gQ.asks; i++) gQ.ask[i].c = NULL;       /* they go with the window */
    } else if (what == kNavCBPopupMenuSelect) {
        const ShowItem *i = parms->eventData.eventDataParms.param;
        if (i && i->creator == 'EnLW' && i->type >= 'F000' && i->type <= 'F000' + gQ.filters) {
            short n = (short)(i->type - 'F000');
            if (n != gQ.filter) {
                UseFilter(gQuestion, n);
                if (!strcmp(gQ.kind, "save")) NewEnding(parms);
            }
        }
    }
    if (what == kNavCBEvent && (e = parms->eventData.eventDataParms.event) && e->what == mouseDown && gQ.asks) ClickAsk(parms->window, e->where);
    if (what != kNavCBEvent || !(e = parms->eventData.eventDataParms.event)) return;
    if (e->what == updateEvt && ForWindow((WindowPtr)e->message)) {
        WindowPtr w = (WindowPtr)e->message;
        BeginUpdate(w);
        PaintKey(w);
        EndUpdate(w);
    } else if (e->what == nullEvent && TickCount() >= next) {
        PollEvents();
        Send();
        next = TickCount() + 6;
    }
}

/* The name an app suggests, as Mac OS can have it: 31 characters, with its
   ending. */
static void SavedName(Str255 out)
{
    char mac[256];
    size_t n, i, end;
    char *dot;
    wc_utf8_to_mac(gQ.name, mac, sizeof mac);
    for (i = 0; mac[i]; i++) if (mac[i] == ':') mac[i] = '-';
    n = strlen(mac);
    dot = strrchr(mac, '.');
    end = dot && dot != mac && strlen(dot) < 12 ? strlen(dot) : 0;
    if (n > 31) {
        memmove(mac + 31 - end, mac + n - end, end);
        mac[31] = 0;
    }
    wm_pstr(out, mac);
    wc_mac_to_utf8(mac, strlen(mac), gQ.shown, sizeof gQ.shown);
}

/* The folder to start in, or the nearest above it that Mac OS finds. */
static Boolean StartFolder(AEDesc *where)
{
    char mac[1024];
    FSSpec f;
    wc_utf8_to_mac(gQ.folder, mac, sizeof mac);
    while (mac[0]) {
        size_t n = strlen(mac);
        if (n < 255) {
            Str255 p;
            p[0] = (unsigned char)(n + 1);
            memcpy(p + 1, mac, n);
            p[n + 1] = ':';
            if (FSMakeFSSpec(0, 0, p, &f) == noErr) return AECreateDesc(typeFSS, &f, sizeof f, where) == noErr;
        }
        { char *up = strrchr(mac, ':'); if (up) *up = 0; else mac[0] = 0; }
    }
    return false;
}

/* The files for the app; true when the question is settled. */
static Boolean Give(unsigned long id, FSSpec *files, short count)
{
    static char paths[kMaxDocs][768];
    const char *list[kMaxDocs];
    const char *shown = gQ.shown;
    Boolean copied = false, save = !strcmp(gQ.kind, "save"), folder = !strncmp(gQ.kind, "folder", 6);
    short i;
    eb_conn *c;
    for (;;) {
        for (i = 0; i < count; i++) {
            if (!MacPath(&files[i], paths[i], sizeof paths[i])) return false;
            list[i] = paths[i];
        }
        if (!(c = wm_conn(&gBridge))) return true;
        {
            static char now[kMaxAsks][8];
            const char *asks[kMaxAsks];
            for (i = 0; i < gQ.asks; i++) {
                snprintf(now[i], sizeof now[i], "%d", gQ.ask[i].now);
                asks[i] = now[i];
            }
            if (wm_done(&gBridge, eb_linux_chosen(c, id, 1, list, count, shown, (uint32_t)gQ.filter, asks, gQ.asks)) != EB_ERR_HOST) return true;
        }
        if (!strcmp(c->error, "gone")) return true;
        if (!strcmp(c->error, "private")) {
            LaunchAlert("This application may use only its own folder.",
                        "The folder is in Private on Linux Home. To let it use every folder, choose Linux App Settings in the Applications menu of Linux Windows, and open the application again.");
            return false;
        }
        if (strcmp(c->error, "not-on-pc") || copied) {
            LaunchAlert(save ? "The document cannot be saved there." : "The document could not be opened.",
                        save ? "The folder was not found on the PC. Choose another place." : "It was not found on the PC.");
            return false;
        }
        if (folder) {
            LaunchAlert("Linux applications cannot see this disk.",
                        "Choose a folder on Linux Home or on one of the PC\325s disks.");
            return false;
        }
        for (i = 0; i < count; i++) {
            FInfo fi;
            OSErr e = noErr;
            Boolean made = false;
            if (save && FSpGetFInfo(&files[i], &fi) == fnfErr) {
                OSType type = 'TEXT', creator = '\077\077\077\077';
                wm_kind_for(files[i].name, &type, &creator);    /* as the Internet control panel has it */
                e = FSpCreate(&files[i], creator, type, smSystemScript);
                made = e == noErr;
            }
            if (e == noErr) {
                FSSpec there = files[i];
                e = CopyOver(&files[i]);
                if (e != noErr && made) FSpDelete(&there);
            }
            if (e != noErr) {
                char msg[160];
                snprintf(msg, sizeof msg, "%s (error %d).", save ? "The document cannot be saved there" : "The document could not be opened", e);
                LaunchAlert(msg, e == nsvErr ? "Linux Home is not on the desktop." : "Choose another place.");
                return false;
            }
        }
        copied = true;
        shown = "";                     /* the copy may have another name */
    }
}

static void EndChoose(void)
{
    short i;
    for (i = 0; i < gQ.asks; i++)
        if (gQ.menu[i]) {
            DeleteMenu((short)(kAskMenu + i));
            DisposeMenu(gQ.menu[i]);
            gQ.menu[i] = NULL;
        }
    DisposeHandle(gQ.show);
    gQ.show = NULL;
}

static void Choose(void)
{
    static NavEventUPP behind;
    static NavObjectFilterUPP show;
    static FSSpec files[kMaxDocs];
    unsigned long id;
    Boolean settled = false;
    eb_conn *c;
    if (!gChooses) return;
    id = gChoose[0];
    memmove(gChoose, gChoose + 1, (size_t)--gChooses * sizeof gChoose[0]);
    memset(&gQ, 0, sizeof gQ);
    gQuestion = id;
    if (!(gQ.show = NewHandle(0))) return;
    if (!(c = wm_conn(&gBridge)) ||
        wm_done(&gBridge, eb_linux_choice(c, id, gQ.kind, sizeof gQ.kind, gQ.app, sizeof gQ.app, gQ.title, sizeof gQ.title,
                                          gQ.button, sizeof gQ.button, gQ.name, sizeof gQ.name, gQ.folder, sizeof gQ.folder,
                                          &gQ.multiple, AddFilter, NULL, &gQ.first, AddAsk, NULL)) != EB_OK) {
        EndChoose();
        return;
    }
    UseFilter(id, gQ.first < (uint32_t)gQ.filters ? (short)gQ.first : 0);
    if (!strcmp(gQ.kind, "open") && gQ.filters) {
        /* every file, if the app does not offer that itself */
        short i, count = gQ.count, filters = gQ.filters;
        Boolean all = count == 0;
        for (i = 0; i < filters && !all; i++) all = EqualString(((ShowItem *)*gQ.show)[i].name, "\pAll files", false, false);
        if (!all) {
            AddFilter(NULL, "All Files");
            gQ.filters = filters;       /* its number means none of the app's */
        }
    }
    if (!behind) behind = NewNavEventUPP(Behind);
    if (!show) show = (NavObjectFilterUPP)NewRoutineDescriptor((ProcPtr)ShowFile, 0x00002FD0, GetCurrentArchitecture());
    SelfToFront();
    while (!settled) {
        static Options o;
        static Reply reply;
        AEDesc where = { typeNull, NULL };
        Boolean at = StartFolder(&where), save = !strcmp(gQ.kind, "save");
        char mac[256];
        int32_t n = 0;
        short i, got = 0;
        OSErr e;
        memset(&o, 0, sizeof o);
        memset(&reply, 0, sizeof reply);
        if (NavGetDefaultDialogOptions(&o.o) != noErr) break;
        o.o.dialogOptionFlags &= ~(NavDialogOptionFlags)(kOptMultiple | kOptStationery);
        o.o.dialogOptionFlags |= kOptDontTranslate | (gQ.filters ? 0 : kOptNoTypePopup) | (gQ.multiple ? kOptMultiple : 0);
        if (gQ.filters) o.o.popupExtension = gQ.show;
        for (i = 0; i < gAppCount; i++)
            if (!strcmp(gAppIds[i], gQ.app)) GetMenuItemText(gApps, (short)(i + 1), o.o.clientName);
        if (gQ.title[0]) { wc_utf8_to_mac(gQ.title, mac, sizeof mac); wm_pstr(o.o.windowTitle, mac); }
        if (gQ.button[0]) { wc_utf8_to_mac(gQ.button, mac, 32); wm_pstr(o.o.actionButtonLabel, mac); }
        if (save) {
            SavedName(o.o.savedFileName);
            e = NavPutFile(at ? &where : NULL, &reply.r, &o.o, behind, 'TEXT', gQ.filters ? '****' : '\077\077\077\077', NULL);
        } else if (!strcmp(gQ.kind, "open")) {
            e = NavGetFile(at ? &where : NULL, &reply.r, &o.o, behind, NULL, show, NULL, NULL);
        } else {
            e = NavChooseFolder(at ? &where : NULL, &reply.r, &o.o, behind, NULL, NULL);
        }
        if (at) AEDisposeDesc(&where);
        if (e == noErr && reply.r.validRecord && AECountItems(&reply.r.selection, &n) == noErr)
            for (i = 1; i <= n && got < kMaxDocs; i++) {
                AEKeyword k;
                DescType t;
                int32_t size;
                if (AEGetNthPtr(&reply.r.selection, i, typeFSS, &k, &t, &files[got], sizeof files[0], &size) == noErr) got++;
            }
        if (e == noErr) NavDisposeReply(&reply.r);
        if (e != noErr && e != userCanceledErr) {
            char msg[80];
            snprintf(msg, sizeof msg, "The dialog could not be shown (error %d).", e);
            LaunchAlert(msg, "Nothing was opened or saved.");
        }
        if (!got) break;                        /* Cancel, or it could not be shown */
        settled = Give(id, files, got);
    }
    if (!settled && (c = wm_conn(&gBridge))) wm_done(&gBridge, eb_linux_chosen(c, id, 0, NULL, 0, "", 0, NULL, 0));
    EndChoose();
    gScrapSeen = -1;
}

int main(void)
{
    EventRecord ev;
    MenuHandle file, edit;
    RgnHandle mouseRgn;
    unsigned long nextPoll = 0;

    /* More stack: when something is dragged out of a Linux window, the Drag
       Manager runs the receiving program's code on it. With the usual 32 KB
       the Finder refused text, and SimpleText crashed in it (9.2.2). */
    SetApplLimit((Ptr)GetApplLimit() - kMoreStack);
    MaxApplZone(); /* the whole partition as heap from the start: the
                      clipboard is loaded into it (Scrap Manager) */
    mouseRgn = NewRgn();
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    RegisterAppearanceClient();
    gApple = NewMenu(kAppleMenu, "\p\x14");
    AppendMenu(gApple, "\pAbout Linux Windows\311");
    AppendResMenu(gApple, 'DRVR');
    file = NewMenu(kFileMenu, "\pFile");
    /* as Mac applications have it; the items that are the app's own go to
       it as its shortcuts (see Menu) */
    AppendMenu(file, "\pNew/N;Open\311/O;(-;Close/W;Save/S;Save As\311;(-;Print\311/P;(-;Get Linux Apps\311;(-;Quit/Q");
    /* Edit, as every Mac application has it: each item is the Linux app's
       own shortcut (Command-C is already the app's Control-C) */
    edit = NewMenu(kEditMenu, "\pEdit");
    AppendMenu(edit, "\pUndo/Z;(-;Cut/X;Copy/C;Paste/V;Clear;(-;Select All/A");
    gApps = NewMenu(kAppsMenu, "\pApplications");
    gFile = file;
    gEdit = edit;
    am_init(&gBridge, gApple);
    InsertMenu(gApple, 0);
    InsertMenu(file, 0);
    InsertMenu(edit, 0);
    InsertMenu(gApps, 0);
    DrawMenuBar();
    AEInstallEventHandler(kCoreEventClass, kAEQuitApplication, NewAEEventHandlerUPP(QuitEvent), 0, false);
    AEInstallEventHandler('EnLW', 'lnch', NewAEEventHandlerUPP(LaunchEvent), 0, false);
    {
        long g;
        gDrags = Gestalt('drag', &g) == noErr && (g & 1);
        if (gDrags) gDropProc = NewDragReceiveHandlerUPP(DropHandler);
    }
    AEInstallEventHandler(kCoreEventClass, kAEOpenDocuments, NewAEEventHandlerUPP(OpenEvent), 0, false);
    AEInstallEventHandler('EnLW', 'docs', NewAEEventHandlerUPP(DocsEvent), 0, false);
    AEInstallEventHandler('EnLW', 'runs', NewAEEventHandlerUPP(RunsEvent), 0, false);
    AEInstallEventHandler('EnLW', 'frnt', NewAEEventHandlerUPP(FrontEvent), 0, false);
    AEInstallEventHandler('EnLW', 'quit', NewAEEventHandlerUPP(AppQuitEvent), 0, false);
    gOwnRes = CurResFile();
    MarkRunning();
    SetEventMask(everyEvent);   /* key-ups too: Linux apps want releases */
    wm_bridge_init(&gBridge, gBuf, sizeof gBuf);
    /* Mac OS may have restarted while encored and the window server ran
       on: ask for every window (and the Linux clipboard) afresh */
    Out("hello");
    FinderToFront();
    gInFront = false;

    while (!gQuit) {
        Boolean got;
        if (TickCount() >= nextPoll || (TickCount() < gBusyUntil && nextPoll > TickCount() + 1)) {
            PollEvents();
            nextPoll = TickCount() + Pace();
        }
        if (gLoadApps && TickCount() >= gLoadAt) { gLoadApps = false; LoadApps(); gStubNext = 0; }
        MakeNextStub();
        FinishQuit();
        if (gCrash[0]) {
            char msg[sizeof gCrash];
            strcpy(msg, gCrash);
            gCrash[0] = 0;
            LaunchAlert(msg, "Its unsaved work may be lost. You can open it again from the Applications menu.");
        }
        if (gLink[0]) {
            /* the browser or mail program chosen in Internet Preferences */
            OSStatus err = wm_open_url(gLink);
            gLink[0] = 0;
            if (err != noErr)
                snprintf(gAlert, sizeof gAlert, "The link could not be opened, because an error of type %ld occurred. "
                         "Choose a browser in the Internet control panel.", (long)err);
        }
        if (gDocument[0]) OpenInMac();
        if (gTrashed) ThrowAway();
        if (gChangedCount) UpdateFolders();
        AppMenus();
        if (gAlert[0]) {
            char msg[sizeof gAlert];
            strcpy(msg, gAlert);
            gAlert[0] = 0;
            LaunchAlert(msg, "It may have been removed. Choose it again from the Applications menu after reinstalling it.");
        }
        if (gDocCount) OpenDocs();
        if (gDropText) DropText();
        PutBackSeen();
        WatchStubs();
        WatchCopies();
        if (gForced && gFocused) AskForced();
        AskRoot();
        AskNotice();
        Choose();
        TakeLinuxClip();
        FollowKeyboard();
        if (gGiveClip && gInFront && TickCount() >= gGiveAt) GiveMacClip();
        Send();
        {
            Point p;
            GetMouse(&p);
            SetPort(qd.thePort);
            LocalToGlobal(&p);
            SetRectRgn(mouseRgn, p.h, p.v, (short)(p.h + 1), (short)(p.v + 1));
        }
        got = WaitNextEvent(everyEvent, &ev, Pace() > 15 ? 15 : Pace(), mouseRgn);
        if (got) Busy();
        if (!got) {
            if (ev.what == nullEvent && (ev.modifiers & 0xFF00) != gMods && ForWindow(FrontDoc()))
                /* Option by itself is not passed on: to a Linux app that
                   is Alt, which opens its menus; held in a drag it stays */
                Modifiers(ev.modifiers & ~(gMods & LA_MOD_OPTION ? 0 : optionKey));
            /* on to the checks below, which must not wait for an event:
               coming to the front with no window of ours and the mouse
               still, an install finishing */
            ev.what = nullEvent;
        }
        switch (ev.what) {
        case updateEvt: {
            WindowPtr w = (WindowPtr)ev.message;
            BeginUpdate(w);
            if (ForWindow(w)) PaintKey(w);
            EndUpdate(w);
            break;
        }
        case activateEvt:
            if (ForWindow((WindowPtr)ev.message)) PaintGrow((WindowPtr)ev.message);
            Focus();
            break;
        case mouseDown:
            MouseDown(&ev);
            break;
        case mouseUp:
            break;
        case keyDown:
        case autoKey:
            if ((ev.modifiers & cmdKey) && ev.what == keyDown) {
                char ch = (char)(ev.message & charCodeMask);
                /* Command-W and Command-Q are the Mac's; other Command
                   keys go to the app as Control (Command-C copies) */
                if (am_shown()) {       /* an app with menus knows Quit itself */
                    if (ch == 'w' || ch == 'W') { CloseFront(); break; }
                } else if (ch == 'w' || ch == 'W' || ch == 'q' || ch == 'Q') {
                    Menu(MenuKey(ch));
                    break;
                }
            }
            /* held keys repeat in the app; a composed one has no key there */
            if (ev.what == keyDown || Composed(&ev)) Key(&ev, 1);
            break;
        case keyUp:
            Key(&ev, 0);
            break;
        case osEvt:
            if (((ev.message >> 24) & 0xFF) == mouseMovedMessage) Motion(ev.where);
            else if (((ev.message >> 24) & 0xFF) == suspendResumeMessage)
                Focus(); /* asks the Process Manager itself, and notices
                            the change (the clipboard hand-over) */
            break;
        case kHighLevelEvent:
            AEProcessAppleEvent(&ev);
            break;
        }
        /* an install from Get Linux Apps that is still going on */
        if (GetAppsWatching()) {
            char line[220];
            line[0] = 0;
            if (GetAppsPoll(line, sizeof line)) {
                LoadApps();
                InstallNotice(line);
            }
        }
        /* coming to the front or leaving it (Application menu,
           Command-Tab, a click in another program) */
        if (IsFront() != gInFront) Focus();
        /* windows moved by Mac OS itself (collapsing, a resolution change)
           are caught here; Place only sends what changed */
        {
            int i;
            for (i = 0; i < kMaxWins; i++)
                if (gWins[i].used && gWins[i].shown) Place(&gWins[i], false);
        }
    }
    /* Quitting closes the Linux windows the way their close boxes do. */
    {
        int i;
        for (i = 0; i < kMaxWins; i++)
            if (gWins[i].used && !gWins[i].popup) Out("close %u", gWins[i].id);
        Send();
    }
    if (gQuitTold) {
        KeepTrash();
        MarkWaiting();
    } else {
        UnmarkRunning();
    }
    return 0;
}
