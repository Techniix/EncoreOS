/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The "Choose a Mac OS Disc Image" dialog (see chooser.h). */
#include "chooser.h"

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/panes.h"
#include "fs.h"

enum { ROW_H = 18, HEAD_H = 18, SIZE_COL = 84 };

static int open_;
static char dir[1024], last_dir[1024];
static mc_fs_entry *all;
static int all_n, read_ok;
static int *vis, vis_n;          /* indexes into all[], after the Show filter */
static int sel = -1, top;        /* selected row (into vis), first visible row */
static int show_all;
static char result[1024];
static int has_result;

/* layout, set by chooser_draw */
static pt_rect r_dialog, r_places, r_loc, r_rows, r_sb, r_show, r_open, r_cancel, r_menu;

/* interaction */
enum { P_NONE, P_OPEN, P_CANCEL, P_PLACES, P_LOC, P_SHOW };
static int pressed, mouse_x, mouse_y;
static int sb_part, sb_drag_dy;  /* scroll bar part held; thumb grab offset */
static unsigned repeat_at;
enum { M_NONE, M_PLACES, M_LOC, M_SHOW };
static int menu, menu_hi = -1, menu_armed;
static pt_menu_item items[40];
static char item_text[40][100];
static char item_path[40][1024];
static int item_n;
static unsigned last_click_ms;
static int last_click_row = -1;
static char typed[32];
static unsigned typed_ms;

int chooser_is_image_name(const char *name)
{
    static const char *const ext[] = { "iso", "img", "toast", "cdr", "dmg", "bin", "cue", "hfs",
                                       "dsk", "image", "smi", "dc42" };
    const char *dot = strrchr(name, '.');
    if (!dot) return 0;
    for (unsigned i = 0; i < sizeof ext / sizeof ext[0]; i++)
        if (!SDL_strcasecmp(dot + 1, ext[i])) return 1;
    return 0;
}

static int rows_visible(void) { return r_rows.h > 0 ? r_rows.h / ROW_H : 10; }

static void clamp_top(void)
{
    int max = vis_n - rows_visible();
    if (top > max) top = max;
    if (top < 0) top = 0;
}

static void reveal(int row)
{
    if (row < 0) return;
    if (row < top) top = row;
    if (row >= top + rows_visible()) top = row - rows_visible() + 1;
    clamp_top();
}

static void filter(void)
{
    free(vis);
    vis = malloc((size_t)(all_n ? all_n : 1) * sizeof *vis);
    vis_n = 0;
    for (int i = 0; vis && i < all_n; i++)
        if (show_all || all[i].is_dir || chooser_is_image_name(all[i].name)) vis[vis_n++] = i;
    if (sel >= vis_n) sel = vis_n - 1;
    clamp_top();
}

/* show folder d; select the entry named `select` if given, else the first */
static void load(const char *d, const char *select)
{
    if (all) mc_fs_free(all, all_n);
    all = NULL;
    snprintf(dir, sizeof dir, "%s", d);
    all_n = mc_fs_list(dir, &all);
    read_ok = all_n >= 0;
    if (all_n < 0) all_n = 0;
    sel = -1;
    top = 0;
    filter();
    if (vis_n) sel = 0;
    for (int i = 0; select && i < vis_n; i++)
        if (!strcmp(all[vis[i]].name, select)) { sel = i; break; }
    reveal(sel);
    snprintf(last_dir, sizeof last_dir, "%s", dir);
}

void chooser_open(const char *start)
{
    char d[1024];
    if (start) snprintf(d, sizeof d, "%s", start);
    else if (last_dir[0] && mc_fs_is_dir(last_dir)) snprintf(d, sizeof d, "%s", last_dir);
    else {
        mc_fs_join(d, sizeof d, mc_fs_home(), "Downloads");
        if (!mc_fs_is_dir(d)) snprintf(d, sizeof d, "%s", mc_fs_home());
    }
    menu = M_NONE;
    pressed = P_NONE;
    sb_part = PT_SB_NONE;
    has_result = 0;
    open_ = 1;
    load(d, NULL);
}

int chooser_is_open(void) { return open_; }

