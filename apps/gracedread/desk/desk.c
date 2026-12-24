/*
 * Grace & Dread: the Toolbox it needs, on SDL3 (desk.h).
 *
 * Sizes are in points, as Mac OS 9 has them; a point is one, two or more of
 * the screen's pixels, always a whole number, so that the pictures stay
 * sharp. Each window has a picture of its own; compose() lays them on the
 * screen, at most once for every picture that the game draws.
 *
 * Copyright (c) 2026 Techniix
 * SPDX-License-Identifier: MIT
 */
/* QuickDraw has these as numbers, and the game's drawing as functions */
#define blend qd_blend
#define fill qd_fill
#define frame qd_frame
#include <Encore/Encore.h>
#undef blend
#undef fill
#undef frame

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../present.h"
#include "../renderint.h"

int fw_main(void);

#define BAR 22                 /* the menu bar */
#define TITLE 24               /* a window's title */
#define WINDOWS 16
#define MENUS 12
#define ITEMS 40
#define EVENTS 128

enum { INK = 0x1a1428, DARK = 0x1c1730, EDGE = 0x0c0916, GOLD = 0xf0c868, PALE = 0xe8e0f4, FAINT = 0x8a80a4, HERE = 0x5a3c94, PAPER = 0xffffff };

typedef struct {
    int used, shown, main, frame, goaway;
    int x, y, w, h;            /* where its content is on the screen */
    char title[80];
    uint32_t *px;              /* the content; for one with a frame, all of it */
    int pw, ph;
    SDL_Texture *tex;
    int tw, th, dirty, front;
    int asked;                 /* it is to be drawn by the game */
} Win;

typedef struct { char text[64]; char key; uint8_t off, check, line; } Item;
typedef struct { int used, id, n, in; char title[40]; Item item[ITEMS]; int x, w; } Menu;

struct Present {
    Rect area;
    int w, h, changed;
    uint32_t *px;
    SDL_Texture *tex;
    int tw, th;
};

struct EncoreMac_Handle { uint8_t *p; LONGINT n; };
struct EncoreMac_SndChannelPtr { SDL_AudioStream *s; int l, r; };

static SDL_Window *gWindow;
static SDL_Renderer *gDraw;
static int gScale = 1, gSW = 1280, gSH = 800;       /* the screen, in points */
static Win gWin[WINDOWS];
static int gOrder[WINDOWS], gOrders;                 /* from the back to the front */
static Menu gMenu[MENUS];
static int gBar[MENUS], gBars;                       /* the menu bar, from the left */
static int gOpenMenu = -1, gOpenItem = -1, gPopX, gPopY;
static int gDirty = 1, gQuit;
static uint64_t gShown;
static int gMX, gMY, gDown;                          /* the mouse, in points */
static Uint32 gHeld;
static EventRecord gQueue[EVENTS];
static int gQ0, gQ1;
static float gWheel;
static struct Present *gPresent;
static int gPort;                                    /* the window that is drawn in */
static uint32_t gInk;
static int gPenX, gPenY;
static char gDocs[8][1024];
static int gNDocs;
static char gInvited[200];                            /* a friend's link that was opened */
static SDL_Cursor *gWatch;
static SDL_IOStream *gPack;

static int there(const char *path);

/* ------------------------------------------------------------ small things */

/* a world, or a friend's link, given to the game by the system */
static int opened(const char *what)
{
    if (!strncmp(what, "gracedread:", 11)) {
        snprintf(gInvited, sizeof gInvited, "%s", what);
        return 1;
    }
    if (gNDocs >= 8 || !there(what)) return 0;
    snprintf(gDocs[gNDocs++], sizeof gDocs[0], "%s", what);
    return 1;
}

int EncoreNextInvitation(char *link, int cap)
{
    if (!gInvited[0]) return 0;
    snprintf(link, (size_t)cap, "%s", gInvited);
    gInvited[0] = 0;
    return 1;
}

static WindowPtr ptr_of(int i) { return (WindowPtr)(uintptr_t)(i + 1); }
static Win *win_of(WindowPtr w)
{
    uintptr_t i = (uintptr_t)w;
    return i >= 1 && i <= WINDOWS && gWin[i - 1].used ? &gWin[i - 1] : NULL;
}
static MenuHandle menu_ptr(int i) { return (MenuHandle)(uintptr_t)(i + 1); }
static Menu *menu_of(MenuHandle m)
{
    uintptr_t i = (uintptr_t)m;
    return i >= 1 && i <= MENUS && gMenu[i - 1].used ? &gMenu[i - 1] : NULL;
}

void EncoreCToPStr(unsigned char *dst, const char *src)
{
    size_t n = strlen(src);
    if (n > 255) n = 255;
    memmove(dst + 1, src, n);
    dst[0] = (unsigned char)n;
}

void EncorePToCStr(char *dst, int cap, const unsigned char *src)
{
    int n = src[0];
    if (n > cap - 1) n = cap - 1;
    memmove(dst, src + 1, (size_t)n);
    dst[n] = 0;
}

void EncorePStrPrintf(unsigned char *dst, const char *fmt, ...)
{
    char s[256];
    va_list a;
    va_start(a, fmt);
    vsnprintf(s, sizeof s, fmt, a);
    va_end(a);
    EncoreCToPStr(dst, s);
}

void SetRect(Rect *r, INTEGER left, INTEGER top, INTEGER right, INTEGER bottom) { r->left = left, r->top = top, r->right = right, r->bottom = bottom; }
void OffsetRect(Rect *r, INTEGER dh, INTEGER dv) { r->left += dh, r->right += dh, r->top += dv, r->bottom += dv; }
Boolean EqualRect(const Rect *a, const Rect *b) { return a->left == b->left && a->top == b->top && a->right == b->right && a->bottom == b->bottom; }

int desk_processors(void) { return SDL_GetNumLogicalCPUCores(); }
void desk_room(int *w, int *h) { *w = gSW, *h = gSH - BAR; }

/* -------------------------------------------------------------- the picture */

static void measure(void)
{
    int pw = 1280, ph = 800, s;
    float d = SDL_GetWindowDisplayScale(gWindow);
    SDL_GetWindowSizeInPixels(gWindow, &pw, &ph);
    s = (int)(d + 0.5f);
    if (s < 1) s = 1;
    /* never so large that the pages do not fit */
    while (s > 1 && (pw / s < 700 || ph / s < 520)) s--;
    if (s == gScale && pw / s == gSW && ph / s == gSH) return;
    gScale = s, gSW = pw / s, gSH = ph / s;
    /* what lies outside now is brought back */
    for (int i = 0; i < WINDOWS; i++) {
        Win *w = &gWin[i];
        if (!w->used || w->main) continue;
        if (w->x + w->w > gSW) w->x = gSW - w->w;
        if (w->x < 0) w->x = 0;
        if (w->y > gSH - 20) w->y = gSH - 20;
    }
    gDirty = 1;
}

