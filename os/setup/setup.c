/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Setup: installs EncoreOS on a PC (docs/design/installer.md).
 *
 * Runs full screen on the PC's display before Mac OS starts, drawn in
 * Mac OS 9's Platinum style with the Media Creator's renderer
 * (os/mediacreator/platinum), in the manner of Apple's installers:
 *
 *   Welcome -> Select Destination -> Options -> Summary -> Installing
 *
 * The disk work is done by tools/encoreos/setup.py (probe, plan, apply);
 * this program only shows what it says and passes the person's choices
 * on. Its rules: existing partitions are never changed, disks that may
 * hold a system are never erased, and nothing is written before the
 * person confirms the plan shown in Summary.
 *
 *   encoreos-setup                   run (exit 0 and "install DATA-PARTITION"
 *                                    on stdout when step 1 is done, 3 to try
 *                                    EncoreOS without installing, 4 to shut down)
 *   encoreos-setup --shot OUT.bmp PANE [--probe FILE] [--erase-alert]
 *                                    draw one pane to a file (tests, CI, review)
 *
 * ENCOREOS_SETUP_TOOL: the command for setup.py (default
 * "python3 -m encoreos.setup").
 */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../mediacreator/platinum/platinum.h"

enum { WIN_W = 600, WIN_H = 440 };
enum { P_WELCOME, P_DEST, P_OPTIONS, P_SUMMARY, P_INSTALL, P_DONE, P_FAILED, P_COUNT };
enum { M_FREE, M_REPLACE, M_ERASE, M_COUNT };
static const char *mode_names[M_COUNT] = { "free", "replace", "erase" };

/* ---- what setup.py reported ---- */

typedef struct { long long start, size; char kind[24], what[64]; } part;
typedef struct {
    char path[64], name[96], size_text[24], systems[128];
    long long size, free_a, free_b;
    int removable;
    part parts[32];
    int nparts;
    int has_opt[M_COUNT];
    char opt_text[M_COUNT][200];
    char losing[8][128];
    int nlosing;
    char notes[4][400];
    int nnotes;
} disk;

static disk disks[16];
static int ndisks;
static char probe_error[300];

typedef struct { long long start, size; char role[8]; } newpart;
static newpart newparts[4];
static int nnew;
static char summary[400];
static char plan_file[256] = "/run/encoreos/setup-plan.json";

/* ---- state ---- */

static int pane = P_WELCOME;
static int install_choice = 1;       /* Welcome: 1 install, 0 try */
static int sel_disk = -1, sel_mode = -1;
static int list_top;
static int mac_gb;                   /* 0 = automatic */
static int alert;                    /* 0 none, 1 erase, 2 battery, 3 message */
static char alert_text[400];
static char fail_text[400];
static char result_data[64];
static int popup_open;

/* the install job (setup.py apply), read by a thread */
static SDL_mutex *job_lock;
static int job_pct, job_done, job_failed;
static char job_line[200];