void chooser_close(void)
{
    open_ = 0;
    menu = M_NONE;
}

int chooser_take(char *path, size_t size)
{
    if (!has_result) return 0;
    snprintf(path, size, "%s", result);
    has_result = 0;
    return 1;
}

static void go_parent(void)
{
    char d[1024], name[1024];
    snprintf(d, sizeof d, "%s", dir);
    const char *a = strrchr(d, '/'), *b = strrchr(d, '\\');
    const char *last = a > b ? a : b;
    snprintf(name, sizeof name, "%s", last && last[1] ? last + 1 : "");
    if (!mc_fs_parent(d)) load(d, name);
}

static void open_selected(void)
{
    if (sel < 0 || sel >= vis_n) return;
    const mc_fs_entry *e = &all[vis[sel]];
    char full[1024];
    mc_fs_join(full, sizeof full, dir, e->name);
    if (e->is_dir) { load(full, NULL); return; }
    snprintf(result, sizeof result, "%s", full);
    has_result = 1;
    chooser_close();
}

static void scroll_by(int rows)
{
    top += rows;
    clamp_top();
}

static void scroll_part(int part)
{
    int page = rows_visible() > 1 ? rows_visible() - 1 : 1;
    switch (part) {
    case PT_SB_UP: scroll_by(-1); break;
    case PT_SB_DOWN: scroll_by(1); break;
    case PT_SB_PAGE_UP: scroll_by(-page); break;
    case PT_SB_PAGE_DOWN: scroll_by(page); break;
    default: break;
    }
}

/* ---- menus ---- */

static void add_item(const char *label, const char *path, int icon, int indent, int enabled, int checked)
{
    if (item_n >= 40) return;
    if (label) {
        snprintf(item_text[item_n], sizeof item_text[0], "%s", label);
        items[item_n].label = item_text[item_n];
    } else {
        items[item_n].label = NULL;
    }
    snprintf(item_path[item_n], sizeof item_path[0], "%s", path ? path : "");
    items[item_n].icon = icon;
    items[item_n].indent = indent;
    items[item_n].enabled = enabled;
    items[item_n].checked = checked;
    item_n++;
}

static void root_name(const char *path, char *out, size_t size)
{
#ifdef _WIN32
    snprintf(out, size, "%c: drive", path[0]);
#else
    (void)path;
    snprintf(out, size, "Computer");
#endif
}

static void folder_name(const char *path, char *out, size_t size)
{
    if (mc_fs_is_root(path)) { root_name(path, out, size); return; }
    char p[1024];
    snprintf(p, sizeof p, "%s", path);
    size_t n = strlen(p);
    while (n > 1 && (p[n - 1] == '/' || p[n - 1] == '\\')) p[--n] = 0;
    const char *a = strrchr(p, '/'), *b = strrchr(p, '\\');
    const char *last = a > b ? a : b;
    snprintf(out, size, "%s", last ? last + 1 : p);
}

static void open_menu(int which)
{
    item_n = 0;
    menu = which;
    menu_hi = -1;
    menu_armed = 0;
    if (which == M_PLACES) {
        mc_place pl[24];
        int n = mc_fs_places(pl, 24), disks = 0;
        for (int i = 0; i < n; i++)
            if (pl[i].kind == MC_PLACE_FOLDER) add_item(pl[i].name, pl[i].path, PT_ICON_FOLDER, 0, 1, 0);
        for (int i = 0; i < n; i++)
            if (pl[i].kind != MC_PLACE_FOLDER) {
                if (!disks++ && item_n) add_item(NULL, NULL, 0, 0, 0, 0);
                add_item(pl[i].name, pl[i].path, pl[i].kind == MC_PLACE_REMOVABLE ? PT_ICON_DISC : PT_ICON_DRIVE,
                         0, 1, 0);
            }
        r_menu = pt_menu_rect(r_places.x, r_places.y + r_places.h, 240, item_n);
    } else if (which == M_LOC) {
        /* this folder, then each enclosing one, as Navigation Services lists them */
        char p[1024], name[200];
        snprintf(p, sizeof p, "%s", dir);
        for (int depth = 0; depth < 30; depth++) {
            folder_name(p, name, sizeof name);
            add_item(name, p, mc_fs_is_root(p) ? PT_ICON_DRIVE : PT_ICON_FOLDER, 0, 1, depth == 0);
            if (mc_fs_parent(p)) break;
        }
        r_menu = pt_menu_rect(r_loc.x, r_loc.y + r_loc.h, r_loc.w, item_n);
    } else if (which == M_SHOW) {
        add_item("Disc Images", NULL, 0, 0, 1, !show_all);
        add_item("All Files", NULL, 0, 0, 1, show_all);
        r_menu = pt_menu_rect(r_show.x, r_show.y + r_show.h, r_show.w, item_n);
    }
    /* keep the menu inside the window: open upwards if needed */
    if (r_menu.y + r_menu.h > r_dialog.y + r_dialog.h + 10)
        r_menu.y = (which == M_SHOW ? r_show.y : r_menu.y - r_loc.h) - r_menu.h;
    if (r_menu.y < 2) r_menu.y = 2;
}

