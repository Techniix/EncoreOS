/*
 * Color Mixer: a native application that uses the Toolbox's callbacks
 * (docs/native-sdk.md, "Callbacks"). A modal dialog with three scroll bars
 * mixes a colour shown in a user item:
 *
 *   - the dialog's filter (ModalFilterUPP) handles Return, Escape and
 *     clicks in the scroll bars;
 *   - each scroll bar's arrows and page areas repeat through an action
 *     procedure (ControlActionUPP) that TrackControl calls while the mouse
 *     is down, which runs inside the filter: callbacks nest;
 *   - the colour swatch is a user item (UserItemUPP), drawn whenever the
 *     Dialog Manager draws the dialog.
 *
 * All three are ordinary C functions of this x86-64 program; Mac OS calls
 * them through the app host as if they were PowerPC code.
 *
 * SPDX-License-Identifier: MIT
 */
#include <Encore/Encore.h>
#include <stdio.h>
#include <string.h>

enum { kOK = 1, kCancel = 2, kSwatch = 3, kValues = 4, kLabelR = 5, kLabelG, kLabelB };

static ControlHandle gBar[3];
static DialogPtr gDialog;

/* --- the dialog's items, built in memory (a 'DITL' resource's layout) --- */

static int put_item(uint8_t *p, short top, short left, short bottom, short right,
                    uint8_t type, const char *text)
{
    size_t n = text ? strlen(text) : 0;
    int len;
    memset(p, 0, 4);                            /* handle or procedure: Mac OS fills it in */
    p[4] = (uint8_t)(top >> 8); p[5] = (uint8_t)top;
    p[6] = (uint8_t)(left >> 8); p[7] = (uint8_t)left;
    p[8] = (uint8_t)(bottom >> 8); p[9] = (uint8_t)bottom;
    p[10] = (uint8_t)(right >> 8); p[11] = (uint8_t)right;
    p[12] = type;
    p[13] = (uint8_t)n;
    memcpy(p + 14, text, n);
    len = 14 + (int)n;
    return (len + 1) & ~1;                      /* items start on even bytes */
}

static Handle make_items(void)
{
    uint8_t b[512];
    int n = 2;
    Handle h;
    b[0] = 0;
    b[1] = 7 - 1;                               /* number of items, minus one */
    n += put_item(b + n, 170, 262, 190, 332, 4 /* button */, "OK");
    n += put_item(b + n, 170, 180, 190, 250, 4, "Cancel");
    n += put_item(b + n, 20, 250, 110, 332, 0 /* user item */, NULL);
    n += put_item(b + n, 120, 250, 138, 340, 8 + 128 /* static text, disabled */, "");
    n += put_item(b + n, 22, 16, 38, 70, 8 + 128, "Red");
    n += put_item(b + n, 56, 16, 72, 70, 8 + 128, "Green");
    n += put_item(b + n, 90, 16, 106, 70, 8 + 128, "Blue");
    h = NewHandle(n);
    EncoreSetHandleData(h, 0, b, n);
    return h;
}

/* --- drawing --- */

static void current_color(RGBColor *c)
{
    c->red = (unsigned short)(GetControlValue(gBar[0]) * 257);
    c->green = (unsigned short)(GetControlValue(gBar[1]) * 257);
    c->blue = (unsigned short)(GetControlValue(gBar[2]) * 257);
}

/* UserItemUPP: the Dialog Manager calls this to draw the swatch */
static void draw_swatch(DialogPtr d, short item)
{
    short type;
    Handle h;
    Rect r;
    RGBColor c, black = { 0, 0, 0 };
    GetDialogItem(d, item, &type, &h, &r);
    current_color(&c);
    RGBForeColor(&c);
    PaintRect(&r);
    RGBForeColor(&black);
    FrameRect(&r);
}

static void show_values(void)
{
    short type;
    Handle h;
    Rect r;
    unsigned char s[64];
    EncorePStrPrintf(s, "#%02X%02X%02X", GetControlValue(gBar[0]),
                                   GetControlValue(gBar[1]), GetControlValue(gBar[2]));
    GetDialogItem(gDialog, kValues, &type, &h, &r);
    SetDialogItemText(h, s);
}

