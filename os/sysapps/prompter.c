/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Prompter: a terminal for the Linux underneath, as a Mac OS 9 application
 * (docs/design/system-apps.md). The shell and the terminal's screen are on
 * the PC (encored's term service, host/encored/src/term.rs); this draws the
 * rows that changed, and sends what is typed.
 *
 *   +- linux@encoreos: ~ ------------------+
 *   | $ ls                               |^|
 *   | Documents  notes.txt               | |
 *   | $ _                                |v|
 *   +------------------------------------+-+
 *
 * Each window is a shell of its own. Control with a letter works as on any
 * terminal; Command-period is Control-C, as it cancels things on a Mac.
 * A file dropped on a window types its path, scripts can say "do script",
 * and programs that want the mouse get it (Option-click selects text then).
 */
#include "sysapp.h"

#include <stdio.h>
#include <string.h>

enum { kMaxRows = 100, kMaxCols = 250, kMaxWindows = 8, kMargin = 4, kBar = 16 };
enum { kSizeMenu = 131 };
enum { fNew = 1, fClose, fLine, fQuit };
enum { eUndo = 1, eLine, eCut, eCopy, ePaste, eClear, eSelectAll };

/* style of a place: foreground and background (0 to 15, 16 the window's
   own), then flags */
#define STYLE(fg, bg, fl) ((unsigned short)((fg) | (bg) << 5 | (fl) << 10))
enum { kPlain = 16 | 16 << 5, kBold = 1, kUnder = 2, kInverse = 4, kDim = 8 };

typedef struct {
    WindowPtr win;
    ControlHandle bar;
    uint32_t session, seen;
    short rows, cols;
    short curRow, curCol;                       /* -1: not shown */
    long history, back;                         /* lines above; how many up we are */
    Boolean ended, more, selecting;
    long selA, selB;                            /* places (row * cols + col), selB after the last; equal: none */
    unsigned long nextRead, lastNews;
    char title[88];
    char text[kMaxRows][kMaxCols];
    unsigned short style[kMaxRows][kMaxCols];
    Boolean dirty[kMaxRows];
} Term;

static Term *gTerms[kMaxWindows];
static short gFont, gSize = 9, gCellW, gCellH, gAscent;
static char gPaste[8192];

/* the PC's 16 colours, as terminals have them, darker where they are on white */
static const RGBColor kColour[16] = {
    { 0, 0, 0 }, { 0xBB00, 0, 0 }, { 0, 0x8000, 0 }, { 0x9900, 0x6600, 0 },
    { 0, 0, 0xBB00 }, { 0x9900, 0, 0x9900 }, { 0, 0x8000, 0x8800 }, { 0xBB00, 0xBB00, 0xBB00 },
    { 0x6600, 0x6600, 0x6600 }, { 0xFF00, 0x3300, 0x3300 }, { 0x2200, 0xAA00, 0x2200 }, { 0xCC00, 0x9900, 0 },
    { 0x4400, 0x4400, 0xFF00 }, { 0xDD00, 0x2200, 0xDD00 }, { 0, 0xAA00, 0xAA00 }, { 0xFFFF, 0xFFFF, 0xFFFF }
};

static Term *TermOf(WindowPtr w)
{
    for (int i = 0; i < kMaxWindows; i++)
        if (gTerms[i] && gTerms[i]->win == w) return gTerms[i];
    return NULL;
}

static void SetFont(void)
{
    TextFont(gFont);
    TextSize(gSize);
    TextFace(normal);
}

static void Measure(void)
{
    FontInfo f;
    GrafPtr old;
    GrafPort port;
    GetPort(&old);
    OpenPort(&port);
    SetFont();
    GetFontInfo(&f);
    gCellW = CharWidth('M');
    gAscent = f.ascent;
    gCellH = (short)(f.ascent + f.descent + f.leading);
    if (gCellH < gSize + 2) gCellH = (short)(gSize + 2);
    ClosePort(&port);
    SetPort(old);
}

/* ---- drawing ---- */

static Boolean Selected(const Term *t, long at)
{
    long a = t->selA < t->selB ? t->selA : t->selB, b = t->selA < t->selB ? t->selB : t->selA;
    return at >= a && at < b;
}

static void DrawRow(Term *t, short r)
{
    short c = 0, y = (short)(kMargin + r * gCellH);
    Rect rest;
    while (c < t->cols) {
        unsigned short st = t->style[r][c];
        Boolean sel = Selected(t, (long)r * t->cols + c);
        Boolean cur = r == t->curRow && c == t->curCol && !t->ended;
        short n = 1, fg = st & 31, bg = st >> 5 & 31, fl = st >> 10;
        Rect box;
        RGBColor f, b;
        Boolean active = t->win == FrontWindow();
        while (!cur && c + n < t->cols && t->style[r][c + n] == st &&
               Selected(t, (long)r * t->cols + c + n) == sel && !(r == t->curRow && c + n == t->curCol)) n++;
        f = kColour[fg > 15 ? 0 : fg];
        b = kColour[bg > 15 ? 15 : bg];
        if (fg > 15 && bg < 16 && bg != 7 && bg != 15) f = kColour[15];     /* white on a colour */
        if (fl & kDim) { f.red = (f.red + b.red) / 2; f.green = (f.green + b.green) / 2; f.blue = (f.blue + b.blue) / 2; }
        if (((fl & kInverse) != 0) != (cur && active)) { RGBColor x = f; f = b; b = x; }
        if (sel) { b = *(RGBColor *)0xDA0; /* HiliteRGB */ if (f.red > 0xC000 && f.green > 0xC000 && f.blue > 0xC000) f = kColour[0]; }
        SetRect(&box, (short)(kMargin + c * gCellW), y, (short)(kMargin + (c + n) * gCellW), (short)(y + gCellH));
        RGBForeColor(&f);
        RGBBackColor(&b);
        EraseRect(&box);
        TextMode(srcOr);
        MoveTo(box.left, (short)(y + gAscent));
        DrawText(&t->text[r][c], 0, n);
        if (fl & kBold) {                       /* a bold Monaco is wider: drawn twice instead */
            MoveTo((short)(box.left + 1), (short)(y + gAscent));
            DrawText(&t->text[r][c], 0, n);
        }
        if (fl & kUnder) {
            MoveTo(box.left, (short)(y + gAscent + 1));
            LineTo((short)(box.right - 1), (short)(y + gAscent + 1));
        }
        if (cur && !active) FrameRect(&box);
        c = (short)(c + n);
    }
    ForeColor(blackColor);
    BackColor(whiteColor);
    SetRect(&rest, (short)(kMargin + t->cols * gCellW), y, (short)(t->win->portRect.right - kBar + 1), (short)(y + gCellH));
    EraseRect(&rest);
    t->dirty[r] = false;
}

static void DrawDirty(Term *t)
{
    SetPort(t->win);
    SetFont();
    for (short r = 0; r < t->rows; r++) if (t->dirty[r]) DrawRow(t, r);
}

static void DirtyAll(Term *t)
{
    memset(t->dirty, 1, sizeof t->dirty);
}

static void Update(WindowPtr w)
{
    Term *t = TermOf(w);
    BeginUpdate(w);
    if (t) {
        Rect r = w->portRect;
        SetPort(w);
        r.right -= kBar - 1;
        EraseRect(&r);
        DirtyAll(t);
        DrawDirty(t);
        DrawControls(w);
        r = w->portRect;
        r.left = (short)(r.right - kBar + 1);
        r.top = (short)(r.bottom - kBar + 1);
        EraseRect(&r);
        r = w->portRect;
        r.left = (short)(r.right - kBar + 1);
        {                                       /* the grow box, without the lines of a second bar */
            RgnHandle old = NewRgn(), only = NewRgn();
            GetClip(old);
            r.top = (short)(r.bottom - kBar + 1);
            RectRgn(only, &r);
            SetClip(only);
            DrawGrowIcon(w);
            SetClip(old);
            DisposeRgn(old);
            DisposeRgn(only);
        }
    }
    EndUpdate(w);
}

/* ---- the PC ---- */

static short Hex(char c)
{
    return (short)(c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 16);
}

/* One piece of a row (term.read): "RRCC", then runs of 0x1C, colours,
 * flags and text. */
static void RowEach(void *user, const char *s)
{
    Term *t = (Term *)user;
    short r, c;
    if (strlen(s) < 4) return;
    r = (short)(Hex(s[0]) * 16 + Hex(s[1]));
    c = (short)(Hex(s[2]) * 16 + Hex(s[3]));
    if (r < 0 || r >= t->rows || c < 0) return;
    if (c == 0) {
        memset(t->text[r], ' ', kMaxCols);
        for (short i = 0; i < kMaxCols; i++) t->style[r][i] = kPlain;
    }
    t->dirty[r] = true;
    s += 4;
    while (*s == 0x1C && s[1] && s[2] && s[3]) {
        unsigned short st = STYLE(Hex(s[1]), Hex(s[2]), Hex(s[3]) & 15);
        const char *end = strchr(s + 4, 0x1C);
        char run[1024], mac[1024];
        size_t n = end ? (size_t)(end - s - 4) : strlen(s + 4);
        if (n >= sizeof run) return;
        memcpy(run, s + 4, n);
        run[n] = 0;
        n = wc_utf8_to_mac(run, mac, sizeof mac);
        for (size_t i = 0; i < n && c < t->cols; i++, c++) { t->text[r][c] = mac[i]; t->style[r][c] = st; }
        if (!end) break;
        s = end;
    }
}

static void Title(Term *t)
{
    Str255 p;
    char mac[96];
    wc_utf8_to_mac(t->title[0] ? t->title : "Prompter", mac, sizeof mac - 12);
    if (t->ended) strcat(mac, " (ended)");
    wm_pstr(p, mac);
    SetWTitle(t->win, p);
}

static void Bar(Term *t)
{
    short most = (short)(t->history > 32000 ? 32000 : t->history);
    if (GetControlMaximum(t->bar) != most) SetControlMaximum(t->bar, most);
    if (GetControlValue(t->bar) != (short)(most - t->back)) SetControlValue(t->bar, (short)(most - t->back));
}

/* What is new; false when the PC does not answer. */
static Boolean Read(Term *t)
{
    eb_conn *c = wm_conn(&gBridge);
    uint32_t changes, more = 0, cursor = 0, history = 0, back = 0, bell = 0, ended = 0;
    char title[88] = "";
    short row, col;
    Boolean news;
    t->nextRead = TickCount() + 60;
    if (!c) return false;
    changes = t->seen;
    if (wm_done(&gBridge, eb_term_read(c, t->session, t->seen, (uint32_t)t->back, &changes, RowEach, t, &more, &cursor,
                                       &history, &back, title, sizeof title, &bell, &ended)) != EB_OK) {
        if (!t->ended) { t->ended = true; Title(t); DirtyAll(t); }      /* encored was started again: the shells went with it */
        return false;
    }
    news = changes != t->seen || more;
    if (news) {
        t->lastNews = TickCount();
        if (t->selA != t->selB && !t->selecting) {                      /* the text under it moved */
            t->selA = t->selB = 0;
            DirtyAll(t);
        }
        row = (short)(cursor ? (cursor - 1) / 256 : -1);
        col = (short)(cursor ? (cursor - 1) % 256 : -1);
        if (row != t->curRow || col != t->curCol) {
            if (t->curRow >= 0 && t->curRow < t->rows) t->dirty[t->curRow] = true;
            if (row >= 0 && row < t->rows) t->dirty[row] = true;
            t->curRow = row;
            t->curCol = col;
        }
        if (strcmp(title, t->title)) { strcpy(t->title, title); Title(t); }
        if (bell) SysBeep(10);
    }
    if (ended && !t->ended) { t->ended = true; Title(t); if (t->curRow >= 0) t->dirty[t->curRow] = true; }
    t->seen = changes;
    t->more = more != 0;
    t->history = (long)history;
    t->back = (long)back;
    Bar(t);
    DrawDirty(t);
    /* soon again while something happens, and seldom when nothing does */
    t->nextRead = t->more ? 0 : TickCount() + (TickCount() - t->lastNews < 120 ? 3 : t->win == FrontWindow() ? 10 : 30);
    return true;
}

static void Oops(void)
{
    SysBeep(10);
}

static void Look(Term *t, long back)
{
    if (back < 0) back = 0;
    if (back > t->history) back = t->history;
    if (back == t->back) return;
    t->back = back;
    t->selA = t->selB = 0;
    DirtyAll(t);
    t->seen = 0;
    Read(t);
}

static void Send(Term *t, const char *utf8, int pasted)
{
    eb_conn *c = wm_conn(&gBridge);
    if (t->ended) { Oops(); return; }
    if (t->back) Look(t, 0);
    if (!c || wm_done(&gBridge, eb_term_write(c, t->session, utf8, pasted)) != EB_OK) Oops();
    t->lastNews = TickCount();
    t->nextRead = TickCount() + 1;
}

static void Key(Term *t, const char *name)
{
    eb_conn *c = wm_conn(&gBridge);
    if (t->ended) { Oops(); return; }
    if (t->back) Look(t, 0);
    if (!c || wm_done(&gBridge, eb_term_key(c, t->session, name)) != EB_OK) Oops();
    t->lastNews = TickCount();
    t->nextRead = TickCount() + 1;
}

/* ---- windows ---- */

static void PlaceBar(Term *t)
{
    Rect r = t->win->portRect;
    MoveControl(t->bar, (short)(r.right - kBar + 1), -1);
    SizeControl(t->bar, kBar, (short)(r.bottom - kBar + 3));
}

/* The places that fit; the window is made to fit them exactly. */
static void Fit(Term *t, short w, short h, Boolean snap)
{
    short cols = (short)((w - 2 * kMargin - kBar + 1) / gCellW), rows = (short)((h - 2 * kMargin) / gCellH);
    cols = cols < 20 ? 20 : cols > kMaxCols ? kMaxCols : cols;
    rows = rows < 5 ? 5 : rows > kMaxRows ? kMaxRows : rows;
    if (snap) SizeWindow(t->win, (short)(cols * gCellW + 2 * kMargin + kBar - 1), (short)(rows * gCellH + 2 * kMargin), true);
    if (cols != t->cols || rows != t->rows) {
        eb_conn *c = wm_conn(&gBridge);
        t->cols = cols;
        t->rows = rows;
        t->selA = t->selB = 0;
        t->curRow = t->curCol = -1;
        memset(t->text, ' ', sizeof t->text);
        for (short r = 0; r < kMaxRows; r++) for (short i = 0; i < kMaxCols; i++) t->style[r][i] = kPlain;
        if (t->session && !t->ended && c) wm_done(&gBridge, eb_term_resize(c, t->session, (uint32_t)rows, (uint32_t)cols));
        t->seen = 0;
        t->nextRead = 0;
    }
    PlaceBar(t);
    SetPort(t->win);
    InvalRect(&t->win->portRect);
}

static pascal void Scrolled(ControlHandle bar, short part)
{
    Term *t = TermOf((*bar)->contrlOwner);
    long by = part == inUpButton ? 1 : part == inDownButton ? -1 : 0;
    if (!t) return;
    if (part == inPageUp) by = t->rows - 1;
    if (part == inPageDown) by = 1 - t->rows;
    if (by) Look(t, t->back + by);
}

static void CloseTerm(Term *t)
{
    eb_conn *c = wm_conn(&gBridge);
    if (c && t->session) wm_done(&gBridge, eb_term_close(c, t->session));
    for (int i = 0; i < kMaxWindows; i++) if (gTerms[i] == t) gTerms[i] = NULL;
    DisposeWindow(t->win);                      /* the scroll bar with it */
    DisposePtr((Ptr)t);
}

static void ModalApp(ModalFilterUPP f, short *item) { ModalDialog(f, item); }

static void NewTerm(void)
{
    static short place;
    eb_conn *c = wm_conn(&gBridge);
    Term *t;
    Rect r;
    int i, e;
    for (i = 0; i < kMaxWindows && gTerms[i]; i++) {}
    if (i == kMaxWindows || !(t = (Term *)NewPtrClear(sizeof *t))) {
        wm_alert(ModalApp, "Prompter cannot open another window.", "Close one you do not need any more.", "OK", NULL);
        return;
    }
    e = c ? wm_done(&gBridge, eb_term_open(c, 24, 80, &t->session)) : EB_ERR_REPLY;
    if (e != EB_OK) {
        Boolean off = c && !strcmp(c->error, "off");
        DisposePtr((Ptr)t);
        wm_alert(ModalApp, off ? "Prompter is turned off." : "The shell could not be started.",
                 off ? "It can be turned on in the EncoreOS control panel." : "Try again in a moment.", "OK", NULL);
        return;
    }
    SetRect(&r, 0, 0, (short)(80 * gCellW + 2 * kMargin + kBar - 1), (short)(24 * gCellH + 2 * kMargin));
    OffsetRect(&r, (short)(12 + place * 18), (short)(46 + place * 18));
    place = (short)((place + 1) % 8);
    t->win = NewCWindow(NULL, &r, "\pPrompter", false, 8 /* zoomDocProc */, (WindowPtr)-1, true, 0);
    SetRect(&r, 0, 0, kBar, 100);
    t->bar = NewControl(t->win, &r, "\p", true, 0, 0, 0, scrollBarProc, 0);
    gTerms[i] = t;
    t->lastNews = TickCount();
    Fit(t, (short)(t->win->portRect.right), (short)(t->win->portRect.bottom), false);
    Title(t);
    ShowWindow(t->win);
}

/* ---- files dropped on a window ---- */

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

enum { kMaxDrops = 32 };
static FSSpec gDrops[kMaxDrops];
static short gDropCount;
static WindowPtr gDropWin;

/* Taken here, passed on from the event loop: the Bridge is not to be waited
   for inside the Drag Manager. */
static pascal OSErr DropHandler(WindowRef w, void *refcon, DragRef drag)
{
    UInt16 n = 0, i;
    (void)refcon;
    if (gDropCount) return dragNotAcceptedErr;
    CountDragItems(drag, &n);
    for (i = 1; i <= n && gDropCount < kMaxDrops; i++) {
        DragItemRef item;
        HFSFlavor f;
        Size size = sizeof f;
        if (GetDragItemReferenceNumber(drag, i, &item) == noErr && GetFlavorData(drag, item, flavorTypeHFS, &f, &size, 0) == noErr)
            gDrops[gDropCount++] = f.fileSpec;
    }
    gDropWin = w;
    return gDropCount ? noErr : dragNotAcceptedErr;
}

static void TypeDrops(void)
{
    static char path[kMaxDrops][768];
    static const char *files[kMaxDrops];
    Term *t = TermOf(gDropWin);
    eb_conn *c = wm_conn(&gBridge);
    size_t n = 0;
    for (short i = 0; i < gDropCount; i++)
        if (MacPath(&gDrops[i], path[n], sizeof path[0])) files[n] = path[n], n++;
    gDropCount = 0;
    if (!t || t->ended || !c || !n) { Oops(); return; }
    if (t->back) Look(t, 0);
    if (wm_done(&gBridge, eb_term_drop(c, t->session, files, n)) != EB_OK) {
        if (!strcmp(c->error, "not-on-pc"))
            wm_alert(ModalApp, "Linux cannot see that file.", "It is on a disk that only Mac OS has. Copy it to Linux Home first.", "OK", NULL);
        else Oops();
        return;
    }
    SelectWindow(t->win);
    t->nextRead = TickCount() + 1;
}

/* ---- scripts ---- */

/* When to open the first window: a moment after being opened, unless a
   script has something else for us by then. 0: not at all. */
static unsigned long gFirst;

static pascal OSErr OpenEvent(const AppleEvent *e, AppleEvent *r, long refcon)
{
    (void)e; (void)r; (void)refcon;
    gFirst = TickCount() + 15;
    return noErr;
}

/* "do shell script": runs on the PC without a window; the event is set
   aside until it has ended, and the windows go on meanwhile. */
enum { kMaxScripts = 4 };
typedef struct {
    Boolean used;
    uint32_t job;
    AppleEvent event, reply;
    unsigned long next, wait;
} Script;
static Script gScripts[kMaxScripts];

static void ScriptText(void *user, const char *utf8)
{
    static char mac[1024];
    wc_utf8_to_mac(utf8, mac, sizeof mac);
    PtrAndHand(mac, (Handle)user, (long)strlen(mac));
}

static void ScriptError(AppleEvent *r, long number, const char *text, long len)
{
    AEPutParamPtr(r, keyErrorNumber, 'long', &number, sizeof number);
    if (len) AEPutParamPtr(r, keyErrorString, typeChar, text, len);
}

static void Scripts(void)
{
    for (int i = 0; i < kMaxScripts; i++) {
        Script *s = &gScripts[i];
        eb_conn *c;
        uint32_t done = 0, status = 0, next = 0;
        Handle h;
        int e;
        if (!s->used || (!gQuit && (long)(TickCount() - s->next) < 0)) continue;
        c = wm_conn(&gBridge);
        h = NewHandle(0);
        if (gQuit) {
            if (c) wm_done(&gBridge, eb_term_stop(c, s->job));
            ScriptError(&s->reply, userCanceledErr, "", 0);
        } else {
            e = c && h ? wm_done(&gBridge, eb_term_output(c, s->job, 0, &done, &status, &next, ScriptText, h)) : EB_ERR_REPLY;
            if (e == EB_OK && !done) {
                if (s->wait < 30) s->wait += 2;
                s->next = TickCount() + s->wait;
                DisposeHandle(h);
                continue;
            }
            while (e == EB_OK && next)
                e = wm_done(&gBridge, eb_term_output(c, s->job, next, &done, &status, &next, ScriptText, h));
            HLock(h);
            if (e != EB_OK) ScriptError(&s->reply, -10000, "The PC did not answer.", 22);
            else if (status) ScriptError(&s->reply, (long)status, *h, GetHandleSize(h));
            else AEPutParamPtr(&s->reply, keyDirectObject, typeChar, *h, GetHandleSize(h));
        }
        if (h) DisposeHandle(h);
        s->used = false;
        AEResumeTheCurrentEvent(&s->event, &s->reply, (AEEventHandlerUPP)0, 0);     /* kAENoDispatch */
    }
}

static pascal OSErr DoShellScript(const AppleEvent *e, AppleEvent *r, long refcon)
{
    static char mac[2001];
    DescType type;
    Size got = 0;
    int i;
    eb_conn *c = wm_conn(&gBridge);
    uint32_t job;
    (void)refcon;
    gFirst = 0;
    if (AEGetParamPtr((AppleEvent *)e, keyDirectObject, typeChar, &type, mac, sizeof mac - 1, &got) != noErr) return errAEDescNotFound;
    if (got > (Size)sizeof mac - 1) { ScriptError(r, -10000, "The command is too long.", 24); return noErr; }
    for (i = 0; i < kMaxScripts && gScripts[i].used; i++) {}
    if (i == kMaxScripts) { ScriptError(r, -10000, "Too many commands are running.", 30); return noErr; }
    gPaste[wc_mac_to_utf8(mac, (size_t)got, gPaste, sizeof gPaste - 1)] = 0;
    if (!c || wm_done(&gBridge, eb_term_run(c, gPaste, &job)) != EB_OK) {
        if (c && !strcmp(c->error, "off")) ScriptError(r, -10000, "Prompter is turned off in the EncoreOS control panel.", 53);
        else ScriptError(r, -10000, "The command could not be started.", 33);
        return noErr;
    }
    if (AESuspendTheCurrentEvent((AppleEvent *)e) != noErr) {
        wm_done(&gBridge, eb_term_stop(c, job));
        return -10000;
    }
    gScripts[i].used = true;
    gScripts[i].job = job;
    gScripts[i].event = *e;
    gScripts[i].reply = *r;
    gScripts[i].wait = 1;
    gScripts[i].next = TickCount() + 1;
    return noErr;
}

static pascal OSErr DoScript(const AppleEvent *e, AppleEvent *r, long refcon)
{
    static char mac[1024];
    static char utf8[3100];
    DescType type;
    Size got = 0;
    int before = 0, after = 0, i;
    Term *t = NULL;
    (void)r; (void)refcon;
    gFirst = 0;
    if (AEGetParamPtr((AppleEvent *)e, keyDirectObject, typeChar, &type, mac, sizeof mac, &got) != noErr) return errAEDescNotFound;
    if (got > (Size)sizeof mac) return errAEParamMissed;        /* longer than a line may be */
    for (i = 0; i < kMaxWindows; i++) before += gTerms[i] != NULL;
    NewTerm();
    for (i = 0; i < kMaxWindows; i++) {
        after += gTerms[i] != NULL;
        if (gTerms[i] && gTerms[i]->win == FrontWindow()) t = gTerms[i];
    }
    if (after == before || !t) return -10000;       /* errAEEventFailed */
    utf8[wc_mac_to_utf8(mac, (size_t)got, utf8, sizeof utf8 - 2)] = 0;
    strcat(utf8, "\r");
    Send(t, utf8, 0);
    return noErr;
}

/* ---- selecting, copying, pasting ---- */

static long At(const Term *t, Point p)
{
    long r = (p.v - kMargin) / gCellH, c = (p.h - kMargin + gCellW / 2) / gCellW;
    if (p.v < kMargin) { r = 0; c = 0; }
    if (r >= t->rows) { r = t->rows - 1; c = t->cols; }
    if (c < 0) c = 0;
    if (c > t->cols) c = t->cols;
    return r * t->cols + c;
}

static Boolean WordAt(const Term *t, long i)
{
    unsigned char c = (unsigned char)t->text[i / t->cols][i % t->cols];
    return c > ' ' && !strchr("\"'`()[]{}<>|;,", c);
}

static void Select(Term *t, long a, long b)
{
    long lo = a < t->selA ? a : t->selA, hi = b > t->selB ? b : t->selB;
    if (t->selB < lo) lo = t->selB;
    if (t->selA > hi) hi = t->selA;
    if (a > hi) hi = a;
    if (b < lo) lo = b;
    t->selA = a;
    t->selB = b;
    for (long r = lo / t->cols; r <= hi / t->cols && r < t->rows; r++) t->dirty[r] = true;
    DrawDirty(t);
}

/* A click for the program in the window, when it asked for the mouse; false:
   it did not, and the click selects text. With Option it always does. */
static Boolean Mouseable(Term *t, EventRecord *ev)
{
    eb_conn *c = wm_conn(&gBridge);
    uint32_t taken = 0, ctl = (ev->modifiers & 0x1000 /* controlKey */) != 0;
    Point p = ev->where;
    short r, k, r0, k0;
    if (!c || t->ended || t->back || ev->modifiers & (optionKey | shiftKey)) return false;
    SetPort(t->win);
    GlobalToLocal(&p);
#define PLACE(v, m, n) ((short)((v) < kMargin ? 0 : ((v) - kMargin) / (m) >= (n) ? (n) - 1 : ((v) - kMargin) / (m)))
    r = r0 = PLACE(p.v, gCellH, t->rows);
    k = k0 = PLACE(p.h, gCellW, t->cols);
    if (wm_done(&gBridge, eb_term_mouse(c, t->session, "down", (uint32_t)r, (uint32_t)k, ctl, &taken)) != EB_OK || !taken) return false;
    t->selA = t->selB = 0;
    t->lastNews = TickCount();
    while (StillDown()) {
        GetMouse(&p);
        r = PLACE(p.v, gCellH, t->rows);
        k = PLACE(p.h, gCellW, t->cols);
        if (r != r0 || k != k0) {
            wm_done(&gBridge, eb_term_mouse(c, t->session, "drag", (uint32_t)r, (uint32_t)k, ctl, &taken));
            r0 = r, k0 = k;
        }
        if ((long)(TickCount() - t->nextRead) >= 0) Read(t);
    }
#undef PLACE
    wm_done(&gBridge, eb_term_mouse(c, t->session, "up", (uint32_t)r0, (uint32_t)k0, ctl, &taken));
    t->nextRead = TickCount() + 1;
    return true;
}

static void Drag(Term *t, EventRecord *ev)
{
    static unsigned long last;
    static long lastAt;
    Point p = ev->where;
    long a, at;
    SetPort(t->win);
    GlobalToLocal(&p);
    a = at = At(t, p);
    if (ev->when - last < GetDblTime() && lastAt / t->cols == a / t->cols && a - lastAt < 2 && lastAt - a < 2) {
        long row = a / t->cols * t->cols, w = p.h < kMargin ? row : row + (p.h - kMargin) / gCellW, e;
        if (w >= row + t->cols) w = row + t->cols - 1;
        for (e = w; e < row + t->cols && WordAt(t, e); e++) {}
        while (w > row && e > w && WordAt(t, w - 1)) w--;
        Select(t, w, e);
        last = 0;
        while (StillDown()) {}
        return;
    }
    last = ev->when;
    lastAt = a;
    if (ev->modifiers & shiftKey && t->selA != t->selB) a = t->selA;
    t->selecting = true;
    Select(t, a, at);
    while (StillDown()) {
        long now;
        GetMouse(&p);
        now = At(t, p);
        if (now != at) Select(t, a, at = now);
    }
    t->selecting = false;
}

static void Copy(Term *t)
{
    long a = t->selA < t->selB ? t->selA : t->selB, b = t->selA < t->selB ? t->selB : t->selA, n = 0;
    Handle h = NewHandle(b - a + t->rows + 1);
    if (!h || a == b) { if (h) DisposeHandle(h); return; }
    for (long i = a; i < b; i++) {
        (*h)[n++] = t->text[i / t->cols][i % t->cols];
        if (i % t->cols == t->cols - 1) {
            /* the end of a row: spaces nobody typed go; a full row goes on in the next */
            Boolean full = (*h)[n - 1] != ' ';
            while (n && (*h)[n - 1] == ' ') n--;
            if (!full && i + 1 < b) (*h)[n++] = '\r';
        }
    }
    ZeroScrap();
    HLock(h);
    PutScrap(n, 'TEXT', *h);
    DisposeHandle(h);
}

static void Paste(Term *t)
{
    Handle h = NewHandle(0);
    long off, len = h ? GetScrap(h, 'TEXT', &off) : 0, at = 0;
    if (len > 200 * 1024L) {
        wm_alert(ModalApp, "The Clipboard has too much text for a terminal.", "Save it as a file and open that instead.", "OK", NULL);
        len = 0;
    }
    HLock(h);
    while (at < len && !t->ended) {
        long n = len - at > 2000 ? 2000 : len - at;             /* up to three bytes for a character */
        gPaste[wc_mac_to_utf8(*h + at, (size_t)n, gPaste, sizeof gPaste - 1)] = 0;
        Send(t, gPaste, 1);
        at += n;
    }
    if (h) DisposeHandle(h);
}

/* ---- events ---- */

static void SetSize(short item)
{
    static const short kSizes[4] = { 9, 10, 12, 14 };
    if (item < 1 || item > 4) return;
    gSize = kSizes[item - 1];
    for (short i = 1; i <= 4; i++) CheckItem(GetMenuHandle(kSizeMenu), i, i == item);
    Measure();
    for (int i = 0; i < kMaxWindows; i++)
        if (gTerms[i]) {                        /* the same places, in a window of another size */
            Term *t = gTerms[i];
            SizeWindow(t->win, (short)(t->cols * gCellW + 2 * kMargin + kBar - 1), (short)(t->rows * gCellH + 2 * kMargin), true);
            Fit(t, t->win->portRect.right, t->win->portRect.bottom, false);
        }
}

static void Menu(long choice)
{
    short menu = (short)(choice >> 16), item = (short)(choice & 0xFFFF);
    Term *t = TermOf(FrontWindow());
    if (menu == kFileMenu) {
        if (item == fNew) NewTerm();
        else if (item == fClose && t) CloseTerm(t);
        else if (item == fQuit) gQuit = true;
    } else if (menu == kEditMenu && t) {
        if (item == eCopy) Copy(t);
        else if (item == ePaste) Paste(t);
        else if (item == eSelectAll) Select(t, 0, (long)t->rows * t->cols);
    } else if (menu == kSizeMenu) SetSize(item);
    else if (menu == kAppleMenu && sa_menu(choice, NULL))
        wm_alert(ModalApp, "Prompter", "A terminal for the Linux system that EncoreOS runs on. "
                 "Commands work as the user linux; sudo asks you first.", "OK", NULL);
    HiliteMenu(0);
}

static void AdjustMenus(void)
{
    Term *t = TermOf(FrontWindow());
    MenuHandle file = GetMenuHandle(kFileMenu), edit = GetMenuHandle(kEditMenu);
    long off;
    if (t) EnableItem(file, fClose); else DisableItem(file, fClose);
    if (t && t->selA != t->selB) EnableItem(edit, eCopy); else DisableItem(edit, eCopy);
    if (t && !t->ended && GetScrap(NULL, 'TEXT', &off) > 0) EnableItem(edit, ePaste); else DisableItem(edit, ePaste);
    if (t) EnableItem(edit, eSelectAll); else DisableItem(edit, eSelectAll);
}

static void Typed(EventRecord *ev)
{
    Term *t = TermOf(FrontWindow());
    char ch = (char)(ev->message & charCodeMask), utf8[8];
    short code = (short)((ev->message & keyCodeMask) >> 8), mods = (short)ev->modifiers;
    const char *name = NULL;
    if (mods & cmdKey) {
        if (ch == '.' && t) Send(t, "\003", 0);
        else if (ev->what == keyDown) { AdjustMenus(); Menu(MenuKey(ch)); }
        return;
    }
    if (!t) return;
    switch (code) {                             /* the same on every keyboard */
    case 0x7E: name = "up"; break;
    case 0x7D: name = "down"; break;
    case 0x7C: name = mods & optionKey ? "word-right" : "right"; break;
    case 0x7B: name = mods & optionKey ? "word-left" : "left"; break;
    case 0x73: name = "home"; break;
    case 0x77: name = "end"; break;
    case 0x72: name = "insert"; break;
    case 0x75: name = "delete"; break;
    case 0x7A: name = "f1"; break;
    case 0x78: name = "f2"; break;
    case 0x63: name = "f3"; break;
    case 0x76: name = "f4"; break;
    case 0x60: name = "f5"; break;
    case 0x61: name = "f6"; break;
    case 0x62: name = "f7"; break;
    case 0x64: name = "f8"; break;
    case 0x65: name = "f9"; break;
    case 0x6D: name = "f10"; break;
    case 0x67: name = "f11"; break;
    case 0x6F: name = "f12"; break;
    case 0x74:                                  /* Page Up and Down look back; with Shift they go to the program */
        if (mods & shiftKey) name = "pageup"; else { Look(t, t->back + t->rows - 1); return; }
        break;
    case 0x79:
        if (mods & shiftKey) name = "pagedown"; else { Look(t, t->back - t->rows + 1); return; }
        break;
    case 0x30: if (mods & shiftKey) name = "backtab"; break;
    }
    if (name) { Key(t, name); return; }
    if (code == 0x4C) ch = '\r';                /* Enter, not Control-C */
    if (code == 0x33) ch = 0x7F;                /* Delete, as terminals send it */
    if (!ch) return;                            /* Control-Space: the Bridge's text cannot hold it */
    if ((unsigned char)ch < 0x20 || ch == 0x7F) { utf8[0] = ch; utf8[1] = 0; }
    else utf8[wc_mac_to_utf8(&ch, 1, utf8, sizeof utf8 - 1)] = 0;
    Send(t, utf8, 0);
}

static void Mouse(EventRecord *ev)
{
    WindowPtr w;
    short part = FindWindow(ev->where, &w);
    Term *t = TermOf(w);
    if (part == inMenuBar) { AdjustMenus(); Menu(MenuSelect(ev->where)); return; }
    if (part == inSysWindow) { SystemClick(ev, w); return; }
    if (!t) return;
    if (part == inDrag) DragWindow(w, ev->where, &(*GetGrayRgn())->rgnBBox);
    else if (part == inGoAway) { if (TrackGoAway(w, ev->where)) CloseTerm(t); }
    else if (part == inGrow) {
        Rect lim;
        long s;
        SetRect(&lim, 160, 80, 4000, 4000);
        s = GrowWindow(w, ev->where, &lim);
        if (s) Fit(t, (short)(s & 0xFFFF), (short)(s >> 16), true);
    } else if (part == inZoomIn || part == inZoomOut) {
        if (TrackBox(w, ev->where, part)) {
            SetPort(w);
            EraseRect(&w->portRect);
            ZoomWindow(w, part, false);
            Fit(t, w->portRect.right, w->portRect.bottom, true);
        }
    } else if (part == inContent) {
        Point p = ev->where;
        ControlHandle c;
        short cp;
        if (w != FrontWindow()) { SelectWindow(w); return; }
        SetPort(w);
        GlobalToLocal(&p);
        if ((cp = FindControl(p, w, &c)) != 0) {
            if (cp == inThumb) {
                if (TrackControl(c, p, NULL)) Look(t, GetControlMaximum(c) - GetControlValue(c));
            } else {
                static ControlActionUPP action;
                if (!action) action = NewControlActionUPP(Scrolled);
                TrackControl(c, p, action);
            }
        } else if (p.h < w->portRect.right - kBar + 1 && !Mouseable(t, ev)) Drag(t, ev);
    }
}

int main(void)
{
    MenuHandle m;
    EventRecord ev;
    long drags = 0;
    sa_start("\pAbout Prompter\311");
    m = GetMenuHandle(kFileMenu);
    while (CountMItems(m)) DeleteMenuItem(m, 1);
    AppendMenu(m, "\pNew Window/N;Close/W;(-;Quit/Q");
    m = GetMenuHandle(kEditMenu);
    AppendMenu(m, "\pSelect All/A");
    m = NewMenu(kSizeMenu, "\pSize");
    AppendMenu(m, "\p9 Point;10 Point;12 Point;14 Point");
    InsertMenu(m, 0);
    CheckItem(m, 1, true);
    DrawMenuBar();
    AEInstallEventHandler(kCoreEventClass, kAEOpenApplication, NewAEEventHandlerUPP(OpenEvent), 0, false);
    AEInstallEventHandler(kCoreEventClass, 'rapp', NewAEEventHandlerUPP(OpenEvent), 0, false);    /* opened again */
    AEInstallEventHandler('syso', 'exec', NewAEEventHandlerUPP(DoShellScript), 0, false);
    AEInstallEventHandler('misc', 'dosc', NewAEEventHandlerUPP(DoScript), 0, false);
    if (Gestalt('drag', &drags) == noErr && (drags & 1) && (long)InstallReceiveHandler != 0)
        InstallReceiveHandler(NewDragReceiveHandlerUPP(DropHandler), NULL, NULL);       /* on any window of ours */
    GetFNum("\pMonaco", &gFont);
    Measure();
    while (!gQuit) {
        long wait = 60;
        unsigned long now = TickCount();
        Boolean any = false;
        for (int i = 0; i < kMaxWindows; i++)
            if (gTerms[i]) {
                any = true;
                if (!gTerms[i]->ended) {
                    long left = (long)(gTerms[i]->nextRead - now);
                    if (left < wait) wait = left < 0 ? 0 : left;
                }
            }
        if (!any && !FrontWindow()) wait = 60;
        for (int i = 0; i < kMaxScripts; i++) if (gScripts[i].used && wait > (long)gScripts[i].wait) wait = (long)gScripts[i].wait;
        if (gFirst && wait > 5) wait = 5;
        if (WaitNextEvent(everyEvent, &ev, wait, NULL)) switch (ev.what) {
        case mouseDown: Mouse(&ev); break;
        case keyDown: case autoKey: Typed(&ev); break;
        case updateEvt: Update((WindowPtr)ev.message); break;
        case activateEvt: {
            Term *t = TermOf((WindowPtr)ev.message);
            if (t) {
                HiliteControl(t->bar, ev.modifiers & activeFlag ? 0 : 255);
                SetPort(t->win);
                InvalRect(&t->win->portRect);
                if (t->curRow >= 0) t->dirty[t->curRow] = true;
            }
            break;
        }
        case kHighLevelEvent: AEProcessAppleEvent(&ev); break;
        }
        if (gFirst && TickCount() >= gFirst) { gFirst = 0; if (!any && !gQuit) NewTerm(); }
        if (gDropCount) TypeDrops();
        Scripts();
        for (int i = 0; i < kMaxWindows; i++)
            if (gTerms[i] && !gTerms[i]->ended && (long)(TickCount() - gTerms[i]->nextRead) >= 0) Read(gTerms[i]);
    }
    Scripts();                                  /* their senders are told */
    for (int i = 0; i < kMaxWindows; i++) if (gTerms[i]) CloseTerm(gTerms[i]);
    return 0;
}
