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
 *   encoreos-media-creator --shot OUT.bmp PANE [DISC_IMAGE] [--alert|--replace|--usb|--choose DIR]
 *                                    draw one pane to a file, no window
 *                                    (PANE 0..5; for docs, tests and CI)
 *   encoreos-media-creator --make OUT.iso [DISC_IMAGE]
 *                                    no window: choose the source as the
 *                                    window would (a Mac OS CD in a drive,
 *                                    else DISC_IMAGE), make and verify an
 *                                    ISO image (tests and CI)
 *
 *   --base FILE (or ENCOREOS_BASE, or encoreos-base.img next to the
 *   program): the EncoreOS base image (iso/build-proto.sh with
 *   DISC_PARTITION_MB).
 *
 * Sources: the Mac OS 9 install CD in any of the PC's CD drives (cdrom.h;
 * drives are looked at again every second and a half, so a disc put in
 * shows up by itself), or a disc image chosen with Choose (chooser.c) or
 * dropped on the window: raw images (.iso, .img, .toast, .cdr), BIN/CUE
 * (raw 2352-byte sectors, core/blockio.c); a compressed .dmg is named as
 * such.
 *
 * Outputs: a USB stick (written, then verified by reading it back) or an
 * ISO image file (same bytes, also verified). Sticks too small, and the
 * stick holding the disc image or the Media Creator itself, can't be
 * chosen; an existing ISO file is only replaced after asking, and a
 * stopped or failed one is removed.
 */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/blockio.h"
#include "../core/panes.h"
#include "../core/stdio_io.h"
#include "cdrom.h"
#include "chooser.h"
#include "fs.h"
#include "usb.h"
#include "../platinum/platinum.h"

enum { WIN_W = 560, WIN_H = 400 };
static uint32_t pixels[WIN_W * WIN_H];
static pt_canvas canvas = { pixels, WIN_W, WIN_H, WIN_W };
static const pt_rect frame = { 0, 0, WIN_W, WIN_H };
static mc_state st;

/* ---- buttons and hit testing ---- */

typedef enum { B_NONE, B_CONTINUE, B_BACK, B_CHOOSE, B_CLOSE, B_ALERT_OK, B_ALERT_CANCEL } button_id;
static button_id pressed = B_NONE;

static pt_rect content;
static pt_rect rect_continue, rect_back, rect_choose, rect_list, rect_src;
static pt_rect rect_alert_ok, rect_alert_cancel;
enum { SRC_ROW = 22, DEST_ROW = 22 };

