/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Media Creator, SDL2 front end (Windows, Mac OS X, Linux).
 *
 * The whole window, frame included, is drawn by the Platinum renderer
 * into a pixel buffer and shown in a borderless SDL window, so it looks
 * like a Mac OS 9 window on every system (rule 8). The host moves the
 * window when its title bar is dragged (SDL hit testing).
 *
 *   encoreos-media-creator [DISC_IMAGE]
 *   encoreos-media-creator --shot OUT.bmp PANE [DISC_IMAGE] [--alert|--choose]
 *                                    draw one pane to a file, no window
 *                                    (PANE 0..5; for docs and CI)
 *
 *   --base FILE (or ENCOREOS_BASE, or encoreos-base.img next to the
 *   program): the EncoreOS base image (iso/build-proto.sh with
 *   DISC_PARTITION_MB); downloading it comes later.
 *
 * Outputs: a USB stick (written, then verified by reading it back) or an
 * ISO image file (same bytes, also verified).
 */
#include <SDL.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../core/panes.h"
#include "../core/stdio_io.h"
#include "usb.h"
#include "../platinum/platinum.h"

#ifdef _WIN32
#define PATH_SEP '\\'
#else
#define PATH_SEP '/'
#endif

enum { WIN_W = 560, WIN_H = 400 };
static uint32_t pixels[WIN_W * WIN_H];
static pt_canvas canvas = { pixels, WIN_W, WIN_H, WIN_W };
static const pt_rect frame = { 0, 0, WIN_W, WIN_H };
static mc_state st;

/* ---- buttons and hit testing ---- */

typedef enum { B_NONE, B_CONTINUE, B_BACK, B_CHOOSE, B_CLOSE, B_ALERT_OK, B_ALERT_CANCEL,
               B_OPEN, B_CANCEL_CHOOSE } button_id;
static button_id pressed = B_NONE;

static pt_rect content;
static pt_rect rect_continue, rect_back, rect_choose, rect_list;
static pt_rect rect_alert_ok, rect_alert_cancel, rect_open, rect_cancel_choose, rect_files;

static int inside(pt_rect r, int x, int y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

/* ---- disc ---- */

static int file_read(void *ctx, uint64_t off, void *buf, uint32_t len)
{
    FILE *f = ctx;
#ifdef _WIN32
    if (_fseeki64(f, (long long)off, SEEK_SET)) return -1;
#else
    if (fseeko(f, (off_t)off, SEEK_SET)) return -1;
#endif
    return fread(buf, 1, len, f) == len ? 0 : -1;
}

static void choose_disc(const char *path)
{
    snprintf(st.disc_path, sizeof st.disc_path, "%s", path);
    FILE *f = fopen(path, "rb");
    if (f) {
        mc_disc_check(file_read, f, &st.disc);
        fclose(f);
    } else {
        memset(&st.disc, 0, sizeof st.disc);
        st.disc.status = MC_DISC_UNREADABLE;
    }
    st.disc_checked = 1;
}

/* ---- destinations ---- */

static void list_destinations(void)
{
    const char *home = getenv("HOME");
#ifdef _WIN32
    if (!home) home = getenv("USERPROFILE");
#endif
    st.dest_count = mc_usb_list(st.dests, MC_MAX_DESTS - 1);
    mc_dest *d = &st.dests[st.dest_count++];
    snprintf(d->name, sizeof d->name, "ISO image file \"EncoreOS Install.iso\" in your home folder");
    snprintf(d->path, sizeof d->path, "%s%cEncoreOS Install.iso", home ? home : ".", PATH_SEP);
    d->is_device = 0;
    if (st.dest_sel >= st.dest_count) st.dest_sel = 0;
}

static char base_path[1024];

static void find_base(const char *arg)
{
    const char *env = getenv("ENCOREOS_BASE");
    if (arg) snprintf(base_path, sizeof base_path, "%s", arg);
    else if (env) snprintf(base_path, sizeof base_path, "%s", env);
    else {
        char *dir = SDL_GetBasePath();
        snprintf(base_path, sizeof base_path, "%sencoreos-base.img", dir ? dir : "");
        SDL_free(dir);
    }
}

/* ---- the "Choose a File" dialog (Navigation Services style) ---- */

enum { MAX_FILES = 256 };
static int choosing;
static char dir[512];
static struct { char name[128]; int is_dir; } files[MAX_FILES];
static int file_count, file_sel, file_top;

static int by_name(const void *a, const void *b)
{
    return SDL_strcasecmp((const char *)a, (const char *)b);
}

static void read_dir(void)
{
    file_count = 0; file_sel = 0; file_top = 0;
    snprintf(files[file_count].name, sizeof files[0].name, "..");
    files[file_count++].is_dir = 1;
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && file_count < MAX_FILES) {
        if (e->d_name[0] == '.') continue;
        char full[1024];
        struct stat sb;
        snprintf(full, sizeof full, "%s%c%s", dir, PATH_SEP, e->d_name);
        if (stat(full, &sb)) continue;
        snprintf(files[file_count].name, sizeof files[0].name, "%.127s", e->d_name);
        files[file_count++].is_dir = S_ISDIR(sb.st_mode);
    }
    closedir(d);
    qsort(files + 1, file_count - 1, sizeof files[0], by_name);
}

