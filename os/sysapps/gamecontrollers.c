/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Game Controllers: the PC's game pads, for Mac OS 9 and for Linux apps
 * (owner requests 2026-12-20; roadmap M12). Modelled on Renga's Gamepads
 * preferences, redone as a Mac OS 9 control panel: a Platinum window with
 * the sections on the left, as in Sound and the EncoreOS control panel.
 *
 * EncoreOS hands each controller plugged into the PC (Xbox, PlayStation,
 * Switch Pro, 8BitDo and others) to Mac OS 9 as a standard USB game pad,
 * under its own name; InputSprocket and the HID Library drive it like any
 * USB pad on a real Mac. Linux apps see the same controllers directly.
 * Everything about them is set here (rule 10); encored keeps the settings
 * (host/encored/src/pads.rs) and macrt follows them (qemu-encore
 * ui/sdl2-pads.c).
 *
 *   Controllers     the connected pads; a live picture of the chosen one,
 *                   with its own face buttons (Xbox letters, PlayStation
 *                   symbols, Nintendo's layout); what it is used with
 *                   (Mac OS and Linux apps, Mac OS only, Linux apps only);
 *                   stick dead zone, trigger point, A/B swap; a rumble
 *                   test; the battery; Map Buttons, which learns the
 *                   buttons of a controller EncoreOS does not know (or
 *                   learns a known one anew), for Mac OS and Linux apps
 *   Keyboard Keys   controllers as a keyboard for programs without
 *                   controller support, Mac or Linux: a key per button,
 *                   the d-pad and left stick as arrows or WASD; for all
 *                   programs or one program (chosen from those running)
 *   Mac OS & Linux  where each controller goes, at a glance; whether Mac
 *                   OS games keep receiving the pads while a Linux app is
 *                   in front; how games choose their controls
 */
#include "sysapp.h"
#include "isp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { kProcCheckBox = 369, kProcPushButton = 368, kProcPopup = 400, kPopupFixedWidth = 1,
       kProcGroupBoxPrimary = 160 };

enum { kWinW = 600, kWinH = 420, kListL = 12, kListT = 12, kListW = 136, kRowH = 22,
       kPaneL = 160, kPaneT = 8, kPaneR = 588, kPaneB = 408 };

enum { kSecPads, kSecKeys, kSecSides, kSectionCount };
static const char *const kSections[kSectionCount] = { "Controllers", "Keyboard Keys", "Mac OS & Linux" };

/* --- settings (gamepads.conf, through encored) --- */

enum { kMaxPads = 8, kMaxTunes = 32, kMaxProfiles = 32, kButtons = 12 };
static const char *const kBtnKey[kButtons] = { "a", "b", "x", "y", "lb", "rb", "lt", "rt", "back", "start", "l3", "r3" };

typedef struct { char guid[33]; short dz, tr; Boolean swap; char side; } Tune;   /* side: b m l */
typedef struct {
    char key[64];            /* "*", mac:HEX, linux:ID */
    char label[64];          /* Mac OS Roman */
    Boolean off;
    char btn[kButtons][12];  /* QEMU key codes, "" none */
    short dpad, stick;       /* 0 none, 1 arrows, 2 wasd */
    Boolean used;            /* has settings worth saving */
} Profile;

static Boolean gFrontOnly = true, gKeysOn;
static Tune gTune[kMaxTunes];
static short gTunes;
static Profile gProf[kMaxProfiles];
static short gProfs;

/* --- connected pads (pads.list) and InputSprocket --- */

typedef struct {
    short slot;
    char name[64];           /* Mac OS Roman */
    char type[16];
    char battery[12];
    char guid[33];
    ISpDeviceReference isp;  /* the Mac's own view of it, or NULL */
    short nEl;
    ISpElementReference el[24];
    ISpElementKind kind[24];
    short which[24];         /* button number (0-based) or axis (0 X, 1 Y,
                                2 Rx, 3 Ry, 4 Z, 5 Rz); -1 unknown */
    UInt32 state[24];
    Boolean moved[24];       /* InputSprocket says 0 (one end) for an axis until it first moves */
} Pad;

static Pad gPad[kMaxPads];
static short gPads, gSel;
static unsigned long gUnmatchedSince, gLastRestart;
static Boolean gIsp, gBridgeOK;

static WindowPtr gWin;
static short gSection;
static ControlHandle gGroup;
/* Controllers */
static ControlHandle gPadPop, gUsePop, gSwap, gDzPop, gTrPop, gRumble, gMap, gSkip, gBack, gCancel;
/* Keyboard Keys */
static ControlHandle gKeysOnBox, gProfPop, gOffBox, gBtnPop[kButtons], gDpadPop, gStickPop;
/* Mac OS & Linux */
static ControlHandle gFrontBox;

static short gMenuId = 200;

/* keys a button may type: label, QEMU key code */
static const char *const kKeys[][2] = {
    { "None", "" }, { "Space", "spc" }, { "Return", "ret" }, { "Escape", "esc" }, { "Tab", "tab" },
    { "Delete", "backspace" }, { "Shift", "shift" }, { "Control", "ctrl" }, { "Option", "alt" },
    { "Command", "meta_l" }, { "Up Arrow", "up" }, { "Down Arrow", "down" }, { "Left Arrow", "left" },
    { "Right Arrow", "right" },
    { "A", "a" }, { "B", "b" }, { "C", "c" }, { "D", "d" }, { "E", "e" }, { "F", "f" }, { "G", "g" },
    { "H", "h" }, { "I", "i" }, { "J", "j" }, { "K", "k" }, { "L", "l" }, { "M", "m" }, { "N", "n" },
    { "O", "o" }, { "P", "p" }, { "Q", "q" }, { "R", "r" }, { "S", "s" }, { "T", "t" }, { "U", "u" },
    { "V", "v" }, { "W", "w" }, { "X", "x" }, { "Y", "y" }, { "Z", "z" },
    { "0", "0" }, { "1", "1" }, { "2", "2" }, { "3", "3" }, { "4", "4" }, { "5", "5" }, { "6", "6" },
    { "7", "7" }, { "8", "8" }, { "9", "9" },
    { "F1", "f1" }, { "F2", "f2" }, { "F3", "f3" }, { "F4", "f4" }, { "F5", "f5" }, { "F6", "f6" },
    { "F7", "f7" }, { "F8", "f8" }, { "F9", "f9" }, { "F10", "f10" }, { "F11", "f11" }, { "F12", "f12" },
};
enum { kKeyCount = sizeof kKeys / sizeof kKeys[0] };

static const short kDz[] = { 0, 5, 10, 15, 20, 25, 30 };
static const short kTr[] = { 0, 10, 25, 50, 75 };

/* --- helpers --- */

static void PStr(Str255 out, const char *s) { wm_pstr(out, s); }

static ControlHandle Popup(const Rect *r, const char *const *items, short n)
{
    MenuHandle m = NewMenu(gMenuId, "\p");
    Str255 t;
    short k;
    ControlHandle c;
    for (k = 0; k < n; k++) {
        AppendMenu(m, "\px");                /* text set after: no metacharacters */
        PStr(t, items[k]);
        SetMenuItemText(m, (short)(k + 1), t);
    }
    InsertMenu(m, -1);
    c = NewControl(gWin, r, "\p", false, 0, gMenuId, 0, kProcPopup + kPopupFixedWidth, gMenuId);
    SetControlMaximum(c, n);
    SetControlValue(c, 1);
    gMenuId++;
    return c;
}

/* the popup's menu ID is kept in its reference constant (Popup) */
static void SetPopupItems(ControlHandle c, const char *const *items, short n)
{
    MenuHandle m = GetMenuHandle((short)GetControlReference(c));
    Str255 t;
    short k;
    if (!m) return;
    while (CountMItems(m)) DeleteMenuItem(m, 1);
    for (k = 0; k < n; k++) {
        AppendMenu(m, "\px");
        PStr(t, items[k]);
        SetMenuItemText(m, (short)(k + 1), t);
    }
    SetControlMaximum(c, n ? n : 1);
}