static int inside(pt_rect r, int x, int y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

/* ---- the disc: open a source for reading ---- */

typedef struct {
    FILE *f;            /* a disc image file */
    void *cd;           /* a CD drive (cdrom.h) */
    mc_raw2352 raw;     /* a BIN image, read as 2048-byte sectors */
    const mc_io *io;
    void *h;
    uint64_t size;
    int compressed;     /* a .dmg, not read */
} disc_handle;

static void close_disc(disc_handle *d)
{
    if (d->f) fclose(d->f);
    if (d->cd) mc_cd_close(d->cd);
    memset(d, 0, sizeof *d);
}

/* a .cue sheet names its .bin: FILE "name.bin" BINARY */
static void cue_to_bin(char *path, size_t size)
{
    const char *dot = strrchr(path, '.');
    if (!dot || SDL_strcasecmp(dot, ".cue")) return;
    FILE *f = mc_fopen(path, "r");
    char line[600];
    while (f && fgets(line, sizeof line, f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (SDL_strncasecmp(p, "FILE ", 5)) continue;
        p += 5;
        char name[512];
        if (*p == '"') {
            char *end = strchr(p + 1, '"');
            if (!end) break;
            snprintf(name, sizeof name, "%.*s", (int)(end - p - 1), p + 1);
        } else {
            snprintf(name, sizeof name, "%s", p);
            name[strcspn(name, " \t\r\n")] = 0;
        }
        char dir[1024], full[1600];
        snprintf(dir, sizeof dir, "%s", path);
        if (mc_fs_parent(dir)) break;
        mc_fs_join(full, sizeof full, dir, name);
        if (mc_fs_exists(full)) snprintf(path, size, "%s", full);
        break;
    }
    if (f) fclose(f);
}

static int open_disc(const mc_source *src, disc_handle *d, char *err, int errlen)
{
    memset(d, 0, sizeof *d);
    if (src->kind == MC_SRC_DRIVE) {
        if (mc_cd_open(src->path, &d->io, &d->cd, &d->size, err, errlen)) return -1;
        d->h = d->cd;
        return 0;
    }
    d->f = mc_fopen(src->path, "rb");
    if (!d->f) { snprintf(err, errlen, "The Mac OS disc image could not be opened."); return -1; }
    d->size = mc_stdio_size(d->f);
    d->io = &mc_stdio_io;
    d->h = d->f;
    if (mc_is_udif(d->io, d->h, d->size)) d->compressed = 1;
    else if (!mc_raw2352_detect(d->io, d->h, d->size, &d->raw)) {
        d->io = &mc_raw2352_io;
        d->h = &d->raw;
        d->size = mc_raw2352_size(&d->raw);
    }
    return 0;
}

static void check_source(int i)
{
    mc_source *src = &st.sources[i];
    disc_handle d;
    char err[200];
    memset(&src->disc, 0, sizeof src->disc);
    if (open_disc(src, &d, err, sizeof err)) src->disc.status = MC_DISC_UNREADABLE;
    else if (d.compressed) src->disc.status = MC_DISC_COMPRESSED;
    else mc_disc_check(d.io->read, d.h, &src->disc);
    close_disc(&d);
    src->checked = 1;
    if (i == st.source_sel) mc_select_source(&st, i);
}

/* the disc image file, if one was chosen (kept across drive refreshes) */
static mc_source file_source;
static int have_file_source;

/* look at the CD drives again; keep what is already known about a drive
 * whose disc hasn't changed, and choose a new Mac OS CD by itself when
 * nothing usable is chosen */
static void refresh_sources(void)
{
    mc_source old[MC_MAX_SOURCES];
    int old_n = st.source_count;
    char sel_path[1024] = "";
    memcpy(old, st.sources, sizeof old);
    if (st.source_sel >= 0 && st.source_sel < old_n) snprintf(sel_path, sizeof sel_path, "%s", old[st.source_sel].path);

    mc_cd cds[MC_MAX_SOURCES - 1];
    int n = mc_cd_list(cds, MC_MAX_SOURCES - 1);
    st.source_count = 0;
    for (int i = 0; i < n; i++) {
        mc_source *s = &st.sources[st.source_count++];
        memset(s, 0, sizeof *s);
        snprintf(s->name, sizeof s->name, "%s", cds[i].name);
        snprintf(s->path, sizeof s->path, "%s", cds[i].path);
        s->kind = MC_SRC_DRIVE;
        s->has_disc = cds[i].has_disc;
        s->stamp = cds[i].stamp;
        for (int k = 0; k < old_n; k++)
            if (old[k].kind == MC_SRC_DRIVE && !strcmp(old[k].path, s->path) &&
                old[k].has_disc == s->has_disc && old[k].stamp == s->stamp) {
                s->checked = old[k].checked;
                s->disc = old[k].disc;
            }
    }
    if (have_file_source && st.source_count < MC_MAX_SOURCES) st.sources[st.source_count++] = file_source;

    st.source_sel = -1;
    for (int i = 0; i < st.source_count; i++)
        if (!strcmp(st.sources[i].path, sel_path)) st.source_sel = i;
    int usable = st.source_sel >= 0 && st.sources[st.source_sel].checked &&
                 st.sources[st.source_sel].disc.status == MC_DISC_OK;
    if (!usable) {
        /* a checked Mac OS CD first, then any drive holding a disc */
        for (int i = 0; i < st.source_count && st.source_sel < 0; i++)
            if (st.sources[i].kind == MC_SRC_DRIVE && st.sources[i].checked && st.sources[i].disc.status == MC_DISC_OK)
                st.source_sel = i;
        if (st.source_sel < 0 || (st.sources[st.source_sel].kind == MC_SRC_DRIVE && !st.sources[st.source_sel].has_disc))
            for (int i = 0; i < st.source_count; i++)
                if (st.sources[i].kind == MC_SRC_DRIVE && st.sources[i].has_disc &&
                    (!st.sources[i].checked || st.sources[i].disc.status == MC_DISC_OK)) { st.source_sel = i; break; }
        if (st.source_sel < 0 && st.source_count) st.source_sel = have_file_source ? st.source_count - 1 : 0;
    }
    if (st.source_sel >= 0) mc_select_source(&st, st.source_sel);
    else { st.disc_checked = 0; st.disc_path[0] = 0; }
}

/* check one drive whose disc hasn't been read yet; 1 if one was read */
static int check_pending(void)
{
    for (int i = 0; i < st.source_count; i++)
        if (st.sources[i].kind == MC_SRC_DRIVE && st.sources[i].has_disc && !st.sources[i].checked) {
            check_source(i);
            refresh_sources();   /* may choose it now that it's read */
            return 1;
        }
    return 0;
}

static void choose_file(const char *picked)
{
    char path[1024];
    snprintf(path, sizeof path, "%s", picked);
    cue_to_bin(path, sizeof path);
    memset(&file_source, 0, sizeof file_source);
    file_source.kind = MC_SRC_FILE;
    snprintf(file_source.path, sizeof file_source.path, "%s", path);
    const char *a = strrchr(path, '/'), *b = strrchr(path, '\\');
    const char *last = a > b ? a : b;
    snprintf(file_source.name, sizeof file_source.name, "%s", last ? last + 1 : path);
    have_file_source = 1;
    refresh_sources();
    for (int i = 0; i < st.source_count; i++)
        if (st.sources[i].kind == MC_SRC_FILE) {
            st.source_sel = i;
            check_source(i);
            file_source = st.sources[i];
            mc_select_source(&st, i);
        }
}

/* ---- destinations ---- */

static char base_path[1024], self_dir[1024];

static void list_destinations(void)
{
    char keep[512] = "";
    if (st.dest_count && st.dest_sel < st.dest_count) snprintf(keep, sizeof keep, "%s", st.dests[st.dest_sel].path);
    st.dest_count = mc_usb_list(st.dests, MC_MAX_DESTS - 1);
    const mc_source *src = st.source_sel >= 0 && st.source_sel < st.source_count ? &st.sources[st.source_sel] : NULL;
    for (int i = 0; i < st.dest_count; i++) {
        mc_dest *d = &st.dests[i];
        d->holds_source = (src && src->kind == MC_SRC_FILE && mc_usb_holds(d, src->path)) ||
                          mc_usb_holds(d, base_path) || (self_dir[0] && mc_usb_holds(d, self_dir));
    }
    mc_dest *d = &st.dests[st.dest_count++];
    memset(d, 0, sizeof *d);
    snprintf(d->name, sizeof d->name, "ISO image file \"EncoreOS Install.iso\"");
    mc_fs_join(d->path, sizeof d->path, mc_fs_home(), "EncoreOS Install.iso");
    d->is_device = 0;
    uint64_t free_bytes = mc_fs_free_space(d->path);
    if (free_bytes != UINT64_MAX) {
        /* an existing file of ours will be replaced: its space counts */
        FILE *old = mc_fopen(d->path, "rb");
        if (old) { free_bytes += mc_stdio_size(old); fclose(old); }
        d->size = free_bytes ? free_bytes : 1;
    }
    st.dest_sel = 0;
    for (int i = 0; i < st.dest_count; i++)
        if (!strcmp(st.dests[i].path, keep)) st.dest_sel = i;
}

static void find_base(const char *arg)
{
    const char *env = getenv("ENCOREOS_BASE");
    char *dir = SDL_GetBasePath();
    snprintf(self_dir, sizeof self_dir, "%s", dir ? dir : "");
    SDL_free(dir);
    if (arg) snprintf(base_path, sizeof base_path, "%s", arg);
    else if (env) snprintf(base_path, sizeof base_path, "%s", env);
    else snprintf(base_path, sizeof base_path, "%sencoreos-base.img", self_dir);
    FILE *f = mc_fopen(base_path, "rb");
    if (f) { st.need_bytes = mc_stdio_size(f); fclose(f); }
}

/* ---- creating: assemble, write and verify (core/media.c) ---- */

static FILE *f_base, *f_dest;
static disc_handle disc;
static void *usb;                 /* the open stick, when writing one */
static mc_job job;
static Uint32 started_ms;

static void close_all(void)
{
    if (f_base) fclose(f_base);
    if (f_dest) fclose(f_dest);
    close_disc(&disc);
    if (usb) mc_usb_close(usb);
    f_base = f_dest = NULL;
    usb = NULL;
}

static void fail(const char *why)
{
    int partial_file = f_dest != NULL;
    st.failed = 1;
    snprintf(st.error, sizeof st.error, "%s", why);
    close_all();
    /* never leave a half-written ISO image behind */
    if (partial_file) mc_fs_remove(st.dests[st.dest_sel].path);
    st.pane = MC_DONE;
}

static void start_create(void)
{
    const mc_dest *d = &st.dests[st.dest_sel];
    char err[200];
    st.failed = 0;
    f_base = mc_fopen(base_path, "rb");
    if (!f_base) { fail("The EncoreOS base image (encoreos-base.img) was not found next to the Media Creator."); return; }
    if (st.source_sel < 0 || open_disc(&st.sources[st.source_sel], &disc, err, sizeof err)) {
        fail(st.source_sel < 0 ? "No Mac OS disc is chosen." : err);
        return;
    }
    const mc_io *dest_io = &mc_stdio_io;
    void *dest = NULL;
    if (d->is_device) {
        if (mc_usb_open(d, &dest_io, &usb, err, sizeof err)) { fail(err); return; }
        dest = usb;
    } else {
        f_dest = mc_fopen(d->path, "w+b");
        if (!f_dest) { fail("The ISO image file could not be created."); return; }
        dest = f_dest;
    }
    if (mc_job_start(&job, &mc_stdio_io, f_base, mc_stdio_size(f_base), disc.h, disc.size, dest, 1)) {
        fail(job.error);
        return;
    }
    job.disc_io = disc.io;
    job.dest_io = dest_io;
    /* a stick keeps a live EncoreOS in its empty space (docs/design/live-session.md) */
    if (d->is_device && d->size) {
        job.live_size = d->size;
        job.live_seed = (uint64_t)SDL_GetPerformanceCounter() ^ ((uint64_t)SDL_GetTicks() << 32) ^ (uint64_t)(uintptr_t)&job;
    }
    st.note[0] = 0;
    st.progress = 0;
    started_ms = SDL_GetTicks();
}

static void step_create(void)
{
    /* sector-aligned: sticks are written unbuffered */
    static uint8_t buf[8 << 20] __attribute__((aligned(4096)));
    if (!f_dest && !usb) return;
    Uint32 until = SDL_GetTicks() + 40;   /* keep the window responsive */
    while (job.phase < MC_JOB_DONE && SDL_GetTicks() < until) mc_job_step(&job, buf, sizeof buf);
    st.progress = mc_job_permille(&job);
    char left[64] = "";
    Uint32 spent = SDL_GetTicks() - started_ms;
    if (st.progress >= 30 && spent > 3000) {
        unsigned secs = (unsigned)((uint64_t)spent * (1000 - st.progress) / st.progress / 1000);
        if (secs < 60) snprintf(left, sizeof left, " Less than a minute left.");
        else snprintf(left, sizeof left, " About %u minute%s left.", (secs + 30) / 60, (secs + 30) / 60 == 1 ? "" : "s");
    }
    snprintf(st.status, sizeof st.status,
             job.phase == MC_JOB_LIVE ? "Preparing the stick's empty space...%s" :
             job.phase == MC_JOB_VERIFYING ? "Checking what was written...%s" : "Writing EncoreOS and \"%.60s\"...%s",
             job.phase == MC_JOB_VERIFYING ? left : st.disc.volume, left);
    if (job.phase == MC_JOB_FAILED) { fail(job.error); return; }
    if (job.phase == MC_JOB_DONE) {
        snprintf(st.note, sizeof st.note, "%s", job.note);
        close_all();
        st.pane = MC_DONE;
    }
}

static void stop_create(void)
{
    if (f_dest || usb) fail("Creating the install media was stopped. The disk or file is incomplete.");
}

/* ---- drawing ---- */

enum { ALERT_NONE, ALERT_ERASE, ALERT_REPLACE };
static int alert;

static void draw_alert(void)
{
    char msg[300];
    pt_rect a = { 50, 120, WIN_W - 100, 140 };
    pt_fill(&canvas, (pt_rect){ a.x + 3, a.y + 3, a.w, a.h }, 0x555555);
    pt_fill(&canvas, a, PT_BODY);
    pt_frame(&canvas, a, PT_BLACK);
    pt_bevel(&canvas, (pt_rect){ a.x + 1, a.y + 1, a.w - 2, a.h - 2 }, 1);
    pt_caution(&canvas, a.x + 16, a.y + 16);
    const char *question, *ok;
    if (alert == ALERT_REPLACE) {
        snprintf(msg, sizeof msg, "\"EncoreOS Install.iso\" already exists in your home folder.");
        question = "Do you want to replace it with new install media?";
        ok = "Replace";
    } else {
        mc_erase_warning(&st, msg, sizeof msg);
        question = "Are you sure you want to erase it and create EncoreOS install media?";
        ok = "Erase";
    }
    int h = pt_paragraph(&canvas, a.x + 64, a.y + 16, a.w - 84, msg, pt_bold, PT_BLACK);
    pt_paragraph(&canvas, a.x + 64, a.y + 22 + h, a.w - 84, question, pt_regular, PT_BLACK);
    rect_alert_ok = (pt_rect){ a.x + a.w - 96, a.y + a.h - 34, 76, PT_BUTTON_H };
    rect_alert_cancel = (pt_rect){ a.x + a.w - 188, a.y + a.h - 34, 76, PT_BUTTON_H };
    pt_button(&canvas, rect_alert_cancel, "Cancel", 0, pressed == B_ALERT_CANCEL, 1);
    pt_button(&canvas, rect_alert_ok, ok, 1, pressed == B_ALERT_OK, 1);
}

static void draw(void)
{
    char body[1024], line[256], detail[96];
    pt_fill(&canvas, frame, PT_DESK);
    content = pt_window(&canvas, frame, "EncoreOS Media Creator", !alert && !chooser_is_open());
    int x = content.x + 20, w = content.w - 40, y = content.y + 14;
    pt_text(&canvas, x, y, mc_title_for(&st), pt_bold, PT_BLACK);
    y += pt_bold->height + 4;
    pt_separator(&canvas, x, y, w);
    y += 12;
    mc_body(&st, body, sizeof body);
    y += pt_paragraph(&canvas, x, y, w, body, pt_regular, PT_BLACK) + 12;

    rect_choose = (pt_rect){ 0, 0, 0, 0 };
    rect_list = (pt_rect){ 0, 0, 0, 0 };
    rect_src = (pt_rect){ 0, 0, 0, 0 };
    if (st.pane == MC_DISC) {
        int rows = st.source_count ? st.source_count : 1;
        if (rows > 4) rows = 4;
        rect_src = (pt_rect){ x, y, w, rows * SRC_ROW + 2 };
        pt_rect in = pt_list_frame(&canvas, rect_src);
        if (!st.source_count)
            pt_list_row_ex(&canvas, in, in.y, SRC_ROW, "No CD drive found. Click Choose to use a disc image.",
                           NULL, PT_ICON_DISC, 0, 1);
        for (int i = 0; i < st.source_count && i < 4; i++) {
            const mc_source *s = &st.sources[i];
            mc_source_line(s, line, sizeof line);
            mc_source_detail(s, detail, sizeof detail);
            int empty = s->kind == MC_SRC_DRIVE && !s->has_disc;
            pt_list_row_ex(&canvas, in, in.y + i * SRC_ROW, SRC_ROW, line,
                           s->kind == MC_SRC_FILE ? "Disc image" : empty ? "CD drive" : detail,
                           empty ? PT_ICON_DRIVE : PT_ICON_DISC, i == st.source_sel, empty);
        }
        const char *problem = mc_disc_problem(&st);
        /* instructions in grey, problems in red */
        if (problem)
            pt_paragraph(&canvas, x, y + rect_src.h + 10, w, problem, pt_regular,
                         st.disc_checked && st.disc.status != MC_DISC_OK ? 0xaa0000 : PT_TEXT_GREY);
        rect_choose = (pt_rect){ content.x + 20, content.y + content.h - 38, 86, PT_BUTTON_H };
        pt_button(&canvas, rect_choose, "Choose...", 0, pressed == B_CHOOSE, 1);
    } else if (st.pane == MC_DEST) {
        int rows = st.dest_count > 5 ? 5 : st.dest_count;
        rect_list = (pt_rect){ x, y, w, (rows < 3 ? 3 : rows) * DEST_ROW + 2 };
        pt_rect in = pt_list_frame(&canvas, rect_list);
        for (int i = 0; i < st.dest_count && i < 5; i++) {
            const mc_dest *d = &st.dests[i];
            char size[32] = "";
            if (d->size) mc_size_text(d->size, size, sizeof size);
            int bad = d->holds_source || (st.need_bytes && d->size && d->size < st.need_bytes);
            if (d->is_device) snprintf(detail, sizeof detail, "%s", bad ? (d->holds_source ? "in use" : "too small") : "");
            else snprintf(detail, sizeof detail, "%s%s", size, size[0] ? " free" : "");
            pt_list_row_ex(&canvas, in, in.y + i * DEST_ROW, DEST_ROW, d->name, detail,
                           d->is_device ? PT_ICON_DRIVE : PT_ICON_DISC, i == st.dest_sel, bad);
        }
        if (st.dest_count == 1)
            pt_text(&canvas, in.x + 8, in.y + DEST_ROW + 4, "No USB stick found. Plug one in to see it here.",
                    pt_regular, PT_DIM);
        const char *problem = mc_dest_problem(&st);
        if (problem) pt_paragraph(&canvas, x, y + rect_list.h + 10, w, problem, pt_regular, 0xaa0000);
    } else if (st.pane == MC_CREATING || (st.pane == MC_DONE && !st.failed)) {
        pt_progress(&canvas, (pt_rect){ x, y, w, 14 }, st.pane == MC_DONE ? 1000 : st.progress);
        if (st.pane == MC_CREATING)
            pt_text_fit(&canvas, x, y + 20, w, st.status, pt_regular, PT_BLACK);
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
    if (chooser_is_open()) chooser_draw(&canvas);
}

/* ---- actions ---- */

static int quit;

static void do_continue(void)
{
    if (!mc_can_continue(&st)) return;
    switch (st.pane) {
    case MC_READY: {
        const mc_dest *d = &st.dests[st.dest_sel];
        if (!alert) {
            if (d->is_device) { alert = ALERT_ERASE; return; }
            if (mc_fs_exists(d->path)) { alert = ALERT_REPLACE; return; }
        }
        alert = ALERT_NONE;
        st.pane = MC_CREATING;
        start_create();
        break;
    }
    case MC_CREATING: stop_create(); break;
    case MC_DONE: quit = 1; break;
    default:
        mc_next(&st);
        if (st.pane == MC_DEST) list_destinations();
    }
}

static button_id hit(int mx, int my)
{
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
    case B_BACK: mc_back(&st); if (st.pane == MC_DISC) refresh_sources(); break;
    case B_CHOOSE: chooser_open(NULL); break;
    case B_CLOSE: if (st.pane != MC_CREATING) quit = 1; break;
    case B_ALERT_OK: do_continue(); break;
    case B_ALERT_CANCEL: alert = ALERT_NONE; break;
    default: break;
    }
}

static SDL_HitTestResult hit_test(SDL_Window *win, const SDL_Point *p, void *data)
{
    (void)win; (void)data;
    if (alert || chooser_is_open()) return SDL_HITTEST_NORMAL;
    if (p->y < PT_TITLE_H && !inside(pt_close_box(frame), p->x, p->y))
        return SDL_HITTEST_DRAGGABLE;
    return SDL_HITTEST_NORMAL;
}

static void key(SDL_Keycode k, Uint16 mod)
{
    int cmd = !!(mod & (KMOD_GUI | KMOD_CTRL));
    if (chooser_is_open()) { chooser_key(k, cmd); return; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
        do_continue();
    } else if (k == SDLK_ESCAPE || (cmd && k == SDLK_PERIOD)) {
        if (alert) alert = ALERT_NONE;
        else if (st.pane == MC_CREATING) stop_create();
    } else if (cmd && k == SDLK_q) {
        if (st.pane != MC_CREATING) quit = 1;
    } else if (cmd && k == SDLK_o && st.pane == MC_DISC) {
        chooser_open(NULL);
    } else if (!alert && st.pane == MC_DISC && st.source_count && (k == SDLK_UP || k == SDLK_DOWN)) {
        int i = st.source_sel + (k == SDLK_UP ? -1 : 1);
        if (i >= 0 && i < st.source_count) mc_select_source(&st, i);
    } else if (!alert && st.pane == MC_DEST && (k == SDLK_UP || k == SDLK_DOWN)) {
        st.dest_sel += k == SDLK_UP ? -1 : 1;
        if (st.dest_sel < 0) st.dest_sel = 0;
        if (st.dest_sel >= st.dest_count) st.dest_sel = st.dest_count - 1;
    }
}

static int shot(const char *out, int pane, const char *disc, const char *extra, const char *arg)
{
    st.pane = (mc_pane)pane;
    refresh_sources();
    while (check_pending()) {}
    if (disc && *disc && strcmp(disc, "-")) choose_file(disc);
    list_destinations();
    if (extra && !strcmp(extra, "--alert")) {
        st.dests[0].is_device = 1;
        snprintf(st.dests[0].name, sizeof st.dests[0].name, "SanDisk Ultra (32 GB)");
        alert = ALERT_ERASE;
    }
    if (extra && !strcmp(extra, "--replace")) alert = ALERT_REPLACE;
    if (extra && !strcmp(extra, "--usb")) {   /* sample sticks, for the docs */
        memmove(&st.dests[2], &st.dests[0], sizeof st.dests[0]);
        st.dests[0] = (mc_dest){ "SanDisk Ultra (32 GB)", "/dev/sdx", 1, 32000000000ULL, 0 };
        st.dests[1] = (mc_dest){ "Generic Flash Disk (1.0 GB)", "/dev/sdy", 1, 1000000000ULL, 0 };
        st.dest_count = 3;
        if (arg) st.dest_sel = atoi(arg);
    }
    if (extra && !strcmp(extra, "--choose")) {
        chooser_open(arg);
        draw();                         /* lay the dialog out, then scroll as asked */
        const char *keys = getenv("MC_SHOT_KEYS");   /* e.g. "dddd" moves down four rows */
        for (; keys && *keys; keys++) {
            if (*keys == 'd') chooser_key(SDLK_DOWN, 0);
            else if (*keys == 'e') chooser_key(SDLK_END, 0);
            else if (*keys == 'l') chooser_mouse(CH_DOWN, 250, 70, 0);   /* the location pop-up */
            else if (*keys == 's') chooser_mouse(CH_DOWN, 60, 70, 0);    /* the Shortcuts pop-up */
            else if (*keys == 'w') chooser_wheel(-2);
            else if (*keys == 'A') { chooser_show_all(1); draw(); }
            else if (*keys == 'u') chooser_mouse(CH_UP, 250, 70, 0);
        }
    }
    if (pane == MC_CREATING) {
        st.progress = 420;
        snprintf(st.status, sizeof st.status, "Writing EncoreOS and \"%s\"... About 3 minutes left.", st.disc.volume);
    }
    draw();
    SDL_Surface *s = SDL_CreateRGBSurfaceFrom(pixels, WIN_W, WIN_H, 32, WIN_W * 4,
                                              0xff0000, 0xff00, 0xff, 0);
    if (!s || SDL_SaveBMP(s, out)) { fprintf(stderr, "%s\n", SDL_GetError()); return 1; }
    SDL_FreeSurface(s);
    return 0;
}

static int make(const char *out, const char *image)
{
    refresh_sources();
    while (check_pending()) {}
    if (image) choose_file(image);
    const char *problem = mc_disc_problem(&st);
    if (problem || !st.disc_checked) {
        fprintf(stderr, "%s\n", problem ? problem : "No Mac OS disc.");
        return 1;
    }
    printf("source: %s (%s), Mac OS %s\n", st.disc.volume, st.sources[st.source_sel].path, st.disc.version);
    st.dest_count = 1;
    st.dest_sel = 0;
    memset(&st.dests[0], 0, sizeof st.dests[0]);
    snprintf(st.dests[0].path, sizeof st.dests[0].path, "%s", out);
    st.pane = MC_CREATING;
    start_create();
    while (st.pane == MC_CREATING) step_create();
    if (st.failed) { fprintf(stderr, "%s\n", st.error); return 1; }
    printf("made and verified %s\n", out);
    return 0;
}

int main(int argc, char **argv)
{
    const char *base_arg = NULL;
    if (argc >= 3 && !strcmp(argv[1], "--base")) { base_arg = argv[2]; argv += 2; argc -= 2; }
    find_base(base_arg);
    if (argc >= 4 && !strcmp(argv[1], "--shot"))
        return shot(argv[2], atoi(argv[3]), argc > 4 ? argv[4] : NULL, argc > 5 ? argv[5] : NULL,
                    argc > 6 ? argv[6] : NULL);
    if (argc >= 3 && !strcmp(argv[1], "--make")) return make(argv[2], argc > 3 ? argv[3] : NULL);
    refresh_sources();
    if (argc > 1) { choose_file(argv[1]); st.pane = MC_DISC; }

    if (SDL_Init(SDL_INIT_VIDEO)) { fprintf(stderr, "%s\n", SDL_GetError()); return 1; }
    SDL_Window *win = SDL_CreateWindow("EncoreOS Media Creator", SDL_WINDOWPOS_CENTERED,
                                       SDL_WINDOWPOS_CENTERED, WIN_W, WIN_H, SDL_WINDOW_BORDERLESS);
    if (!win) { fprintf(stderr, "%s\n", SDL_GetError()); return 1; }
    SDL_SetWindowHitTest(win, hit_test, NULL);
    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, 0);
    SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING,
                                         WIN_W, WIN_H);
    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
    SDL_StartTextInput();
    Uint32 next_poll = 0;
    while (!quit) {
        SDL_Event e;
        int wait = st.pane == MC_CREATING ? 0 : 50;
        while (SDL_WaitEventTimeout(&e, wait)) {
            wait = 0;
            if (e.type == SDL_QUIT) { if (st.pane != MC_CREATING) quit = 1; }
            else if (e.type == SDL_DROPFILE) {
                if ((st.pane == MC_DISC || st.pane == MC_WELCOME) && !chooser_is_open()) {
                    choose_file(e.drop.file);
                    st.pane = MC_DISC;
                }
                SDL_free(e.drop.file);
            } else if (chooser_is_open() && (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) &&
                       e.button.button == SDL_BUTTON_LEFT) {
                chooser_mouse(e.type == SDL_MOUSEBUTTONDOWN ? CH_DOWN : CH_UP, e.button.x, e.button.y,
                              e.button.timestamp);
            } else if (chooser_is_open() && e.type == SDL_MOUSEMOTION) {
                chooser_mouse(CH_MOVE, e.motion.x, e.motion.y, e.motion.timestamp);
            } else if (chooser_is_open() && e.type == SDL_MOUSEWHEEL) {
                chooser_wheel(e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y);
            } else if (chooser_is_open() && e.type == SDL_TEXTINPUT) {
                chooser_text(e.text.text);
            } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
                pressed = hit(e.button.x, e.button.y);
                if (alert) continue;
                if (st.pane == MC_DISC && inside(rect_src, e.button.x, e.button.y)) {
                    int row = (e.button.y - rect_src.y - 1) / SRC_ROW;
                    if (row < st.source_count) mc_select_source(&st, row);
                } else if (st.pane == MC_DEST && inside(rect_list, e.button.x, e.button.y)) {
                    int row = (e.button.y - rect_list.y - 1) / DEST_ROW;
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
        Uint32 now = SDL_GetTicks();
        char picked[1024];
        if (chooser_take(picked, sizeof picked)) choose_file(picked);
        if (chooser_is_open()) chooser_tick(now);
        /* drives and sticks come and go: look again now and then */
        if (now >= next_poll && !alert && !chooser_is_open()) {
            if (st.pane == MC_DISC || st.pane == MC_WELCOME) refresh_sources();
            else if (st.pane == MC_DEST) list_destinations();
            next_poll = now + (st.pane == MC_DEST ? 2000 : 1500);
        }
        if (st.pane == MC_CREATING) step_create();
        draw();
        SDL_UpdateTexture(tex, NULL, pixels, WIN_W * 4);
        SDL_RenderCopy(ren, tex, NULL, NULL);
        SDL_RenderPresent(ren);
        /* read a newly put-in disc after showing "reading...": it can take
           a few seconds while the drive spins up */
        if (st.pane == MC_DISC && !chooser_is_open() && !alert && check_pending()) next_poll = SDL_GetTicks() + 1500;
    }
    SDL_Quit();
    return 0;
}