static void open_chooser(void)
{
    if (!dir[0]) {
        const char *home = getenv("HOME");
#ifdef _WIN32
        if (!home) home = getenv("USERPROFILE");
#endif
        snprintf(dir, sizeof dir, "%s", home ? home : ".");
    }
    read_dir();
    choosing = 1;
}

static void chooser_open_selected(void)
{
    if (file_sel < 0 || file_sel >= file_count) return;
    if (file_sel == 0) {                       /* parent folder */
        char *p = strrchr(dir, PATH_SEP);
        if (p && p != dir) *p = 0; else snprintf(dir, sizeof dir, "%c", PATH_SEP);
        read_dir();
        return;
    }
    char full[sizeof dir];
    snprintf(full, sizeof full, "%.380s%s%s", dir, dir[strlen(dir) - 1] == PATH_SEP ? "" : "/",
             files[file_sel].name);
    if (files[file_sel].is_dir) {
        memcpy(dir, full, sizeof dir);
        read_dir();
    } else {
        choose_disc(full);
        choosing = 0;
    }
}

/* ---- creating: assemble, write and verify (core/media.c) ---- */

static FILE *f_base, *f_disc, *f_dest;
static void *usb;                 /* the open stick, when writing one */
static mc_job job;

static void close_all(void)
{
    if (f_base) fclose(f_base);
    if (f_disc) fclose(f_disc);
    if (f_dest) fclose(f_dest);
    if (usb) mc_usb_close(usb);
    f_base = f_disc = f_dest = NULL;
    usb = NULL;
}

static void fail(const char *why)
{
    st.failed = 1;
    snprintf(st.error, sizeof st.error, "%s", why);
    close_all();
    st.pane = MC_DONE;
}

static void start_create(void)
{
    const mc_dest *d = &st.dests[st.dest_sel];
    f_base = fopen(base_path, "rb");
    if (!f_base) { fail("The EncoreOS base image (encoreos-base.img) was not found next to the Media Creator."); return; }
    f_disc = fopen(st.disc_path, "rb");
    if (!f_disc) { fail("The Mac OS disc image could not be opened."); return; }
    const mc_io *dest_io = &mc_stdio_io;
    void *dest = NULL;
    if (d->is_device) {
        char err[200];
        if (mc_usb_open(d, &dest_io, &usb, err, sizeof err)) { fail(err); return; }
        dest = usb;
    } else {
        f_dest = fopen(d->path, "w+b");
        if (!f_dest) { fail("The ISO image file could not be created."); return; }
        dest = f_dest;
    }
    if (mc_job_start(&job, &mc_stdio_io, f_base, mc_stdio_size(f_base), f_disc,
                     mc_stdio_size(f_disc), dest, 1)) {
        fail(job.error);
        return;
    }
    job.dest_io = dest_io;
    st.progress = 0;
}