static void Check(const char *label, ControlHandle *c, const Rect *r)
{
    Str255 t;
    PStr(t, label);
    *c = NewControl(gWin, r, t, false, 0, 0, 1, kProcCheckBox, 0);
}

static Tune *TuneFor(const char *guid, Boolean make)
{
    short i;
    for (i = 0; i < gTunes; i++)
        if (!strcmp(gTune[i].guid, guid)) return &gTune[i];
    if (!make || gTunes >= kMaxTunes) return NULL;
    memset(&gTune[gTunes], 0, sizeof gTune[0]);
    snprintf(gTune[gTunes].guid, sizeof gTune[0].guid, "%s", guid);
    gTune[gTunes].side = 'b';
    return &gTune[gTunes++];
}

static Profile *ProfileFor(const char *key, Boolean make)
{
    short i;
    for (i = 0; i < gProfs; i++)
        if (!strcmp(gProf[i].key, key)) return &gProf[i];
    if (!make || gProfs >= kMaxProfiles) return NULL;
    memset(&gProf[gProfs], 0, sizeof gProf[0]);
    snprintf(gProf[gProfs].key, sizeof gProf[0].key, "%s", key);
    return &gProf[gProfs++];
}

/* --- settings: load and save --- */

static void Defaults(Profile *p)
{
    /* for all programs: the usual game keys */
    static const char *const def[kButtons] = { "spc", "ctrl", "alt", "shift", "", "", "", "", "esc", "ret", "", "" };
    short i;
    for (i = 0; i < kButtons; i++) strcpy(p->btn[i], def[i]);
    p->dpad = 1;
    p->stick = 1;
}

static void ParseLine(char *l)
{
    char a[64], b[16], c[16], d[32];
    int n1, n2, n3;
    Tune *t;
    Profile *p;
    short i;
    if (sscanf(l, "front-only %d", &n1) == 1) gFrontOnly = n1 != 0;
    else if (sscanf(l, "keys %d", &n1) == 1) gKeysOn = n1 != 0;
    else if (sscanf(l, "tune %32s %d %d %d", a, &n1, &n2, &n3) == 4 && (t = TuneFor(a, true))) {
        t->dz = (short)n1; t->tr = (short)n2; t->swap = n3 != 0;
    } else if (sscanf(l, "use %32s %15s", a, b) == 2 && (t = TuneFor(a, true))) {
        t->side = !strcmp(b, "mac") ? 'm' : !strcmp(b, "linux") ? 'l' : 'b';
    } else if (sscanf(l, "label %63s", a) == 1 && (p = ProfileFor(a, true))) {
        const char *rest = l + 6 + strlen(a);
        while (*rest == ' ') rest++;
        wc_utf8_to_mac(rest, p->label, sizeof p->label);
    } else if (sscanf(l, "map %63s %15s", a, b) == 2 && (p = ProfileFor(a, true))) {
        p->used = true;
        if (!strcmp(b, "off")) p->off = true;
        else if (!strcmp(b, "button") && sscanf(l, "map %*s %*s %15s %31s", c, d) == 2) {
            for (i = 0; i < kButtons; i++)
                if (!strcmp(kBtnKey[i], c)) snprintf(p->btn[i], sizeof p->btn[i], "%.11s", strcmp(d, "none") ? d : "");
        } else if ((!strcmp(b, "dpad") || !strcmp(b, "stick")) && sscanf(l, "map %*s %*s %15s", c) == 1) {
            short v = !strcmp(c, "arrows") ? 1 : !strcmp(c, "wasd") ? 2 : 0;
            if (b[0] == 'd') p->dpad = v; else p->stick = v;
        }
    }
}

static void LoadSettings(void)
{
    static char text[16384];
    eb_conn *c;
    char *l, *next;
    Profile *all;
    gTunes = gProfs = 0;
    gFrontOnly = true;
    gKeysOn = false;
    text[0] = 0;
    gBridgeOK = (c = wm_conn(&gBridge)) && wm_done(&gBridge, eb_pads_settings(c, text, sizeof text)) == EB_OK;
    all = ProfileFor("*", true);
    Defaults(all);
    strcpy(all->label, "All programs");
    for (l = text; l && *l; l = next) {
        next = strchr(l, '\n');
        if (next) *next++ = 0;
        ParseLine(l);
    }
    all->used = true;
}

static const char *const kHow[3] = { "none", "arrows", "wasd" };

static void SaveSettings(void)
{
    static char text[16384], utf[128];
    size_t n = 0;
    short i, k;
    eb_conn *c;
    n += snprintf(text + n, sizeof text - n, "# EncoreOS game controllers (Game Controllers)\nfront-only %d\nkeys %d\n",
                  gFrontOnly ? 1 : 0, gKeysOn ? 1 : 0);
    for (i = 0; i < gTunes; i++) {
        Tune *t = &gTune[i];
        if (t->dz || t->tr || t->swap)
            n += snprintf(text + n, sizeof text - n, "tune %s %d %d %d\n", t->guid, t->dz, t->tr, t->swap ? 1 : 0);
        if (t->side != 'b')
            n += snprintf(text + n, sizeof text - n, "use %s %s\n", t->guid, t->side == 'm' ? "mac" : "linux");
    }
    for (i = 0; i < gProfs; i++) {
        Profile *p = &gProf[i];
        if (!p->used) continue;
        if (strcmp(p->key, "*") && p->label[0]) {
            wc_mac_to_utf8(p->label, strlen(p->label), utf, sizeof utf);
            n += snprintf(text + n, sizeof text - n, "label %s %s\n", p->key, utf);
        }
        if (p->off) {
            n += snprintf(text + n, sizeof text - n, "map %s off\n", p->key);
            continue;
        }
        for (k = 0; k < kButtons; k++)
            n += snprintf(text + n, sizeof text - n, "map %s button %s %s\n", p->key, kBtnKey[k],
                          p->btn[k][0] ? p->btn[k] : "none");
        n += snprintf(text + n, sizeof text - n, "map %s dpad %s\nmap %s stick %s\n",
                      p->key, kHow[p->dpad], p->key, kHow[p->stick]);
    }
    if ((c = wm_conn(&gBridge))) wm_done(&gBridge, eb_pads_set_settings(c, text));
}

/* --- pads --- */

static void AddPad(void *u, const char *line)
{
    char f[6][80];
    int n = 0;
    const char *p = line;
    Pad *d;
    (void)u;
    while (n < 6) {
        const char *t = strchr(p, '\t');
        size_t len = t ? (size_t)(t - p) : strlen(p);
        if (len >= sizeof f[0]) len = sizeof f[0] - 1;
        memcpy(f[n], p, len);
        f[n][len] = 0;
        n++;
        if (!t) break;
        p = t + 1;
    }
    if (n < 6 || gPads >= kMaxPads) return;
    d = &gPad[gPads++];
    memset(d, 0, sizeof *d);
    d->slot = (short)atoi(f[0]);
    wc_utf8_to_mac(f[1], d->name, sizeof d->name);
    snprintf(d->type, sizeof d->type, "%.15s", f[2]);
    snprintf(d->battery, sizeof d->battery, "%.11s", f[3]);
    snprintf(d->guid, sizeof d->guid, "%.32s", f[4]);
}

/*
 * Which button or axis an element is. InputSprocket's element list is not
 * in the report's order (seen on 9.2.2), so its own names are used:
 * "Button 3", "X Axis", "Rz Axis" and so on, from the HID usages.
 */
static short Which(const ISpElementInfo *in)
{
    char s[64];
    short len = in->theString[0] < 63 ? in->theString[0] : 63, i;
    memcpy(s, in->theString + 1, len);
    s[len] = 0;
    if (in->theKind == kISpElementKind_Button) {
        for (i = (short)(len - 1); i >= 0 && s[i] >= '0' && s[i] <= '9'; i--) ;
        if (i < len - 1) return (short)(atoi(s + i + 1) - 1);
        return -1;
    }
    if (in->theKind == kISpElementKind_Axis) {
        static const char *const names[6] = { "X", "Y", "Rx", "Ry", "Z", "Rz" };
        for (i = 0; i < 6; i++) {
            size_t n = strlen(names[i]);
            if (!strncmp(s, names[i], n) && (s[n] == ' ' || !s[n])) return i;
        }
    }
    return -1;
}

