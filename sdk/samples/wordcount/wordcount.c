/*
 * Word Count: a native application that opens documents
 * (docs/native-sdk.md, "Documents"). Drop text files on its icon, or
 * open them with it, and it shows their size, lines, words and
 * characters, one window per file.
 *
 * It reads each file whole with FSRead, however large; the SDK splits
 * the read into pieces the connection to Mac OS can carry. Counting runs
 * at the PC's speed. It installs no menus, so EncoreOS gives it the Apple
 * menu and File > Quit. Its texts and version are resources
 * (wordcount.r, compiled by Retro68's Rez).
 *
 * SPDX-License-Identifier: MIT
 */
#include <Encore/Encore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Doc {
    WindowPtr window;
    unsigned char name[64];
    long bytes, lines, words, chars;
    OSErr err;
    struct Doc *next;
} Doc;

enum { kTexts = 128 };       /* 'STR#' 128 in wordcount.r */

static Doc *gDocs;
static WindowPtr gHelp;

static void count(Doc *d, const unsigned char *p, long n)
{
    long i;
    int inword = 0;
    d->bytes = n;
    d->lines = n > 0 ? 1 : 0;
    for (i = 0; i < n; i++) {
        unsigned char c = p[i];
        if (c == '\r' || c == '\n') {
            if (c == '\r' || i == 0 || p[i - 1] != '\r')
                if (i + 1 < n)
                    d->lines++;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            inword = 0;
        } else {
            d->chars++;
            if (!inword)
                d->words++;
            inword = 1;
        }
    }
}

static void open_document(const FSSpec *spec)
{
    Doc *d = calloc(1, sizeof *d);
    short ref;
    LONGINT eof = 0;
    Rect r;
    static short stagger;

    memcpy(d->name, spec->name, 64);
    d->err = FSpOpenDF((FSSpecPtr)spec, fsRdPerm, &ref);
    if (d->err == noErr) {
        d->err = GetEOF(ref, &eof);
        if (d->err == noErr) {
            unsigned char *buf = malloc(eof ? eof : 1);
            LONGINT n = eof;
            d->err = FSRead(ref, &n, buf);
            if (d->err == eofErr)
                d->err = noErr;
            count(d, buf, n);
            free(buf);
        }
        FSClose(ref);
    }
    SetRect(&r, 40 + stagger, 60 + stagger, 360 + stagger, 200 + stagger);
    stagger = (short)((stagger + 22) % 220);
    d->window = NewCWindow(NULL, &r, d->name, true, noGrowDocProc, (WindowPtr)-1, true, 0);
    d->next = gDocs;
    gDocs = d;
}

static void line(short v, const char *label, long value)
{
    unsigned char s[64];
    MoveTo(20, v);
    s[0] = (unsigned char)snprintf((char *)s + 1, 63, "%s", label);
    DrawString(s);
    MoveTo(140, v);
    s[0] = (unsigned char)snprintf((char *)s + 1, 63, "%ld", value);
    DrawString(s);
}

static void draw(WindowPtr w)
{
    Rect r;
    Doc *d;
    SetPortWindowPort(w);
    GetWindowPortBounds(w, &r);
    EraseRect(&r);
    if (w == gHelp) {
        Str255 s;
        GetIndString(s, kTexts, 1);             /* the texts are resources (wordcount.r) */
        MoveTo(20, 40);
        DrawString(s);
        GetIndString(s, kTexts, 2);
        MoveTo(20, 58);
        DrawString(s);
        return;
    }
    for (d = gDocs; d; d = d->next)
        if (d->window == w) {
            if (d->err) {
                Str255 fmt;
                char cfmt[256];
                unsigned char s[64];
                GetIndString(fmt, kTexts, 3);
                memcpy(cfmt, fmt + 1, fmt[0]);
                cfmt[fmt[0]] = 0;
                MoveTo(20, 40);
                s[0] = (unsigned char)snprintf((char *)s + 1, 63, cfmt, d->err);
                DrawString(s);
                return;
            }
            line(36, "Bytes", d->bytes);
            line(56, "Lines", d->lines);
            line(76, "Words", d->words);
            line(96, "Characters", d->chars);
            return;
        }
}

static void close_window(WindowPtr w)
{
    Doc **pp;
    if (w == gHelp)
        gHelp = NULL;
    for (pp = &gDocs; *pp; pp = &(*pp)->next)
        if ((*pp)->window == w) {
            Doc *d = *pp;
            *pp = d->next;
            free(d);
            break;
        }
    DisposeWindow(w);
}

int main(void)
{
    EventRecord ev;
    WindowPtr w;
    FSSpec spec;
    Boolean print;
    long waited = 0;

    EncoreInitToolbox();
    while (!EncoreQuitRequested()) {
        if (!WaitNextEvent(everyEvent, &ev, 30, NULL)) {
            /* opened without documents: say how to use it, once */
            if (!gDocs && !gHelp && ++waited == 4) {
                Rect r;
                SetRect(&r, 60, 80, 400, 170);
                gHelp = NewCWindow(NULL, &r, "\pWord Count", true, noGrowDocProc, (WindowPtr)-1, true, 0);
            }
            continue;
        }
        switch (ev.what) {
        case kHighLevelEvent:
            /* open (or print) documents: EncoreOS has the files ready */
            while (EncoreNextDocument(&spec, &print))
                open_document(&spec);
            if (gDocs && gHelp)
                close_window(gHelp);
            break;
        case updateEvt:
            w = EncoreEventWindow(&ev);
            BeginUpdate(w);
            draw(w);
            EndUpdate(w);
            break;
        case mouseDown:
            switch (FindWindow(ev.where, &w)) {
            case inDrag: {
                Rect lim;
                EncoreGetScreenBounds(&lim);
                DragWindow(w, ev.where, &lim);
                break;
            }
            case inGoAway:
                if (TrackGoAway(w, ev.where))
                    close_window(w);
                break;
            case inContent:
                SelectWindow(w);
                break;
            }
            break;
        }
    }
    return 0;
}
