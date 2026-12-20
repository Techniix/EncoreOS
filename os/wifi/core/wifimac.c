/* SPDX-License-Identifier: GPL-2.0-or-later */
/* See wifimac.h. No writable globals: the Control Strip module links this
 * too, and a module must keep its state in memory of its own. */
#include "wifimac.h"

#include <string.h>
#include <stdio.h>

void wm_pstr(Str255 out, const char *s)
{
    size_t n = strlen(s);
    if (n > 255) n = 255;
    out[0] = (unsigned char)n;
    memcpy(out + 1, s, n);
}

/* --- the Encore Bridge ---------------------------------------------------- */

static int Send(void *ctx, const void *b, uint32_t n)
{
    ParamBlockRec pb;
    memset(&pb, 0, sizeof pb);
    pb.ioParam.ioRefNum = *(short *)ctx;
    pb.ioParam.ioBuffer = (Ptr)b;
    pb.ioParam.ioReqCount = (long)n;
    return PBWriteSync(&pb) || pb.ioParam.ioActCount != (long)n ? -1 : 0;
}

static int Recv(void *ctx, void *b, uint32_t n)
{
    ParamBlockRec pb;
    memset(&pb, 0, sizeof pb);
    pb.ioParam.ioRefNum = *(short *)ctx;
    pb.ioParam.ioBuffer = (Ptr)b;
    pb.ioParam.ioReqCount = (long)n;
    return PBReadSync(&pb) || pb.ioParam.ioActCount != (long)n ? -1 : 0;
}

void wm_bridge_init(wm_bridge *b, uint8_t *buf, size_t cap)
{
    memset(b, 0, sizeof *b);
    b->buf = buf;
    b->cap = cap;
}

eb_conn *wm_conn(wm_bridge *b)
{
    if (!b->ref && !b->tried) {
        b->tried = true;
        if (OpenDriver("\p.EncoreBridge", &b->ref) != noErr) b->ref = 0;
    }
    if (!b->ref || !b->buf) return NULL;
    if (b->retryAt && TickCount() < b->retryAt) return NULL;
    if (!b->ready) {
        eb_init(&b->conn, (eb_transport){ Send, Recv, &b->ref }, b->buf, b->cap);
        /* ids of our own, apart from other programs on the same stream */
        b->conn.next_id = (uint32_t)TickCount() << 8;
        b->ready = true;
    }
    return &b->conn;
}

int wm_done(wm_bridge *b, int r)
{
    if (r == EB_ERR_TRANSPORT || r == EB_ERR_REPLY) {
        b->backoff = b->backoff ? (b->backoff * 2 > 18000 ? 18000 : b->backoff * 2) : 1800;
        b->retryAt = TickCount() + b->backoff;
    } else {
        b->backoff = 0;
        b->retryAt = 0;
    }
    return r;
}

/* --- glyphs ---------------------------------------------------------------- */

static Handle MakeSuite(int bars, int lock)
{
    uint8_t px[16][16], ics[64], ics8[256];
    Handle suite = NULL, h1, h8;
    wc_glyph(bars, lock, px);
    wc_ics1(px, ics);
    wc_ics8(px, ics8);
    if (NewIconSuite(&suite) != noErr || !suite) return NULL;
    if (PtrToHand(ics, &h1, 64) == noErr) AddIconToSuite(h1, suite, 'ics#');
    if (PtrToHand(ics8, &h8, 256) == noErr) AddIconToSuite(h8, suite, 'ics8');
    return suite;
}

Handle wm_glyph(wm_glyphs *g, int kind, int lock)
{
    lock = lock ? 1 : 0;
    if (kind < 0 || kind >= WM_GLYPH_COUNT) return NULL;
    if (!g->suite[lock][kind]) {
        int bars = kind == WM_GLYPH_OFF ? WC_GLYPH_OFF : kind == WM_GLYPH_SEARCH ? WC_GLYPH_SEARCHING
                 : kind - WM_GLYPH_BARS1 + 1;
        THz save = GetZone();
        if (g->sys) SetZone(SystemZone());
        g->suite[lock][kind] = MakeSuite(bars, lock);
        SetZone(save);
    }
    return g->suite[lock][kind];
}

int wm_kind_for_signal(unsigned signal)
{
    return WM_GLYPH_BARS1 + wc_bars(signal) - 1;
}

void wm_glyphs_dispose(wm_glyphs *g)
{
    for (int l = 0; l < 2; l++)
        for (int k = 0; k < WM_GLYPH_COUNT; k++)
            if (g->suite[l][k]) { DisposeIconSuite(g->suite[l][k], true); g->suite[l][k] = NULL; }
}

/* --- the join dialog -------------------------------------------------------- */

/* A dialog item list built in memory (no resources: the module has none
 * open when it runs): {placeholder, rect, type, data} per item. */