/* Find each pad among InputSprocket's devices: the USB pad carries the
   controller's name; pads with the same name are matched in slot order. */
static void MatchIsp(void)
{
    ISpDeviceReference refs[16];
    Boolean taken[16];
    UInt32 n = 0, i, m;
    short k;
    if (!gIsp || ISpDevices_Extract(16, &n, refs) != noErr) n = 0;
    memset(taken, 0, sizeof taken);
    for (k = 0; k < gPads; k++) {
        Pad *d = &gPad[k];
        d->isp = NULL;
        d->nEl = 0;
        for (i = 0; i < n && i < 16; i++) {
            ISpDeviceDefinition def;
            char nm[64];
            short len;
            if (taken[i]) continue;
            memset(&def, 0, sizeof def);
            if (ISpDevice_GetDefinition(refs[i], sizeof def, &def) != noErr) continue;
            len = def.deviceName[0] < 63 ? def.deviceName[0] : 63;
            memcpy(nm, def.deviceName + 1, len);
            nm[len] = 0;
            if (strcmp(nm, d->name)) continue;
            taken[i] = true;
            d->isp = refs[i];
            break;
        }
        if (d->isp) {
            ISpElementListReference list;
            ISpElementReference el[24];
            if (ISpDevice_GetElementList(d->isp, &list) == noErr &&
                ISpElementList_Extract(list, 24, &m, el) == noErr) {
                for (i = 0; i < m && d->nEl < 24; i++) {
                    ISpElementInfo info;
                    if (ISpElement_GetInfo(el[i], &info) != noErr) continue;
                    d->el[d->nEl] = el[i];
                    d->kind[d->nEl] = info.theKind;
                    d->which[d->nEl++] = Which(&info);
                }
            }
            {   /* no numbered names: fall back to the list's order */
                short b = 0, a = 0, j;
                Boolean named = false;
                for (j = 0; j < d->nEl; j++)
                    if (d->kind[j] == kISpElementKind_Button && d->which[j] >= 0) named = true;
                for (j = 0; !named && j < d->nEl; j++)
                    if (d->kind[j] == kISpElementKind_Button) d->which[j] = b++;
                named = false;
                for (j = 0; j < d->nEl; j++)
                    if (d->kind[j] == kISpElementKind_Axis && d->which[j] >= 0) named = true;
                for (j = 0; !named && j < d->nEl; j++)
                    if (d->kind[j] == kISpElementKind_Axis) d->which[j] = a++;
            }
            ISpDevices_Activate(1, &d->isp);
        }
    }
}

/* No buttons known yet (macrt's "unmapped"): Mac OS does not get it. */
static Boolean Unmapped(const Pad *d) { return !strcmp(d->type, "unmapped"); }

/* One Mac OS never sees, so there is no use in waiting for it. */
static Boolean NotForMac(const Pad *d)
{
    Tune *t = TuneFor(d->guid, false);
    return Unmapped(d) || (t && t->side == 'l');
}

/* Ask for the pads again; true when the list changed. */
static Boolean LoadPads(void)
{
    eb_conn *c;
    static Pad old[kMaxPads];
    short oldN = gPads, i;
    Boolean same;
    memcpy(old, gPad, sizeof old);
    gPads = 0;
    if ((c = wm_conn(&gBridge))) wm_done(&gBridge, eb_pads_list(c, AddPad, NULL));
    same = oldN == gPads;
    for (i = 0; same && i < gPads; i++)
        same = !strcmp(old[i].guid, gPad[i].guid) && !strcmp(old[i].battery, gPad[i].battery) &&
               !strcmp(old[i].type, gPad[i].type) && (old[i].isp != NULL || NotForMac(&gPad[i]));
    MatchIsp();
    /*
     * InputSprocket learns its devices when it starts, so a controller
     * plugged in after that is found by starting it again (USB needs a
     * moment to set a new pad up first).
     */
    for (i = 0; i < gPads && (gPad[i].isp || NotForMac(&gPad[i])); i++) ;
    if (i == gPads || !gIsp) {
        gUnmatchedSince = 0;
    } else if (!gUnmatchedSince) {
        gUnmatchedSince = TickCount();
    } else if (TickCount() - gUnmatchedSince > 180 && TickCount() - gLastRestart > 300) {
        gLastRestart = TickCount();
        ISpShutdown();
        gIsp = ISpStartup() == noErr;
        MatchIsp();
    }
    for (i = 0; same && i < gPads; i++)
        same = gPad[i].isp == old[i].isp;
    if (same)
        for (i = 0; i < gPads; i++) {
            memcpy(gPad[i].state, old[i].state, sizeof gPad[i].state);
            memcpy(gPad[i].moved, old[i].moved, sizeof gPad[i].moved);
        }
    /* the same controller stays chosen when the others change places */
    {
        short was = gSel, now = -1;
        for (i = 0; i < gPads && oldN; i++)
            if (!strcmp(gPad[i].guid, old[was].guid) && (now < 0 || gPad[i].slot == old[was].slot)) now = i;
        gSel = now < 0 ? 0 : now;
    }
    return !same;
}

/*
 * Map Buttons: what to press, in this order. While it runs, the picture
 * shows the control asked for as pressed (Btn and Axis below), macrt
 * reports the controller's own inputs (pads.learned), and the result is
 * one SDL mapping line, which Mac OS and Linux apps then both follow.
 */
typedef struct { const char *field; signed char btn, axis; short value; const char *ask; } Step;
static const Step kSteps[] = {
    { "a", 0, -1, 0, "Press the bottom face button (A)." },
    { "b", 1, -1, 0, "Press the right face button (B)." },
    { "x", 2, -1, 0, "Press the left face button (X)." },
    { "y", 3, -1, 0, "Press the top face button (Y)." },
    { "leftshoulder", 4, -1, 0, "Press the left shoulder button." },
    { "rightshoulder", 5, -1, 0, "Press the right shoulder button." },
    { "lefttrigger", -1, 4, 1000, "Press the left trigger, all the way." },
    { "righttrigger", -1, 5, 1000, "Press the right trigger, all the way." },
    { "back", 6, -1, 0, "Press Back (Select)." },
    { "start", 7, -1, 0, "Press Start." },
    { "guide", 10, -1, 0, "Press the button in the middle (Home), if there is one." },
    { "dpup", 11, -1, 0, "Press up on the d-pad." },
    { "dpdown", 12, -1, 0, "Press down on the d-pad." },
    { "dpleft", 13, -1, 0, "Press left on the d-pad." },
    { "dpright", 14, -1, 0, "Press right on the d-pad." },
    { "leftx", -1, 0, 1000, "Push the left stick to the right." },
    { "lefty", -1, 1, 1000, "Push the left stick down." },
    { "rightx", -1, 2, 1000, "Push the right stick to the right." },
    { "righty", -1, 3, 1000, "Push the right stick down." },
    { "leftstick", 8, -1, 0, "Click the left stick." },
    { "rightstick", 9, -1, 0, "Click the right stick." },
};
enum { kStepCount = sizeof kSteps / sizeof kSteps[0] };
static short gStep = -1;                /* -1: not mapping */
static char gGot[kStepCount][8];        /* "" skipped */
static char gMapGuid[33];
static uint32_t gSeen;
static Boolean gUsed;                   /* the last input was taken already */

/* the pad's state as the Mac sees it: button n (0-based, macrt's order) */
static Boolean Btn(const Pad *d, short n)
{
    short i;
    if (gStep >= 0) return kSteps[gStep].btn == n;
    for (i = 0; i < d->nEl; i++)
        if (d->kind[i] == kISpElementKind_Button && d->which[i] == n) return d->state[i] != 0;
    return false;
}

/* axis n (X, Y, Rx, Ry, Z, Rz) as -1000..1000 (sticks, up negative) or
   0..1000 (triggers) */
