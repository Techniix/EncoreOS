/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The EncoreOS control panel: settings Mac OS 9 never had, in a Mac OS 9
 * control panel (rule 8 in docs/PROJECT.md). Like Mac OS 9's own
 * Appearance and Sound panels it is an application kept in the Control
 * Panels folder (file type 'APPC'), with the system's Appearance
 * controls in a Platinum window.
 *
 * Laid out like Mac OS 9's Sound control panel: a list of sections on the
 * left, the chosen section's settings on the right. Everything about how
 * EncoreOS runs is set here, inside EncoreOS (rule 10: nothing has to be
 * configured outside the operating environment):
 *
 *   Mac OS        memory, processor, multiprocessing, translation, growing
 *                 Macintosh HD
 *                 (take effect when Mac OS restarts; "Restart Now")
 *   Display       screen size, refresh rate, double size on large displays
 *   Graphics      graphics card (standard or ATI Radeon 3D), video memory,
 *                 hardware cursor (docs/design/graphics.md)
 *   Network       shared connection or the PC's network; AppleTalk
 *   PC Disks      the PC's disks and home folder in the Finder
 *   Linux Apps    classic icons, the penguin badge
 *   Startup       Startup Disk chooser, startup sound
 *
 * Settings already belonging to an Apple control panel stay there and are
 * made real instead (resolution: Monitors; volume: Sound; time: Date &
 * Time; docs/design/system-apps.md).
 *
 * Settings are kept in "EncoreOS Preferences" in the Preferences folder
 * as plain "key=value" lines, which `encored` reads and applies over the
 * Bridge (M5); until then the panel only records them.
 * Design: docs/design/encoreos-settings.md.
 */
#include <Multiverse.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "../installer/appearance_compat.h"
#include "../../guest/bridge/eb_methods.h"

enum { kProcCheckBox = 369, kProcPushButton = 368, kProcPopup = 400,
       kProcGroupBoxPrimary = 160, kPopupFixedWidth = 1 };

enum { kKindCheck, kKindPopup };

struct Setting {
    short section;
    short kind;
    const char *key;
    const char *label;
    const char *choices;     /* popup: items separated by ';' */
    const char *values;      /* popup: stored values, ';' separated */
    short value;             /* checkbox 0/1, popup item (1-based) */
    Boolean restart;         /* takes effect at the next Mac OS start */
    ControlHandle ctl;
    Boolean advanced;        /* shown only with "Show advanced options" */
};

enum { kSecMacOS, kSecDisplay, kSecGraphics, kSecNetwork, kSecDisks, kSecLinux, kSecTrackpad, kSecPower, kSecStartup, kSectionCount };

static const char *const kSections[kSectionCount] = {
    "Mac OS", "Display", "Graphics", "Network", "PC Disks", "Linux Apps", "Trackpad", "Power", "Startup",
};
static const char *const kNotes[kSectionCount] = {
    "Changes here take effect when Mac OS restarts.",
    "Mac OS starts at this size; Monitors can change it until it restarts.",
    "The Radeon needs 32 MB or more for 3D, and shows at most 2048 wide.",
    "The clock and firewall follow at once; the rest at a restart.",
    "Infinite HD comes from infinitemac.org by Mihai Parparita (1.3 GB).",
    "When classic icons are off, Linux applications show their own icons.",
    "For laptop touchpads; changes take effect at once.",
    "A charge limit helps a battery that is mostly plugged in.",
    "Hold Option while the computer starts to see the chooser once.",
};