static int inside(pt_rect r, int x, int y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

static const char *tool(void)
{
    const char *t = getenv("ENCOREOS_SETUP_TOOL");
    return t && *t ? t : "python3 -m encoreos.setup";
}

/* split a line at tabs, in place; returns the field count */
static int fields(char *line, char **f, int max)
{
    int n = 0;
    line[strcspn(line, "\r\n")] = 0;
    while (n < max) {
        f[n++] = line;
        char *t = strchr(line, '\t');
        if (!t) break;
        *t = 0;
        line = t + 1;
    }
    return n;
}

static void copy(char *dst, size_t cap, const char *src)
{
    snprintf(dst, cap, "%s", src ? src : "");
}

static void read_probe(FILE *in)
{
    char line[1024], *f[10];
    disk *d = NULL;
    ndisks = 0;
    while (fgets(line, sizeof line, in)) {
        int n = fields(line, f, 10);
        if (!strcmp(f[0], "disk") && n >= 9 && ndisks < 16) {
            d = &disks[ndisks++];
            memset(d, 0, sizeof *d);
            copy(d->path, sizeof d->path, f[1]);
            copy(d->name, sizeof d->name, f[2]);
            copy(d->size_text, sizeof d->size_text, f[3]);
            d->size = atoll(f[4]);
            d->removable = atoi(f[5]);
            copy(d->systems, sizeof d->systems, f[6]);
            d->free_a = atoll(f[7]);
            d->free_b = atoll(f[8]);
        } else if (!d) {
            continue;
        } else if (!strcmp(f[0], "part") && n >= 5 && d->nparts < 32) {
            part *p = &d->parts[d->nparts++];
            p->start = atoll(f[1]);
            p->size = atoll(f[2]);
            copy(p->kind, sizeof p->kind, f[3]);
            copy(p->what, sizeof p->what, f[4]);
        } else if (!strcmp(f[0], "option") && n >= 3) {
            for (int m = 0; m < M_COUNT; m++)
                if (!strcmp(f[1], mode_names[m])) {
                    d->has_opt[m] = 1;
                    copy(d->opt_text[m], sizeof d->opt_text[m], f[2]);
                }
        } else if (!strcmp(f[0], "losing") && n >= 3 && d->nlosing < 8) {
            copy(d->losing[d->nlosing++], sizeof d->losing[0], f[2]);
        } else if (!strcmp(f[0], "note") && n >= 2 && d->nnotes < 4) {
            copy(d->notes[d->nnotes++], sizeof d->notes[0], f[1]);
        }
    }
}

static void probe(void)
{
    char cmd[512];
    snprintf(cmd, sizeof cmd, "%s probe --lines 2>/dev/null", tool());
    FILE *p = popen(cmd, "r");
    probe_error[0] = 0;
    if (!p) { copy(probe_error, sizeof probe_error, "The disks could not be read."); return; }
    read_probe(p);
    if (pclose(p) != 0 && !ndisks)
        copy(probe_error, sizeof probe_error, "The disks could not be read.");
    sel_disk = -1;
    sel_mode = -1;
}

/* setup.py plan: writes the plan file, prints the summary and new parts */
static int make_plan(void)
{
    char cmd[700], line[600], *f[5];
    disk *d = &disks[sel_disk];
    snprintf(cmd, sizeof cmd, "%s plan '%s' %s --out '%s'", tool(), d->path,
             mode_names[sel_mode], plan_file);
    if (mac_gb) snprintf(cmd + strlen(cmd), sizeof cmd - strlen(cmd), " --mac-gb %d", mac_gb);
    strcat(cmd, " 2>&1");
    FILE *p = popen(cmd, "r");
    if (!p) return -1;
    nnew = 0;
    summary[0] = 0;
    fail_text[0] = 0;
    while (fgets(line, sizeof line, p)) {
        int n = fields(line, f, 5);
        if (!strcmp(f[0], "summary") && n >= 2) copy(summary, sizeof summary, f[1]);
        else if (!strcmp(f[0], "new") && n >= 4 && nnew < 4) {
            newparts[nnew].start = atoll(f[1]);
            newparts[nnew].size = atoll(f[2]);
            copy(newparts[nnew].role, sizeof newparts[0].role, f[3]);
            nnew++;
        } else if (!strcmp(f[0], "failed") && n >= 1)
            copy(fail_text, sizeof fail_text, line + 7);
    }
    int rc = pclose(p);
    return rc == 0 && summary[0] ? 0 : -1;
}

static int apply_thread(void *unused)
{
    (void)unused;
    char cmd[600], line[400];
    snprintf(cmd, sizeof cmd, "%s apply '%s' 2>&1", tool(), plan_file);
    FILE *p = popen(cmd, "r");
    if (!p) {
        SDL_LockMutex(job_lock);
        job_failed = 1;
        copy(job_line, sizeof job_line, "EncoreOS Setup could not start installing.");
        SDL_UnlockMutex(job_lock);
        return 0;
    }
    while (fgets(line, sizeof line, p)) {
        line[strcspn(line, "\r\n")] = 0;
        SDL_LockMutex(job_lock);
        if (!strncmp(line, "progress ", 9)) {
            char *sp = strchr(line + 9, ' ');
            job_pct = atoi(line + 9);
            if (sp) copy(job_line, sizeof job_line, sp + 1);
        } else if (!strncmp(line, "done ", 5)) {
            copy(result_data, sizeof result_data, line + 5);
            job_done = 1;
        } else if (!strncmp(line, "failed ", 7)) {
            copy(job_line, sizeof job_line, line + 7);
            job_failed = 1;
        }
        SDL_UnlockMutex(job_lock);
    }
    int rc = pclose(p);
    SDL_LockMutex(job_lock);
    if (!job_done && !job_failed) {
        job_failed = 1;
        if (!job_line[0] || rc) copy(job_line, sizeof job_line, "Installing stopped unexpectedly.");
    }
    SDL_UnlockMutex(job_lock);
    return 0;
}

/* on battery below 30 %: ask for the charger first */
static int battery_low(void)
{
    char path[128], buf[32];
    for (int i = 0; i < 4; i++) {
        snprintf(path, sizeof path, "/sys/class/power_supply/BAT%d/status", i);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        int discharging = fgets(buf, sizeof buf, f) && !strncmp(buf, "Discharging", 11);
        fclose(f);
        snprintf(path, sizeof path, "/sys/class/power_supply/BAT%d/capacity", i);
        f = fopen(path, "r");
        int cap = 100;
        if (f) { if (fgets(buf, sizeof buf, f)) cap = atoi(buf); fclose(f); }
        if (discharging && cap < 30) return 1;
    }
    return 0;
}

/* ---- drawing ---- */

static pt_canvas cv;
static pt_rect win, content;
static pt_rect r_cont, r_back, r_list, r_popup, r_alert_ok, r_alert_cancel;
static pt_rect r_choice[M_COUNT + 2];
static int pressed;      /* 1 continue, 2 back, 3 alert ok, 4 alert cancel */
enum { ROW = 36 };

static const char *titles[P_COUNT] = {
    "Install EncoreOS", "Install EncoreOS", "Install EncoreOS", "Install EncoreOS",
    "Install EncoreOS", "Install EncoreOS", "Install EncoreOS",
};
static const char *headings[P_COUNT] = {
    "Welcome to EncoreOS", "Select Destination", "Options", "Install Software",
    "Installing", "Step 1 is done", "Installation Stopped",
};

static int dest_ready(void)
{
    return sel_disk >= 0 && sel_mode >= 0 && disks[sel_disk].has_opt[sel_mode];
}

static const char *continue_label(void)
{
    switch (pane) {
    case P_WELCOME: return install_choice ? "Continue" : "Try EncoreOS";
    case P_SUMMARY: return sel_mode == M_ERASE ? "Erase and Install" : "Install";
    case P_DONE: return "Continue";
    case P_FAILED: return "Start Over";
    default: return "Continue";
    }
}

static int continue_enabled(void)
{
    if (pane == P_DEST) return dest_ready();
    if (pane == P_INSTALL) return 0;
    return 1;
}

static void draw_heading(void)
{
    pt_text(&cv, content.x + 16, content.y + 12, headings[pane], pt_bold, PT_BLACK);
    pt_separator(&cv, content.x + 16, content.y + 34, content.w - 32);
}

/* a disk drawn as a bar: its partitions in order, sizes to scale (at
 * least 4 pixels each), existing ones grey, EncoreOS's in its colour */
static void disk_bar(int x, int y, int w, const disk *d, const newpart *np, int nn, int erase)
{
    pt_rect bar = { x, y, w, 22 };
    pt_fill(&cv, bar, PT_WHITE);
    pt_frame(&cv, bar, PT_BLACK);
    long long total = d->size > 0 ? d->size : 1;
    #define PX(b) (x + 1 + (int)((long double)(b) * (w - 2) / total))
    if (!erase)
        for (int i = 0; i < d->nparts; i++) {
            const part *p = &d->parts[i];
            if (p->start < 0) continue;
            int a = PX(p->start), b = PX(p->start + p->size);
            if (b - a < 4) b = a + 4;
            pt_rect r = { a, y + 1, b - a, 20 };
            pt_fill(&cv, r, PT_MID);
            pt_frame(&cv, r, PT_SHADOW);
            if (pt_text_width(p->what, pt_regular) < r.w - 6)
                pt_text(&cv, r.x + 3, y + 4, p->what, pt_regular, PT_BLACK);
        }
    for (int i = 0; i < nn; i++) {
        int a = PX(np[i].start), b = PX(np[i].start + np[i].size);
        if (b - a < 4) b = a + 4;
        pt_rect r = { a, y + 1, b - a, 20 };
        pt_fill(&cv, r, strcmp(np[i].role, "data") ? PT_BAR_LIGHT : PT_BAR);
        pt_frame(&cv, r, PT_BLACK);
        if (!strcmp(np[i].role, "data") && pt_text_width("EncoreOS", pt_bold) < r.w - 6)
            pt_text(&cv, r.x + 4, y + 4, "EncoreOS", pt_bold, PT_WHITE);
    }
    #undef PX
}

static void draw_welcome(void)
{
    int x = content.x + 24, y = content.y + 50, w = content.w - 48;
    y += pt_paragraph(&cv, x, y, w,
        "EncoreOS turns this PC into a Mac OS 9 computer. Mac OS 9 is installed from your own "
        "Mac OS disc, and starts every time you turn the computer on.", pt_regular, PT_BLACK) + 18;
    r_choice[0] = (pt_rect){ x, y, w, 20 };
    pt_radio(&cv, x, y, "Install EncoreOS on this computer", install_choice, 1);
    y += 22;
    y += pt_paragraph(&cv, x + 18, y, w - 18,
        "Choose a disk, or the free space beside Windows or Linux. Other systems on this "
        "computer are not changed.", pt_regular, PT_TEXT_GREY) + 14;
    r_choice[1] = (pt_rect){ x, y, w, 20 };
    pt_radio(&cv, x, y, "Try EncoreOS without installing", !install_choice, 1);
    y += 22;
    pt_paragraph(&cv, x + 18, y, w - 18,
        "Mac OS runs from this computer's memory. Nothing on the computer is changed, and "
        "nothing you do is kept after you shut down.", pt_regular, PT_TEXT_GREY);
}

static void draw_dest(void)
{
    int x = content.x + 16, y = content.y + 44, w = content.w - 32;
    pt_text(&cv, x, y, "Select where you want to install EncoreOS.", pt_regular, PT_BLACK);
    y += 20;
    int rows = 4;
    r_list = (pt_rect){ x, y, w, rows * ROW + 2 };
    pt_rect in = pt_list_frame(&cv, r_list);
    if (probe_error[0] || !ndisks)
        pt_text(&cv, in.x + 8, in.y + 8, probe_error[0] ? probe_error : "No disks were found.",
                pt_regular, PT_TEXT_GREY);
    for (int i = list_top; i < ndisks && i < list_top + rows; i++) {
        const disk *d = &disks[i];
        int ry = in.y + (i - list_top) * ROW;
        int any = d->has_opt[0] || d->has_opt[1] || d->has_opt[2];
        if (i == sel_disk) pt_fill(&cv, (pt_rect){ in.x, ry, in.w, ROW }, PT_HILITE);
        pt_icon(&cv, in.x + 6, ry + 4, PT_ICON_DRIVE);
        char line[200];
        snprintf(line, sizeof line, "%s%s", d->name, d->removable ? " (external)" : "");
        pt_text_fit(&cv, in.x + 28, ry + 3, in.w - 120, line, pt_bold, any ? PT_BLACK : PT_DIM);
        pt_text(&cv, in.x + in.w - 8 - pt_text_width(d->size_text, pt_regular), ry + 3,
                d->size_text, pt_regular, any ? PT_BLACK : PT_DIM);
        char what[200];
        if (d->systems[0]) snprintf(what, sizeof what, "Has %s", d->systems);
        else if (d->nparts) snprintf(what, sizeof what, "%d partition%s, no system", d->nparts,
                                     d->nparts == 1 ? "" : "s");
        else snprintf(what, sizeof what, "Empty");
        pt_text_fit(&cv, in.x + 28, ry + 19, in.w - 40, what, pt_regular, PT_TEXT_GREY);
    }
    y += r_list.h + 12;
    for (int m = 0; m < M_COUNT; m++) r_choice[m] = (pt_rect){ 0, 0, 0, 0 };
    if (sel_disk < 0) {
        pt_paragraph(&cv, x, y, w, ndisks ? "Click a disk to see what EncoreOS can do with it." : "",
                     pt_regular, PT_TEXT_GREY);
        return;
    }
    const disk *d = &disks[sel_disk];
    for (int m = 0; m < M_COUNT; m++) {
        if (!d->has_opt[m]) continue;
        r_choice[m] = (pt_rect){ x, y, w, 20 };
        pt_radio(&cv, x, y, d->opt_text[m], sel_mode == m, 1);
        y += 24;
    }
    for (int i = 0; i < d->nnotes && y < content.y + content.h - 60; i++)
        y += pt_paragraph(&cv, x, y, w, d->notes[i], pt_regular, PT_TEXT_GREY) + 6;
}

static const int mac_sizes[] = { 0, 16, 32, 64, 128 };
enum { N_SIZES = 5 };

static long long data_space(void)
{
    if (sel_disk < 0) return 0;
    const disk *d = &disks[sel_disk];
    if (sel_mode == M_FREE) return d->free_b - d->free_a - (1LL << 30);
    if (sel_mode == M_ERASE) return d->size - (1LL << 30) - (4LL << 20);
    return 0;
}

static int size_allowed(int gb)
{
    return gb == 0 || (long long)gb * (1LL << 30) + (4LL << 30) <= data_space();
}

static void size_label(char *buf, size_t cap, int gb)
{
    if (gb) { snprintf(buf, cap, "%d GB", gb); return; }
    long long auto_gb = (data_space() - (4LL << 30)) >> 30;
    if (auto_gb > 128) auto_gb = 128;
    if (auto_gb < 2) auto_gb = 2;
    snprintf(buf, cap, "Automatic (%lld GB)", auto_gb);
}

static void draw_options(void)
{
    int x = content.x + 16, y = content.y + 50, w = content.w - 32;
    char lab[64];
    if (sel_mode == M_REPLACE) {
        pt_paragraph(&cv, x, y, w,
            "The EncoreOS system on this disk will be replaced with this version. Your Mac OS "
            "disk, its files, your settings and your Linux applications stay as they are.",
            pt_regular, PT_BLACK);
        r_popup = (pt_rect){ 0, 0, 0, 0 };
        return;
    }
    y += pt_paragraph(&cv, x, y, w,
        "Mac OS 9 gets a disk of its own, \"Macintosh HD\", inside EncoreOS's space. The rest is "
        "kept for EncoreOS and Linux applications.", pt_regular, PT_BLACK) + 16;
    pt_text(&cv, x, y + 2, "Size of Macintosh HD:", pt_bold, PT_BLACK);
    r_popup = (pt_rect){ x + 160, y, 200, PT_BUTTON_H };
    size_label(lab, sizeof lab, mac_gb);
    pt_popup(&cv, r_popup, lab, PT_ICON_DRIVE, popup_open, 1);
    y += 36;
    pt_paragraph(&cv, x, y, w,
        "Automatic makes Macintosh HD as large as the space allows (128 GB at most, the "
        "largest disks of Mac OS 9's time), keeping 4 GB for EncoreOS.",
        pt_regular, PT_TEXT_GREY);
}

static void draw_popup_menu(void)
{
    pt_menu_item items[N_SIZES];
    char labels[N_SIZES][64];
    for (int i = 0; i < N_SIZES; i++) {
        size_label(labels[i], sizeof labels[i], mac_sizes[i]);
        items[i] = (pt_menu_item){ labels[i], 0, 0, size_allowed(mac_sizes[i]), mac_sizes[i] == mac_gb };
    }
    pt_rect m = pt_menu_rect(r_popup.x, r_popup.y + r_popup.h, r_popup.w, N_SIZES);
    pt_menu(&cv, m, items, N_SIZES, -1);
}

static void draw_summary(void)
{
    const disk *d = &disks[sel_disk];
    int x = content.x + 16, y = content.y + 48, w = content.w - 32;
    y += pt_paragraph(&cv, x, y, w, summary, pt_regular, PT_BLACK) + 16;
    if (sel_mode != M_REPLACE) {
        pt_text(&cv, x, y, "Now:", pt_bold, PT_BLACK);
        disk_bar(x + 70, y - 3, w - 70, d, NULL, 0, 0);
        y += 32;
        pt_text(&cv, x, y, "After:", pt_bold, PT_BLACK);
        disk_bar(x + 70, y - 3, w - 70, d, newparts, nnew, sel_mode == M_ERASE);
        y += 34;
    }
    if (sel_mode == M_ERASE && d->nlosing) {
        pt_text(&cv, x, y, "These will be erased:", pt_bold, PT_BLACK);
        y += 18;
        for (int i = 0; i < d->nlosing && i < 4; i++, y += 16)
            pt_text_fit(&cv, x + 12, y, w - 12, d->losing[i], pt_regular, PT_BLACK);
        y += 6;
    }
    pt_paragraph(&cv, x, y, w,
        "Click Install to begin. Installing has two steps: EncoreOS is copied (about a minute), "
        "then Mac OS is installed from your disc with Apple's own installer (about 10 minutes).",
        pt_regular, PT_TEXT_GREY);
}

static void draw_install(void)
{
    int x = content.x + 16, y = content.y + 56, w = content.w - 32;
    SDL_LockMutex(job_lock);
    int pct = job_pct;
    char line[200];
    copy(line, sizeof line, job_line);
    SDL_UnlockMutex(job_lock);
    pt_text(&cv, x, y, "Step 1 of 2: Copying EncoreOS", pt_bold, PT_BLACK);
    y += 24;
    pt_text_fit(&cv, x, y, w, line[0] ? line : "Starting", pt_regular, PT_BLACK);
    y += 22;
    pt_progress(&cv, (pt_rect){ x, y, w, 14 }, pct * 10);
    y += 34;
    pt_paragraph(&cv, x, y, w,
        "Please don't turn off the computer or remove the EncoreOS stick.", pt_regular, PT_TEXT_GREY);
}

static void draw_done(void)
{
    int x = content.x + 16, y = content.y + 52, w = content.w - 32;
    y += pt_paragraph(&cv, x, y, w,
        "EncoreOS is on the disk. Step 2 of 2: Mac OS is installed next, from your Mac OS disc.",
        pt_regular, PT_BLACK) + 14;
    y += pt_paragraph(&cv, x, y, w,
        "Apple's installer opens and EncoreOS works it for you. The one thing it needs from you "
        "is Apple's software licence: read it and click Agree. Please leave the mouse and keyboard "
        "alone until Mac OS starts by itself (about 10 minutes).", pt_regular, PT_BLACK) + 14;
    pt_paragraph(&cv, x, y, w,
        "When Mac OS has started, EncoreOS is installed. The next time you turn the computer on, "
        "remove the EncoreOS stick first.", pt_regular, PT_TEXT_GREY);
}

static void draw_failed(void)
{
    int x = content.x + 60, y = content.y + 52, w = content.w - 76;
    pt_caution(&cv, content.x + 16, y);
    y += pt_paragraph(&cv, x, y, w, "EncoreOS could not be installed.", pt_bold, PT_BLACK) + 8;
    y += pt_paragraph(&cv, x, y, w, fail_text, pt_regular, PT_BLACK) + 12;
    pt_paragraph(&cv, x, y, w,
        "Your disks were not changed by the step that failed: EncoreOS Setup checks the disk "
        "before writing and puts the partition table back if anything is not as planned. A record "
        "is kept in /run/encoreos.", pt_regular, PT_TEXT_GREY);
}

static void draw_alert(void)
{
    pt_fill(&cv, win, 0x888888);   /* dim behind, as a modal dialog */
    pt_rect a = { win.x + (win.w - 420) / 2, win.y + 90, 420, 190 };
    pt_fill(&cv, a, PT_BODY);
    pt_frame(&cv, a, PT_BLACK);
    pt_bevel(&cv, (pt_rect){ a.x + 1, a.y + 1, a.w - 2, a.h - 2 }, 1);
    pt_caution(&cv, a.x + 16, a.y + 16);
    int x = a.x + 64, y = a.y + 16, w = a.w - 80;
    if (alert == 1) {
        const disk *d = &disks[sel_disk];
        char t[300];
        snprintf(t, sizeof t, "Erase \"%s\"?", d->name);
        y += pt_paragraph(&cv, x, y, w, t, pt_bold, PT_BLACK) + 6;
        y += pt_paragraph(&cv, x, y, w, d->nlosing ?
            "Everything on this disk will be lost, including the items listed in the window. "
            "This cannot be undone." : "Anything on this disk will be lost. This cannot be undone.",
            pt_regular, PT_BLACK);
        r_alert_cancel = (pt_rect){ a.x + a.w - 186, a.y + a.h - 34, 80, PT_BUTTON_H };
        r_alert_ok = (pt_rect){ a.x + a.w - 96, a.y + a.h - 34, 80, PT_BUTTON_H };
        pt_button(&cv, r_alert_ok, "Erase", 0, pressed == 3, 1);
        pt_button(&cv, r_alert_cancel, "Cancel", 1, pressed == 4, 1);
    } else {
        y += pt_paragraph(&cv, x, y, w, alert == 2 ? "Connect the power adapter." : "EncoreOS Setup",
                          pt_bold, PT_BLACK) + 6;
        pt_paragraph(&cv, x, y, w, alert == 2 ?
            "The battery is low. Installing must not be interrupted by the computer turning off. "
            "Connect the power adapter, then click OK." : alert_text, pt_regular, PT_BLACK);
        r_alert_cancel = (pt_rect){ 0, 0, 0, 0 };
        r_alert_ok = (pt_rect){ a.x + a.w - 96, a.y + a.h - 34, 80, PT_BUTTON_H };
        pt_button(&cv, r_alert_ok, "OK", 1, pressed == 3, 1);
    }
}

static void draw(void)
{
    pt_fill(&cv, (pt_rect){ 0, 0, cv.w, cv.h }, PT_DESK);
    win = (pt_rect){ (cv.w - WIN_W) / 2, (cv.h - WIN_H) / 2, WIN_W, WIN_H };
    if (win.x < 0) win.x = 0;
    if (win.y < 0) win.y = 0;
    content = pt_window(&cv, win, titles[pane], 1);
    draw_heading();
    switch (pane) {
    case P_WELCOME: draw_welcome(); break;
    case P_DEST: draw_dest(); break;
    case P_OPTIONS: draw_options(); break;
    case P_SUMMARY: draw_summary(); break;
    case P_INSTALL: draw_install(); break;
    case P_DONE: draw_done(); break;
    case P_FAILED: draw_failed(); break;
    }
    int by = content.y + content.h - PT_BUTTON_H - 14;
    r_cont = (pt_rect){ content.x + content.w - 16 - 130, by, 130, PT_BUTTON_H };
    r_back = (pt_rect){ content.x + content.w - 16 - 130 - 12 - 90, by, 90, PT_BUTTON_H };
    if (pane != P_INSTALL) {
        pt_button(&cv, r_cont, continue_label(), 1, pressed == 1, continue_enabled());
        if (pane == P_DEST || pane == P_OPTIONS || pane == P_SUMMARY)
            pt_button(&cv, r_back, "Go Back", 0, pressed == 2, 1);
        else if (pane == P_WELCOME)
            pt_button(&cv, r_back, "Shut Down", 0, pressed == 2, 1);
        else
            r_back = (pt_rect){ 0, 0, 0, 0 };
    }
    if (pane == P_OPTIONS && popup_open) draw_popup_menu();
    if (alert) draw_alert();
}

/* ---- actions ---- */

static int quit_code = -1;

static void start_install(void)
{
    job_pct = 0;
    job_done = job_failed = 0;
    job_line[0] = 0;
    pane = P_INSTALL;
    SDL_Thread *t = SDL_CreateThread(apply_thread, "apply", NULL);
    if (t) SDL_DetachThread(t);
    else { copy(fail_text, sizeof fail_text, "EncoreOS Setup could not start installing."); pane = P_FAILED; }
}

static void go_continue(void)
{
    switch (pane) {
    case P_WELCOME:
        if (!install_choice) { quit_code = 3; return; }
        probe();
        pane = P_DEST;
        break;
    case P_DEST:
        if (!dest_ready()) return;
        mac_gb = 0;
        pane = P_OPTIONS;
        break;
    case P_OPTIONS:
        if (make_plan()) {
            copy(fail_text, sizeof fail_text, fail_text[0] ? fail_text :
                 "The plan for this disk could not be made.");
            pane = P_FAILED;
            return;
        }
        pane = P_SUMMARY;
        break;
    case P_SUMMARY:
        if (battery_low()) { alert = 2; return; }
        if (sel_mode == M_ERASE) { alert = 1; return; }
        start_install();
        break;
    case P_DONE:
        printf("install %s\n", result_data);
        fflush(stdout);
        quit_code = 0;
        break;
    case P_FAILED:
        probe();
        pane = P_DEST;
        break;
    }
}

static void go_back(void)
{
    if (pane == P_WELCOME) { quit_code = 4; return; }
    if (pane == P_DEST) pane = P_WELCOME;
    else if (pane == P_OPTIONS) pane = P_DEST;
    else if (pane == P_SUMMARY) pane = P_OPTIONS;
}

static void alert_ok(void)
{
    int which = alert;
    alert = 0;
    if (which == 1) start_install();
}

static void click(int x, int y, int down)
{
    if (alert) {
        if (down) {
            pressed = inside(r_alert_ok, x, y) ? 3 : inside(r_alert_cancel, x, y) ? 4 : 0;
            return;
        }
        int was = pressed;
        pressed = 0;
        if (was == 3 && inside(r_alert_ok, x, y)) alert_ok();
        else if (was == 4 && inside(r_alert_cancel, x, y)) alert = 0;
        return;
    }
    if (pane == P_OPTIONS && popup_open) {
        if (down) return;
        pt_rect m = pt_menu_rect(r_popup.x, r_popup.y + r_popup.h, r_popup.w, N_SIZES);
        int i = pt_menu_hit(m, N_SIZES, x, y);
        if (i >= 0 && size_allowed(mac_sizes[i])) mac_gb = mac_sizes[i];
        if (i >= 0 || !inside(r_popup, x, y)) popup_open = 0;
        return;
    }
    if (down) {
        pressed = inside(r_cont, x, y) && continue_enabled() && pane != P_INSTALL ? 1 :
                  inside(r_back, x, y) ? 2 : 0;
        if (pressed) return;
        if (pane == P_WELCOME) {
            if (inside(r_choice[0], x, y)) install_choice = 1;
            if (inside(r_choice[1], x, y)) install_choice = 0;
        } else if (pane == P_DEST) {
            if (inside(r_list, x, y)) {
                int i = list_top + (y - r_list.y - 1) / ROW;
                if (i < ndisks && i != sel_disk) {
                    sel_disk = i;
                    sel_mode = -1;
                    /* one possibility: choose it; two or more: the person chooses */
                    int count = 0, only = -1;
                    for (int m = 0; m < M_COUNT; m++) if (disks[i].has_opt[m]) { count++; only = m; }
                    if (count == 1 && only != M_ERASE) sel_mode = only;
                }
            }
            for (int m = 0; m < M_COUNT; m++)
                if (inside(r_choice[m], x, y)) sel_mode = m;
        } else if (pane == P_OPTIONS && inside(r_popup, x, y)) {
            popup_open = 1;
        }
        return;
    }
    int was = pressed;
    pressed = 0;
    if (was == 1 && inside(r_cont, x, y)) go_continue();
    else if (was == 2 && inside(r_back, x, y)) go_back();
}

static void key(SDL_Keycode k)
{
    if (alert) {
        if (k == SDLK_RETURN || k == SDLK_KP_ENTER) { if (alert == 1) alert = 0; else alert_ok(); }
        else if (k == SDLK_ESCAPE) alert = 0;
        return;
    }
    if (popup_open) { if (k == SDLK_ESCAPE || k == SDLK_RETURN) popup_open = 0; return; }
    if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && continue_enabled() && pane != P_INSTALL)
        go_continue();
    else if (k == SDLK_ESCAPE && pane != P_INSTALL && pane != P_WELCOME)
        go_back();
    else if (pane == P_WELCOME && (k == SDLK_UP || k == SDLK_DOWN))
        install_choice = !install_choice;
    else if (pane == P_DEST && (k == SDLK_UP || k == SDLK_DOWN) && ndisks) {
        int i = sel_disk < 0 ? 0 : sel_disk + (k == SDLK_DOWN ? 1 : -1);
        if (i >= 0 && i < ndisks) {
            sel_disk = i;
            sel_mode = -1;
            if (i < list_top) list_top = i;
            if (i >= list_top + 4) list_top = i - 3;
        }
    }
}