static void AddItem(Handle h, short t, short l, short b, short r, unsigned char type, const char *text)
{
    long at = GetHandleSize(h);
    size_t n = strlen(text);
    long len = 4 + 8 + 2 + (long)n + (n & 1);
    unsigned char *p;
    SetHandleSize(h, at + len);
    if (MemError()) return;
    p = (unsigned char *)*h + at;
    memset(p, 0, (size_t)len);
    ((short *)(p + 4))[0] = t; ((short *)(p + 4))[1] = l;
    ((short *)(p + 4))[2] = b; ((short *)(p + 4))[3] = r;
    p[12] = type;
    p[13] = (unsigned char)n;
    memcpy(p + 14, text, n);
    (*(short *)*h)++;
}

enum { kBtn = 4, kCheck = 5, kStat = 8 | 128, kEdit = 16 };

/* What the password field has been given; the field itself shows a bullet
 * for each character. Reached through the dialog's refCon. */
typedef struct { char typed[96]; short len; short item; Boolean shown; } Typed;

/* Editing the password is typing and Delete at the end, the way Mac OS
 * password fields worked; arrows and pasting would put the bullets and
 * the characters out of step, so they are not taken there. */
static pascal Boolean PasswordFilter(DialogPtr d, EventRecord *e, short *item)
{
    Typed *t = (Typed *)GetWRefCon(d);
    if (e->what == keyDown || e->what == autoKey) {
        unsigned char ch = (unsigned char)(e->message & charCodeMask);
        if (ch == 0x0D || ch == 0x03) { *item = 1; return true; }
        if (ch == 0x1B || (ch == '.' && (e->modifiers & cmdKey))) { *item = 2; return true; }
        if (t && ((DialogPeek)d)->editField + 1 == t->item) {
            if (e->modifiers & cmdKey) { e->what = nullEvent; return false; }
            SelectDialogItemText(d, t->item, 32767, 32767);
            if (ch == 0x08) {
                if (t->len > 0) t->len--;
            } else if (ch >= 0x20 && ch != 0x7F) {
                if (t->len < (short)sizeof t->typed - 1) {
                    t->typed[t->len++] = (char)ch;
                    if (!t->shown)
                        e->message = (e->message & ~charCodeMask) | 0xA5;  /* a bullet */
                } else e->what = nullEvent;
            } else if (ch != 0x09) e->what = nullEvent;
        }
    }
    return false;
}