static struct Setting gSettings[] = {
    { kSecMacOS, kKindPopup, "mac-memory-mb", "Memory:",
      "Automatic;256 MB;512 MB;768 MB;1 GB;1.5 GB", "auto;256;512;768;1024;1536", 1, true, NULL },
    { kSecMacOS, kKindPopup, "mac-processor", "Processor:",
      "PowerPC G4 (with AltiVec);PowerPC G3", "g4;g3", 1, true, NULL },
    { kSecMacOS, kKindPopup, "mac-translation", "Translation:",
      "Fastest;Most compatible (slow)", "fast;compatible", 1, true, NULL },
    /* grown before Mac OS starts (the session runs mkhfs -g on the Mac OS
       Extended disk, never shrinking it); a size at or below the disk's
       own changes nothing; installed EncoreOS only */
    { kSecMacOS, kKindPopup, "mac-disk-grow", "Macintosh HD:",
      "Keep its size;Grow to 16 GB;Grow to 32 GB;Grow to 64 GB;Grow to 128 GB;Grow into the free space",
      "0;16384;32768;65536;131072;max", 1, true, NULL },
    { kSecDisplay, kKindPopup, "display-size", "Screen size:",
      "Same as the monitor;1024 x 768;1152 x 870;1280 x 720;1280 x 1024;1360 x 768;"
      "1600 x 900;1600 x 1200;1920 x 1080;1920 x 1200;2560 x 1440;"
      "1712 x 720 (ultrawide);1920 x 800 (ultrawide);2048 x 864 (ultrawide);"
      "2560 x 1080 (ultrawide);3440 x 1440 (ultrawide);3840 x 1600 (ultrawide);"
      "5120 x 1440 (super ultrawide)",
      "auto;1024x768;1152x870;1280x720;1280x1024;1360x768;1600x900;1600x1200;1920x1080;1920x1200;2560x1440;"
      "1712x720;1920x800;2048x864;2560x1080;3440x1440;3840x1600;5120x1440",
      1, true, NULL },
    { kSecDisplay, kKindPopup, "display-refresh", "Refresh rate:",
      "60 Hz;75 Hz;85 Hz;100 Hz;120 Hz;144 Hz", "60;75;85;100;120;144", 1, true, NULL },
    { kSecDisplay, kKindPopup, "display-filter", "Scaling:",
      "Sharp and smooth;Sharp (square pixels);Smooth", "sharp-smooth;sharp;smooth", 1, true, NULL },
    { kSecDisplay, kKindPopup, "display-scale", "Size of items:",
      "Automatic;Actual size;125%;150%;175%;200%", "auto;100;125;150;175;200", 1, true, NULL },
    { kSecDisplay, kKindCheck, "display-integer-scale", "Scale by whole multiples only (borders)",
      NULL, NULL, 0, true, NULL },
    { kSecGraphics, kKindPopup, "display-gpu", "Graphics card:",
      "Standard (2D);ATI Radeon (3D on the PC's GPU)", "0;1", 1, true, NULL },
    { kSecGraphics, kKindPopup, "display-vram-mb", "Video memory:",
      "16 MB;32 MB;64 MB;128 MB", "16;32;64;128", 3, true, NULL },
    { kSecGraphics, kKindCheck, "display-hw-cursor", "Use the graphics card's hardware cursor",
      NULL, NULL, 1, true, NULL },
    { kSecGraphics, kKindCheck, "display-advanced", "Show advanced options",
      NULL, NULL, 0, false, NULL },
    { kSecGraphics, kKindPopup, "display-tex-filter", "Textures:",
      "As the game asks;Bilinear;Trilinear", "0;1;2", 1, true, NULL, true },
    { kSecGraphics, kKindPopup, "display-anisotropy", "Anisotropic:",
      "Off;2x;4x;8x;16x", "0;2;4;8;16", 1, true, NULL, true },
    /* "mac-mp-all-cores" (Mac OS), "net-mode" and "net-appletalk" (here)
       come back when something acts on them: Multiprocessing on several
       processors and a network of Mac OS's own are open items in
       docs/PROJECT.md. test_settings.py checks that every setting shown
       here is read by something. */
    { kSecNetwork, kKindCheck, "net-gateway", "Use EncoreOS's web gateway (modern HTTPS)",
      NULL, NULL, 1, true, NULL },
    { kSecNetwork, kKindPopup, "net-web", "Web pages:",
      "Automatic;Simple (fastest);Full (modern sites)", "auto;simple;full", 1, true, NULL },
    /* a time set by hand in Date & Time turns this off (EncoreOS Disks) */
    { kSecNetwork, kKindCheck, "time-network", "Set the clock over the Internet",
      NULL, NULL, 1, false, NULL },
    /* encored firewall.rs: only what EncoreOS shares can be reached */
    { kSecNetwork, kKindCheck, "firewall", "Firewall: others reach only what Mac OS shares",
      NULL, NULL, 1, false, NULL },
    { kSecDisks, kKindCheck, "disks-pc", "Show the PC's disks in the Finder",
      NULL, NULL, 1, false, NULL },
    { kSecDisks, kKindCheck, "disks-home", "Show my Linux home folder as a disk",
      NULL, NULL, 1, false, NULL },
    /* Infinite Mac's software collection (Mihai Parparita, infinitemac.org),
       downloaded from there when turned on; on the desktop from the next
       start (EncoreOS Disks says when it is ready) */
    { kSecDisks, kKindCheck, "disks-infinite-hd", "Infinite HD: classic software from Infinite Mac",
      NULL, NULL, 0, true, NULL },
    { kSecLinux, kKindCheck, "classic-linux-icons", "Use classic icons for Linux applications",
      NULL, NULL, 1, false, NULL },
    { kSecLinux, kKindCheck, "linux-badge", "Mark Linux applications with a penguin badge",
      NULL, NULL, 1, false, NULL },
    { kSecLinux, kKindCheck, "allow-prompter", "Allow Prompter (Linux commands in a window)",
      NULL, NULL, 1, false, NULL },
    /* laptop touchpads, through libinput (os/session-tools/touchpad.c) */
    { kSecTrackpad, kKindCheck, "trackpad-tap", "Tap the trackpad to click",
      NULL, NULL, 1, false, NULL },
    { kSecTrackpad, kKindCheck, "trackpad-natural", "Scroll in the direction the fingers move",
      NULL, NULL, 0, false, NULL },
    { kSecTrackpad, kKindPopup, "trackpad-speed", "Tracking speed:",
      "Slow;Medium;Fast", "slow;medium;fast", 2, false, NULL },
    /* the PC's power (encored power.rs: logind for the lid and the power
       key, power-profiles or the CPU governor, the battery's charge
       threshold); applied at once */
    { kSecPower, kKindPopup, "power-lid", "Closing the lid:",
      "Puts the computer to sleep;Does nothing;Shuts the computer down", "sleep;nothing;shut-down", 1, false, NULL },
    /* the power key goes to Mac OS, which asks whether to shut down, as
       on a Mac; or the PC sleeps */
    { kSecPower, kKindPopup, "power-button", "Power button:",
      "Asks whether to shut down;Puts the computer to sleep", "shut-down;sleep", 1, false, NULL },
    { kSecPower, kKindPopup, "power-profile", "Performance:",
      "Quiet;Balanced;Highest", "quiet;balanced;performance", 2, false, NULL },
    { kSecPower, kKindPopup, "power-charge-limit", "Charge battery to:",
      "100%;90%;80%;60%", "0;90;80;60", 1, false, NULL },
    /* the hardware clock's alarm, set again every day (Energy Saver's own
       Schedule cannot be read on this machine) */
    { kSecPower, kKindPopup, "power-start-at", "Start up daily at:",
      "Never;5:00 AM;6:00 AM;6:30 AM;7:00 AM;7:30 AM;8:00 AM;8:30 AM;9:00 AM;10:00 AM;11:00 AM;12:00 PM;"
      "1:00 PM;2:00 PM;3:00 PM;4:00 PM;5:00 PM;6:00 PM;7:00 PM;8:00 PM;9:00 PM;10:00 PM",
      "0;05:00;06:00;06:30;07:00;07:30;08:00;08:30;09:00;10:00;11:00;12:00;"
      "13:00;14:00;15:00;16:00;17:00;18:00;19:00;20:00;21:00;22:00", 1, false, NULL },
    { kSecStartup, kKindCheck, "always-show-chooser", "Show the Startup Disk chooser at every start",
      NULL, NULL, 0, false, NULL },
    { kSecStartup, kKindCheck, "startup-sound", "Play the startup sound",
      NULL, NULL, 1, false, NULL },
};
enum { kSettingCount = sizeof gSettings / sizeof gSettings[0] };