static void step_create(void)
{
    /* sector-aligned: sticks are written unbuffered */
    static uint8_t buf[8 << 20] __attribute__((aligned(4096)));
    if (!f_dest && !usb) return;
    Uint32 until = SDL_GetTicks() + 40;   /* keep the window responsive */
    while (job.phase < MC_JOB_DONE && SDL_GetTicks() < until) mc_job_step(&job, buf, sizeof buf);
    st.progress = mc_job_permille(&job);
    snprintf(st.status, sizeof st.status,
             job.phase == MC_JOB_VERIFYING ? "Verifying..." : "Writing EncoreOS and \"%s\"...",
             st.disc.volume);
    if (job.phase == MC_JOB_FAILED) { fail(job.error); return; }
    if (job.phase == MC_JOB_DONE) {
        close_all();
        st.pane = MC_DONE;
    }
}

static void stop_create(void)
{
    if (f_dest || usb) fail("Creating the install media was stopped. The disk or file is incomplete.");
}

/* ---- drawing ---- */

static int alert;   /* erase confirmation shown */

static void draw_alert(void)
{
    char msg[256];
    pt_rect a = { 50, 120, WIN_W - 100, 140 };
    pt_fill(&canvas, (pt_rect){ a.x + 3, a.y + 3, a.w, a.h }, 0x555555);
    pt_fill(&canvas, a, PT_BODY);
    pt_frame(&canvas, a, PT_BLACK);
    pt_bevel(&canvas, (pt_rect){ a.x + 1, a.y + 1, a.w - 2, a.h - 2 }, 1);
    pt_caution(&canvas, a.x + 16, a.y + 16);
    mc_erase_warning(&st, msg, sizeof msg);
    int h = pt_paragraph(&canvas, a.x + 64, a.y + 16, a.w - 84, msg, pt_bold, PT_BLACK);
    pt_paragraph(&canvas, a.x + 64, a.y + 22 + h, a.w - 84,
                 "Are you sure you want to erase it and create EncoreOS install media?",
                 pt_regular, PT_BLACK);
    rect_alert_ok = (pt_rect){ a.x + a.w - 96, a.y + a.h - 34, 76, PT_BUTTON_H };
    rect_alert_cancel = (pt_rect){ a.x + a.w - 188, a.y + a.h - 34, 76, PT_BUTTON_H };
    pt_button(&canvas, rect_alert_cancel, "Cancel", 0, pressed == B_ALERT_CANCEL, 1);
    pt_button(&canvas, rect_alert_ok, "Erase", 1, pressed == B_ALERT_OK, 1);
}

static void draw_chooser(void)
{
    pt_rect a = { 30, 40, WIN_W - 60, WIN_H - 70 };
    pt_fill(&canvas, (pt_rect){ a.x + 3, a.y + 3, a.w, a.h }, 0x555555);
    pt_rect in = pt_window(&canvas, a, "Choose a Mac OS Disc Image", 1);
    /* the folder, as Navigation Services' location pop-up shows it */
    const char *name = strrchr(dir, PATH_SEP);
    name = name && name[1] ? name + 1 : dir;
    pt_rect pop = { in.x + 14, in.y + 10, 220, 20 };
    pt_button(&canvas, pop, "", 0, 0, 1);
    pt_icon(&canvas, pop.x + 6, pop.y + 2, PT_ICON_FOLDER);
    pt_text(&canvas, pop.x + 28, pop.y + 1, name, pt_regular, PT_BLACK);
    pt_text(&canvas, pop.x + pop.w - 16, pop.y + 1, "v", pt_bold, PT_BLACK);
    rect_files = (pt_rect){ in.x + 14, in.y + 40, in.w - 28, in.h - 90 };
    pt_rect li = pt_list_frame(&canvas, rect_files);
    int row_h = 20, rows = li.h / row_h;
    if (file_sel < file_top) file_top = file_sel;
    if (file_sel >= file_top + rows) file_top = file_sel - rows + 1;
    for (int i = 0; i < rows && file_top + i < file_count; i++) {
        int k = file_top + i;
        const char *label = k == 0 ? "(Enclosing folder)" : files[k].name;
        pt_list_row(&canvas, li, i, row_h, label, files[k].is_dir ? PT_ICON_FOLDER : PT_ICON_FILE,
                    k == file_sel);
    }
    rect_open = (pt_rect){ in.x + in.w - 96, in.y + in.h - 34, 76, PT_BUTTON_H };
    rect_cancel_choose = (pt_rect){ in.x + in.w - 188, in.y + in.h - 34, 76, PT_BUTTON_H };
    pt_button(&canvas, rect_cancel_choose, "Cancel", 0, pressed == B_CANCEL_CHOOSE, 1);
    pt_button(&canvas, rect_open, "Open", 1, pressed == B_OPEN, file_count > 0);
}