static void pick_menu_item(int i)
{
    int which = menu;
    menu = M_NONE;
    if (i < 0 || i >= item_n || !items[i].label || !items[i].enabled) return;
    if (which == M_SHOW) {
        int was = show_all;
        show_all = i == 1;
        if (was != show_all) {
            const char *name = sel >= 0 && sel < vis_n ? all[vis[sel]].name : NULL;
            char keep[1024] = "";
            if (name) snprintf(keep, sizeof keep, "%s", name);
            sel = -1;
            filter();
            for (int k = 0; keep[0] && k < vis_n; k++)
                if (!strcmp(all[vis[k]].name, keep)) sel = k;
            if (sel < 0 && vis_n) sel = 0;
            reveal(sel);
        }
    } else {
        char from[200] = "";
        if (which == M_LOC && i > 0) folder_name(item_path[i - 1], from, sizeof from);
        load(item_path[i], from[0] ? from : NULL);
    }
}

void chooser_show_all(int on)
{
    if (!!on != show_all) { show_all = !!on; filter(); if (sel < 0 && vis_n) sel = 0; }
}

/* ---- drawing ---- */

void chooser_draw(pt_canvas *c)
{
    char text[200];
    r_dialog = (pt_rect){ 20, 28, c->w - 40, c->h - 44 };
    pt_fill(c, (pt_rect){ r_dialog.x + 3, r_dialog.y + 3, r_dialog.w, r_dialog.h }, 0x555555);
    pt_rect in = pt_window(c, r_dialog, "Choose a Mac OS Disc Image", menu == M_NONE);

    r_places = (pt_rect){ in.x + 12, in.y + 10, 118, 20 };
    r_loc = (pt_rect){ r_places.x + r_places.w + 10, in.y + 10, in.w - 24 - r_places.w - 10, 20 };
    pt_popup(c, r_places, "Shortcuts", PT_ICON_DRIVE, pressed == P_PLACES || menu == M_PLACES, 1);
    folder_name(dir, text, sizeof text);
    pt_popup(c, r_loc, text, mc_fs_is_root(dir) ? PT_ICON_DRIVE : PT_ICON_FOLDER,
             pressed == P_LOC || menu == M_LOC, 1);

    /* the list: header with columns, rows, scroll bar */
    pt_rect box = { in.x + 12, in.y + 40, in.w - 24, in.h - 40 - 44 };
    pt_rect li = pt_list_frame(c, box);
    pt_rect head = { li.x, li.y, li.w, HEAD_H };
    pt_fill(c, head, PT_BODY);
    pt_bevel(c, head, 1);
    pt_fill(c, (pt_rect){ li.x, li.y + HEAD_H - 1, li.w, 1 }, PT_SHADOW);
    int size_right = li.x + li.w - PT_SCROLL_W - 8;
    pt_text(c, li.x + 28, li.y + (HEAD_H - pt_regular->height) / 2, "Name", pt_regular, PT_BLACK);
    pt_text(c, size_right - pt_text_width("Size", pt_regular), li.y + (HEAD_H - pt_regular->height) / 2,
            "Size", pt_regular, PT_BLACK);
    pt_fill(c, (pt_rect){ size_right - SIZE_COL, li.y + 3, 1, HEAD_H - 6 }, PT_SHADOW);
    r_rows = (pt_rect){ li.x, li.y + HEAD_H, li.w - PT_SCROLL_W, li.h - HEAD_H };
    r_sb = (pt_rect){ li.x + li.w - PT_SCROLL_W, li.y + HEAD_H - 1, PT_SCROLL_W + 1, li.h - HEAD_H + 2 };
    clamp_top();
    for (int i = 0; i < rows_visible() + 1 && top + i < vis_n; i++) {
        const mc_fs_entry *e = &all[vis[top + i]];
        char detail[32] = "--";
        if (!e->is_dir) mc_size_text(e->size, detail, sizeof detail);
        int icon = e->is_dir ? PT_ICON_FOLDER : chooser_is_image_name(e->name) ? PT_ICON_DISC : PT_ICON_FILE;
        pt_list_row_ex(c, r_rows, r_rows.y + i * ROW_H, ROW_H, e->name, detail, icon, top + i == sel, 0);
    }
    if (!vis_n) {
        const char *msg = !read_ok ? "This folder can't be opened."
                        : all_n ? "No disc images in this folder. Choose All Files under Show to see everything."
                                : "This folder is empty.";
        pt_paragraph(c, r_rows.x + 16, r_rows.y + 24, r_rows.w - 32, msg, pt_regular, PT_DIM);
    }
    pt_scrollbar(c, r_sb, top, rows_visible(), vis_n, sb_part);

    /* Show pop-up, Cancel, Open */
    int by = in.y + in.h - 32;
    pt_text(c, in.x + 12, by + (20 - pt_regular->height) / 2, "Show:", pt_regular, PT_BLACK);
    r_show = (pt_rect){ in.x + 12 + pt_text_width("Show:", pt_regular) + 8, by, 130, 20 };
    pt_popup(c, r_show, show_all ? "All Files" : "Disc Images", 0, pressed == P_SHOW || menu == M_SHOW, 1);
    r_open = (pt_rect){ in.x + in.w - 92, by, 76, PT_BUTTON_H };
    r_cancel = (pt_rect){ in.x + in.w - 184, by, 76, PT_BUTTON_H };
    pt_button(c, r_cancel, "Cancel", 0, pressed == P_CANCEL, 1);
    pt_button(c, r_open, "Open", 1, pressed == P_OPEN, sel >= 0);

    if (menu != M_NONE) pt_menu(c, r_menu, items, item_n, menu_hi);
}