static WindowPtr gWin;
static Boolean gQuit, gDirty, gNeedsRestart;
static short gSection;
static ControlHandle gGroup, gRestart, gPcRestart, gPcOff, gReport;
static const char kPrefsName[] = "EncoreOS Preferences";

/* window layout */
enum { kWinW = 520, kWinH = 270, kListL = 14, kListT = 14, kListW = 120, kRowH = 20,
       kPaneL = 148, kPaneT = 10, kPaneR = 506, kPaneB = 220, kLabelW = 118 };

static void PStr(Str255 p, const char *s)
{
    size_t n = strlen(s);
    if (n > 255) n = 255;
    p[0] = (unsigned char)n;
    memcpy(p + 1, s, n);
}

/* the n-th (1-based) ';'-separated field of list, into out */
static void Field(const char *list, short n, char *out, size_t size)
{
    const char *p = list;
    while (--n > 0 && (p = strchr(p, ';'))) p++;
    if (!p) { out[0] = 0; return; }
    size_t len = strcspn(p, ";");
    if (len >= size) len = size - 1;
    memcpy(out, p, len);
    out[len] = 0;
}

static short FieldCount(const char *list)
{
    short n = 1;
    for (; *list; list++) n += *list == ';';
    return n;
}

/* --- preferences file (Preferences folder, plain text) --- */