static void draw(void)
{
    char body[1024], line[256];
    pt_fill(&canvas, frame, PT_DESK);
    content = pt_window(&canvas, frame, "EncoreOS Media Creator", !alert && !choosing);
    int x = content.x + 20, w = content.w - 40, y = content.y + 14;
    pt_text(&canvas, x, y, mc_title_for(&st), pt_bold, PT_BLACK);
    y += pt_bold->height + 4;
    pt_separator(&canvas, x, y, w);
    y += 12;
    mc_body(&st, body, sizeof body);
    y += pt_paragraph(&canvas, x, y, w, body, pt_regular, PT_BLACK) + 14;

    rect_choose = (pt_rect){ 0, 0, 0, 0 };
    rect_list = (pt_rect){ 0, 0, 0, 0 };
    if (st.pane == MC_DISC) {
        pt_rect box = { x, y, w, 44 };
        pt_rect in = pt_list_frame(&canvas, box);
        mc_disc_line(&st, line, sizeof line);
        pt_icon(&canvas, in.x + 10, in.y + 13, PT_ICON_DISC);
        pt_text(&canvas, in.x + 34, in.y + 12, line, st.disc_checked ? pt_bold : pt_regular,
                st.disc_checked ? PT_BLACK : PT_TEXT_GREY);
        const char *problem = mc_disc_problem(&st);
        if (problem && st.disc_checked)
            pt_paragraph(&canvas, x, y + 56, w, problem, pt_regular, 0xaa0000);
        rect_choose = (pt_rect){ content.x + 20, content.y + content.h - 38, 86, PT_BUTTON_H };
        pt_button(&canvas, rect_choose, "Choose...", 0, pressed == B_CHOOSE, 1);
    } else if (st.pane == MC_DEST) {
        rect_list = (pt_rect){ x, y, w, 120 };
        pt_rect in = pt_list_frame(&canvas, rect_list);
        for (int i = 0; i < st.dest_count; i++)
            pt_list_row(&canvas, in, i, 22, st.dests[i].name,
                        st.dests[i].is_device ? PT_ICON_DRIVE : PT_ICON_DISC, i == st.dest_sel);
        if (st.dest_count == 1)
            pt_text(&canvas, in.x + 8, in.y + 26, "No USB stick found. Plug one in to see it here.",
                    pt_regular, PT_DIM);
    } else if (st.pane == MC_CREATING || (st.pane == MC_DONE && !st.failed)) {
        pt_progress(&canvas, (pt_rect){ x, y, w, 14 }, st.pane == MC_DONE ? 1000 : st.progress);
        if (st.pane == MC_CREATING)
            pt_text(&canvas, x, y + 20, st.status, pt_regular, PT_BLACK);
    }

    int by = content.y + content.h - 38, bx = content.x + content.w - 20;
    rect_continue = (pt_rect){ bx - 86, by, 86, PT_BUTTON_H };
    pt_button(&canvas, rect_continue, mc_continue_label(st.pane), 1,
              pressed == B_CONTINUE, mc_can_continue(&st));
    rect_back = (pt_rect){ 0, 0, 0, 0 };
    if (mc_can_go_back(st.pane)) {
        rect_back = (pt_rect){ bx - 86 - 14 - 86, by, 86, PT_BUTTON_H };
        pt_button(&canvas, rect_back, "Go Back", 0, pressed == B_BACK, 1);
    }
    if (alert) draw_alert();
    if (choosing) draw_chooser();
}