static short Axis(const Pad *d, short n)
{
    short i;
    if (gStep >= 0) return kSteps[gStep].axis == n ? kSteps[gStep].value : 0;
    for (i = 0; i < d->nEl; i++)
        if (d->kind[i] == kISpElementKind_Axis && d->which[i] == n) {
            long v = (long)(d->state[i] >> 16) - 0x8000;          /* -32768..32767 */
            if (!d->moved[i] && !d->state[i]) return 0;
            if (n >= 4) return (short)((d->state[i] >> 16) * 1000L / 0xFFFF);
            if (n == 1 || n == 3) v = -v;                         /* InputSprocket: up is high */
            return (short)(v * 1000L / 32768);
        }
    return 0;
}

/* --- drawing --- */

/* pressed: the Platinum selection's deep blue, unlike any face colour */
static void Blue(void) { sa_rgb(0x2222, 0x2222, 0x8888); }
static void Light(void) { sa_rgb(0xeeee, 0xeeee, 0xeeee); }
static void Dark(void) { sa_rgb(0x4444, 0x4444, 0x4444); }

static Rect TesterRect(void)
{
    Rect r;
    SetRect(&r, kPaneL + 14, kPaneT + 58, kPaneR - 14, kPaneT + 232);
    return r;
}

/* one round button at (x, y), lit when down; label drawn inside */
static void RoundBtn(short x, short y, short rad, Boolean down, const char *label,
                     unsigned short r, unsigned short g, unsigned short b)
{
    Rect o;
    SetRect(&o, (short)(x - rad), (short)(y - rad), (short)(x + rad), (short)(y + rad));
    if (down) Blue(); else sa_rgb(r, g, b);
    PaintOval(&o);
    Dark();
    FrameOval(&o);
    if (label && *label) {
        if (down) sa_rgb(0xffff, 0xffff, 0xffff); else sa_rgb(0x2222, 0x2222, 0x2222);
        MoveTo((short)(x - sa_width(label) / 2), (short)(y + 4));
        sa_draw(label);
    }
}

/* PlayStation's symbols, drawn (Mac OS Roman has no such characters) */
static void PsSymbol(short x, short y, short which, Boolean down)
{
    Rect o;
    PenSize(2, 2);
    if (down) sa_rgb(0xffff, 0xffff, 0xffff);
    else if (which == 0) sa_rgb(0x7777, 0x9999, 0xeeee);
    else if (which == 1) sa_rgb(0xeeee, 0x5555, 0x5555);
    else if (which == 2) sa_rgb(0xeeee, 0x8888, 0xcccc);
    else sa_rgb(0x4444, 0xcccc, 0x9999);
    switch (which) {
    case 0: MoveTo((short)(x - 4), (short)(y - 4)); LineTo((short)(x + 3), (short)(y + 3));
            MoveTo((short)(x + 3), (short)(y - 4)); LineTo((short)(x - 4), (short)(y + 3)); break;
    case 1: SetRect(&o, (short)(x - 5), (short)(y - 5), (short)(x + 5), (short)(y + 5)); FrameOval(&o); break;
    case 2: SetRect(&o, (short)(x - 4), (short)(y - 4), (short)(x + 4), (short)(y + 4)); FrameRect(&o); break;
    default: MoveTo(x, (short)(y - 5)); LineTo((short)(x + 5), (short)(y + 3));
             LineTo((short)(x - 5), (short)(y + 3)); LineTo(x, (short)(y - 5)); break;
    }
    PenSize(1, 1);
}

static void Stick(short x, short y, short ax, short ay, Boolean click, short deadzone)
{
    Rect o;
    short dx = (short)(ax * 13L / 1000), dy = (short)(ay * 13L / 1000);
    SetRect(&o, (short)(x - 22), (short)(y - 22), (short)(x + 22), (short)(y + 22));
    Light();
    PaintOval(&o);
    Dark();
    FrameOval(&o);
    if (deadzone) {                        /* the dead zone, as a ring */
        short dr = (short)(22L * deadzone / 100 + 9);
        SetRect(&o, (short)(x - dr), (short)(y - dr), (short)(x + dr), (short)(y + dr));
        sa_rgb(0xaaaa, 0xaaaa, 0xaaaa);
        FrameOval(&o);
    }
    SetRect(&o, (short)(x + dx - 9), (short)(y + dy - 9), (short)(x + dx + 9), (short)(y + dy + 9));
    if (click) Blue(); else sa_rgb(0x8888, 0x8888, 0x8888);
    PaintOval(&o);
    Dark();
    FrameOval(&o);
}

static void TriggerBar(short x, short y, short v, const char *label)
{
    Rect o;
    SetRect(&o, x, y, (short)(x + 44), (short)(y + 8));
    sa_rgb(0xffff, 0xffff, 0xffff);
    PaintRect(&o);
    SetRect(&o, x, y, (short)(x + 44L * v / 1000), (short)(y + 8));
    Blue();
    PaintRect(&o);
    SetRect(&o, x, y, (short)(x + 44), (short)(y + 8));
    Dark();
    FrameRect(&o);
    MoveTo((short)(x - 4 - sa_width(label)), (short)(y + 8));
    sa_draw(label);
}

static void Centered(short cx, short y, const char *s)
{
    MoveTo((short)(cx - sa_width(s) / 2), y);
    sa_draw(s);
}