static OSErr PrefsSpec(FSSpec *spec)
{
    short vref;
    long dir;
    Str255 name;
    OSErr e = FindFolder(kOnSystemDisk, kPreferencesFolderType, kCreateFolder, &vref, &dir);
    if (e) return e;
    PStr(name, kPrefsName);
    e = FSMakeFSSpec(vref, dir, name, spec);
    return e == fnfErr ? noErr : e;
}

static void LoadPrefs(void)
{
    FSSpec spec;
    short ref;
    static char buf[4096];
    long n = sizeof buf - 1;
    if (PrefsSpec(&spec) || FSpOpenDF(&spec, fsRdPerm, &ref)) return;
    if (FSRead(ref, &n, buf) == noErr || n > 0) {
        buf[n] = 0;
        for (int i = 0; i < kSettingCount; i++) {
            struct Setting *s = &gSettings[i];
            size_t kl = strlen(s->key);
            for (const char *p = buf; (p = strstr(p, s->key)); p += kl) {
                if ((p != buf && p[-1] != '\r' && p[-1] != '\n') || p[kl] != '=') continue;
                const char *v = p + kl + 1;
                if (s->kind == kKindCheck) {
                    s->value = *v == '1';
                } else {
                    char item[32];
                    for (short k = 1; k <= FieldCount(s->values); k++) {
                        Field(s->values, k, item, sizeof item);
                        size_t il = strlen(item);
                        if (!strncmp(v, item, il) && (v[il] == '\r' || v[il] == '\n' || !v[il]))
                            s->value = k;
                    }
                }
                break;
            }
        }
    }
    FSClose(ref);
}

static void SavePrefs(void)
{
    FSSpec spec;
    short ref;
    static char buf[4096];
    long n = 0;
    if (PrefsSpec(&spec)) return;
    FSpCreate(&spec, 'EnCP', 'TEXT', smSystemScript);
    if (FSpOpenDF(&spec, fsWrPerm, &ref)) return;
    n += snprintf(buf + n, sizeof buf - n, "# EncoreOS settings (read by encored)\r");
    for (int i = 0; i < kSettingCount; i++) {
        struct Setting *s = &gSettings[i];
        if (s->kind == kKindCheck) {
            n += snprintf(buf + n, sizeof buf - n, "%s=%d\r", s->key, s->value ? 1 : 0);
        } else {
            char item[32];
            Field(s->values, s->value, item, sizeof item);
            n += snprintf(buf + n, sizeof buf - n, "%s=%s\r", s->key, item);
        }
    }
    SetEOF(ref, 0);
    FSWrite(ref, &n, buf);
    FSClose(ref);
    gDirty = false;
}