/* ---- actions ---- */

static int quit;

static void do_continue(void)
{
    if (!mc_can_continue(&st)) return;
    switch (st.pane) {
    case MC_READY:
        if (st.dests[st.dest_sel].is_device && !alert) { alert = 1; return; }
        alert = 0;
        st.pane = MC_CREATING;
        start_create();
        break;
    case MC_CREATING: stop_create(); break;
    case MC_DONE: quit = 1; break;
    default:
        mc_next(&st);
        if (st.pane == MC_DEST) list_destinations();
    }
}

static button_id hit(int mx, int my)
{
    if (choosing) {
        if (inside(rect_open, mx, my)) return B_OPEN;
        if (inside(rect_cancel_choose, mx, my)) return B_CANCEL_CHOOSE;
        return B_NONE;
    }
    if (alert) {
        if (inside(rect_alert_ok, mx, my)) return B_ALERT_OK;
        if (inside(rect_alert_cancel, mx, my)) return B_ALERT_CANCEL;
        return B_NONE;
    }
    if (inside(pt_close_box(frame), mx, my)) return B_CLOSE;
    if (inside(rect_continue, mx, my) && mc_can_continue(&st)) return B_CONTINUE;
    if (inside(rect_back, mx, my)) return B_BACK;
    if (inside(rect_choose, mx, my)) return B_CHOOSE;
    return B_NONE;
}

static void click(button_id b)
{
    switch (b) {
    case B_CONTINUE: do_continue(); break;
    case B_BACK: mc_back(&st); break;
    case B_CHOOSE: open_chooser(); break;
    case B_CLOSE: if (st.pane != MC_CREATING) quit = 1; break;
    case B_ALERT_OK: do_continue(); break;
    case B_ALERT_CANCEL: alert = 0; break;
    case B_OPEN: chooser_open_selected(); break;
    case B_CANCEL_CHOOSE: choosing = 0; break;
    default: break;
    }
}

static SDL_HitTestResult hit_test(SDL_Window *win, const SDL_Point *p, void *data)
{
    (void)win; (void)data;
    if (alert || choosing) return SDL_HITTEST_NORMAL;
    if (p->y < PT_TITLE_H && !inside(pt_close_box(frame), p->x, p->y))
        return SDL_HITTEST_DRAGGABLE;
    return SDL_HITTEST_NORMAL;
}

static void key(SDL_Keycode k, Uint16 mod)
{
    int cmd = mod & (KMOD_GUI | KMOD_CTRL);
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
        if (choosing) chooser_open_selected(); else do_continue();
    } else if (k == SDLK_ESCAPE || (cmd && k == SDLK_PERIOD)) {
        if (choosing) choosing = 0;
        else if (alert) alert = 0;
        else if (st.pane == MC_CREATING) stop_create();
    } else if (cmd && k == SDLK_q) {
        if (st.pane != MC_CREATING) quit = 1;
    } else if (choosing && (k == SDLK_UP || k == SDLK_DOWN)) {
        file_sel += k == SDLK_UP ? -1 : 1;
        if (file_sel < 0) file_sel = 0;
        if (file_sel >= file_count) file_sel = file_count - 1;
    } else if (st.pane == MC_DEST && (k == SDLK_UP || k == SDLK_DOWN)) {
        st.dest_sel += k == SDLK_UP ? -1 : 1;
        if (st.dest_sel < 0) st.dest_sel = 0;
        if (st.dest_sel >= st.dest_count) st.dest_sel = st.dest_count - 1;
    }
}