static void show_px(SDL_Texture **t, int *tw, int *th, const uint32_t *px, int w, int h)
{
    if (!*t || *tw != w || *th != h) {
        if (*t) SDL_DestroyTexture(*t);
        *t = SDL_CreateTexture(gDraw, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
        *tw = w, *th = h;
        if (!*t) return;
        SDL_SetTextureScaleMode(*t, SDL_SCALEMODE_NEAREST);
    }
    SDL_UpdateTexture(*t, NULL, px, w * 4);
}

static void place(SDL_Texture *t, int x, int y, int w, int h)
{
    SDL_FRect r = { (float)(x * gScale), (float)(y * gScale), (float)(w * gScale), (float)(h * gScale) };
    if (t) SDL_RenderTexture(gDraw, t, NULL, &r);
}

static void box(const Canvas *c, int x, int y, int w, int h, uint32_t col)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++) put(c, i, j, col);
}

/* the frame of a window, drawn round its content */
static void frame(Win *w, int front)
{
    Canvas c = { w->px, w->pw, 0, 0, w->pw, w->ph };
    int tw = tx_w(1, w->title);
    box(&c, 0, 0, w->pw, TITLE, front ? 0x2c2348 : 0x221c34);
    box(&c, 0, 0, w->pw, 1, front ? 0x6a54a0 : 0x3c3258);
    box(&c, 0, TITLE - 1, w->pw, 1, EDGE);
    box(&c, 0, TITLE, 1, w->ph - TITLE, EDGE), box(&c, w->pw - 1, TITLE, 1, w->ph - TITLE, EDGE), box(&c, 0, w->ph - 1, w->pw, 1, EDGE);
    tx(&c, 1, (w->pw - tw) / 2, 5, w->title, front ? GOLD : FAINT);
    if (w->goaway) {
        int x = w->pw - 17, y = TITLE / 2;
        for (int k = -4; k <= 4; k++)
            for (int j = 0; j < 2; j++) put(&c, x + k + j, y + k, front ? PALE : FAINT), put(&c, x + k + j, y - k, front ? PALE : FAINT);
    }
}

/* one open menu, in a picture of its own */
static void menu_size(const Menu *m, int *w, int *h)
{
    *w = 60, *h = 8;
    for (int i = 0; i < m->n; i++) {
        int k = tx_w(1, m->item[i].text) + 34 + (m->item[i].key ? 64 : 0);
        if (k > *w) *w = k;
        *h += m->item[i].line ? 9 : 19;
    }
}

static int menu_item_at(const Menu *m, int x, int y, int x0, int y0)
{
    int w, h, yy = y0 + 4;
    menu_size(m, &w, &h);
    if (x < x0 || x >= x0 + w) return -1;
    for (int i = 0; i < m->n; i++) {
        int k = m->item[i].line ? 9 : 19;
        if (y >= yy && y < yy + k) return m->item[i].line || m->item[i].off ? -1 : i;
        yy += k;
    }
    return -1;
}

static void draw_menu(const Menu *m, int x0, int y0)
{
    static SDL_Texture *t;
    static int tw, th;
    static uint32_t *px;
    int w, h, y = 4;
    Canvas c;
    menu_size(m, &w, &h);
    px = realloc(px, (size_t)w * (size_t)h * 4);
    if (!px) return;
    c = (Canvas){ px, w, 0, 0, w, h };
    box(&c, 0, 0, w, h, 0x4a3c70);
    box(&c, 1, 1, w - 2, h - 2, DARK);
    for (int i = 0; i < m->n; i++) {
        const Item *it = &m->item[i];
        if (it->line) {
            box(&c, 8, y + 4, w - 16, 1, 0x40345e);
            y += 9;
            continue;
        }
        if (i == gOpenItem) box(&c, 2, y, w - 4, 19, HERE);
        if (it->check)
            for (int k = 0; k < 7; k++) {
                int yy = k < 3 ? y + 9 + k : y + 11 - (k - 2);
                put(&c, 8 + k, yy, GOLD), put(&c, 8 + k, yy + 1, GOLD);
            }
        tx(&c, 1, 22, y + 3, it->text, it->off ? 0x5c5474 : i == gOpenItem ? 0xffffff : PALE);
        if (it->key) {
            char s[16];
#ifdef __APPLE__
            snprintf(s, sizeof s, "Cmd %c", it->key);
#else
            snprintf(s, sizeof s, "Ctrl+%c", it->key);
#endif
            tx(&c, 0, w - 12 - tx_w(0, s), y + 3, s, it->off ? 0x5c5474 : FAINT);
        }
        y += 19;
    }
    SDL_SetRenderDrawColor(gDraw, 0, 0, 0, 90);
    SDL_RenderFillRect(gDraw, &(SDL_FRect){ (float)((x0 + 3) * gScale), (float)((y0 + 3) * gScale), (float)(w * gScale), (float)(h * gScale) });
    show_px(&t, &tw, &th, px, w, h);
    place(t, x0, y0, w, h);
}

static void draw_bar(void)
{
    static SDL_Texture *t;
    static int tw, th;
    static uint32_t *px;
    Canvas c;
    int x = 6;
    px = realloc(px, (size_t)gSW * BAR * 4);
    if (!px) return;
    c = (Canvas){ px, gSW, 0, 0, gSW, BAR };
    box(&c, 0, 0, gSW, BAR, DARK);
    box(&c, 0, BAR - 1, gSW, 1, 0x4a3c70);
    for (int i = 0; i < gBars; i++) {
        Menu *m = &gMenu[gBar[i]];
        m->x = x, m->w = tx_w(1, m->title) + 20;
        if (gOpenMenu == gBar[i]) box(&c, x, 0, m->w, BAR - 1, HERE);
        tx(&c, 1, x + 10, 4, m->title, i ? PALE : GOLD);
        x += m->w;
    }
    show_px(&t, &tw, &th, px, gSW, BAR);
    place(t, 0, 0, gSW, BAR);
}

static int front_index(void)
{
    for (int k = gOrders - 1; k >= 0; k--) if (gWin[gOrder[k]].shown) return gOrder[k];
    return -1;
}