/* The chosen controller, drawn in the standard layout as the Mac sees it. */
static void DrawTester(void)
{
    Rect area = TesterRect(), body, o;
    const Pad *d = gPads ? &gPad[gSel] : NULL;
    Tune *t = d ? TuneFor(d->guid, false) : NULL;
    short cx = (short)((area.left + area.right) / 2), cy = (short)(area.top + 98);
    Boolean nin = d && !strcmp(d->type, "nintendo"), ps = d && !strcmp(d->type, "playstation");
    short i;

    sa_rgb(0xffff, 0xffff, 0xffff);
    PaintRect(&area);
    TextFont(1);
    TextSize(9);
    if (!d) {
        Dark();
        Centered(cx, (short)(cy - 8), "No game controller is connected.");
        Centered(cx, (short)(cy + 8), "Plug one into the PC, or pair one in Bluetooth.");
        goto out;
    }
    if (gStep < 0 && Unmapped(d)) {
        Dark();
        Centered(cx, (short)(cy - 8), "EncoreOS does not know this controller's buttons yet.");
        Centered(cx, (short)(cy + 8), "Click Map Buttons and press each one when it is asked for.");
        goto out;
    }
    if (gStep < 0 && !d->isp) {
        Dark();
        Centered(cx, cy, (t && t->side == 'l') ? "This controller is set for Linux apps only."
                                              : "Mac OS is still finding this controller\311");
        goto out;
    }
    /* body: a rounded pad with two grips */
    SetRect(&body, (short)(cx - 140), (short)(cy - 50), (short)(cx + 140), (short)(cy + 34));
    sa_rgb(0xdddd, 0xdddd, 0xe4e4);
    SetRect(&o, (short)(cx - 140), (short)(cy - 14), (short)(cx - 60), (short)(cy + 66));
    PaintOval(&o);
    SetRect(&o, (short)(cx + 60), (short)(cy - 14), (short)(cx + 140), (short)(cy + 66));
    PaintOval(&o);
    PaintRoundRect(&body, 60, 60);
    Dark();
    FrameRoundRect(&body, 60, 60);
    /* shoulders, and the triggers' travel above them */
    for (i = 0; i < 2; i++) {
        short x = i ? (short)(cx + 64) : (short)(cx - 124);
        SetRect(&o, x, (short)(cy - 60), (short)(x + 60), (short)(cy - 50));
        if (Btn(d, (short)(4 + i))) Blue(); else Light();
        PaintRoundRect(&o, 8, 8);
        Dark();
        FrameRoundRect(&o, 8, 8);
        TriggerBar((short)(x + 16), (short)(cy - 78), Axis(d, (short)(4 + i)),
                   i ? (nin ? "ZR" : ps ? "R2" : "RT") : (nin ? "ZL" : ps ? "L2" : "LT"));
    }
    Stick((short)(cx - 90), (short)(cy - 12), Axis(d, 0), Axis(d, 1), Btn(d, 8), t ? t->dz : 0);
    Stick((short)(cx + 44), (short)(cy + 20), Axis(d, 2), Axis(d, 3), Btn(d, 9), t ? t->dz : 0);
    /* d-pad */
    {
        short x = (short)(cx - 44), y = (short)(cy + 20);
        static const signed char ox[4] = { 0, 0, -1, 1 }, oy[4] = { -1, 1, 0, 0 };
        for (i = 0; i < 4; i++) {
            SetRect(&o, (short)(x + ox[i] * 11 - 6), (short)(y + oy[i] * 11 - 6),
                    (short)(x + ox[i] * 11 + 6), (short)(y + oy[i] * 11 + 6));
            if (Btn(d, (short)(11 + i))) Blue(); else sa_rgb(0x9999, 0x9999, 0x9999);
            PaintRect(&o);
            Dark();
            FrameRect(&o);
        }
    }
    /* face buttons: south, east, west, north (macrt's A, B, X, Y) */
    {
        short x = (short)(cx + 90), y = (short)(cy - 12);
        static const signed char ox[4] = { 0, 1, -1, 0 }, oy[4] = { 1, 0, 0, -1 };
        static const char *const xb[4] = { "A", "B", "X", "Y" }, *const nn[4] = { "B", "A", "Y", "X" };
        static const unsigned short col[4][3] = {
            { 0x6666, 0xbbbb, 0x5555 }, { 0xdddd, 0x5555, 0x5555 }, { 0x5555, 0x8888, 0xdddd }, { 0xeeee, 0xcccc, 0x4444 } };
        for (i = 0; i < 4; i++) {
            short bx = (short)(x + ox[i] * 17), by = (short)(y + oy[i] * 17);
            Boolean down = Btn(d, i);
            if (ps) {
                RoundBtn(bx, by, 9, down, "", 0x3333, 0x3333, 0x3333);
                PsSymbol(bx, by, i, down);
            } else if (nin) {
                RoundBtn(bx, by, 9, down, nn[i], 0xcccc, 0xcccc, 0xcccc);
            } else {
                RoundBtn(bx, by, 9, down, xb[i], col[i][0], col[i][1], col[i][2]);
            }
        }
    }
    /* back, guide, start */
    RoundBtn((short)(cx - 26), (short)(cy - 26), 6, Btn(d, 6), "", 0xaaaa, 0xaaaa, 0xaaaa);
    RoundBtn(cx, (short)(cy - 34), 8, Btn(d, 10), "", 0xbbbb, 0xbbbb, 0xbbbb);
    RoundBtn((short)(cx + 26), (short)(cy - 26), 6, Btn(d, 7), "", 0xaaaa, 0xaaaa, 0xaaaa);
    Dark();
    Centered((short)(cx - 26), (short)(cy - 9), ps ? "Create" : nin ? "\320" : "Back");
    Centered((short)(cx + 26), (short)(cy - 9), ps ? "Options" : nin ? "+" : "Start");
out:
    Dark();
    FrameRect(&area);
    sa_rgb(0, 0, 0);
    TextFont(0);
    TextSize(12);
}

static void Battery(const Pad *d, char *s, size_t cap)
{
    if (!strcmp(d->battery, "wired")) snprintf(s, cap, "Connected by cable.");
    else if (!strcmp(d->battery, "unknown")) snprintf(s, cap, "This controller does not report its battery.");
    else snprintf(s, cap, "Battery: %s%%", d->battery);
}

/* Mac OS & Linux: where each controller goes */
static void DrawSides(void)
{
    short i, y = kPaneT + 40;
    Rect o;
    TextFont(0);
    TextSize(12);
    sa_rgb(0, 0, 0);
    MoveTo(kPaneL + 14, y);
    sa_draw("Controller");
    MoveTo(kPaneL + 262, y);
    sa_draw("Mac OS games");
    MoveTo(kPaneL + 352, y);
    sa_draw("Linux apps");
    y += 6;
    sa_rgb(0x8888, 0x8888, 0x8888);
    MoveTo(kPaneL + 14, y);
    LineTo(kPaneR - 14, y);
    TextFont(1);
    TextSize(10);
    sa_rgb(0, 0, 0);
    if (!gPads) {
        MoveTo(kPaneL + 14, (short)(y + 20));
        sa_draw("No controller is connected.");
    }
    for (i = 0; i < gPads; i++) {
        Tune *t = TuneFor(gPad[i].guid, false);
        char side = t ? t->side : 'b';
        short ry = (short)(y + 22 + i * 24), k;
        sa_rgb(0, 0, 0);
        MoveTo(kPaneL + 14, ry);
        sa_draw(gPad[i].name);
        for (k = 0; k < 2; k++) {
            Boolean on = k == 0 ? side != 'l' : side != 'm';
            short x = (short)(kPaneL + (k ? 382 : 302));
            SetRect(&o, (short)(x - 6), (short)(ry - 10), (short)(x + 6), (short)(ry + 2));
            if (on) sa_rgb(0x3333, 0xaaaa, 0x4444); else sa_rgb(0xdddd, 0xdddd, 0xdddd);
            PaintOval(&o);
            Dark();
            FrameOval(&o);
        }
    }
    sa_rgb(0, 0, 0);
    {
        Rect r;
        SetRect(&r, kPaneL + 14, kPaneT + 226, kPaneR - 14, kPaneB - 10);
        sa_para("Mac OS games use the controllers through InputSprocket: choose a game's "
                "controls in the game's own setup (often \"Configure Controls\" or "
                "\"Input\"), where the controller shows under its own name. Linux apps "
                "find the controllers by themselves.", &r, 13);
        OffsetRect(&r, 0, 56);
        sa_para("To keep a controller to one side, choose it in Controllers and set "
                "\"Use with\". Linux apps already open keep what they had until they "
                "are opened again.", &r, 13);
    }
    TextFont(0);
    TextSize(12);
}

static void DrawList(void)
{
    Rect r, row;
    short i;
    SetRect(&r, kListL, kListT, kListL + kListW, kListT + kSectionCount * kRowH + 4);
    InsetRect(&r, -1, -1);
    DrawThemeListBoxFrame(&r, kThemeStateActive);
    InsetRect(&r, 1, 1);
    sa_rgb(0xffff, 0xffff, 0xffff);
    PaintRect(&r);
    TextFont(0);
    TextSize(12);
    for (i = 0; i < kSectionCount; i++) {
        SetRect(&row, r.left, (short)(r.top + 2 + i * kRowH), r.right, (short)(r.top + 2 + (i + 1) * kRowH));
        if (i == gSection) { sa_rgb(0xcccc, 0xcccc, 0xffff); PaintRect(&row); }
        sa_rgb(0, 0, 0);
        MoveTo((short)(row.left + 8), (short)(row.bottom - 6));
        sa_draw(kSections[i]);
    }
}

static void Label(short x, short y, const char *s)
{
    MoveTo(x, (short)(y + 15));
    sa_draw(s);
}

static Boolean KeysHidden(void)
{
    return GetControlValue(gOffBox) != 0;
}