static int shot(const char *out, int pane, const char *disc, const char *extra)
{
    st.pane = (mc_pane)pane;
    if (disc && *disc) choose_disc(disc);
    if (extra && !strcmp(extra, "--alert")) {
        st.dests[0].is_device = 1;
        snprintf(st.dests[0].name, sizeof st.dests[0].name, "SanDisk Ultra (32 GB)");
        alert = 1;
    }
    if (extra && !strcmp(extra, "--usb")) {   /* a sample stick, for the docs */
        memmove(&st.dests[1], &st.dests[0], sizeof st.dests[0]);
        snprintf(st.dests[0].name, sizeof st.dests[0].name, "SanDisk Ultra (32 GB)");
        st.dests[0].is_device = 1;
        st.dest_count = 2;
    }
    if (extra && !strcmp(extra, "--choose")) open_chooser();
    if (pane == MC_CREATING) {
        st.progress = 420;
        snprintf(st.status, sizeof st.status, "Writing EncoreOS and \"%s\"...", st.disc.volume);
    }
    draw();
    SDL_Surface *s = SDL_CreateRGBSurfaceFrom(pixels, WIN_W, WIN_H, 32, WIN_W * 4,
                                              0xff0000, 0xff00, 0xff, 0);
    if (!s || SDL_SaveBMP(s, out)) { fprintf(stderr, "%s\n", SDL_GetError()); return 1; }
    SDL_FreeSurface(s);
    return 0;
}

int main(int argc, char **argv)
{
    const char *base_arg = NULL;
    if (argc >= 3 && !strcmp(argv[1], "--base")) { base_arg = argv[2]; argv += 2; argc -= 2; }
    find_base(base_arg);
    list_destinations();
    if (argc >= 4 && !strcmp(argv[1], "--shot"))
        return shot(argv[2], atoi(argv[3]), argc > 4 ? argv[4] : NULL, argc > 5 ? argv[5] : NULL);
    if (argc > 1) choose_disc(argv[1]);

    if (SDL_Init(SDL_INIT_VIDEO)) { fprintf(stderr, "%s\n", SDL_GetError()); return 1; }
    SDL_Window *win = SDL_CreateWindow("EncoreOS Media Creator", SDL_WINDOWPOS_CENTERED,
                                       SDL_WINDOWPOS_CENTERED, WIN_W, WIN_H, SDL_WINDOW_BORDERLESS);
    if (!win) { fprintf(stderr, "%s\n", SDL_GetError()); return 1; }
    SDL_SetWindowHitTest(win, hit_test, NULL);
    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, 0);
    SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING,
                                         WIN_W, WIN_H);
    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
    Uint32 last_click = 0;
    while (!quit) {
        SDL_Event e;
        int wait = st.pane == MC_CREATING ? 0 : 50;
        while (SDL_WaitEventTimeout(&e, wait)) {
            wait = 0;
            if (e.type == SDL_QUIT) { if (st.pane != MC_CREATING) quit = 1; }
            else if (e.type == SDL_DROPFILE) {
                if (st.pane == MC_DISC || st.pane == MC_WELCOME) {
                    choose_disc(e.drop.file);
                    st.pane = MC_DISC;
                }
                SDL_free(e.drop.file);
            } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
                pressed = hit(e.button.x, e.button.y);
                if (choosing && inside(rect_files, e.button.x, e.button.y)) {
                    int row = (e.button.y - rect_files.y - 1) / 20 + file_top;
                    if (row < file_count) {
                        if (row == file_sel && e.button.timestamp - last_click < 400)
                            chooser_open_selected();
                        else file_sel = row;
                    }
                    last_click = e.button.timestamp;
                } else if (st.pane == MC_DEST && inside(rect_list, e.button.x, e.button.y)) {
                    int row = (e.button.y - rect_list.y - 1) / 22;
                    if (row < st.dest_count) st.dest_sel = row;
                }
            } else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) {
                button_id b = hit(e.button.x, e.button.y);
                if (b != B_NONE && b == pressed) click(b);
                pressed = B_NONE;
            } else if (e.type == SDL_KEYDOWN) {
                key(e.key.keysym.sym, e.key.keysym.mod);
            }
        }
        if (st.pane == MC_CREATING) step_create();
        draw();
        SDL_UpdateTexture(tex, NULL, pixels, WIN_W * 4);
        SDL_RenderCopy(ren, tex, NULL, NULL);
        SDL_RenderPresent(ren);
    }
    SDL_Quit();
    return 0;
}