static void compose(void)
{
    int front = front_index();
    gDirty = 0;
    gShown = SDL_GetTicksNS();
    SDL_SetRenderDrawBlendMode(gDraw, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(gDraw, 12, 9, 22, 255);
    SDL_RenderClear(gDraw);
    for (int k = 0; k < gOrders; k++) {
        Win *w = &gWin[gOrder[k]];
        int t = w->frame ? TITLE : 0, e = w->frame ? 1 : 0;
        if (!w->shown) continue;
        if (w->frame && (w->dirty || w->front != (front == gOrder[k]))) frame(w, front == gOrder[k]), w->front = front == gOrder[k], w->dirty = 1;
        if (w->dirty || !w->tex) show_px(&w->tex, &w->tw, &w->th, w->px, w->pw, w->ph), w->dirty = 0;
        if (w->frame) {
            SDL_SetRenderDrawColor(gDraw, 0, 0, 0, 80);
            for (int s = 2; s <= 6; s += 2)
                SDL_RenderFillRect(gDraw, &(SDL_FRect){ (float)((w->x - e + s) * gScale), (float)((w->y - t + s) * gScale), (float)(w->pw * gScale), (float)(w->ph * gScale) });
        }
        place(w->tex, w->x - e, w->y - t, w->pw, w->ph);
        if (w->main && gPresent && gPresent->tex)
            place(gPresent->tex, w->x + gPresent->area.left, w->y + gPresent->area.top, gPresent->area.right - gPresent->area.left, gPresent->area.bottom - gPresent->area.top);
    }
    draw_bar();
    if (gOpenMenu >= 0) draw_menu(&gMenu[gOpenMenu], gPopX, gPopY);
    SDL_RenderPresent(gDraw);
}

static void show(void)
{
    if (gDirty && SDL_GetTicksNS() - gShown > 7000000) compose();
}

/* ----------------------------------------------------------- what happens */

static void happen(int what, LONGINT message, int mods)
{
    EventRecord *e = &gQueue[gQ1 % EVENTS];
    if (gQ1 - gQ0 >= EVENTS) return;
    memset(e, 0, sizeof *e);
    e->what = (INTEGER)what;
    e->message = message;
    e->when = (LONGINT)(SDL_GetTicks() * 60 / 1000);
    e->where.h = (INTEGER)gMX, e->where.v = (INTEGER)gMY;
    e->modifiers = (INTEGER)mods;
    gQ1++;
}

static int modifiers(void)
{
    SDL_Keymod m = SDL_GetModState();
    int k = 0;
    if (m & SDL_KMOD_SHIFT) k |= shiftKey;
    if (m & SDL_KMOD_ALT) k |= optionKey;
#ifdef __APPLE__
    if (m & SDL_KMOD_GUI) k |= cmdKey;
#else
    if (m & SDL_KMOD_CTRL) k |= cmdKey;
#endif
    return k;
}

static void mouse_at(float x, float y)
{
    float d = SDL_GetWindowPixelDensity(gWindow);
    gMX = (int)(x * d) / gScale, gMY = (int)(y * d) / gScale;
}

static void pump(void)
{
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED: gQuit = 1; break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        case SDL_EVENT_WINDOW_RESIZED: measure(); gDirty = 1; break;
        case SDL_EVENT_WINDOW_EXPOSED: gDirty = 1; break;
        case SDL_EVENT_RENDER_TARGETS_RESET:
        case SDL_EVENT_RENDER_DEVICE_RESET:
            for (int i = 0; i < WINDOWS; i++) gWin[i].dirty = 1;
            gDirty = 1;
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST: gHeld = 0, gDown = 0; break;
        case SDL_EVENT_MOUSE_MOTION: mouse_at(e.motion.x, e.motion.y); break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            mouse_at(e.button.x, e.button.y);
            gHeld |= 1u << e.button.button;
            gDown = 1;
            SDL_CaptureMouse(true);
            /* the other buttons move the map, as Command-drag does */
            happen(mouseDown, 0, modifiers() | (e.button.button == SDL_BUTTON_LEFT ? 0 : cmdKey));
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            mouse_at(e.button.x, e.button.y);
            gHeld &= ~(1u << e.button.button);
            gDown = gHeld != 0;
            if (!gDown) SDL_CaptureMouse(false);
            happen(mouseUp, 0, modifiers());
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            mouse_at(e.wheel.mouse_x, e.wheel.mouse_y);
            gWheel += e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
            if (gWheel >= 1) happen(keyDown, '+', 0), gWheel = 0;
            else if (gWheel <= -1) happen(keyDown, '-', 0), gWheel = 0;
            break;
        case SDL_EVENT_KEY_DOWN: {
            int mods = modifiers(), c = 0, what = e.key.repeat ? autoKey : keyDown;
            SDL_Keycode k = e.key.key;
            if ((k == SDLK_RETURN && (mods & optionKey)) || k == SDLK_F11) {
                SDL_SetWindowFullscreen(gWindow, !(SDL_GetWindowFlags(gWindow) & SDL_WINDOW_FULLSCREEN));
                break;
            }
            switch (k) {
            case SDLK_LEFT: c = 0x1c; break;
            case SDLK_RIGHT: c = 0x1d; break;
            case SDLK_UP: c = 0x1e; break;
            case SDLK_DOWN: c = 0x1f; break;
            case SDLK_RETURN: c = '\r'; break;
            case SDLK_KP_ENTER: c = 3; break;
            case SDLK_ESCAPE: c = 0x1b; break;
            case SDLK_TAB: c = '\t'; break;
            case SDLK_BACKSPACE: case SDLK_DELETE: c = 8; break;
            default: break;
            }
            if (!c && (mods & cmdKey) && k >= 32 && k < 127) c = (int)k;
            if (c) happen(what, c, mods);
            break;
        }
        case SDL_EVENT_TEXT_INPUT:
            if (!(modifiers() & cmdKey))
                for (const char *p = e.text.text; *p; p++)
                    if (*p >= 32 && *p < 127) happen(keyDown, *p, modifiers());
            break;
        case SDL_EVENT_DROP_FILE:
            if (e.drop.data && opened(e.drop.data)) happen(kHighLevelEvent, 0, 0);
            break;
        default: break;
        }
    }
}

Boolean Button(void)
{
    pump();
    show();
    return gDown != 0;
}

void desk_rest(unsigned us)
{
    show();
    SDL_DelayPrecise((Uint64)us * 1000);
}

Boolean WaitNextEvent(INTEGER mask, EventRecord *ev, LONGINT sleep, RgnHandle region)
{
    (void)mask, (void)sleep, (void)region;
    pump();
    show();
    while (gQ0 < gQ1) {
        *ev = gQueue[gQ0++ % EVENTS];
        if (ev->what != mouseUp) return true;
    }
    for (int i = 0; i < WINDOWS; i++)
        if (gWin[i].used && gWin[i].shown && gWin[i].asked) {
            gWin[i].asked = 0;
            memset(ev, 0, sizeof *ev);
            ev->what = updateEvt;
            ev->message = i + 1;
            return true;
        }
    memset(ev, 0, sizeof *ev);
    return false;
}

Boolean EncoreQuitRequested(void) { return gQuit != 0; }

Boolean EncoreNextDocument(FSSpec *spec, Boolean *print);

/* -------------------------------------------------------------- the windows */

static void size_it(Win *w)
{
    int t = w->frame ? TITLE : 0, e = w->frame ? 1 : 0;
    w->pw = w->w + 2 * e, w->ph = w->h + t + e;
    free(w->px);
    w->px = malloc((size_t)w->pw * (size_t)w->ph * 4);
    if (!w->px) exit(1);
    memset(w->px, 0xff, (size_t)w->pw * (size_t)w->ph * 4);
    w->dirty = 1;
}

static void to_front(int i)
{
    int k = 0;
    while (k < gOrders && gOrder[k] != i) k++;
    if (k == gOrders) gOrder[gOrders++] = i;
    for (; k < gOrders - 1; k++) gOrder[k] = gOrder[k + 1];
    gOrder[gOrders - 1] = i;
    gDirty = 1;
}