static void Draw(void)
{
    char s[96];
    short i;
    SetPort(gWin);
    EraseRect(&gWin->portRect);
    DrawControls(gWin);
    DrawList();
    TextFont(0);
    TextSize(12);
    sa_rgb(0, 0, 0);
    if (!gBridgeOK) {
        Rect r;
        SetRect(&r, kListL, kPaneB - 60, kListL + kListW, kPaneB);
        TextFont(1);
        TextSize(9);
        sa_para("EncoreOS is not answering: settings can't be changed now.", &r, 12);
        TextFont(0);
        TextSize(12);
    }
    if (gSection == kSecPads) {
        if (gPads) Label(kPaneL + 14, kPaneT + 28, "Controller:");
        DrawTester();
        if (gStep >= 0) {
            Rect r;
            Label(kPaneL + 106, kPaneT + 29, gPad[gSel].name);
            Label(kPaneL + 14, kPaneT + 242, kSteps[gStep].ask);
            SetRect(&r, kPaneL + 14, kPaneT + 268, kPaneR - 14, kPaneB - 40);
            TextFont(1);
            TextSize(10);
            snprintf(s, sizeof s, "%d of %d.  %s", gStep + 1, (int)kStepCount,
                     gUsed ? "That one is in use already; press another." : "");
            sa_para(s, &r, 13);
            OffsetRect(&r, 0, 20);
            sa_para("Press it and let go. Skip what this controller does not have. "
                    "Mac OS games and Linux apps both use the result.", &r, 13);
            TextFont(0);
            TextSize(12);
        } else if (gPads && Unmapped(&gPad[gSel])) {
            ;
        } else if (gPads) {
            Label(kPaneL + 14, kPaneT + 242, "Use with:");
            Label(kPaneL + 14, kPaneT + 294, "Stick dead zone:");
            Label(kPaneL + 14, kPaneT + 320, "Triggers press at:");
            TextFont(1);
            TextSize(10);
            Battery(&gPad[gSel], s, sizeof s);
            MoveTo(kPaneL + 14, kPaneB - 46);
            sa_draw(s);
            TextFont(0);
            TextSize(12);
        }
    } else if (gSection == kSecKeys) {
        Label(kPaneL + 14, kPaneT + 52, "Settings for:");
        if (!KeysHidden()) {
            static const char *const names[kButtons] = { "A (bottom):", "B (right):", "X (left):", "Y (top):",
                "Left shoulder:", "Right shoulder:", "Left trigger:", "Right trigger:", "Back:", "Start:",
                "L. stick click:", "R. stick click:" };
            for (i = 0; i < kButtons; i++)
                Label((short)(kPaneL + 14 + (i / 6) * 212), (short)(kPaneT + 108 + (i % 6) * 26), names[i]);
            Label(kPaneL + 14, kPaneT + 268, "D-pad:");
            Label(kPaneL + 232, kPaneT + 268, "Left stick:");
        }
        {
            Rect r;
            SetRect(&r, kPaneL + 14, kPaneT + 306, kPaneR - 14, kPaneB - 8);
            TextFont(1);
            TextSize(10);
            sa_para("Keys reach whatever is in front, Mac programs and Linux apps alike. "
                    "\"Settings for\" lists the programs open now; a program's own settings "
                    "are used while it is in front, \"All programs\" otherwise. Hold Back "
                    "and Start together for three seconds to turn keys off.", &r, 13);
            TextFont(0);
            TextSize(12);
        }
    } else {
        DrawSides();
    }
}

/* --- controls --- */

static const char *gPadNames[kMaxPads];
static char gPadLabels[kMaxPads][96];

/* "Settings for": all programs, the programs running now, then ones that
   have settings of their own */
static short gProfIdx[kMaxProfiles + 1], gProfCount;

static void AddRunning(void)
{
    ProcessSerialNumber psn = { 0, kNoProcess };
    while (GetNextProcess(&psn) == noErr) {
        ProcessInfoRec info;
        Str31 name;
        FSSpec spec;
        char key[64], label[64];
        Profile *p;
        memset(&info, 0, sizeof info);
        info.processInfoLength = sizeof info;
        info.processName = name;
        info.processAppSpec = &spec;
        if (GetProcessInformation(&psn, &info) != noErr) continue;
        if (info.processMode & modeOnlyBackground) continue;
        if (info.processSignature == 'MACS' || info.processSignature == 'EnGC' ||
            info.processSignature == 'EnLW') continue;
        memcpy(label, name + 1, name[0]);
        label[name[0]] = 0;
        if (info.processSignature == 'EnLA') {
            /* a Linux app's own process: its desktop ID (as EncoreOS Disks reports it) */
            short ref, cur = CurResFile(), k = 6, i;
            Handle h;
            strcpy(key, "linux:");
            ref = FSpOpenResFile(&spec, fsRdPerm);
            if (ref == -1) continue;
            if ((h = Get1Resource('STR ', 128)) != NULL)
                for (i = 0; i < (unsigned char)(*h)[0] && k < 62; i++) {
                    char ch = (*h)[1 + i];
                    if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
                        ch == '.' || ch == '-' || ch == '_' || ch == '+')
                        key[k++] = ch;
                }
            key[k] = 0;
            CloseResFile(ref);
            UseResFile(cur);
            if (k == 6) continue;
            strncat(label, " (Linux)", sizeof label - strlen(label) - 1);
        } else {
            snprintf(key, sizeof key, "mac:%08lx", (unsigned long)info.processSignature);
        }
        if ((p = ProfileFor(key, true)) != NULL && !p->label[0])
            snprintf(p->label, sizeof p->label, "%s", label);
    }
}

static void FillProfiles(void)
{
    static const char *items[kMaxProfiles + 1];
    short i;
    AddRunning();
    gProfCount = 0;
    for (i = 0; i < gProfs; i++) {
        gProfIdx[gProfCount] = i;
        items[gProfCount++] = gProf[i].label[0] ? gProf[i].label : gProf[i].key;
    }
    SetPopupItems(gProfPop, items, gProfCount);
}

static Profile *CurProfile(void)
{
    short v = GetControlValue(gProfPop);
    if (v < 1 || v > gProfCount) return &gProf[0];
    return &gProf[gProfIdx[v - 1]];
}

static short KeyIndex(const char *code)
{
    short k;
    for (k = 0; k < kKeyCount; k++)
        if (!strcmp(kKeys[k][1], code)) return k;
    return 0;
}

static void ShowSection(short sec);

/* Put the settings into the controls, then show the section. */
static void Refresh(void)
{
    short i;
    if (gPads) {
        Tune *t = TuneFor(gPad[gSel].guid, false);
        for (i = 0; i < gPads; i++) {
            if (Unmapped(&gPad[i])) snprintf(gPadLabels[i], sizeof gPadLabels[i], "%s (buttons not known)", gPad[i].name);
            else snprintf(gPadLabels[i], sizeof gPadLabels[i], "%s (player %d)", gPad[i].name, gPad[i].slot + 1);
            gPadNames[i] = gPadLabels[i];
        }
        SetPopupItems(gPadPop, gPadNames, gPads);
        SetControlValue(gPadPop, (short)(gSel + 1));
        SetControlValue(gUsePop, !t || t->side == 'b' ? 1 : t->side == 'm' ? 2 : 3);
        SetControlValue(gSwap, t && t->swap);
        SetControlValue(gDzPop, 1);
        for (i = 0; i < (short)(sizeof kDz / sizeof kDz[0]); i++)
            if (t && t->dz == kDz[i]) SetControlValue(gDzPop, (short)(i + 1));
        SetControlValue(gTrPop, 1);
        for (i = 0; i < (short)(sizeof kTr / sizeof kTr[0]); i++)
            if (t && t->tr == kTr[i]) SetControlValue(gTrPop, (short)(i + 1));
    }
    SetControlValue(gKeysOnBox, gKeysOn);
    SetControlValue(gFrontBox, gFrontOnly);
    {
        Profile *p = CurProfile();
        SetControlValue(gOffBox, p->off);
        HiliteControl(gOffBox, p == &gProf[0] ? 255 : 0);
        for (i = 0; i < kButtons; i++) SetControlValue(gBtnPop[i], (short)(KeyIndex(p->btn[i]) + 1));
        SetControlValue(gDpadPop, (short)(p->dpad == 0 ? 3 : p->dpad));
        SetControlValue(gStickPop, (short)(p->stick == 0 ? 3 : p->stick));
    }
    ShowSection(gSection);
}

