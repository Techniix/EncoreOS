/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * A Linux app's own menus in the Mac menu bar, while one of its windows is
 * in front (docs/design/linux-app-menus.md). encored has them as lines
 * (linux.menus); here they become Mac menus, and what is chosen goes back
 * (linux.menu_choose).
 *
 * An app changes its menus often: LibreOffice whenever the cursor moves. So
 * they are made when the app comes to the front, and after that looked at
 * again only when the person goes to the menu bar.
 */
#include <Multiverse.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "appmenus.h"
#include "../../wifi/core/wificore.h"

/* Menu Manager of Mac OS 8.5, missing from Multiverse.h */
extern pascal OSErr SetMenuItemModifiers(MenuHandle menu, short item, UInt8 modifiers);
extern pascal void DisableMenuItem(MenuHandle menu, short item);
extern pascal void EnableMenuItem(MenuHandle menu, short item);
enum { kShift = 1, kOption = 2, kControl = 4, kNoCommand = 8 };

enum {
    kTitles = 24,                       /* a menu bar has room for no more */
    kFirstTitle = 300,                  /* menu IDs of the titles */
    kSubs = 214,                        /* hierarchical menus: see SubID */
    kLines = 4000,
    kHelpMenu = -16490                  /* kHMHelpMenuID */
};

static wm_bridge *gB;
static MenuHandle gApple;               /* its first item is the front app's About */
static Str255 gOurAbout;
static Boolean gAbout;
static unsigned gAboutNumber;
static MenuHandle gHelp;                /* Mac OS's, while items of the app are in it */
static short gHelpOwn;                  /* how many Mac OS has there */
static short gHelpLine;                 /* 1: and a line of ours after those */
static Str255 gName;                    /* what the app is called */
static char gFor[128];                  /* whose menus these are; empty: none */
static uint32_t gSerial;
static Boolean gIn, gStale;             /* in the menu bar; the app has changed them */
static char *gText;                     /* the lines, each ended by a zero */
static long gTextSize, gTextUsed;
static long gCount, *gAt;               /* where each begins */
static MenuHandle gTitle[kTitles], gSub[kSubs + 1];
static short gTitles, gSubs;
typedef struct { short menu, item; unsigned number; } Choice;
static Choice *gChoice;
static unsigned long gMade;             /* how often menus were made */
static long gChoices;

/* Menus in menus have IDs from 1 to 235; 128 to 131 are Linux Windows' own */
static short SubID(short n) { return n < 120 ? n : n + 21; }

/* --- getting the lines ------------------------------------------------------ */

static void TakeLine(void *user, const char *s)
{
    long n = (long)strlen(s) + 1;
    (void)user;
    if (gCount >= kLines) return;
    if (gTextUsed + n > gTextSize) {
        char *more = realloc(gText, (size_t)(gTextSize + n + 32768));
        if (!more) return;
        gText = more;
        gTextSize += n + 32768;
    }
    memcpy(gText + gTextUsed, s, (size_t)n);
    gAt[gCount++] = gTextUsed;
    gTextUsed += n;
}

/* True if all came, of one serial number */
static Boolean Fetch(const char *app)
{
    uint32_t serial = 0, count = 0, s = 0;
    short tries;
    if (!gAt && !(gAt = malloc(kLines * sizeof *gAt))) return false;
    for (tries = 0; tries < 3; tries++) {
        gCount = gTextUsed = 0;
        do {
            long before = gCount;
            eb_conn *c = wm_conn(gB);
            if (!c || wm_done(gB, eb_linux_menus(c, app, (uint32_t)gCount, &s, &count, TakeLine, NULL)) != EB_OK) return false;
            if (!before) serial = s;
            if (s != serial || gCount == before) break;
        } while (gCount < (long)count && gCount < kLines);
        if (s == serial && gCount == (long)count) {
            gSerial = serial;
            return gCount > 0;
        }
    }
    return false;
}

/* The fields of a line: 0 kind, 1 depth, 2 flags, 3 key, 4 number, 5 label */
static const char *Field(const char *s, short n)
{
    while (n-- > 0) {
        if (!(s = strchr(s, '\t'))) return "";
        s++;
    }
    return s;
}

static Boolean Flag(const char *line, char f)
{
    const char *s = Field(line, 2);
    for (; *s && *s != '\t'; s++) if (*s == f) return true;
    return false;
}

/* --- making menus ------------------------------------------------------------ */

static void Label(MenuHandle m, short item, const char *line)
{
    char mac[256];
    Str255 p;
    size_t n;
    wc_utf8_to_mac(Field(line, 5), mac, sizeof mac);
    n = strlen(mac);
    if (n > 3 && !strcmp(mac + n - 3, "...")) mac[n - 3] = (char)0xC9, mac[n - 2] = 0;
    wm_pstr(p, mac[0] ? mac : " ");
    if (item) SetMenuItemText(m, item, p);
}