WindowPtr NewCWindow(void *storage, const Rect *r, ConstStringPtr title, Boolean visible, INTEGER kind, WindowPtr behind, Boolean goaway, LONGINT ref)
{
    int i = 0, first = gOrders == 0;
    Win *w;
    (void)storage, (void)behind, (void)ref;
    while (i < WINDOWS && gWin[i].used) i++;
    if (i == WINDOWS) return NULL;
    w = &gWin[i];
    memset(w, 0, sizeof *w);
    w->used = 1, w->shown = visible != 0, w->main = first;
    w->frame = !first && kind != plainDBox;
    w->goaway = goaway;
    w->x = first ? 0 : r->left, w->y = first ? BAR : r->top;
    w->w = r->right - r->left, w->h = r->bottom - r->top;
    if (!first) {
        /* the bar is higher here than in Mac OS, and a title may not hide under it */
        int least = BAR + (w->frame ? TITLE : 0);
        if (w->y + w->h > gSH - 4) w->y = gSH - 4 - w->h;
        if (w->y < least) w->y = least;
    }
    size_it(w);
    EncorePToCStr(w->title, sizeof w->title, title);
    if (first) SDL_SetWindowTitle(gWindow, w->title);
    to_front(i);
    w->asked = 1;
    return ptr_of(i);
}

WindowPtr FrontWindow(void)
{
    int i = front_index();
    return i < 0 ? NULL : ptr_of(i);
}

void SelectWindow(WindowPtr p)
{
    Win *w = win_of(p);
    /* the map is the ground that the others lie on */
    if (!w) return;
    if (w->main) {
        for (int k = 0, i = (int)(w - gWin); k < gOrders; k++)
            if (gOrder[k] != i && gWin[gOrder[k]].shown && gWin[gOrder[k]].frame) return;
    }
    to_front((int)(w - gWin));
}

void ShowWindow(WindowPtr p)
{
    Win *w = win_of(p);
    if (w && !w->shown) w->shown = w->asked = 1, gDirty = 1;
}

void HideWindow(WindowPtr p)
{
    Win *w = win_of(p);
    if (w && w->shown && !w->main) w->shown = 0, gDirty = 1;
}

void MoveWindow(WindowPtr p, INTEGER h, INTEGER v, Boolean front)
{
    Win *w = win_of(p);
    if (!w || w->main) return;
    w->x = h, w->y = v;
    if (front) to_front((int)(w - gWin));
    gDirty = 1;
}

void SizeWindow(WindowPtr p, INTEGER width, INTEGER height, Boolean flag)
{
    Win *w = win_of(p);
    (void)flag;
    if (!w || (w->w == width && w->h == height)) return;
    w->w = width, w->h = height;
    size_it(w);
    w->asked = 1, gDirty = 1;
}

void SetWTitle(WindowPtr p, ConstStringPtr t)
{
    Win *w = win_of(p);
    if (!w) return;
    EncorePToCStr(w->title, sizeof w->title, t);
    if (w->main) SDL_SetWindowTitle(gWindow, w->title);
    w->dirty = 1, gDirty = 1;
}

INTEGER FindWindow(Point p, WindowPtr *out)
{
    *out = NULL;
    if (p.v < BAR) return inMenuBar;
    for (int k = gOrders - 1; k >= 0; k--) {
        Win *w = &gWin[gOrder[k]];
        int t = w->frame ? TITLE : 0;
        if (!w->shown || p.h < w->x || p.h >= w->x + w->w || p.v < w->y - t || p.v >= w->y + w->h) continue;
        *out = ptr_of(gOrder[k]);
        if (p.v >= w->y) return inContent;
        return w->goaway && p.h >= w->x + w->w - 28 ? inGoAway : inDrag;
    }
    return inDesk;
}

Boolean TrackGoAway(WindowPtr p, Point at)
{
    WindowPtr over;
    (void)at;
    while (Button()) desk_rest(8000);
    return FindWindow((Point){ .v = (INTEGER)gMY, .h = (INTEGER)gMX }, &over) == inGoAway && over == p;
}

void DragWindow(WindowPtr p, Point from, const Rect *lim)
{
    Win *w = win_of(p);
    int x, y;
    (void)lim;
    if (!w || w->main) return;
    SelectWindow(p);
    x = w->x, y = w->y;
    while (Button()) {
        w->x = clampi(x + gMX - from.h, 40 - w->w, gSW - 40), w->y = clampi(y + gMY - from.v, BAR + TITLE, gSH - 8);
        gDirty = 1;
        desk_rest(6000);
    }
}

void EncoreGetMouseInWindow(WindowPtr p, Point *at)
{
    Win *w = win_of(p);
    at->h = (INTEGER)(gMX - (w ? w->x : 0)), at->v = (INTEGER)(gMY - (w ? w->y : 0));
}

Rect *EncoreGetScreenBounds(Rect *r)
{
    SetRect(r, 0, 0, (INTEGER)gSW, (INTEGER)gSH);
    return r;
}

void EncoreSetArrowCursor(void) { SDL_SetCursor(SDL_GetDefaultCursor()); }
void EncoreSetCursorID(short id)
{
    if (!gWatch) gWatch = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAIT);
    SDL_SetCursor(id == 4 && gWatch ? gWatch : SDL_GetDefaultCursor());
}

/* ------------------------------------------------------- drawing in them */

static Canvas ground(Win *w)
{
    int e = w->frame ? 1 : 0, t = w->frame ? TITLE : 0;
    return (Canvas){ w->px + (size_t)t * (size_t)w->pw + e, w->pw, 0, 0, w->w, w->h };
}

static Win *port(void)
{
    Win *w = &gWin[gPort];
    if (!w->used) return NULL;
    w->dirty = 1, gDirty = 1;
    return w;
}

void SetPortWindowPort(WindowPtr p) { if (win_of(p)) gPort = (int)(win_of(p) - gWin); }
void BeginUpdate(WindowPtr p) { SetPortWindowPort(p); }
void EndUpdate(WindowPtr p) { (void)p; }
void LocalToGlobal(Point *p) { p->h += (INTEGER)gWin[gPort].x, p->v += (INTEGER)gWin[gPort].y; }
void RGBForeColor(RGBColor *c) { gInk = (uint32_t)(c->red >> 8) << 16 | (uint32_t)(c->green >> 8) << 8 | c->blue >> 8; }
void TextFont(INTEGER f) { (void)f; }
void TextSize(INTEGER s) { (void)s; }
void MoveTo(INTEGER h, INTEGER v) { gPenX = h, gPenY = v; }

static void fill_rect(const Rect *r, uint32_t col)
{
    Win *w = port();
    if (w) {
        Canvas c = ground(w);
        box(&c, r->left, r->top, r->right - r->left, r->bottom - r->top, col);
    }
}

void EraseRect(const Rect *r) { fill_rect(r, PAPER); }
void PaintRect(const Rect *r) { fill_rect(r, gInk); }
void FrameRect(const Rect *r)
{
    Rect a = *r, b = *r, c = *r, d = *r;
    a.bottom = (INTEGER)(r->top + 1), b.top = (INTEGER)(r->bottom - 1), c.right = (INTEGER)(r->left + 1), d.left = (INTEGER)(r->right - 1);
    PaintRect(&a), PaintRect(&b), PaintRect(&c), PaintRect(&d);
}