static void ShowSection(short sec)
{
    ControlHandle pads[6];
    short i;
    Boolean keys = sec == kSecKeys, perKey = keys && !KeysHidden();
    Str255 t;
    pads[0] = gPadPop; pads[1] = gUsePop; pads[2] = gSwap; pads[3] = gDzPop; pads[4] = gTrPop; pads[5] = gRumble;
    gSection = sec;
    PStr(t, kSections[sec]);
    SetControlTitle(gGroup, t);
    for (i = 0; i < 6; i++) {
        /* for one whose buttons are not known only the choice of controller */
        if (sec == kSecPads && gPads && gStep < 0 && (i == 0 || !Unmapped(&gPad[gSel]))) ShowControl(pads[i]);
        else HideControl(pads[i]);
    }
    if (sec == kSecPads && gPads && gStep < 0) ShowControl(gMap); else HideControl(gMap);
    if (gStep >= 0) { ShowControl(gSkip); ShowControl(gBack); ShowControl(gCancel); HiliteControl(gBack, gStep ? 0 : 255); }
    else { HideControl(gSkip); HideControl(gBack); HideControl(gCancel); }
    if (keys) { ShowControl(gKeysOnBox); ShowControl(gProfPop); ShowControl(gOffBox); }
    else { HideControl(gKeysOnBox); HideControl(gProfPop); HideControl(gOffBox); }
    for (i = 0; i < kButtons; i++)
        if (perKey) ShowControl(gBtnPop[i]); else HideControl(gBtnPop[i]);
    if (perKey) { ShowControl(gDpadPop); ShowControl(gStickPop); }
    else { HideControl(gDpadPop); HideControl(gStickPop); }
    if (sec == kSecSides) ShowControl(gFrontBox); else HideControl(gFrontBox);
    SetPort(gWin);
    InvalRect(&gWin->portRect);
}

static void Setup(void)
{
    Rect r, screen = qd.screenBits.bounds;
    static const char *const use[] = { "Mac OS and Linux apps", "Mac OS only", "Linux apps only" };
    static const char *const dz[] = { "None", "5%", "10%", "15%", "20%", "25%", "30%" };
    static const char *const tr[] = { "The lightest touch", "10%", "A quarter", "Half way", "Three quarters" };
    static const char *const how[] = { "Arrow keys", "W A S D", "Nothing" };
    static const char *keys[kKeyCount];
    static const char *const none[] = { " " };
    short i;

    SetRect(&r, 0, 0, kWinW, kWinH);
    OffsetRect(&r, (short)((screen.right - kWinW) / 2), 60);
    gWin = NewCWindow(NULL, &r, "\pGame Controllers", true, kWindowDocumentProc, (WindowPtr)-1, true, 0);
    SetPort(gWin);
    SetThemeWindowBackground(gWin, kThemeBrushDialogBackgroundActive, false);
    SetRect(&r, kPaneL, kPaneT, kPaneR, kPaneB);
    gGroup = NewControl(gWin, &r, "\p", true, 0, 0, 1, kProcGroupBoxPrimary, 0);

    /* Controllers */
    SetRect(&r, kPaneL + 100, kPaneT + 28, kPaneR - 14, kPaneT + 48);
    gPadPop = Popup(&r, none, 1);
    SetRect(&r, kPaneL + 132, kPaneT + 242, kPaneR - 14, kPaneT + 262);
    gUsePop = Popup(&r, use, 3);
    SetRect(&r, kPaneL + 14, kPaneT + 268, kPaneR - 14, kPaneT + 286);
    Check("Swap A with B and X with Y", &gSwap, &r);
    SetRect(&r, kPaneL + 132, kPaneT + 294, kPaneL + 300, kPaneT + 314);
    gDzPop = Popup(&r, dz, 7);
    SetRect(&r, kPaneL + 132, kPaneT + 320, kPaneL + 300, kPaneT + 340);
    gTrPop = Popup(&r, tr, 5);
    SetRect(&r, kPaneR - 114, kPaneB - 34, kPaneR - 14, kPaneB - 14);
    gRumble = NewControl(gWin, &r, "\pRumble", false, 0, 0, 1, kProcPushButton, 0);
    SetRect(&r, kPaneR - 244, kPaneB - 34, kPaneR - 126, kPaneB - 14);
    gMap = NewControl(gWin, &r, "\pMap Buttons\311", false, 0, 0, 1, kProcPushButton, 0);
    SetRect(&r, kPaneR - 94, kPaneB - 34, kPaneR - 14, kPaneB - 14);
    gSkip = NewControl(gWin, &r, "\pSkip", false, 0, 0, 1, kProcPushButton, 0);
    SetRect(&r, kPaneR - 186, kPaneB - 34, kPaneR - 106, kPaneB - 14);
    gBack = NewControl(gWin, &r, "\pBack", false, 0, 0, 1, kProcPushButton, 0);
    SetRect(&r, kPaneL + 14, kPaneB - 34, kPaneL + 94, kPaneB - 14);
    gCancel = NewControl(gWin, &r, "\pCancel", false, 0, 0, 1, kProcPushButton, 0);

    /* Keyboard Keys */
    SetRect(&r, kPaneL + 14, kPaneT + 26, kPaneR - 14, kPaneT + 44);
    Check("Controller buttons type keys", &gKeysOnBox, &r);
    SetRect(&r, kPaneL + 110, kPaneT + 52, kPaneR - 14, kPaneT + 72);
    gProfPop = Popup(&r, none, 1);
    SetRect(&r, kPaneL + 14, kPaneT + 78, kPaneR - 14, kPaneT + 96);
    Check("No keys: this program has its own controller support", &gOffBox, &r);
    for (i = 0; i < kKeyCount; i++) keys[i] = kKeys[i][0];
    for (i = 0; i < kButtons; i++) {
        short col = (short)(i / 6), row = (short)(i % 6);
        SetRect(&r, (short)(kPaneL + 116 + col * 212), (short)(kPaneT + 108 + row * 26),
                (short)(kPaneL + 210 + col * 212), (short)(kPaneT + 128 + row * 26));
        gBtnPop[i] = Popup(&r, keys, kKeyCount);
    }
    SetRect(&r, kPaneL + 116, kPaneT + 268, kPaneL + 222, kPaneT + 288);
    gDpadPop = Popup(&r, how, 3);
    SetRect(&r, kPaneL + 310, kPaneT + 268, kPaneL + 414, kPaneT + 288);
    gStickPop = Popup(&r, how, 3);

    /* Mac OS & Linux */
    SetRect(&r, kPaneL + 14, kPaneT + 184, kPaneR - 14, kPaneT + 202);
    Check("Mac OS games ignore pads while a Linux app is in front", &gFrontBox, &r);

    FillProfiles();
    Refresh();
}

/* --- Map Buttons --- */

static void EndMapping(void)
{
    eb_conn *c;
    if (gStep < 0) return;
    gStep = -1;
    if ((c = wm_conn(&gBridge))) wm_done(&gBridge, eb_pads_learn(c, ""));
}

static void StartMapping(void)
{
    eb_conn *c;
    if (!gPads) return;
    strcpy(gMapGuid, gPad[gSel].guid);
    if (!(c = wm_conn(&gBridge)) || wm_done(&gBridge, eb_pads_learn(c, gMapGuid)) != EB_OK) {
        SysBeep(1);
        return;
    }
    memset(gGot, 0, sizeof gGot);
    gStep = 0;
    gSeen = 0;
    gUsed = false;
    Refresh();
}

/* The mapping line, once every control was asked for. */
static void FinishMapping(void)
{
    static char line[1024];
    char name[128], *p;
    size_t n;
    short i, got = 0;
    eb_conn *c;
    wc_mac_to_utf8(gPad[gSel].name, strlen(gPad[gSel].name), name, sizeof name);
    for (p = name; *p; p++) if (*p == ',') *p = ' ';
    n = (size_t)snprintf(line, sizeof line, "%s,%s,", gMapGuid, name);
    for (i = 0; i < kStepCount; i++)
        if (gGot[i][0]) {
            n += (size_t)snprintf(line + n, sizeof line - n, "%s:%s,", kSteps[i].field, gGot[i]);
            got++;
        }
    snprintf(line + n, sizeof line - n, "platform:Linux,");
    EndMapping();
    if (got && (!(c = wm_conn(&gBridge)) || wm_done(&gBridge, eb_pads_add_mapping(c, line)) != EB_OK)) SysBeep(1);
    Refresh();
}