/* The state only: what changes all the time */
static void State(MenuHandle m, short item, const char *line)
{
    if (Flag(line, 'd')) DisableMenuItem(m, item); else EnableMenuItem(m, item);
    if (line[0] == 'i') SetItemMark(m, item, Flag(line, 'c') ? 18 /* the check mark */ : 0);
}

/* "cs:s": Control is Command here. Keys without a sign of their own in a
   Mac menu (F5, Page Up) are not shown; they work all the same. */
static void KeySign(MenuHandle m, short item, const char *line)
{
    const char *k = Field(line, 3);
    UInt8 mods = kNoCommand;
    char c;
    for (; *k && *k != ':' && *k != '\t'; k++) {
        if (*k == 'c') mods &= (UInt8)~kNoCommand;
        else if (*k == 's') mods |= kShift;
        else if (*k == 'a') mods |= kOption;
    }
    if (*k != ':' || !k[1] || k[2] != '\t' || (mods & kNoCommand)) return;
    c = k[1];
    if (c >= 'a' && c <= 'z') c -= 32;
    SetItemCmd(m, item, c);
    SetMenuItemModifiers(m, item, mods);
}

static void Dispose(void)
{
    short i;
    if (gHelp) for (i = CountMItems(gHelp); i > gHelpOwn; i--) DeleteMenuItem(gHelp, i);
    gHelp = NULL;
    if (gAbout) {
        SetMenuItemText(gApple, 1, gOurAbout);
        EnableMenuItem(gApple, 1);
    }
    gAbout = false;
    for (i = 0; i < gTitles; i++) { DeleteMenu((short)(kFirstTitle + i)); DisposeMenu(gTitle[i]); }
    for (i = 1; i <= gSubs; i++) { DeleteMenu(SubID(i)); DisposeMenu(gSub[i]); }
    gTitles = gSubs = 0;
    gChoices = 0;
}

/* The items of a menu, from line at on, as long as they are this deep, after
   those it has. Returns the line after them. */
static long Fill(MenuHandle m, short id, long at, int depth)
{
    short item = CountMItems(m);
    while (at < gCount) {
        const char *line = gText + gAt[at];
        int d = atoi(Field(line, 1));
        if (d < depth) break;
        at++;
        if (d > depth) continue;
        if (line[0] == 'l') {
            AppendMenu(m, "\p(-");
            item++;
            continue;
        }
        AppendMenu(m, "\px");                   /* the text has no special characters this way */
        item++;
        Label(m, item, line);
        State(m, item, line);
        if (line[0] == 'm') {
            Str255 none;
            none[0] = 0;
            if (gSubs < kSubs && (gSub[gSubs + 1] = NewMenu(SubID((short)(gSubs + 1)), none))) {
                short sub = ++gSubs;
                InsertMenu(gSub[sub], -1);      /* hierarchical */
                SetItemCmd(m, item, 0x1B);
                SetItemMark(m, item, (char)SubID(sub));
                at = Fill(gSub[sub], SubID(sub), at, depth + 1);
            } else DisableMenuItem(m, item);
        } else {
            KeySign(m, item, line);
            gChoice[gChoices].menu = id;
            gChoice[gChoices].item = item;
            gChoice[gChoices++].number = (unsigned)strtoul(Field(line, 4), NULL, 10);
        }
    }
    return at;
}

static Boolean Make(short before)
{
    long at = 0;
    gMade++;
    Dispose();
    free(gChoice);
    if (!(gChoice = malloc((size_t)(gCount + 1) * sizeof *gChoice))) return false;
    while (at < gCount) {
        const char *line = gText + gAt[at++];
        char mac[256];
        Str255 p;
        MenuHandle m;
        if (line[0] == 'i' && Flag(line, 'a') && !gAbout) {
            gAbout = true;
            gAboutNumber = (unsigned)strtoul(Field(line, 4), NULL, 10);
            GetMenuItemText(gApple, 1, gOurAbout);
            Label(gApple, 1, line);
            GetMenuItemText(gApple, 1, p);              /* "About" alone: of what? */
            if (!memchr(p + 1, ' ', p[0]) && p[0] + gName[0] < 62 && gName[0]) {
                if (p[p[0]] == 0xC9) p[0]--;
                p[++p[0]] = ' ';
                memcpy(p + p[0] + 1, gName + 1, gName[0]);
                p[0] += gName[0];
                SetMenuItemText(gApple, 1, p);
            }
            State(gApple, 1, line);
        }
        if (line[0] != 'm' || gTitles >= kTitles) continue;
        /* Mac OS has one Help menu, at the right, and in it the program's
           items come after its own */
        if (Flag(line, 'h') && !gHelp && HMGetHelpMenuHandle(&gHelp) == noErr && gHelp) {
            gHelpOwn = CountMItems(gHelp);
            GetMenuItemText(gHelp, gHelpOwn, p);
            gHelpLine = p[0] == 1 && p[1] == '-' ? 0 : 1;   /* Mac OS's own may end with one */
            if (gHelpLine) AppendMenu(gHelp, "\p(-");
            at = Fill(gHelp, kHelpMenu, at, 1);
            continue;
        }
        wc_utf8_to_mac(Field(line, 5), mac, sizeof mac);
        wm_pstr(p, mac);
        if (!(m = NewMenu((short)(kFirstTitle + gTitles), p))) break;
        gTitle[gTitles] = m;
        InsertMenu(m, before);
        at = Fill(m, (short)(kFirstTitle + gTitles), at, 1);
        gTitles++;
    }
    return gTitles > 0;
}