void LineTo(INTEGER h, INTEGER v)
{
    Win *w = port();
    if (w) {
        Canvas c = ground(w);
        line(&c, gPenX, gPenY, h, v, gInk, 256, 0);
    }
    gPenX = h, gPenY = v;
}

void DrawString(ConstStringPtr s)
{
    Win *w = port();
    char t[256];
    if (!w) return;
    EncorePToCStr(t, sizeof t, s);
    {
        Canvas c = ground(w);
        tx(&c, 0, gPenX, gPenY - 11, t, gInk);
        gPenX += tx_w(0, t);
    }
}

void EncoreDrawPixels(WindowPtr p, short left, short top, short width, short height, const uint32_t *pixels, long row)
{
    Win *w = win_of(p);
    Canvas c;
    int n = width;
    if (!w) return;
    c = ground(w);
    if (left < 0 || top < 0 || left >= w->w) return;
    if (left + n > w->w) n = w->w - left;
    for (int y = 0; y < height && top + y < w->h; y++)
        memcpy(c.px + (size_t)(top + y) * (size_t)c.stride + left, pixels + (size_t)y * (size_t)row, (size_t)n * 4);
    w->dirty = 1, gDirty = 1;
}

/* ---------------------------------------------------------------- the map */

static void present_make(Present *p)
{
    p->w = p->area.right - p->area.left, p->h = p->area.bottom - p->area.top;
    if (p->w < 1) p->w = 1;
    if (p->h < 1) p->h = 1;
    free(p->px);
    p->px = calloc((size_t)p->w * (size_t)p->h, 4);
}

Present *present_new(WindowPtr window, const Rect *area)
{
    Present *p = calloc(1, sizeof *p);
    (void)window;
    if (!p) return NULL;
    p->area = *area;
    present_make(p);
    return gPresent = p;
}

void present_size(Present *p, int *w, int *h) { *w = p->w, *h = p->h; }
uint32_t *present_begin(Present *p) { return p->px; }
void present_end(Present *p) { show_px(&p->tex, &p->tw, &p->th, p->px, p->w, p->h), gDirty = 1; }
int present_poll(Present *p) { int c = p->changed; p->changed = 0; return c; }
void present_key(Present *p) { (void)p; }
void present_moved(Present *p) { (void)p; }
void present_area(Present *p, const Rect *area)
{
    if (EqualRect(&p->area, area)) return;
    p->area = *area;
    present_make(p);
    p->changed = 1;
}

/* -------------------------------------------------------------- the menus */

MenuHandle NewMenu(INTEGER id, ConstStringPtr title)
{
    int i = 0;
    while (i < MENUS && gMenu[i].used) i++;
    if (i == MENUS) return NULL;
    memset(&gMenu[i], 0, sizeof gMenu[i]);
    gMenu[i].used = 1, gMenu[i].id = id;
    EncorePToCStr(gMenu[i].title, sizeof gMenu[i].title, title);
    if (gMenu[i].title[0] == 0x14) snprintf(gMenu[i].title, sizeof gMenu[i].title, "Grace & Dread");      /* where the apple is */
    return menu_ptr(i);
}

void DisposeMenu(MenuHandle h) { Menu *m = menu_of(h); if (m) m->used = 0; }

/* "Open.../O;(-;Close/W": items, their keys, and lines between them */
void AppendMenu(MenuHandle h, ConstStringPtr str)
{
    Menu *m = menu_of(h);
    char s[256];
    if (!m) return;
    EncorePToCStr(s, sizeof s, str);
    for (char *p = s, *next; p && m->n < ITEMS; p = next) {
        Item *it = &m->item[m->n];
        char *k;
        next = strchr(p, ';');
        if (next) *next++ = 0;
        memset(it, 0, sizeof *it);
        if (*p == '(') it->off = 1, p++;
        if (*p == '-' && !p[1]) it->line = 1;
        if ((k = strrchr(p, '/')) && k[1] && !k[2]) it->key = k[1], *k = 0;
        snprintf(it->text, sizeof it->text, "%s", p);
        m->n++;
    }
}

void AppendResMenu(MenuHandle h, ResType t)
{
    /* no desk accessories here, nor the line above them */
    Menu *m = menu_of(h);
    (void)t;
    if (m && m->n && m->item[m->n - 1].line) m->n--;
}

void InsertMenu(MenuHandle h, INTEGER before)
{
    Menu *m = menu_of(h);
    if (m && before != -1 && gBars < MENUS) gBar[gBars++] = (int)(m - gMenu), gDirty = 1;
}

void DeleteMenu(INTEGER id) { (void)id; }
void DrawMenuBar(void) { gDirty = 1; }
void HiliteMenu(INTEGER id) { (void)id; }
INTEGER OpenDeskAcc(ConstStringPtr s) { (void)s; return 0; }

static Item *item_of(MenuHandle h, int i)
{
    Menu *m = menu_of(h);
    return m && i >= 1 && i <= m->n ? &m->item[i - 1] : NULL;
}

void CheckItem(MenuHandle h, INTEGER i, Boolean on) { Item *it = item_of(h, i); if (it) it->check = on != 0; }
void EnableItem(MenuHandle h, INTEGER i) { Item *it = item_of(h, i); if (it && !it->line) it->off = 0; }
void DisableItem(MenuHandle h, INTEGER i) { Item *it = item_of(h, i); if (it) it->off = 1; }
void SetMenuItemText(MenuHandle h, INTEGER i, ConstStringPtr s) { Item *it = item_of(h, i); if (it) EncorePToCStr(it->text, sizeof it->text, s); }
void GetMenuItemText(MenuHandle h, INTEGER i, StringPtr s) { Item *it = item_of(h, i); EncoreCToPStr(s, it ? it->text : ""); }

LONGINT MenuKey(CharParameter c)
{
    if (c >= 'a' && c <= 'z') c = (CharParameter)(c - 32);
    for (int b = 0; b < gBars; b++) {
        Menu *m = &gMenu[gBar[b]];
        for (int i = 0; i < m->n; i++)
            if (m->item[i].key == c && !m->item[i].off) return (LONGINT)m->id << 16 | (i + 1);
    }
    return 0;
}

static int bar_at(int x, int y)
{
    if (y < BAR)
        for (int b = 0; b < gBars; b++) if (x >= gMenu[gBar[b]].x && x < gMenu[gBar[b]].x + gMenu[gBar[b]].w) return gBar[b];
    return -1;
}

/* a menu is open: until something is chosen or not. bar: the others open as the mouse passes them.
   It works held down, and with a click to open and another to choose */