/* The section to open at: Mac OS, unless another program asked for one
 * by leaving its name in "EncoreOS Panel Section" in the Preferences
 * folder (the Battery Control Strip module's Power Settings... does,
 * with "Power"); the note is read once and removed. */
static short FirstSection(void)
{
    short vRef, ref, i;
    long dir, len = 31;
    FSSpec spec;
    char want[32];
    if (FindFolder(kOnSystemDisk, kPreferencesFolderType, false, &vRef, &dir) != noErr ||
        FSMakeFSSpec(vRef, dir, "\pEncoreOS Panel Section", &spec) != noErr)
        return kSecMacOS;
    memset(want, 0, sizeof want);
    if (FSpOpenDF(&spec, fsRdPerm, &ref) == noErr) {
        FSRead(ref, &len, want);
        FSClose(ref);
    }
    FSpDelete(&spec);
    for (i = 0; i < kSectionCount; i++)
        if (!strcmp(want, kSections[i])) return i;
    return kSecMacOS;
}

/* --- window --- */

static Rect ListRect(void)
{
    Rect r;
    SetRect(&r, kListL, kListT, kListL + kListW, kListT + kSectionCount * kRowH + 4);
    return r;
}

static void DrawList(void)
{
    Rect r = ListRect(), row;
    RGBColor white = { 0xffff, 0xffff, 0xffff }, hilite = { 0xcccc, 0xcccc, 0xffff },
             black = { 0, 0, 0 };
    InsetRect(&r, -1, -1);
    DrawThemeListBoxFrame(&r, kThemeStateActive);
    InsetRect(&r, 1, 1);
    RGBForeColor(&white);
    PaintRect(&r);
    TextFont(0);
    TextSize(12);
    for (short i = 0; i < kSectionCount; i++) {
        SetRect(&row, r.left, r.top + 2 + i * kRowH, r.right, r.top + 2 + (i + 1) * kRowH);
        if (i == gSection) { RGBForeColor(&hilite); PaintRect(&row); }
        RGBForeColor(&black);
        MoveTo(row.left + 8, row.bottom - 6);
        DrawText((Ptr)kSections[i], 0, (short)strlen(kSections[i]));
    }
    RGBForeColor(&black);
}

/* a setting shows in its section; advanced ones only with "Show advanced
 * options" on (docs/design/graphics.md) */
static Boolean Visible(const struct Setting *s, short sec)
{
    if (s->section != sec) return false;
    if (!s->advanced) return true;
    for (int i = 0; i < kSettingCount; i++)
        if (!strcmp(gSettings[i].key, "display-advanced")) return gSettings[i].value != 0;
    return false;
}

static void Draw(void)
{
    SetPort(gWin);
    EraseRect(&gWin->portRect);
    DrawControls(gWin);
    DrawList();
    TextFont(0);
    TextSize(12);
    short row = 0;
    for (int i = 0; i < kSettingCount; i++) {
        const struct Setting *s = &gSettings[i];
        if (!Visible(s, gSection)) continue;
        if (s->kind == kKindPopup) {
            MoveTo(kPaneL + 14, kPaneT + 28 + row * 26 + 15);
            DrawText((Ptr)s->label, 0, (short)strlen(s->label));
        }
        row++;
    }
    TextFont(1);
    TextSize(10);
    MoveTo(kPaneL + 14, kPaneB - 12);
    DrawText((Ptr)kNotes[gSection], 0, (short)strlen(kNotes[gSection]));
}

