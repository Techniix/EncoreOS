/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The EncoreOS control panel: settings Mac OS 9 never had, in a Mac OS 9
 * control panel (rule 8 in docs/PROJECT.md). Like Mac OS 9's own
 * Appearance and Sound panels it is an application kept in the Control
 * Panels folder (file type 'APPC'), with the system's Appearance
 * controls: group boxes, checkboxes, a Platinum window.
 *
 * Sections (first set):
 *   Linux Applications  [x] Use classic icons for Linux applications
 *                       (owner requirement 2026-12-18: on by default;
 *                       off shows each app's own icon)
 *   Startup             [ ] Show the Startup Disk chooser at every start
 *                       [x] Play the startup sound
 *
 * Settings are kept in "EncoreOS Preferences" in the Preferences folder
 * as plain "key=value" lines, which `encored` will read and apply over
 * the Bridge (M5); until then the panel only records them.
 *
 * Documented Toolbox calls only; Appearance declarations as in
 * os/installer/appearance_compat.h.
 */
#include <Multiverse.h>
#include <string.h>
#include <stdio.h>

#include "../installer/appearance_compat.h"

enum { kProcCheckBox = 369, kProcGroupBoxPrimary = 160 };

struct Setting {
    const char *key;
    const char *label;
    Boolean value;          /* default */
    short group;            /* 0 = Linux Applications, 1 = Startup */
    ControlHandle ctl;
};

static struct Setting gSettings[] = {
    { "classic-linux-icons", "Use classic icons for Linux applications", true, 0, NULL },
    { "always-show-chooser", "Show the Startup Disk chooser at every start", false, 1, NULL },
    { "startup-sound", "Play the startup sound", true, 1, NULL },
};
enum { kSettingCount = sizeof gSettings / sizeof gSettings[0] };

static const char *const kGroupTitles[] = { "Linux Applications", "Startup" };
static const char *const kGroupNotes[] = {
    "When off, Linux applications show their own icons.",
    "Hold Option while the computer starts to see it once.",
};

static WindowPtr gWin;
static Boolean gQuit, gDirty;
static const char kPrefsName[] = "EncoreOS Preferences";

static void PStr(Str255 p, const char *s)
{
    size_t n = strlen(s);
    if (n > 255) n = 255;
    p[0] = (unsigned char)n;
    memcpy(p + 1, s, n);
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
    char buf[1024];
    long n = sizeof buf - 1;
    if (PrefsSpec(&spec) || FSpOpenDF(&spec, fsRdPerm, &ref)) return;
    if (FSRead(ref, &n, buf) == noErr || n > 0) {
        buf[n] = 0;
        for (int i = 0; i < kSettingCount; i++) {
            const char *p = strstr(buf, gSettings[i].key);
            if (p && p[strlen(gSettings[i].key)] == '=')
                gSettings[i].value = p[strlen(gSettings[i].key) + 1] == '1';
        }
    }
    FSClose(ref);
}

static void SavePrefs(void)
{
    FSSpec spec;
    short ref;
    char buf[1024];
    long n = 0;
    if (PrefsSpec(&spec)) return;
    FSpCreate(&spec, 'EnCP', 'TEXT', smSystemScript);
    if (FSpOpenDF(&spec, fsWrPerm, &ref)) return;
    n += snprintf(buf + n, sizeof buf - n, "# EncoreOS settings (read by encored)\r");
    for (int i = 0; i < kSettingCount; i++)
        n += snprintf(buf + n, sizeof buf - n, "%s=%d\r", gSettings[i].key, gSettings[i].value ? 1 : 0);
    SetEOF(ref, 0);
    FSWrite(ref, &n, buf);
    FSClose(ref);
    gDirty = false;
}

/* --- window --- */

static Rect GroupRect(short g)
{
    Rect r;
    SetRect(&r, 16, 16 + g * 112, 420, 16 + g * 112 + 100);
    return r;
}

static void Draw(void)
{
    SetPort(gWin);
    EraseRect(&gWin->portRect);
    DrawControls(gWin);
    TextFont(1);
    TextSize(10);
    for (short g = 0; g < 2; g++) {
        Rect r = GroupRect(g);
        MoveTo(r.left + 16, r.bottom - 12);
        DrawText((Ptr)kGroupNotes[g], 0, (short)strlen(kGroupNotes[g]));
    }
}

static void Setup(void)
{
    Rect r, screen = qd.screenBits.bounds;
    Str255 t;
    short w = 436, h = 252;

    SetRect(&r, 0, 0, w, h);
    OffsetRect(&r, (screen.right - w) / 2, 80);
    gWin = NewCWindow(NULL, &r, "\pEncoreOS", true, kWindowDocumentProc, (WindowPtr)-1, true, 0);
    SetPort(gWin);
    SetThemeWindowBackground(gWin, kThemeBrushDialogBackgroundActive, false);
    for (short g = 0; g < 2; g++) {
        Rect gr = GroupRect(g);
        PStr(t, kGroupTitles[g]);
        NewControl(gWin, &gr, t, true, 0, 0, 1, kProcGroupBoxPrimary, 0);
    }
    short row[2] = { 0, 0 };
    for (int i = 0; i < kSettingCount; i++) {
        Rect gr = GroupRect(gSettings[i].group), cr;
        SetRect(&cr, gr.left + 14, gr.top + 26 + row[gSettings[i].group] * 22,
                gr.right - 14, gr.top + 44 + row[gSettings[i].group] * 22);
        row[gSettings[i].group]++;
        PStr(t, gSettings[i].label);
        gSettings[i].ctl = NewControl(gWin, &cr, t, true, gSettings[i].value ? 1 : 0, 0, 1,
                                      kProcCheckBox, i);
    }
}

static void Click(Point where)
{
    ControlHandle c;
    SetPort(gWin);
    GlobalToLocal(&where);
    if (FindControl(where, gWin, &c) && TrackControl(c, where, NULL)) {
        for (int i = 0; i < kSettingCount; i++) {
            if (gSettings[i].ctl == c) {
                gSettings[i].value = !gSettings[i].value;
                SetControlValue(c, gSettings[i].value ? 1 : 0);
                gDirty = true;
                SavePrefs();      /* control panels apply at once */
            }
        }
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
        case keyDown:
            if (ev.modifiers & cmdKey) {
                char ch = ev.message & charCodeMask;
                if (ch == 'q' || ch == 'Q' || ch == 'w' || ch == 'W') gQuit = true;
            }
            break;
        default:
            break;
        }
    }
    if (gDirty) SavePrefs();
    return 0;
}