static LONGINT track(int bar)
{
    uint64_t since = SDL_GetTicks();
    int held = 1, chosen = -1, menu = -1, sx = gMX, sy = gMY;
    gDirty = 1;
    while (!gQuit) {
        int item, over;
        pump();
        over = bar ? bar_at(gMX, gMY) : -1;
        if (over >= 0 && over != gOpenMenu) gOpenMenu = over, gPopX = gMenu[over].x, gPopY = BAR, gOpenItem = -1, gDirty = 1;
        item = menu_item_at(&gMenu[gOpenMenu], gMX, gMY, gPopX, gPopY);
        if (item != gOpenItem) gOpenItem = item, gDirty = 1;
        if (held && !gDown) {
            held = 0;
            /* let go at once, where it was pressed: the menu stays open */
            if (SDL_GetTicks() - since > 350 || abs(gMX - sx) + abs(gMY - sy) > 6) {
                if (item >= 0) chosen = item, menu = gOpenMenu;
                if (item >= 0 || over < 0) break;
            }
        }
        for (; gQ0 < gQ1; gQ0++) {
            const EventRecord *e = &gQueue[gQ0 % EVENTS];
            if ((e->what == keyDown || e->what == autoKey) && (e->message & 255) == 0x1b) goto done;
            if (e->what == mouseDown && !held) {
                if (item >= 0) chosen = item, menu = gOpenMenu;
                while (Button()) desk_rest(4000);
                goto done;
            }
        }
        show();
        SDL_DelayPrecise(5000000);
    }
done:
    gQ0 = gQ1 = 0;
    gOpenMenu = gOpenItem = -1;
    gDirty = 1;
    return chosen >= 0 ? (LONGINT)gMenu[menu].id << 16 | (chosen + 1) : 0;
}

LONGINT MenuSelect(Point p)
{
    int b = bar_at(p.h, p.v);
    if (b < 0) return 0;
    gQ0 = gQ1 = 0;
    gOpenMenu = b, gOpenItem = -1, gPopX = gMenu[b].x, gPopY = BAR;
    return track(1);
}

LONGINT PopUpMenuSelect(MenuHandle h, INTEGER top, INTEGER left, INTEGER item)
{
    Menu *m = menu_of(h);
    int w, hh;
    if (!m) return 0;
    menu_size(m, &w, &hh);
    gOpenMenu = (int)(m - gMenu), gOpenItem = -1;
    gPopX = clampi(left, 4, gSW - w - 4), gPopY = clampi(top - 4 - (item > 0 ? (item - 1) * 19 : 0), BAR, gSH - hh - 4);
    gQ0 = gQ1 = 0;
    return track(0);
}

/* ------------------------------------------------------------- questions */

static void two(char *out, size_t cap, ConstStr255Param a, ConstStr255Param b)
{
    char s[256], t[256];
    EncorePToCStr(s, sizeof s, a), EncorePToCStr(t, sizeof t, b);
    snprintf(out, cap, "%s%s%s", s, t[0] ? "\n\n" : "", t);
}

short EncoreAlert(short kind, ConstStr255Param error, ConstStr255Param explanation)
{
    char s[520];
    two(s, sizeof s, error, explanation);
    compose();
    SDL_ShowSimpleMessageBox(kind == 1 ? SDL_MESSAGEBOX_INFORMATION : SDL_MESSAGEBOX_WARNING, "Grace & Dread", s, gWindow);
    gHeld = 0, gDown = 0;
    return 1;
}

short EncoreAsk(ConstStr255Param question, ConstStr255Param explanation, ConstStr255Param yes, ConstStr255Param no, ConstStr255Param cancel)
{
    char s[520], y[64], n[64], c[64];
    SDL_MessageBoxButtonData b[3] = { { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 2, c }, { 0, 3, n }, { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, y } };
    SDL_MessageBoxData d = { SDL_MESSAGEBOX_INFORMATION, gWindow, "Grace & Dread", s, 3, b, NULL };
    int hit = 2;
    two(s, sizeof s, question, explanation);
    EncorePToCStr(y, sizeof y, yes), EncorePToCStr(n, sizeof n, no), EncorePToCStr(c, sizeof c, cancel);
    compose();
    if (!SDL_ShowMessageBox(&d, &hit) || hit < 1) hit = 2;
    gHeld = 0, gDown = 0;
    return (short)hit;
}

/* --------------------------------------------------------------- the disk */

/* Mac OS names a file by its folder's number and its name. The folders'
   numbers are kept in a list beside the preferences, so that they mean the
   same the next time. Number 1 is the preferences' own. */
#define PLACES 400
static char *gPlace[PLACES];
static int gPlaces;

static int place_of(const char *dir)
{
    char list[1200];
    SDL_IOStream *f;
    for (int i = 0; i < gPlaces; i++) if (!strcmp(gPlace[i], dir)) return i + 1;
    if (gPlaces == PLACES) return 0;
    gPlace[gPlaces++] = SDL_strdup(dir);
    if (gPlaces > 1) {
        snprintf(list, sizeof list, "%splaces.txt", gPlace[0]);
        if ((f = SDL_IOFromFile(list, "ab"))) SDL_WriteIO(f, dir, strlen(dir)), SDL_WriteIO(f, "\n", 1), SDL_CloseIO(f);
    }
    return gPlaces;
}

static void places_begin(void)
{
    char *own = SDL_GetPrefPath("Techniix", "Grace and Dread"), list[1200], *t;
    size_t n;
    gPlace[gPlaces++] = own ? own : SDL_strdup("./");
    snprintf(list, sizeof list, "%splaces.txt", gPlace[0]);
    if (!(t = SDL_LoadFile(list, &n))) return;
    for (char *p = t, *e; *p && (e = strchr(p, '\n')) && gPlaces < PLACES; p = e + 1) {
        *e = 0;
        gPlace[gPlaces++] = SDL_strdup(p);
    }
    SDL_free(t);
}

static int path_of(const FSSpec *s, char *out, size_t cap)
{
    char n[64];
    if (s->parID < 1 || s->parID > gPlaces) return 0;
    EncorePToCStr(n, sizeof n, s->name);
    snprintf(out, cap, "%s%s", gPlace[s->parID - 1], n);
    return 1;
}

/* a path as a folder's number and a name; a name too long for Mac OS (63
   bytes) is not taken */
static int spec_of(const char *path, FSSpec *s)
{
    char dir[1024];
    const char *name = path;
    for (const char *p = path; *p; p++) if (*p == '/' || *p == '\\') name = p + 1;
    if (strlen(name) > 63 || (size_t)(name - path) >= sizeof dir) return 0;
    snprintf(dir, sizeof dir, "%.*s", (int)(name - path), path);
    s->vRefNum = -1;
    s->parID = place_of(dir);
    EncoreCToPStr(s->name, name);
    return s->parID != 0;
}

static int there(const char *path)
{
    SDL_PathInfo i;
    return SDL_GetPathInfo(path, &i) && i.type == SDL_PATHTYPE_FILE;
}

OSErr SysEnvirons(INTEGER v, SysEnvRecPtr e) { (void)v; memset(e, 0, sizeof *e); return noErr; }

OSErr FSMakeFSSpec(int16_t v, int32_t dir, ConstStringPtr name, FSSpecPtr s)
{
    char n[256], path[1200];
    EncorePToCStr(n, sizeof n, name);
    memset(s, 0, sizeof *s);
    s->vRefNum = v;
    if (!strncmp(n, ":Preferences:", 13)) s->parID = 1, memmove(n, n + 13, strlen(n + 13) + 1);
    else s->parID = dir;
    n[63] = 0;
    EncoreCToPStr(s->name, n);
    if (!path_of(s, path, sizeof path)) return -120 /* dirNFErr */;
    return there(path) ? noErr : fnfErr;
}