static void ShowSection(short sec)
{
    Str255 t;
    gSection = sec;
    PStr(t, kSections[sec]);
    SetControlTitle(gGroup, t);
    short row = 0;
    for (int i = 0; i < kSettingCount; i++) {
        struct Setting *s = &gSettings[i];
        if (!Visible(s, sec)) { HideControl(s->ctl); continue; }
        MoveControl(s->ctl, kPaneL + 14 + (s->kind == kKindPopup ? kLabelW : 0), kPaneT + 28 + row * 26);
        ShowControl(s->ctl);
        row++;
    }
    if (sec == kSecStartup) { ShowControl(gPcRestart); ShowControl(gPcOff); ShowControl(gReport); }
    else { HideControl(gPcRestart); HideControl(gPcOff); HideControl(gReport); }
    InvalRect(&gWin->portRect);
}

static void Setup(void)
{
    Rect r, screen = qd.screenBits.bounds;
    Str255 t;

    SetRect(&r, 0, 0, kWinW, kWinH);
    OffsetRect(&r, (screen.right - kWinW) / 2, 80);
    gWin = NewCWindow(NULL, &r, "\pEncoreOS", true, kWindowDocumentProc, (WindowPtr)-1, true, 0);
    SetPort(gWin);
    SetThemeWindowBackground(gWin, kThemeBrushDialogBackgroundActive, false);
    SetRect(&r, kPaneL, kPaneT, kPaneR, kPaneB);
    gGroup = NewControl(gWin, &r, "\p", true, 0, 0, 1, kProcGroupBoxPrimary, 0);
    SetRect(&r, kWinW - 120, kWinH - 36, kWinW - 16, kWinH - 16);
    gRestart = NewControl(gWin, &r, "\pRestart Now", true, 0, 0, 1, kProcPushButton, 0);
    HiliteControl(gRestart, 255);
    /* Startup: the whole PC (PcPower) */
    SetRect(&r, kPaneL + 14, kPaneB - 64, kPaneL + 164, kPaneB - 44);
    gPcRestart = NewControl(gWin, &r, "\pRestart the PC\311", false, 0, 0, 1, kProcPushButton, 0);
    SetRect(&r, kPaneL + 174, kPaneB - 64, kPaneL + 324, kPaneB - 44);
    gPcOff = NewControl(gWin, &r, "\pShut Down the PC\311", false, 0, 0, 1, kProcPushButton, 0);
    SetRect(&r, kPaneL + 14, kPaneB - 92, kPaneL + 324, kPaneB - 72);
    gReport = NewControl(gWin, &r, "\pSave a Report to a USB Stick", false, 0, 0, 1, kProcPushButton, 0);

    short menu_id = 200;
    for (int i = 0; i < kSettingCount; i++) {
        struct Setting *s = &gSettings[i];
        PStr(t, s->label);
        if (s->kind == kKindCheck) {
            SetRect(&r, 0, 0, kPaneR - kPaneL - 28, 18);
            s->ctl = NewControl(gWin, &r, t, false, s->value, 0, 1, kProcCheckBox, i);
        } else {
            MenuHandle m = NewMenu(menu_id, "\p");
            char item[64];
            Str255 it;
            for (short k = 1; k <= FieldCount(s->choices); k++) {
                Field(s->choices, k, item, sizeof item);
                PStr(it, "x");
                AppendMenu(m, it);               /* text set below: no metacharacters */
                PStr(it, item);
                SetMenuItemText(m, k, it);
            }
            InsertMenu(m, -1);
            /* the label is drawn beside it (Draw), the popup takes the rest */
            SetRect(&r, 0, 0, kPaneR - kPaneL - 28 - kLabelW, 20);
            s->ctl = NewControl(gWin, &r, "\p", false, 0, menu_id, 0, kProcPopup + kPopupFixedWidth, i);
            SetControlValue(s->ctl, s->value);
            menu_id++;
        }
    }
    ShowSection(FirstSection());
}

/* --- the Encore Bridge: tell encored at once (guest/bridge) --- */

static short gBridgeRef;
static Boolean gBridgeTried;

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

/* Send one setting to encored. Without the Bridge (an older EncoreOS, or
 * Mac OS on a real Mac) the preferences file still holds it. */