/* Only states differ: no new menus */
static long Update(MenuHandle m, short item, long at, int depth, short *sub)
{
    while (at < gCount) {
        const char *line = gText + gAt[at];
        int d = atoi(Field(line, 1));
        if (d < depth) break;
        at++;
        if (d > depth) continue;
        item++;
        if (line[0] == 'l') continue;
        State(m, item, line);
        if (line[0] == 'm' && *sub < gSubs) {
            short s = ++*sub;
            at = Update(gSub[s], 0, at, depth + 1, sub);
        }
    }
    return at;
}

/* Everything but the flags and the numbers, of all lines */
static unsigned long Shape(void)
{
    unsigned long h = 5381;
    long i;
    for (i = 0; i < gCount; i++) {
        const char *s = gText + gAt[i];
        short f = 0;
        for (; *s; s++) {
            if (*s == '\t') f++;
            if (f != 2) h = h * 33 + (unsigned char)*s;
        }
        h = h * 33 + 1;
    }
    return h;
}

/* --- what the program calls --------------------------------------------------- */

void am_init(wm_bridge *b, MenuHandle apple)
{
    gB = b;
    gApple = apple;
}

Boolean am_shown(void) { return gIn; }

void am_changed(const char *app)
{
    if (!strcmp(app, gFor)) gStale = true;
}

Boolean am_wanted(const char *app)
{
    return strcmp(app, gFor) != 0 || (gStale && !gIn);
}

void am_name(ConstStringPtr name) { memcpy(gName, name, name[0] + 1); }

/* The menus of this app in front of the menu before; false: it has none */
Boolean am_show(const char *app, short before)
{
    static unsigned long shape;
    unsigned long now;
    Boolean same = !strcmp(app, gFor);
    snprintf(gFor, sizeof gFor, "%s", app);
    gStale = false;
    if (!app[0] || !Fetch(app)) {
        Dispose();
        return gIn = false;
    }
    now = Shape();
    if (gIn && same && now == shape) {
        long at = 0;
        short title = 0, sub = 0;
        Boolean help = false;
        while (at < gCount) {
            const char *line = gText + gAt[at++];
            if (line[0] == 'i' && Flag(line, 'a') && gAbout) State(gApple, 1, line);
            if (line[0] != 'm') continue;
            if (gHelp && !help && Flag(line, 'h')) {
                help = true;
                at = Update(gHelp, (short)(gHelpOwn + gHelpLine), at, 1, &sub);
            } else if (title < gTitles) at = Update(gTitle[title++], 0, at, 1, &sub);
        }
        return true;
    }
    shape = now;
    return gIn = Make(before);
}

/* The person goes to the menu bar. True if the menus are others now. */
Boolean am_refresh(short before)
{
    char app[sizeof gFor];
    unsigned long was = gMade;
    if (!gIn || !gStale) return false;
    strcpy(app, gFor);
    am_show(app, before);
    return !gIn || was != gMade;
}

static void Chosen(unsigned number)
{
    eb_conn *c = wm_conn(gB);
    if (c) wm_done(gB, eb_linux_menu_choose(c, gFor, gSerial, number));
}

/* The first item of the Apple menu; false: it is not the app's */
Boolean am_about(void)
{
    if (!gIn || !gAbout) return false;
    Chosen(gAboutNumber);
    return true;
}

Boolean am_choose(short menu, short item)
{
    long i;
    if (!gIn || !(menu >= kFirstTitle || (menu == kHelpMenu && gHelp) || (menu > 0 && (menu < 120 || menu > 140)))) return false;
    for (i = 0; i < gChoices; i++)
        if (gChoice[i].menu == menu && gChoice[i].item == item) {
            Chosen(gChoice[i].number);
            break;
        }
    return true;
}