static void changed(void)
{
    draw_swatch(gDialog, kSwatch);
    show_values();
}

/* ControlActionUPP: called over and over while an arrow or page area is held */
static void bar_action(ControlHandle bar, short part)
{
    short v = GetControlValue(bar), step;
    switch (part) {
    case inUpButton: step = -1; break;
    case inDownButton: step = 1; break;
    case inPageUp: step = -16; break;
    case inPageDown: step = 16; break;
    default: return;
    }
    SetControlValue(bar, v + step);             /* the Control Manager keeps it in range */
    changed();
}

/* ModalFilterUPP: sees every event before ModalDialog does */
static Boolean filter(DialogPtr d, EventRecord *ev, short *item)
{
    if (ev->what == keyDown || ev->what == autoKey) {
        char c = (char)(ev->message & charCodeMask);
        if (c == '\r' || c == 3) {              /* Return, Enter */
            *item = kOK;
            return true;
        }
        if (c == 27 || (c == '.' && (ev->modifiers & cmdKey))) {
            *item = kCancel;
            return true;
        }
    }
    if (ev->what == mouseDown) {
        Point pt = ev->where;
        ControlHandle ctl;
        short part;
        int i;
        SetPortWindowPort(GetDialogWindow(d));
        GlobalToLocal(&pt);
        part = FindControl(pt, GetDialogWindow(d), &ctl);
        for (i = 0; i < 3; i++)
            if (part && ctl == gBar[i]) {
                if (part == inThumb) {
                    if (TrackControl(ctl, pt, NULL))
                        changed();
                } else {
                    TrackControl(ctl, pt, NewControlActionUPP(bar_action));
                }
                *item = kSwatch;                /* handled: an item the loop ignores */
                return true;
            }
    }
    return false;
}

int main(void)
{
    Rect r;
    short item = 0;
    int i;
    ModalFilterUPP filterUPP;
    const short tops[3] = { 22, 56, 90 };

    EncoreInitToolbox();
    EncoreSetArrowCursor();
    SetRect(&r, 0, 0, 350, 206);
    {
        Rect screen;
        EncoreGetScreenBounds(&screen);
        OffsetRect(&r, (screen.right - screen.left - 350) / 2, 80);
    }
    gDialog = NewColorDialog(NULL, &r, "\pColor Mixer", false, movableDBoxProc, (WindowPtr)-1, false, 0,
                        make_items());
    SetPortWindowPort(GetDialogWindow(gDialog));
    for (i = 0; i < 3; i++) {
        SetRect(&r, 76, tops[i], 236, tops[i] + 16);
        /* start from a soft violet: red and green half, blue full */
        gBar[i] = NewControl(GetDialogWindow(gDialog), &r, "\p", true, i == 2 ? 255 : 128, 0, 255,
                             scrollBarProc, 0);
    }
    EncoreSetUserItem(gDialog, kSwatch, NewUserItemUPP(draw_swatch));
    SetDialogDefaultItem(gDialog, kOK);
    SetDialogCancelItem(gDialog, kCancel);
    show_values();
    ShowWindow(GetDialogWindow(gDialog));

    filterUPP = NewModalFilterUPP(filter);
    do {
        ModalDialog(filterUPP, &item);
    } while (item != kOK && item != kCancel);
    DisposeModalFilterUPP(filterUPP);

    if (item == kOK) {
        unsigned char msg[64];
        EncorePStrPrintf(msg, "You mixed #%02X%02X%02X.",
                                         GetControlValue(gBar[0]), GetControlValue(gBar[1]),
                                         GetControlValue(gBar[2]));
        DisposeDialog(gDialog);
        printf("Color Mixer: OK\n");
        EncoreAlert(1 /* note */, msg, "\pEvery callback in that dialog ran as x86-64 code.");
    } else {
        DisposeDialog(gDialog);
        printf("Color Mixer: Cancel\n");
    }
    return 0;
}