static eb_conn *BridgeConn(void)
{
    static uint8_t buf[4096];
    static eb_conn c;            /* one connection: request ids keep rising (eb.h) */
    if (!gBridgeTried) {
        gBridgeTried = true;
        if (OpenDriver("\p.EncoreBridge", &gBridgeRef) != noErr) gBridgeRef = 0;
        if (gBridgeRef) {
            eb_init(&c, (eb_transport){ BridgeSend, BridgeRecv, NULL }, buf, sizeof buf);
            c.next_id = (uint32_t)TickCount() << 8;   /* apart from other programs' ids */
        }
    }
    return gBridgeRef ? &c : NULL;
}

static void BridgeSet(const char *key, const char *value)
{
    eb_conn *c = BridgeConn();
    if (!c) return;
    if (eb_prefs_set(c, &key, &value, 1, NULL, NULL, NULL, NULL) == EB_ERR_TRANSPORT)
        gBridgeRef = 0;   /* encored not answering: stop trying this session */
}

/* Restart or turn off the whole PC from Mac OS: encored is told what to do
 * once Mac OS has stopped, then Mac OS shuts down the usual way, so its
 * disks are put away cleanly first. (Special > Shut Down already turns the
 * PC off; Special > Restart restarts Mac OS alone, which is quick.) */
/* A report about the PC for whoever is helping with a problem: encored
 * writes it to a USB stick (host/encored/src/report.rs). */
static void SaveReport(void)
{
    eb_conn *c = BridgeConn();
    char device[64] = "", file[96] = "", text[200];
    Str255 a, b;
    AlertStdAlertParamRec p;
    short hit;
    CursHandle watch = GetCursor(watchCursor);
    int r;
    memset(&p, 0, sizeof p);
    p.movable = true;
    p.defaultText = (ConstStringPtr)-1;
    p.defaultButton = kAlertStdAlertOKButton;
    p.position = kWindowDefaultPosition;
    if (!c) {
        PStr(a, "EncoreOS is not answering.");
        PStr(b, "The report could not be saved.");
        StandardAlert(kAlertStopAlert, a, b, &p, &hit);
        return;
    }
    if (watch) SetCursor(*watch);
    r = eb_system_save_report(c, device, sizeof device, file, sizeof file);
    InitCursor();
    if (r == EB_OK) {
        PStr(a, "The report is saved.");
        snprintf(text, sizeof text, "\322%s\323 is on the USB stick. You can remove the stick now.", file);
        PStr(b, text);
        StandardAlert(kAlertNoteAlert, a, b, &p, &hit);
    } else {
        PStr(a, "The report could not be saved.");
        PStr(b, !strcmp(c->error, "no-stick") ? "Plug in a USB stick formatted as FAT, exFAT or NTFS (most are), then try again."
                                              : "The USB stick could not be written to. Try another stick.");
        StandardAlert(kAlertStopAlert, a, b, &p, &hit);
    }
}

static void PcPower(Boolean restart)
{
    eb_conn *c = BridgeConn();
    Str255 a, b;
    AlertStdAlertParamRec p;
    short hit = 0;
    PStr(a, restart ? "Restart the PC?" : "Shut down the PC?");
    PStr(b, restart ? "Mac OS shuts down, then the whole computer restarts, for example to start another system."
                    : "Mac OS shuts down, then the computer turns off.");
    memset(&p, 0, sizeof p);
    p.movable = true;
    p.defaultText = restart ? "\pRestart" : "\pShut Down";
    p.cancelText = (ConstStringPtr)-1;
    p.defaultButton = kAlertStdAlertOKButton;
    p.cancelButton = kAlertStdAlertCancelButton;
    p.position = kWindowDefaultPosition;
    StandardAlert(kAlertCautionAlert, a, b, &p, &hit);
    if (hit != kAlertStdAlertOKButton) return;
    if (!c || (restart ? eb_system_restart_pc(c) : eb_system_shutdown_pc(c)) != EB_OK) {
        PStr(a, "EncoreOS is not answering.");
        PStr(b, "Choose Shut Down from the Special menu to turn the PC off.");
        p.cancelText = NULL;
        p.defaultText = (ConstStringPtr)-1;
        StandardAlert(kAlertStopAlert, a, b, &p, &hit);
        return;
    }
    ShutDwnPower();
}