static void poll_job(void)
{
    if (pane != P_INSTALL) return;
    SDL_LockMutex(job_lock);
    int done = job_done, failed = job_failed;
    if (failed) copy(fail_text, sizeof fail_text, job_line);
    SDL_UnlockMutex(job_lock);
    if (done) pane = P_DONE;
    else if (failed) pane = P_FAILED;
}

/* ---- screenshots for tests and review ---- */

static int shot(const char *out, int p, const char *probe_file, int erase_alert)
{
    static uint32_t px[1024 * 768];
    cv = (pt_canvas){ px, 1024, 768, 1024 };
    if (probe_file) {
        FILE *f = fopen(probe_file, "r");
        if (!f) return 1;
        read_probe(f);
        fclose(f);
    }
    pane = p;
    for (int i = 0; i < ndisks && sel_disk < 0; i++)
        if (disks[i].has_opt[M_FREE]) { sel_disk = i; sel_mode = M_FREE; }
    for (int i = 0; i < ndisks && sel_disk < 0; i++)
        if (disks[i].has_opt[M_ERASE]) { sel_disk = i; sel_mode = M_ERASE; }
    if (erase_alert) {
        for (int i = 0; i < ndisks; i++)
            if (disks[i].has_opt[M_ERASE]) { sel_disk = i; sel_mode = M_ERASE; }
        alert = 1;
    }
    if (p == P_SUMMARY && sel_disk >= 0) {
        const disk *d = &disks[sel_disk];
        if (sel_mode == M_FREE) {
            snprintf(summary, sizeof summary, "EncoreOS will use the free space on %s. %s and its files "
                     "are not changed.", d->name, d->systems[0] ? d->systems : "Everything");
            newparts[0] = (newpart){ d->free_a, 1LL << 30, "boot" };
            newparts[1] = (newpart){ d->free_a + (1LL << 30), d->free_b - d->free_a - (1LL << 30), "data" };
            nnew = 2;
        } else {
            snprintf(summary, sizeof summary, "%s will be erased and EncoreOS installed on it.", d->name);
            newparts[0] = (newpart){ 1 << 20, 1 << 20, "bios" };
            newparts[1] = (newpart){ 2 << 20, 1LL << 30, "boot" };
            newparts[2] = (newpart){ (2 << 20) + (1LL << 30), d->size - (1LL << 30) - (3 << 20), "data" };
            nnew = 3;
        }
    }
    if (p == P_INSTALL) { job_pct = 46; copy(job_line, sizeof job_line, "Copying EncoreOS"); }
    if (p == P_FAILED)
        copy(fail_text, sizeof fail_text, "The disk changed since it was chosen; nothing was written. "
             "Choose the destination again.");
    draw();
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(px, cv.w, cv.h, 32, cv.pitch * 4,
                                                        SDL_PIXELFORMAT_RGB888);
    int rc = s ? SDL_SaveBMP(s, out) : -1;
    if (s) SDL_FreeSurface(s);
    return rc ? 1 : 0;
}