Boolean wm_ask_join(wm_modal_fn modal, Handle icon, const char *macName,
                    char *nameOut, size_t nameSize, char *pwOut, size_t pwSize)
{
    Handle items = NewHandle(2);
    DialogPtr d;
    short hit = 0, top, nameItem = 0, kind;
    Rect r;
    Handle ih;
    Str255 s;
    char prompt[160];
    ModalFilterUPP upp;
    Typed typed;
    Boolean other = macName == NULL;

    if (!items) return false;
    memset(&typed, 0, sizeof typed);
    *(short *)*items = -1;                       /* count minus one */
    AddItem(items, 124, 300, 144, 370, kBtn, "Join");
    AddItem(items, 124, 214, 144, 284, kBtn, "Cancel");
    if (other)
        snprintf(prompt, sizeof prompt, "Type the name of the Wi-Fi network to join, and its password if it has one.");
    else
        snprintf(prompt, sizeof prompt, "The Wi-Fi network \322%s\323 needs a password.", macName);
    AddItem(items, 12, 64, 44, 370, kStat, prompt);
    top = 52;
    if (other) {
        AddItem(items, (short)(top + 3), 64, (short)(top + 19), 140, kStat, "Name:");
        AddItem(items, (short)(top + 2), 144, (short)(top + 18), 366, kEdit, "");
        nameItem = 5;
        typed.item = 7;
        top = (short)(top + 26);
    } else {
        typed.item = 5;
        top = (short)(top + 12);
    }
    /* items: 1 Join, 2 Cancel, 3 prompt, [4 Name:, 5 name,] Password:,
       password, Show password */
    AddItem(items, (short)(top + 3), 64, (short)(top + 19), 140, kStat, "Password:");
    AddItem(items, (short)(top + 2), 144, (short)(top + 18), 366, kEdit, "");
    AddItem(items, (short)(top + 24), 142, (short)(top + 42), 366, kCheck, "Show password");
    SetRect(&r, 0, 0, 382, 156);
    {
        Rect sc = (*GetMainDevice())->gdRect;
        OffsetRect(&r, (short)((sc.right - sc.left - 382) / 2), (short)((sc.bottom - sc.top - 156) / 3));
    }
    d = NewDialog(NULL, &r, "\pWi-Fi", false, 5 /* movableDBoxProc */, (WindowPtr)-1, false, (long)&typed, items);
    if (!d) return false;
    SetDialogDefaultItem(d, 1);
    SetDialogCancelItem(d, 2);
    ShowWindow(d);
    SelectDialogItemText(d, other ? nameItem : typed.item, 0, 32767);
    {
        GrafPtr save;
        Rect ir = { 14, 16, 46, 48 };
        GetPort(&save);
        SetPort(d);
        DrawDialog(d);
        if (icon) PlotIconSuite(&ir, atAbsoluteCenter, ttNone, icon);
        SetPort(save);
    }
    upp = NewModalFilterUPP(PasswordFilter);
    do {
        modal(upp, &hit);
        if (hit == typed.item + 1) {
            /* Show password: the field shows what was typed, or bullets */
            char shown[96];
            Str255 t;
            ControlHandle cb;
            GetDialogItem(d, hit, &kind, &ih, &r);
            cb = (ControlHandle)ih;
            typed.shown = !typed.shown;
            SetControlValue(cb, typed.shown);
            if (typed.shown) memcpy(shown, typed.typed, (size_t)typed.len);
            else memset(shown, 0xA5, (size_t)typed.len);
            t[0] = (unsigned char)typed.len;
            memcpy(t + 1, shown, (size_t)typed.len);
            GetDialogItem(d, typed.item, &kind, &ih, &r);
            SetDialogItemText(ih, t);
            /* the field being edited shows its TextEdit record's text, not
               the item's: put the new text there too and redraw it */
            {
                GrafPtr save;
                DialogPeek dp = (DialogPeek)d;
                GetPort(&save);
                SetPort(d);
                if (dp->editField + 1 == typed.item && dp->textH) {
                    TESetText(shown, typed.len, dp->textH);
                    InsetRect(&r, -1, -1);
                    EraseRect(&r);
                    InsetRect(&r, 1, 1);
                    TEUpdate(&r, dp->textH);
                }
                SetPort(save);
            }
            SelectDialogItemText(d, typed.item, 32767, 32767);
            memset(shown, 0, sizeof shown);
            memset(t, 0, sizeof t);
            hit = 0;
            continue;
        }
        if (hit == 1 && other) {
            GetDialogItem(d, nameItem, &kind, &ih, &r);
            GetDialogItemText(ih, s);
            if (s[0] == 0) { SysBeep(1); hit = 0; }
        }
    } while (hit != 1 && hit != 2);
    if (hit == 1) {
        if (other) {
            GetDialogItem(d, nameItem, &kind, &ih, &r);
            GetDialogItemText(ih, s);
            wc_mac_to_utf8((const char *)s + 1, s[0], nameOut, nameSize);
        }
        wc_mac_to_utf8(typed.typed, (size_t)typed.len, pwOut, pwSize);
    }
    memset(&typed, 0, sizeof typed);
    DisposeRoutineDescriptor((UniversalProcPtr)upp);
    DisposeDialog(d);
    return hit == 1;
}

/* An alert for code that runs inside the Control Strip: StandardAlert
 * there drew its buttons but not its text, so this is a plain dialog run
 * through the given modal function. Caution icon (the system's 'cicn'/
 * ICON 2), bold message, smaller explanation, OK and optional Cancel.
 * Returns true for OK. */
Boolean wm_alert(wm_modal_fn modal, const char *message, const char *explain, const char *ok, const char *cancel)
{
    Handle items = NewHandle(2);
    DialogPtr d;
    short hit = 0, h;
    Rect r;
    if (!items) return false;
    *(short *)*items = -1;
    AddItem(items, 110, 300, 130, 370, kBtn, ok);
    if (cancel) AddItem(items, 110, 214, 130, 284, kBtn, cancel);
    else AddItem(items, 0, 0, 0, 0, kStat, "");
    AddItem(items, 12, 64, 48, 370, kStat, message);
    AddItem(items, 52, 64, 100, 370, kStat, explain);
    h = 142;
    SetRect(&r, 0, 0, 382, h);
    {
        Rect sc = (*GetMainDevice())->gdRect;
        OffsetRect(&r, (short)((sc.right - sc.left - 382) / 2), (short)((sc.bottom - sc.top - h) / 3));
    }
    d = NewDialog(NULL, &r, "\p", false, 1 /* dBoxProc */, (WindowPtr)-1, false, 0, items);
    if (!d) return false;
    SetDialogDefaultItem(d, 1);
    if (cancel) SetDialogCancelItem(d, 2);
    ShowWindow(d);
    {
        GrafPtr save;
        Rect ir = { 14, 16, 46, 48 };
        Handle icon = GetIcon(2);           /* the system's caution icon */
        GetPort(&save);
        SetPort(d);
        DrawDialog(d);
        if (icon) PlotIcon(&ir, icon);
        SetPort(save);
    }
    do {
        modal(NULL, &hit);
    } while (hit != 1 && !(cancel && hit == 2));
    DisposeDialog(d);
    return hit == 1;
}