static void Changed(struct Setting *s)
{
    char value[32];
    gDirty = true;
    SavePrefs();                     /* control panels apply at once */
    if (s->kind == kKindCheck) snprintf(value, sizeof value, "%d", s->value ? 1 : 0);
    else Field(s->values, s->value, value, sizeof value);
    BridgeSet(s->key, value);
    if (s->restart && !gNeedsRestart) {
        gNeedsRestart = true;
        HiliteControl(gRestart, 0);
    }
}

static void Click(Point where)
{
    ControlHandle c;
    Rect lr = ListRect();
    SetPort(gWin);
    GlobalToLocal(&where);
    if (PtInRect(where, &lr)) {
        short sec = (where.v - lr.top - 2) / kRowH;
        if (sec >= 0 && sec < kSectionCount && sec != gSection) ShowSection(sec);
        return;
    }
    if (!FindControl(where, gWin, &c)) return;
    short part = TrackControl(c, where, (ControlActionUPP)-1);
    if (!part) return;
    if (c == gRestart) {
        ShutDwnStart();              /* Special > Restart, as Apple's panels do */
        return;
    }
    if (c == gReport) {
        SaveReport();
        return;
    }
    if (c == gPcRestart || c == gPcOff) {
        PcPower(c == gPcRestart);
        return;
    }
    for (int i = 0; i < kSettingCount; i++) {
        struct Setting *s = &gSettings[i];
        if (s->ctl != c) continue;
        if (s->kind == kKindCheck) {
            s->value = !s->value;
            SetControlValue(c, s->value);
        } else {
            s->value = GetControlValue(c);
        }
        Changed(s);
        if (!strcmp(s->key, "display-advanced")) ShowSection(gSection);
    }
}

int main(void)
{
    EventRecord ev;
    MenuHandle apple, file;

    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    RegisterAppearanceClient();
    apple = NewMenu(128, "\p\x14");
    AppendMenu(apple, "\pAbout EncoreOS...");
    AppendResMenu(apple, 'DRVR');
    file = NewMenu(129, "\pFile");
    AppendMenu(file, "\pClose/W;Quit/Q");
    InsertMenu(apple, 0);
    InsertMenu(file, 0);
    DrawMenuBar();
    LoadPrefs();
    Setup();

    while (!gQuit) {
        if (!WaitNextEvent(everyEvent, &ev, 30, NULL)) continue;
        switch (ev.what) {
        case updateEvt:
            BeginUpdate((WindowPtr)ev.message);
            Draw();
            EndUpdate((WindowPtr)ev.message);
            break;
        case mouseDown: {
            WindowPtr w;
            short part = FindWindow(ev.where, &w);
            if (part == inMenuBar) {
                long m = MenuSelect(ev.where);
                if ((m >> 16) == 129) gQuit = true;
                else if ((m >> 16) == 128 && (m & 0xFFFF) > 1) {
                    Str255 name;
                    GetMenuItemText(apple, m & 0xFFFF, name);
                    OpenDeskAcc(name);
                }
                HiliteMenu(0);
            } else if (part == inDrag) DragWindow(w, ev.where, &qd.screenBits.bounds);
            else if (part == inGoAway && TrackGoAway(w, ev.where)) gQuit = true;
            else if (part == inContent && w == gWin) Click(ev.where);
            break;
        }
        case keyDown: {
            char ch = ev.message & charCodeMask;
            if (ev.modifiers & cmdKey) {
                if (ch == 'q' || ch == 'Q' || ch == 'w' || ch == 'W') gQuit = true;
            } else if (ch == 0x1e || ch == 0x1f) {      /* up/down arrows move in the list */
                short sec = gSection + (ch == 0x1e ? -1 : 1);
                if (sec >= 0 && sec < kSectionCount) ShowSection(sec);
            }
            break;
        }
        default:
            break;
        }
    }
    if (gDirty) SavePrefs();
    return 0;
}