static SDL_IOStream *gFile[16];

OSErr FSpOpenDF(FSSpecPtr s, SignedByte perm, int16_t *ref)
{
    char path[1200];
    int i = 0;
    if (!path_of(s, path, sizeof path) || !there(path)) return fnfErr;
    while (i < 16 && gFile[i]) i++;
    if (i == 16) return -42 /* tmfoErr */;
    if (!(gFile[i] = SDL_IOFromFile(path, perm == fsRdPerm ? "rb" : "r+b"))) return -54 /* permErr */;
    *ref = (int16_t)(i + 1);
    return noErr;
}

OSErr FSpCreate(FSSpecPtr s, OSType creator, OSType type, ScriptCode script)
{
    char path[1200];
    SDL_IOStream *f;
    (void)creator, (void)type, (void)script;
    if (!path_of(s, path, sizeof path)) return -120;
    if (there(path)) return dupFNErr;
    if (!(f = SDL_IOFromFile(path, "wb"))) return -61 /* wrPermErr */;
    return SDL_CloseIO(f) ? noErr : -36;
}

static SDL_IOStream *file_of(INTEGER r) { return r >= 1 && r <= 16 ? gFile[r - 1] : NULL; }

OSErr FSClose(INTEGER r)
{
    SDL_IOStream *f = file_of(r);
    if (!f) return -38 /* fnOpnErr */;
    gFile[r - 1] = NULL;
    return SDL_CloseIO(f) ? noErr : -36 /* ioErr */;
}

OSErr FSRead(INTEGER r, LONGINT *n, void *p)
{
    SDL_IOStream *f = file_of(r);
    LONGINT want = *n;
    if (!f) return -38;
    *n = (LONGINT)SDL_ReadIO(f, p, (size_t)want);
    return *n == want ? noErr : eofErr;
}

OSErr FSWrite(INTEGER r, LONGINT *n, const void *p)
{
    SDL_IOStream *f = file_of(r);
    LONGINT want = *n;
    if (!f) return -38;
    *n = (LONGINT)SDL_WriteIO(f, p, (size_t)want);
    return *n == want && SDL_FlushIO(f) ? noErr : dskFulErr;
}

OSErr GetEOF(INTEGER r, LONGINT *n)
{
    SDL_IOStream *f = file_of(r);
    if (!f) return -38;
    *n = (LONGINT)SDL_GetIOSize(f);
    return *n >= 0 ? noErr : -36;
}

/* only ever asked for a file that was just written, to its own length */
OSErr SetEOF(INTEGER r, LONGINT n) { (void)n; return file_of(r) ? noErr : -38; }

OSErr FSpDelete(FSSpecPtr s)
{
    char path[1200];
    if (!path_of(s, path, sizeof path) || !there(path)) return fnfErr;
    return SDL_RemovePath(path) ? noErr : -47 /* fBsyErr */;
}

OSErr FSpRename(FSSpecPtr s, ConstStringPtr name)
{
    char from[1200], to[1200];
    FSSpec t = *s;
    memcpy(t.name, name, name[0] + 1u);
    if (!path_of(s, from, sizeof from) || !path_of(&t, to, sizeof to) || !there(from)) return fnfErr;
    if (there(to)) return dupFNErr;
    return SDL_RenamePath(from, to) ? noErr : -36;
}

OSErr FSpGetFInfo(FSSpecPtr s, FInfo *i)
{
    char path[1200];
    memset(i, 0, sizeof *i);
    return path_of(s, path, sizeof path) && there(path) ? noErr : fnfErr;
}

/* the new file takes the old one's place in one step; the old one then has the new one's name */
OSErr FSpExchangeFiles(FSSpecPtr a, FSSpecPtr b)
{
    char pa[1200], pb[1200], old[1220];
    if (!path_of(a, pa, sizeof pa) || !path_of(b, pb, sizeof pb)) return fnfErr;
    snprintf(old, sizeof old, "%s.old", pb);
    SDL_RemovePath(old);
    if (!SDL_CopyFile(pb, old)) return -36;
    if (!SDL_RenamePath(pa, pb)) {
        SDL_RemovePath(old);
        return -36;
    }
    SDL_RenamePath(old, pa);
    return noErr;
}

/* the system's own dialogs: they answer from elsewhere, some time later */
static struct { SDL_AtomicInt done; char path[1024]; } gAnswer;

static void SDLCALL answered(void *user, const char *const *files, int filter)
{
    (void)user, (void)filter;
    gAnswer.path[0] = 0;
    if (files && files[0] && strlen(files[0]) < sizeof gAnswer.path) strcpy(gAnswer.path, files[0]);
    SDL_SetAtomicInt(&gAnswer.done, 1);
}

static int wait_answer(void)
{
    while (!SDL_GetAtomicInt(&gAnswer.done) && !gQuit) {
        pump();
        gQ0 = gQ1 = 0;
        show();
        SDL_Delay(10);
    }
    gHeld = 0, gDown = 0;
    return gAnswer.path[0] != 0;
}

static const SDL_DialogFileFilter kWorlds[] = { { "Worlds of Grace & Dread", "gdworld" }, { "All files", "*" } };

static void reply_with(StandardFileReply *r)
{
    memset(r, 0, sizeof *r);
    if (!wait_answer()) return;
    if (spec_of(gAnswer.path, &r->sfFile)) {
        r->sfGood = true;
        r->sfReplacing = there(gAnswer.path);
    } else {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Grace & Dread", "That name is too long: 63 letters at most.", gWindow);
    }
}

void StandardGetFile(FileFilterUPP filter, INTEGER n, SFTypeList types, StandardFileReply *r)
{
    (void)filter, (void)n, (void)types;
    SDL_SetAtomicInt(&gAnswer.done, 0);
    SDL_ShowOpenFileDialog(answered, NULL, gWindow, kWorlds, 2, NULL, false);
    reply_with(r);
}

void StandardPutFile(ConstStringPtr prompt, ConstStringPtr name, StandardFileReply *r)
{
    char n[80];
    (void)prompt;
    EncorePToCStr(n, 60, name);
    if (!strstr(n, ".gdworld")) strcat(n, ".gdworld");
    SDL_SetAtomicInt(&gAnswer.done, 0);
    SDL_ShowSaveFileDialog(answered, NULL, gWindow, kWorlds, 1, n);
    if (wait_answer() && !strstr(gAnswer.path, ".gdworld") && strlen(gAnswer.path) + 9 < sizeof gAnswer.path) strcat(gAnswer.path, ".gdworld");
    reply_with(r);
}

Boolean EncoreNextDocument(FSSpec *spec, Boolean *print)
{
    *print = false;
    while (gNDocs) {
        int ok = there(gDocs[0]) && spec_of(gDocs[0], spec);
        memmove(gDocs[0], gDocs[1], sizeof gDocs[0] * (size_t)--gNDocs);
        if (ok) return true;
    }
    return false;
}