/* ---- events ---- */

static int inside(pt_rect r, int x, int y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

static int at_button(int x, int y)
{
    if (inside(r_open, x, y)) return sel >= 0 ? P_OPEN : P_NONE;
    if (inside(r_cancel, x, y)) return P_CANCEL;
    if (inside(r_places, x, y)) return P_PLACES;
    if (inside(r_loc, x, y)) return P_LOC;
    if (inside(r_show, x, y)) return P_SHOW;
    return P_NONE;
}

void chooser_mouse(int what, int x, int y, unsigned ms)
{
    mouse_x = x;
    mouse_y = y;
    if (menu != M_NONE) {
        menu_hi = pt_menu_hit(r_menu, item_n, x, y);
        if (what == CH_MOVE && menu_hi >= 0) menu_armed = 1;
        if (what == CH_DOWN) {
            if (menu_hi >= 0) menu_armed = 1;
            else { menu = M_NONE; pressed = P_NONE; }
        } else if (what == CH_UP) {
            /* a click opens the menu and leaves it open; press, drag and
               release picks the item under the pointer, as on the Mac */
            if (menu_hi >= 0 && menu_armed) pick_menu_item(menu_hi);
            pressed = P_NONE;
        }
        return;
    }
    if (what == CH_DOWN) {
        pressed = at_button(x, y);
        if (pressed == P_PLACES) open_menu(M_PLACES);
        else if (pressed == P_LOC) open_menu(M_LOC);
        else if (pressed == P_SHOW) open_menu(M_SHOW);
        if (pressed != P_NONE) return;
        sb_part = pt_scroll_hit(r_sb, top, rows_visible(), vis_n, x, y);
        if (sb_part == PT_SB_THUMB) {
            sb_drag_dy = y - pt_scroll_thumb(r_sb, top, rows_visible(), vis_n).y;
        } else if (sb_part != PT_SB_NONE) {
            scroll_part(sb_part);
            repeat_at = ms + 350;
        } else if (inside(r_rows, x, y)) {
            int row = top + (y - r_rows.y) / ROW_H;
            if (row < vis_n) {
                if (row == last_click_row && ms - last_click_ms < 450 && row == sel) {
                    open_selected();
                    last_click_row = -1;
                    return;
                }
                sel = row;
                reveal(sel);
                last_click_row = row;
                last_click_ms = ms;
            }
        }
    } else if (what == CH_MOVE) {
        if (sb_part == PT_SB_THUMB) top = pt_scroll_pos_for(r_sb, rows_visible(), vis_n, y - sb_drag_dy);
    } else if (what == CH_UP) {
        int b = at_button(x, y);
        if (b == pressed) {
            if (b == P_OPEN) open_selected();
            else if (b == P_CANCEL) chooser_close();
        }
        pressed = P_NONE;
        sb_part = PT_SB_NONE;
    }
}

void chooser_tick(unsigned ms)
{
    if (sb_part == PT_SB_NONE || sb_part == PT_SB_THUMB || ms < repeat_at) return;
    /* keep repeating while the pointer stays on the part it pressed */
    if (pt_scroll_hit(r_sb, top, rows_visible(), vis_n, mouse_x, mouse_y) == sb_part) scroll_part(sb_part);
    repeat_at = ms + 60;
}

void chooser_wheel(int lines)
{
    if (menu != M_NONE) return;
    scroll_by(-3 * lines);
}

static void move_sel(int to)
{
    if (!vis_n) return;
    if (to < 0) to = 0;
    if (to >= vis_n) to = vis_n - 1;
    sel = to;
    reveal(sel);
}

void chooser_key(int k, int cmd)
{
    int page = rows_visible() > 1 ? rows_visible() - 1 : 1;
    if (menu != M_NONE) {
        if (k == SDLK_ESCAPE) menu = M_NONE;
        else if (k == SDLK_UP || k == SDLK_DOWN) {
            int i = menu_hi;
            do i += k == SDLK_UP ? -1 : 1; while (i >= 0 && i < item_n && !items[i].label);
            if (i >= 0 && i < item_n) menu_hi = i;
        } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) pick_menu_item(menu_hi);
        return;
    }
    switch (k) {
    case SDLK_ESCAPE: chooser_close(); break;
    case SDLK_PERIOD: if (cmd) chooser_close(); break;
    case SDLK_RETURN: case SDLK_KP_ENTER: open_selected(); break;
    case SDLK_UP:
        if (cmd) go_parent(); else move_sel(sel < 0 ? 0 : sel - 1);
        break;
    case SDLK_DOWN:
        if (cmd) open_selected(); else move_sel(sel + 1);
        break;
    case SDLK_BACKSPACE: go_parent(); break;
    case SDLK_PAGEUP: move_sel(sel - page); break;
    case SDLK_PAGEDOWN: move_sel(sel + page); break;
    case SDLK_HOME: move_sel(0); break;
    case SDLK_END: move_sel(vis_n - 1); break;
    default: break;
    }
}

void chooser_text(const char *utf8)
{
    unsigned now = SDL_GetTicks();
    if (menu != M_NONE) return;
    if (now - typed_ms > 1000) typed[0] = 0;
    typed_ms = now;
    size_t n = strlen(typed);
    snprintf(typed + n, sizeof typed - n, "%s", utf8);
    n = strlen(typed);
    /* the first name that starts with what was typed, else the first after it */
    int best = -1;
    for (int i = 0; i < vis_n; i++) {
        const char *name = all[vis[i]].name;
        if (!SDL_strncasecmp(name, typed, n)) { best = i; break; }
        if (best < 0 && SDL_strcasecmp(name, typed) > 0) best = i;
    }
    if (best >= 0) move_sel(best);
}