int main(int argc, char **argv)
{
    job_lock = SDL_CreateMutex();
    if (argc >= 4 && !strcmp(argv[1], "--shot")) {
        const char *probe_file = NULL;
        int ea = 0;
        for (int i = 4; i < argc; i++) {
            if (!strcmp(argv[i], "--probe") && i + 1 < argc) probe_file = argv[++i];
            else if (!strcmp(argv[i], "--erase-alert")) ea = 1;
        }
        return shot(argv[2], atoi(argv[3]), probe_file, ea);
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER)) {
        fprintf(stderr, "encoreos-setup: %s\n", SDL_GetError());
        return 2;
    }
    SDL_DisplayMode dm;
    int sw = 1024, sh = 768;
    if (!SDL_GetDesktopDisplayMode(0, &dm)) { sw = dm.w; sh = dm.h; }
    /* large screens: draw at half or a third and let SDL scale it up, so
     * the window is the size a Mac OS 9 window looks on such a screen */
    int scale = sh >= 2000 ? 3 : sh >= 1300 ? 2 : 1;
    int cw = sw / scale, ch = sh / scale;
    if (cw < WIN_W || ch < WIN_H) { cw = sw; ch = sh; scale = 1; }
    SDL_Window *w = SDL_CreateWindow("EncoreOS Setup", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
                                     sw, sh, SDL_WINDOW_FULLSCREEN_DESKTOP);
    SDL_Renderer *r = w ? SDL_CreateRenderer(w, -1, 0) : NULL;
    if (!r) { fprintf(stderr, "encoreos-setup: %s\n", SDL_GetError()); return 2; }
    SDL_RenderSetLogicalSize(r, cw, ch);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_Texture *tex = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, cw, ch);
    uint32_t *px = calloc((size_t)cw * ch, 4);
    if (!tex || !px) return 2;
    cv = (pt_canvas){ px, cw, ch, cw };
    SDL_ShowCursor(SDL_ENABLE);
    while (quit_code < 0) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) quit_code = pane == P_INSTALL ? -1 : 4;
            else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
                click(e.button.x, e.button.y, 1);
            else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
                click(e.button.x, e.button.y, 0);
            else if (e.type == SDL_KEYDOWN) key(e.key.keysym.sym);
            else if (e.type == SDL_MOUSEWHEEL && pane == P_DEST) {
                list_top -= e.wheel.y;
                if (list_top > ndisks - 4) list_top = ndisks - 4;
                if (list_top < 0) list_top = 0;
            }
        }
        poll_job();
        draw();
        SDL_UpdateTexture(tex, NULL, px, cw * 4);
        SDL_RenderClear(r);
        SDL_RenderCopy(r, tex, NULL, NULL);
        SDL_RenderPresent(r);
        SDL_Delay(30);
    }
    SDL_Quit();
    return quit_code;
}