/* music, sounds and the title's world: one file beside the program */
long EncoreReadAppData(long offset, void *buf, long len)
{
    static int tried;
    if (!gPack && !tried) {
        const char *base = SDL_GetBasePath();
        char path[1200];
        tried = 1;
        snprintf(path, sizeof path, "%sgracedread.pack", base ? base : "");
        gPack = SDL_IOFromFile(path, "rb");
    }
    if (!gPack || SDL_SeekIO(gPack, offset, SDL_IO_SEEK_SET) < 0) return 0;
    return (long)SDL_ReadIO(gPack, buf, (size_t)len);
}

/* -------------------------------------------------- handles, the clipboard */

Handle NewHandle(Size n)
{
    Handle h = calloc(1, sizeof *h);
    if (h && !(h->p = malloc((size_t)n + 1))) free(h), h = NULL;
    if (h) h->n = n;
    return h;
}

Handle TempNewHandle(Size n, OSErr *e)
{
    Handle h = NewHandle(n);
    *e = h ? noErr : memFullErr;
    return h;
}

void DisposeHandle(Handle h) { if (h) free(h->p), free(h); }
void HLockHi(Handle h) { (void)h; }

long EncoreGetHandleData(Handle h, long at, void *buf, long len)
{
    if (!h || at < 0 || at > h->n) return 0;
    if (len > h->n - at) len = h->n - at;
    memcpy(buf, h->p + at, (size_t)len);
    return len;
}

OSErr EncoreSetHandleData(Handle h, long at, const void *buf, long len)
{
    if (!h || at < 0 || len < 0 || at + len > h->n) return -50 /* paramErr */;
    memcpy(h->p + at, buf, (size_t)len);
    return noErr;
}

LONGINT ZeroScrap(void) { return noErr; }

LONGINT PutScrap(LONGINT len, ResType type, Ptr p)
{
    char s[1024];
    (void)type;
    if (len < 0 || len >= (LONGINT)sizeof s) return -50;
    memcpy(s, (const void *)p, (size_t)len);
    s[len] = 0;
    return SDL_SetClipboardText(s) ? noErr : -50;
}

LONGINT GetScrap(Handle h, ResType type, LONGINT *off)
{
    char *t = SDL_GetClipboardText();
    LONGINT n = t ? (LONGINT)strlen(t) : 0;
    uint8_t *p;
    (void)type;
    *off = 0;
    if (n > 65536) n = 65536;
    if (n && (p = realloc(h->p, (size_t)n))) h->p = p, h->n = n, memcpy(p, t, (size_t)n);
    else n = -102 /* noTypeErr */;
    SDL_free(t);
    return n;
}

/* --------------------------------------------------------------- the sound */

static SDL_AudioDeviceID gAudio;

OSErr SndNewChannel(SndChannelPtr *out, INTEGER synth, LONGINT init, SndCallbackUPP cb)
{
    static const SDL_AudioSpec k = { SDL_AUDIO_S16, 2, 44100 };
    SndChannelPtr c;
    (void)synth, (void)init, (void)cb;
    *out = NULL;
    if (!gAudio && !(gAudio = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, NULL))) return -200 /* noHardwareErr */;
    if (!(c = calloc(1, sizeof *c))) return memFullErr;
    c->l = c->r = 256;
    if (!(c->s = SDL_CreateAudioStream(&k, NULL)) || !SDL_BindAudioStream(gAudio, c->s)) {
        SDL_DestroyAudioStream(c->s);
        free(c);
        return -200;
    }
    *out = c;
    return noErr;
}

OSErr SndDisposeChannel(SndChannelPtr c, Boolean now)
{
    (void)now;
    if (c) SDL_DestroyAudioStream(c->s), free(c);
    return noErr;
}

OSErr SndDoImmediate(SndChannelPtr c, SndCommand *k)
{
    if (k->cmd == flushCmd || k->cmd == quietCmd) {
        SDL_ClearAudioStream(c->s);
    } else if (k->cmd == 46 /* volumeCmd */) {
        c->r = k->param2 >> 16 & 0xffff, c->l = k->param2 & 0xffff;
        /* the louder side is the stream's; the other is made quieter in what is played after */
        SDL_SetAudioStreamGain(c->s, (float)(c->l > c->r ? c->l : c->r) / 256);
    }
    return noErr;
}

/* a sound as sounds.c lays it out: an 'snd ' of format 1 with an extended
   header; big-endian, 16 bits, one side or two */
OSErr SndPlay(SndChannelPtr c, Handle h, Boolean async)
{
    const uint8_t *x = h->p + 20, *s = h->p + 84;
    int sides = x[7], n = x[22] << 24 | x[23] << 16 | x[24] << 8 | x[25], most = c->l > c->r ? c->l : c->r;
    int16_t *o;
    bool ok;
    (void)async;
    if (h->n < 84 || n < 1 || (sides != 1 && sides != 2) || (long)n * sides * 2 > h->n - 84) return -206 /* badFormat */;
    if (!(o = malloc((size_t)n * 4))) return memFullErr;
    if (most < 1) most = 1;
    for (int i = 0; i < n; i++) {
        const uint8_t *a = s + (size_t)i * (size_t)sides * 2, *b = sides == 2 ? a + 2 : a;
        o[i * 2] = (int16_t)((int16_t)(a[0] << 8 | a[1]) * c->l / most);
        o[i * 2 + 1] = (int16_t)((int16_t)(b[0] << 8 | b[1]) * c->r / most);
    }
    ok = SDL_PutAudioStreamData(c->s, o, n * 4);
    free(o);
    return ok ? noErr : -200;
}

#ifdef _WIN32
static void heard(const char *link)
{
    if (!opened(link)) return;
    happen(kHighLevelEvent, 0, 0);
    SDL_RestoreWindow(gWindow);
    SDL_RaiseWindow(gWindow);
}
#endif

/* --------------------------------------------------------------- beginning */

void EncoreInitToolbox(void) {}

int main(int argc, char **argv)
{
    SDL_Rect use = { 0, 0, 1280, 800 };
    int w, h;
#ifdef _WIN32
    if (argc == 2 && !strncmp(argv[1], "gracedread:", 11) && desk_hand_over(argv[1])) return 0;
#endif
    SDL_SetAppMetadata("Grace & Dread", "1.0", "io.github.techniix.gracedread");
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "0");
    if (!SDL_Init(SDL_INIT_VIDEO) || !SDL_InitSubSystem(SDL_INIT_AUDIO)) SDL_Log("%s", SDL_GetError());       /* without sound it plays on */
    SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &use);
    w = use.w * 85 / 100, h = use.h * 85 / 100;
    if (getenv("GRACE_WINDOW")) sscanf(getenv("GRACE_WINDOW"), "%dx%d", &w, &h);
    if (!(gWindow = SDL_CreateWindow("Grace & Dread", w, h, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY)) || !(gDraw = SDL_CreateRenderer(gWindow, NULL))) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Grace & Dread", SDL_GetError(), NULL);
        return 1;
    }
    SDL_SetWindowMinimumSize(gWindow, 700, 540);
    SDL_StartTextInput(gWindow);
    measure();
    places_begin();
    for (int i = 1; i < argc; i++) opened(argv[i]);
#ifdef _WIN32
    desk_take_links(heard);
#endif
    w = fw_main();
    SDL_Quit();
    return w;
}