static void NextStep(void)
{
    gUsed = false;
    if (++gStep >= kStepCount) {
        gStep = kStepCount - 1;
        FinishMapping();
    } else {
        Refresh();
    }
}

/* Inputs moved together, as macrt lists them: "b6 a3" for a trigger that
   is a button and an axis at once. */
static void TakeInput(const char *inputs)
{
    char w[8], best[8] = "";
    const Step *st = &kSteps[gStep];
    Boolean stick = st->axis >= 0 && st->axis < 4;
    short i, n;
    while (*inputs) {
        for (n = 0; *inputs && *inputs != ' '; inputs++) if (n < 7) w[n++] = *inputs;
        w[n] = 0;
        while (*inputs == ' ') inputs++;
        /* a stick or trigger is best read as an axis */
        if (!best[0] || (st->axis >= 0 && strchr(w, 'a') && !strchr(best, 'a'))) strcpy(best, w);
    }
    if (stick) {
        char *a = strchr(best, 'a');
        Boolean back = best[0] == '-';
        if (!a) { SysBeep(1); return; }
        memmove(best, a, strlen(a) + 1);
        n = (short)strlen(best);
        if (back && n < 7) { best[n] = '~'; best[n + 1] = 0; }      /* the other way round */
    }
    for (i = 0; i < gStep; i++)
        if (gGot[i][0] && !strcmp(gGot[i], best)) {
            gUsed = true;
            SysBeep(1);
            Refresh();
            return;
        }
    strcpy(gGot[gStep], best);
    NextStep();
}

static void PollMapping(void)
{
    static unsigned long next;
    char inputs[128];
    uint32_t count, held;
    eb_conn *c;
    if (gStep < 0 || TickCount() < next) return;
    next = TickCount() + 6;
    if (!gPads || strcmp(gPad[gSel].guid, gMapGuid)) {      /* unplugged */
        EndMapping();
        Refresh();
        return;
    }
    if (!(c = wm_conn(&gBridge)) ||
        wm_done(&gBridge, eb_pads_learned(c, &count, &held, inputs, sizeof inputs)) != EB_OK) return;
    if (count == gSeen || held || !inputs[0]) return;
    gSeen = count;
    TakeInput(inputs);
}

/* --- clicks --- */

static void Click(EventRecord *ev)
{
    Point pt = ev->where;
    ControlHandle c;
    short part, i;
    Rect lr;
    SetPort(gWin);
    GlobalToLocal(&pt);
    SetRect(&lr, kListL, kListT, kListL + kListW, kListT + kSectionCount * kRowH + 4);
    if (PtInRect(pt, &lr)) {
        i = (short)((pt.v - kListT - 2) / kRowH);
        if (i >= 0 && i < kSectionCount && i != gSection) {
            EndMapping();
            gSection = i;
            if (i == kSecKeys) FillProfiles();
            Refresh();
        }
        return;
    }
    part = FindControl(pt, gWin, &c);
    if (!part || !TrackControl(c, pt, (ControlActionUPP)-1)) return;
    if (c == gPadPop) {
        gSel = (short)(GetControlValue(gPadPop) - 1);
        Refresh();
        return;
    }
    if (c == gProfPop) {
        Refresh();
        return;
    }
    if (c == gMap) { StartMapping(); return; }
    if (c == gCancel) { EndMapping(); Refresh(); return; }
    if (c == gSkip) { gGot[gStep][0] = 0; NextStep(); return; }
    if (c == gBack) { if (gStep) gStep--; gUsed = false; Refresh(); return; }
    if (c == gRumble) {
        eb_conn *bc;
        if (gPads && (bc = wm_conn(&gBridge))) wm_done(&gBridge, eb_pads_rumble(bc, (uint32_t)gPad[gSel].slot));
        return;
    }
    if (c == gSwap || c == gKeysOnBox || c == gOffBox || c == gFrontBox)
        SetControlValue(c, !GetControlValue(c));
    if (gPads && (c == gUsePop || c == gSwap || c == gDzPop || c == gTrPop)) {
        Tune *t = TuneFor(gPad[gSel].guid, true);
        if (!t) return;
        if (c == gUsePop) t->side = "bml"[GetControlValue(gUsePop) - 1];
        if (c == gSwap) t->swap = GetControlValue(gSwap) != 0;
        if (c == gDzPop) t->dz = kDz[GetControlValue(gDzPop) - 1];
        if (c == gTrPop) t->tr = kTr[GetControlValue(gTrPop) - 1];
    } else if (c == gKeysOnBox) {
        gKeysOn = GetControlValue(gKeysOnBox) != 0;
    } else if (c == gFrontBox) {
        gFrontOnly = GetControlValue(gFrontBox) != 0;
    } else {
        Profile *p = CurProfile();
        if (!p->used && p != &gProf[0]) {
            /* a program's own keys start from the "All programs" ones */
            for (i = 0; i < kButtons; i++) strcpy(p->btn[i], gProf[0].btn[i]);
            p->dpad = gProf[0].dpad;
            p->stick = gProf[0].stick;
        }
        p->used = true;
        if (c == gOffBox) p->off = GetControlValue(gOffBox) != 0;
        if (c == gDpadPop) p->dpad = (short)(GetControlValue(gDpadPop) % 3);
        if (c == gStickPop) p->stick = (short)(GetControlValue(gStickPop) % 3);
        for (i = 0; i < kButtons; i++)
            if (c == gBtnPop[i]) snprintf(p->btn[i], sizeof p->btn[i], "%s", kKeys[GetControlValue(c) - 1][1]);
        if (c == gOffBox) ShowSection(gSection);
    }
    SaveSettings();
    SetPort(gWin);
    InvalRect(&gWin->portRect);
}

/* Poll the chosen pad's elements; redraw the picture when it changed. */
static void Poll(void)
{
    Pad *d;
    short k;
    Boolean changed = false;
    if (gSection != kSecPads || !gPads || gStep >= 0) return;
    d = &gPad[gSel];
    if (!d->isp) return;
    for (k = 0; k < d->nEl; k++) {
        UInt32 v = 0;
        if (ISpElement_GetSimpleState(d->el[k], &v) == noErr && v != d->state[k]) {
            if (d->kind[k] != kISpElementKind_Axis || (v >> 26) != (d->state[k] >> 26)) changed = true;
            d->state[k] = v;
            d->moved[k] = true;
        }
    }
    if (changed) {
        GrafPtr old;
        GetPort(&old);
        SetPort(gWin);
        DrawTester();
        SetPort(old);
    }
}

int main(void)
{
    EventRecord ev;
    unsigned long lastScan = 0;
    sa_start("\pAbout Game Controllers\311");
    gIsp = ISpStartup() == noErr;
    LoadSettings();
    LoadPads();
    Setup();
    while (!gQuit) {
        if (WaitNextEvent(everyEvent, &ev, 2, NULL)) {
            switch (ev.what) {
            case updateEvt:
                BeginUpdate((WindowPtr)ev.message);
                if ((WindowPtr)ev.message == gWin) Draw();
                EndUpdate((WindowPtr)ev.message);
                break;
            case activateEvt:
                if ((WindowPtr)ev.message == gWin && (ev.modifiers & activeFlag)) {
                    LoadSettings();
                    FillProfiles();
                    Refresh();
                }
                break;
            case mouseDown:
                if (sa_mouse(&ev, gWin)) Click(&ev);
                break;
            case keyDown:
                if (ev.modifiers & cmdKey) sa_menu(MenuKey((char)(ev.message & charCodeMask)), gWin);
                break;
            case kHighLevelEvent:
                AEProcessAppleEvent(&ev);
                break;
            }
        }
        Poll();
        PollMapping();
        /* controllers come and go: look again every two seconds */
        if (TickCount() - lastScan > 120) {
            lastScan = TickCount();
            if (LoadPads()) Refresh();
        }
    }
    EndMapping();
    if (gIsp) ISpShutdown();
    return 0;
}
