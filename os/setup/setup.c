/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * EncoreOS Setup: installs EncoreOS on a PC (docs/design/installer.md).
 *
 * Runs full screen on the PC's display before Mac OS starts, drawn in
 * Mac OS 9's Platinum style with the Media Creator's renderer
 * (os/mediacreator/platinum), in the manner of Apple's installers:
 *
 *   Welcome -> Select Destination [-> Advanced] -> Install Software
 *           -> Installing (step 1 of 2) -> Installing Mac OS (step 2 of 2)
 *
 * The disk work is done by tools/encoreos/setup.py (probe, plan, apply);
 * this program only shows what it says and passes the person's choices
 * on. Its rules: existing partitions are never changed, disks that may
 * hold a system are never erased, and nothing is written before the
 * person confirms the plan shown in Install Software. Advanced (owner
 * request) lets the person delete partitions and place EncoreOS by hand,
 * after a warning, and asks again before a system is deleted.
 *
 *   encoreos-setup                   run (exit 0 and "install DATA-PARTITION"
 *                                    on stdout when step 1 is done, 3 to try
 *                                    EncoreOS without installing, 4 to shut down)
 *   encoreos-setup --carry LIVE-DIR  as above; after step 1 the live system's
 *                                    Mac OS disk (LIVE-DIR/macos.img) is copied
 *                                    onto the new partition (setup.py carry), so
 *                                    Apple's installer does not run again
 *   encoreos-setup --apply PLAN [--carry LIVE-DIR]
 *                                    only the progress: a plan the person already
 *                                    confirmed in Mac OS (Install EncoreOS, over
 *                                    the Bridge); exit 0 with "install DATA", or
 *                                    5 when it failed (the live system goes on)
 *   encoreos-setup --shot OUT.bmp PANE [--probe FILE] [--alert N] [--carried] [--apply-only]
 *                                    draw one pane to a file (tests, CI, review)
 *
 * Keyboard: Return = the default button, Esc = Go Back / Cancel, Tab moves
 * between the disk list and the choices, arrows move, Space chooses.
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
enum { P_WELCOME, P_DEST, P_ADVANCED, P_SUMMARY, P_INSTALL, P_STEP2, P_FAILED, P_COUNT };
enum { M_FREE, M_REPLACE, M_ERASE, M_ADVANCED, M_COUNT };
static const char *mode_names[M_COUNT] = { "free", "replace", "erase", "advanced" };
enum { A_NONE, A_ERASE, A_BATTERY, A_ADV_WARN, A_DELETE_SYS, A_OPTIONS, A_SECUREBOOT };

/* ---- what setup.py reported ---- */

typedef struct {
    long long start, size;
    char kind[24], what[64], fstype[16];
    int number, mounted;
} part;
typedef struct { long long a, b; } region;
typedef struct {
    char path[64], name[96], size_text[24], systems[128], contents[160], serial[64], transport[16];
    int boot_media;
    long long size, free_a, free_b;
    int removable;
    part parts[32];
    int nparts;
    region regions[16];
    int nregions;
    int has_opt[M_COUNT];
    char opt_text[M_COUNT][200];
    char losing[8][128];
    int nlosing;
    char notes[4][400];
    int nnotes;
    char adv_note[200];
} disk;

static disk disks[16];
static int ndisks;
static char probe_error[300];
static int secure_boot_on;
static char global_note[300];
static char plan_identity[200];

typedef struct { long long start, size; char role[8]; } newpart;
static newpart newparts[4];
static int nnew;
static char summary[600];
static char deleting[8][128];   /* the plan lists at most 8; more are refused below */
static int ndeleting;
static char deleting_systems[200];
static char plan_file[256] = "/run/encoreos/setup-plan.json";

/* ---- state ---- */

static int pane = P_WELCOME;
static int install_choice = 1;       /* Welcome: 1 install, 0 try */
static int sel_disk = -1, sel_mode = -1;
static int focus_choices;            /* Select Destination: Tab focus on the choices */
static int list_top;
static int mac_gb, opt_mac_gb;       /* 0 = automatic */
static int alert;
static char fail_text[400], fail_stage[16], done_note[400];
static char result_data[64];
static int popup_open;
/* Advanced */
typedef struct { int is_part, idx, ndel; long long start, size; } adv_row;
static adv_row adv_rows[48];
static int nadv, adv_sel, adv_top;
static int adv_delete[129];          /* by partition number */
static int adv_target = -1;          /* row index (rebuilt with the rows) */
static long long adv_target_at = -1; /* where EncoreOS goes: a byte offset */
static int adv_size_gb;              /* 0 = all of it */

/* the install job (setup.py apply), read by a thread */
static SDL_mutex *job_lock;
static int job_pct, job_done, job_failed;
static char job_line[200], job_stage[16], job_note[400];
/* the live system to carry onto the PC (--carry), the plan given (--apply) */
static const char *carry_src;
static int apply_only, job_carried, carried;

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

static void human(char *buf, size_t cap, long long n)
{
    if (n >= 1000LL << 30) snprintf(buf, cap, "%.1f TB", n / (double)(1LL << 40));
    else if (n >= 1LL << 30) snprintf(buf, cap, "%lld GB", (n + (1LL << 29)) >> 30);
    else snprintf(buf, cap, "%lld MB", n >> 20 ? n >> 20 : 1);
}

static void read_probe(FILE *in)
{
    char line[1024], *f[14];
    disk *d = NULL;
    ndisks = 0;
    secure_boot_on = 0;
    global_note[0] = 0;
    while (fgets(line, sizeof line, in)) {
        int n = fields(line, f, 14);
        if (!strcmp(f[0], "secureboot")) { secure_boot_on = 1; continue; }
        if (!strcmp(f[0], "global") && n >= 2) { copy(global_note, sizeof global_note, f[1]); continue; }
        if (!strcmp(f[0], "disk") && n >= 13 && !strcmp(f[12], "1")) { d = NULL; continue; }  /* the stick */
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
            if (n >= 10) copy(d->contents, sizeof d->contents, f[9]);
            if (n >= 11) copy(d->serial, sizeof d->serial, f[10]);
            if (n >= 12) copy(d->transport, sizeof d->transport, f[11]);
        } else if (!d) {
            continue;
        } else if (!strcmp(f[0], "part") && n >= 5 && d->nparts < 32) {
            part *p = &d->parts[d->nparts++];
            memset(p, 0, sizeof *p);
            p->start = atoll(f[1]);
            p->size = atoll(f[2]);
            copy(p->kind, sizeof p->kind, f[3]);
            copy(p->what, sizeof p->what, f[4]);
            if (n >= 8) {
                p->number = atoi(f[5]);
                copy(p->fstype, sizeof p->fstype, f[6]);
                p->mounted = atoi(f[7]);
            }
        } else if (!strcmp(f[0], "free") && n >= 3 && d->nregions < 16) {
            d->regions[d->nregions].a = atoll(f[1]);
            d->regions[d->nregions].b = atoll(f[2]);
            d->nregions++;
        } else if (!strcmp(f[0], "advanced") && n >= 2) {
            d->has_opt[M_ADVANCED] = atoi(f[1]);
            if (n >= 3) copy(d->adv_note, sizeof d->adv_note, f[2]);
        } else if (!strcmp(f[0], "option") && n >= 3) {
            for (int m = 0; m < M_ADVANCED; m++)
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
    list_top = 0;
}

/* setup.py plan: writes the plan file, prints the summary and new parts */
static int make_plan(void)
{
    char cmd[1200], line[600], *f[5];
    disk *d = &disks[sel_disk];
    snprintf(cmd, sizeof cmd, "%s plan '%s' %s --out '%s' --size %lld", tool(), d->path,
             mode_names[sel_mode], plan_file, d->size);
    if (d->serial[0] && !strchr(d->serial, '\'')) snprintf(cmd + strlen(cmd), sizeof cmd - strlen(cmd), " --serial '%s'", d->serial);
    if (mac_gb) snprintf(cmd + strlen(cmd), sizeof cmd - strlen(cmd), " --mac-gb %d", mac_gb);
    if (sel_mode == M_ADVANCED) {
        char del[400] = "";
        for (int n = 1; n < 129; n++)
            if (adv_delete[n]) snprintf(del + strlen(del), sizeof del - strlen(del), "%s%d", del[0] ? "," : "", n);
        if (del[0]) snprintf(cmd + strlen(cmd), sizeof cmd - strlen(cmd), " --delete %s", del);
        const adv_row *t = &adv_rows[adv_target];
        snprintf(cmd + strlen(cmd), sizeof cmd - strlen(cmd), " --target free:%lld:%lld",
                 t->start, t->start + t->size);
        if (adv_size_gb) snprintf(cmd + strlen(cmd), sizeof cmd - strlen(cmd), " --size-gb %d", adv_size_gb);
    }
    strcat(cmd, " 2>&1");
    FILE *p = popen(cmd, "r");
    if (!p) return -1;
    nnew = ndeleting = 0;
    summary[0] = deleting_systems[0] = fail_text[0] = 0;
    while (fgets(line, sizeof line, p)) {
        int n = fields(line, f, 5);
        if (!strcmp(f[0], "summary") && n >= 2) copy(summary, sizeof summary, f[1]);
        else if (!strcmp(f[0], "new") && n >= 4 && nnew < 4) {
            newparts[nnew].start = atoll(f[1]);
            newparts[nnew].size = atoll(f[2]);
            copy(newparts[nnew].role, sizeof newparts[0].role, f[3]);
            nnew++;
        } else if (!strcmp(f[0], "deleting") && n >= 2 && ndeleting < 8)
            copy(deleting[ndeleting++], sizeof deleting[0], f[1]);
        else if (!strcmp(f[0], "deleting-system") && n >= 2) {
            if (deleting_systems[0]) strncat(deleting_systems, " and ", sizeof deleting_systems - strlen(deleting_systems) - 1);
            strncat(deleting_systems, f[1], sizeof deleting_systems - strlen(deleting_systems) - 1);
        } else if (!strncmp(f[0], "failed ", 7))
            copy(fail_text, sizeof fail_text, f[0] + 7);
    }
    int rc = pclose(p);
    return rc == 0 && summary[0] ? 0 : -1;
}

/* setup.py carry after apply: progress continues from 40 % to 100 %; a
 * failure here is not a failed installation (EncoreOS is on the disk), so
 * it becomes the note on the last pane and Mac OS comes from the disc */
static void carry_job(void)
{
    char cmd[700], line[600], fail[400] = "";
    snprintf(cmd, sizeof cmd, "%s carry '%s' '%s' 2>&1", tool(), carry_src, result_data);
    FILE *p = popen(cmd, "r");
    if (!p) return;
    while (fgets(line, sizeof line, p)) {
        line[strcspn(line, "\r\n")] = 0;
        SDL_LockMutex(job_lock);
        if (!strncmp(line, "progress ", 9)) {
            char *sp = strchr(line + 9, ' ');
            job_pct = 40 + atoi(line + 9) * 60 / 100;
            if (sp) copy(job_line, sizeof job_line, sp + 1);
        } else if (!strncmp(line, "carried ", 8)) {
            job_carried = line[8] == '1';
        } else if (!strncmp(line, "failed ", 7)) {
            copy(fail, sizeof fail, line + 7);
        }
        SDL_UnlockMutex(job_lock);
    }
    pclose(p);
    if (fail[0]) {
        SDL_LockMutex(job_lock);
        copy(job_note, sizeof job_note, fail);
        SDL_UnlockMutex(job_lock);
    }
}

static int apply_thread(void *unused)
{
    (void)unused;
    char cmd[600], line[600];
    int done = 0;
    snprintf(cmd, sizeof cmd, "%s apply '%s' 2>&1", tool(), plan_file);
    FILE *p = popen(cmd, "r");
    if (!p) {
        SDL_LockMutex(job_lock);
        job_failed = 1;
        copy(job_line, sizeof job_line, "EncoreOS Setup could not start installing.");
        copy(job_stage, sizeof job_stage, "nothing");
        SDL_UnlockMutex(job_lock);
        return 0;
    }
    while (fgets(line, sizeof line, p)) {
        line[strcspn(line, "\r\n")] = 0;
        SDL_LockMutex(job_lock);
        if (!strncmp(line, "progress ", 9)) {
            char *sp = strchr(line + 9, ' ');
            job_pct = atoi(line + 9);
            if (carry_src) job_pct = job_pct * 40 / 100;
            if (sp) copy(job_line, sizeof job_line, sp + 1);
        } else if (!strncmp(line, "done ", 5)) {
            copy(result_data, sizeof result_data, line + 5);
            done = 1;
        } else if (!strncmp(line, "stage ", 6)) {
            copy(job_stage, sizeof job_stage, line + 6);
        } else if (!strncmp(line, "note\t", 5)) {
            copy(job_note, sizeof job_note, line + 5);
        } else if (!strncmp(line, "failed ", 7)) {
            copy(job_line, sizeof job_line, line + 7);
            job_failed = 1;
        }
        SDL_UnlockMutex(job_lock);
    }
    int rc = pclose(p);
    if (done && carry_src && !job_failed) carry_job();
    SDL_LockMutex(job_lock);
    if (done && !job_failed) job_done = 1;
    if (!job_done && !job_failed) {
        job_failed = 1;
        copy(job_stage, sizeof job_stage, "partial");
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

/* ---- choosing ---- */

static int dest_ready(void)
{
    return sel_disk >= 0 && sel_mode >= 0 && sel_mode != M_ADVANCED && disks[sel_disk].has_opt[sel_mode];
}

static int count_choices(const disk *d)
{
    int c = 0;
    for (int m = 0; m < M_ADVANCED; m++) c += d->has_opt[m];
    return c;
}

static void select_disk(int i)
{
    if (i < 0 || i >= ndisks || i == sel_disk) return;
    sel_disk = i;
    sel_mode = -1;
    /* one possibility, and it erases nothing: choose it for the person */
    const disk *d = &disks[i];
    if (count_choices(d) == 1)
        for (int m = 0; m < M_ADVANCED; m++)
            if (d->has_opt[m] && m != M_ERASE) sel_mode = m;
    if (i < list_top) list_top = i;
    if (i >= list_top + 4) list_top = i - 3;
}

static void move_choice(int dir)
{
    if (sel_disk < 0) return;
    const disk *d = &disks[sel_disk];
    int m = sel_mode;
    for (int k = 0; k < M_ADVANCED; k++) {
        m = m < 0 ? (dir > 0 ? 0 : M_ADVANCED - 1) : (m + dir + M_ADVANCED) % M_ADVANCED;
        if (d->has_opt[m]) { sel_mode = m; return; }
    }
}

/* The rows of Advanced: each partition kept, and each run of free space
   and partitions marked Delete joined into one "Free space" row, so that
   deleting a partition next to free space makes one larger space. */
static void layout_adv_rows(void)
{
    const disk *d = &disks[sel_disk];
    typedef struct { long long a, b; int part, del; } item;
    item it[64];
    int n = 0;
    for (int i = 0; i < d->nparts && n < 64; i++)
        if (d->parts[i].start >= 0) {
            const part *p = &d->parts[i];
            int del = p->number > 0 && p->number < 129 && adv_delete[p->number];
            it[n++] = (item){ p->start, p->start + p->size, i, del };
        }
    for (int i = 0; i < d->nregions && n < 64; i++)
        it[n++] = (item){ d->regions[i].a, d->regions[i].b, -1, 1 };
    /* in disk order */
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && it[j].a < it[j - 1].a; j--) { item t = it[j]; it[j] = it[j - 1]; it[j - 1] = t; }
    nadv = 0;
    for (int i = 0; i < n && nadv < 48; i++) {
        if (it[i].part >= 0 && !it[i].del) {
            adv_rows[nadv++] = (adv_row){ 1, it[i].part, 0, it[i].a, it[i].b - it[i].a };
            continue;
        }
        /* a run of free space and deleted partitions (gaps under 16 MB,
           left by alignment, count as part of it) */
        long long a = it[i].a, b = it[i].b;
        int ndel = it[i].part >= 0;
        while (i + 1 < n && (it[i + 1].part < 0 || it[i + 1].del) && it[i + 1].a - b < (16LL << 20)) {
            i++;
            if (it[i].b > b) b = it[i].b;
            ndel += it[i].part >= 0;
        }
        adv_rows[nadv++] = (adv_row){ 0, -1, ndel, a, b - a };
    }
    adv_target = -1;
    for (int i = 0; i < nadv; i++)
        if (!adv_rows[i].is_part && adv_target_at >= adv_rows[i].start &&
            adv_target_at < adv_rows[i].start + adv_rows[i].size)
            adv_target = i;
    if (adv_target < 0) adv_target_at = -1;
    if (adv_sel >= nadv) adv_sel = nadv - 1;
}

static void build_adv_rows(void)
{
    memset(adv_delete, 0, sizeof adv_delete);
    adv_target_at = -1;
    adv_sel = 0;
    adv_top = 0;
    adv_size_gb = 0;
    layout_adv_rows();
    if (!nadv) adv_sel = -1;
}

/* the space a row would give EncoreOS (a partition: itself, freed) */
static long long adv_space(int row)
{
    if (row < 0) return 0;
    return adv_rows[row].size;
}

static int adv_deleted_count(void);
static void adv_toggle_delete(void);
static void adv_here(void);

/* ---- drawing ---- */

static pt_canvas cv;
static pt_rect win, content;
static pt_rect r_cont, r_back, r_left, r_list, r_sb, r_popup, r_alert_ok, r_alert_cancel;
static pt_rect r_choice[M_COUNT + 2], r_adv_del, r_adv_here, r_opt_popup;
static int pressed;      /* 1 continue, 2 back, 3 alert ok, 4 alert cancel, 5 left, 6 delete, 7 here */
enum { ROW = 36, AROW = 22, DEST_ROWS = 4, ADV_ROWS = 8 };

static const char *headings[P_COUNT] = {
    "Welcome to EncoreOS", "Select Destination", "Advanced Options", "Install Software",
    "Installing EncoreOS", "Installing Mac OS", "Installation Stopped",
};

static const char *continue_label(void)
{
    switch (pane) {
    case P_WELCOME: return install_choice ? "Continue" : "Try EncoreOS";
    case P_SUMMARY: return sel_mode == M_ERASE ? "Erase and Install" : "Install";
    case P_STEP2: return "Continue";
    case P_FAILED: return apply_only ? "Continue" : "Try Again";
    default: return "Continue";
    }
}

static int continue_enabled(void)
{
    if (pane == P_DEST) return dest_ready();
    if (pane == P_ADVANCED) return adv_target >= 0;
    if (pane == P_INSTALL) return 0;
    return 1;
}

static void draw_heading(void)
{
    const char *h = pane == P_STEP2 && carried ? "Installation Complete" : headings[pane];
    pt_text(&cv, content.x + 16, content.y + 12, h, pt_bold, PT_BLACK);
    /* carrying the Mac OS tried: there is no second step */
    if ((pane == P_INSTALL || pane == P_STEP2) && !carry_src) {
        const char *step = pane == P_INSTALL ? "Step 1 of 2" : "Step 2 of 2";
        pt_text(&cv, content.x + content.w - 16 - pt_text_width(step, pt_regular), content.y + 12,
                step, pt_regular, PT_TEXT_GREY);
    }
    pt_separator(&cv, content.x + 16, content.y + 34, content.w - 32);
}

/* a disk drawn as a bar: its partitions in order, sizes to scale (at
 * least 4 pixels each), existing ones grey, EncoreOS's in its colour */
static void disk_bar(int x, int y, int w, const disk *d, const newpart *np, int nn, int erase,
                     int show_free)
{
    pt_rect bar = { x, y, w, 22 };
    pt_fill(&cv, bar, PT_WHITE);
    pt_frame(&cv, bar, PT_BLACK);
    long long total = d->size > 0 ? d->size : 1;
    #define PX(b) (x + 1 + (int)((long double)(b) * (w - 2) / total))
    if (show_free && d->free_b > d->free_a) {
        char t[64], sz[24];
        human(sz, sizeof sz, d->free_b - d->free_a);
        snprintf(t, sizeof t, "Free space (%s)", sz);
        int a = PX(d->free_a), b = PX(d->free_b);
        if (pt_text_width(t, pt_regular) < b - a - 6) pt_text(&cv, a + 4, y + 4, t, pt_regular, PT_TEXT_GREY);
    }
    if (!erase)
        for (int i = 0; i < d->nparts; i++) {
            const part *p = &d->parts[i];
            if (p->start < 0) continue;
            if (sel_mode == M_ADVANCED && p->number > 0 && p->number < 129 && adv_delete[p->number] && np)
                continue;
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
    int x = content.x + 24, y = content.y + 48, w = content.w - 48;
    y += pt_paragraph(&cv, x, y, w,
        "EncoreOS turns this PC into a Mac OS 9 computer. Mac OS 9 is installed from the copy of "
        "your Mac OS disc on this EncoreOS stick, and starts every time you turn the computer on.",
        pt_regular, PT_BLACK) + 14;
    r_choice[0] = (pt_rect){ x, y, w, 20 };
    pt_radio(&cv, x, y, "Install EncoreOS on this computer", install_choice, 1);
    y += 22;
    y += pt_paragraph(&cv, x + 18, y, w - 18,
        "Choose a disk, or the free space beside Windows or Linux. Other systems on this "
        "computer keep working.", pt_regular, PT_TEXT_GREY) + 10;
    r_choice[1] = (pt_rect){ x, y, w, 20 };
    pt_radio(&cv, x, y, "Try EncoreOS without installing", !install_choice, 1);
    y += 22;
    y += pt_paragraph(&cv, x + 18, y, w - 18,
        "Mac OS runs from this computer's memory. Nothing on the computer is changed, nothing you do "
        "is kept after you shut down, and you can install later from this stick.",
        pt_regular, PT_TEXT_GREY) + 14;
    pt_paragraph(&cv, x, y, w,
        "Before you install: back up important files, and connect a laptop's power adapter. "
        "Installing takes about 15 minutes.", pt_regular, PT_BLACK);
}

static void draw_dest(void)
{
    int x = content.x + 16, y = content.y + 44, w = content.w - 32;
    pt_text(&cv, x, y, "Select where you want to install EncoreOS.", pt_regular, PT_BLACK);
    y += 20;
    r_list = (pt_rect){ x, y, w - PT_SCROLL_W + 1, DEST_ROWS * ROW + 2 };
    r_sb = (pt_rect){ x + w - PT_SCROLL_W, y, PT_SCROLL_W, DEST_ROWS * ROW + 2 };
    pt_rect in = pt_list_frame(&cv, r_list);
    if (!focus_choices) pt_frame(&cv, (pt_rect){ r_list.x - 1, r_list.y - 1, r_list.w + 2, r_list.h + 2 }, PT_BAR);
    pt_scrollbar(&cv, r_sb, list_top, DEST_ROWS, ndisks > DEST_ROWS ? ndisks : DEST_ROWS, PT_SB_NONE);
    if (probe_error[0] || !ndisks)
        pt_text(&cv, in.x + 8, in.y + 8, probe_error[0] ? probe_error : "No disks were found.",
                pt_regular, PT_TEXT_GREY);
    for (int i = list_top; i < ndisks && i < list_top + DEST_ROWS; i++) {
        const disk *d = &disks[i];
        int ry = in.y + (i - list_top) * ROW;
        int any = count_choices(d) || d->has_opt[M_ADVANCED];
        if (i == sel_disk) pt_fill(&cv, (pt_rect){ in.x, ry, in.w, ROW }, PT_HILITE);
        pt_icon(&cv, in.x + 6, ry + 4, d->removable ? PT_ICON_DISC : PT_ICON_DRIVE);
        char line[200];
        snprintf(line, sizeof line, "%s%s", d->name, d->removable ? " (external)" : "");
        pt_text_fit(&cv, in.x + 28, ry + 3, in.w - 120, line, pt_bold, any ? PT_BLACK : PT_DIM);
        pt_text(&cv, in.x + in.w - 8 - pt_text_width(d->size_text, pt_regular), ry + 3,
                d->size_text, pt_regular, any ? PT_BLACK : PT_DIM);
        char what[240];
        if (d->systems[0]) snprintf(what, sizeof what, "Has %s", d->systems);
        else if (d->contents[0]) snprintf(what, sizeof what, "Files: %s", d->contents);
        else if (d->nparts) snprintf(what, sizeof what, "%d partition%s", d->nparts, d->nparts == 1 ? "" : "s");
        else snprintf(what, sizeof what, "Empty");
        if (d->transport[0] || d->serial[0]) {
            char tr[16];
            copy(tr, sizeof tr, d->transport);
            for (char *c = tr; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
            size_t sl = strlen(d->serial);
            snprintf(what + strlen(what), sizeof what - strlen(what), "  -  %s%s%s", tr,
                     sl ? (tr[0] ? ", serial ..." : "serial ...") : "", sl ? d->serial + (sl > 6 ? sl - 6 : 0) : "");
        }
        pt_text_fit(&cv, in.x + 28, ry + 19, in.w - 40, what, pt_regular, PT_TEXT_GREY);
    }
    y += r_list.h + 12;
    if (global_note[0] && sel_disk < 0)
        y += pt_paragraph(&cv, x, y, w, global_note, pt_regular, PT_TEXT_GREY) + 6;
    for (int m = 0; m < M_COUNT; m++) r_choice[m] = (pt_rect){ 0, 0, 0, 0 };
    if (sel_disk < 0) {
        pt_paragraph(&cv, x, y, w, ndisks ? "Click a disk to see what EncoreOS can do with it." : "",
                     pt_regular, PT_TEXT_GREY);
        return;
    }
    const disk *d = &disks[sel_disk];
    for (int m = 0; m < M_ADVANCED; m++) {
        if (!d->has_opt[m]) continue;
        r_choice[m] = (pt_rect){ x, y, w, 20 };
        pt_radio(&cv, x, y, d->opt_text[m], sel_mode == m, 1);
        if (focus_choices && sel_mode == m)
            pt_frame(&cv, (pt_rect){ x - 3, y, pt_text_width(d->opt_text[m], pt_bold) + 26, 18 }, PT_BAR);
        y += 24;
    }
    if (!count_choices(d))
        y += pt_paragraph(&cv, x, y, w, "EncoreOS can't be installed on this disk by itself.",
                          pt_bold, PT_BLACK) + 6;
    if (!d->has_opt[M_ADVANCED] && d->adv_note[0]) {
        char t[260];
        snprintf(t, sizeof t, "Advanced options: %s", d->adv_note);
        y += pt_paragraph(&cv, x, y, w, t, pt_regular, PT_TEXT_GREY) + 6;
    }
    for (int i = 0; i < d->nnotes && y < content.y + content.h - 60; i++)
        y += pt_paragraph(&cv, x, y, w, d->notes[i], pt_regular, PT_TEXT_GREY) + 6;
}

static void draw_advanced(void)
{
    const disk *d = &disks[sel_disk];
    int x = content.x + 16, y = content.y + 44, w = content.w - 32;
    char t[300];
    snprintf(t, sizeof t, "%s (%s): select a partition or free space, then click Install Here. "
             "A deleted partition becomes free space; nothing is deleted before installing starts.", d->name, d->size_text);
    y += pt_paragraph(&cv, x, y, w, t, pt_regular, PT_BLACK) + 8;
    r_list = (pt_rect){ x, y, w - PT_SCROLL_W + 1, ADV_ROWS * AROW + 2 };
    r_sb = (pt_rect){ x + w - PT_SCROLL_W, y, PT_SCROLL_W, ADV_ROWS * AROW + 2 };
    pt_rect in = pt_list_frame(&cv, r_list);
    pt_scrollbar(&cv, r_sb, adv_top, ADV_ROWS, nadv > ADV_ROWS ? nadv : ADV_ROWS, PT_SB_NONE);
    for (int i = adv_top; i < nadv && i < adv_top + ADV_ROWS; i++) {
        const adv_row *r = &adv_rows[i];
        int ry = in.y + (i - adv_top) * AROW;
        char name[160], sz[24], mark[40] = "";
        human(sz, sizeof sz, r->size);
        int dim = 0;
        if (r->is_part) {
            const part *p = &d->parts[r->idx];
            snprintf(name, sizeof name, "%d  %s%s%s%s", p->number, p->what[0] ? p->what : "Partition",
                     p->fstype[0] ? " (" : "", p->fstype, p->fstype[0] ? ")" : "");
            if (p->mounted) copy(mark, sizeof mark, "In use");
        } else if (r->ndel) {
            snprintf(name, sizeof name, "    Free space, after deleting %d partition%s", r->ndel, r->ndel == 1 ? "" : "s");
        } else {
            snprintf(name, sizeof name, "    Free space");
        }
        if (i == adv_target) copy(mark, sizeof mark, "EncoreOS goes here");
        if (i == adv_sel) pt_fill(&cv, (pt_rect){ in.x, ry, in.w, AROW }, PT_HILITE);
        pt_text_fit(&cv, in.x + 8, ry + 3, in.w - 230, name, r->is_part ? pt_bold : pt_regular,
                    dim ? PT_DIM : PT_BLACK);
        pt_text(&cv, in.x + in.w - 210, ry + 3, mark, pt_bold, i == adv_target ? PT_BAR : PT_BLACK);
        pt_text(&cv, in.x + in.w - 8 - pt_text_width(sz, pt_regular), ry + 3, sz, pt_regular,
                dim ? PT_DIM : PT_BLACK);
    }
    y += r_list.h + 10;
    int is_part = adv_sel >= 0 && adv_rows[adv_sel].is_part;
    const part *sp = is_part ? &d->parts[adv_rows[adv_sel].idx] : NULL;
    int keep_on = adv_sel >= 0 && !is_part && adv_rows[adv_sel].ndel;
    r_adv_del = (pt_rect){ x, y, 90, PT_BUTTON_H };
    pt_button(&cv, r_adv_del, keep_on ? "Keep" : "Delete", 0, pressed == 6, (sp && !sp->mounted) || keep_on);
    r_adv_here = (pt_rect){ x + 100, y, 110, PT_BUTTON_H };
    pt_button(&cv, r_adv_here, "Install Here", 0, pressed == 7,
              adv_sel >= 0 && !(sp && sp->mounted) && adv_space(adv_sel) >= (16LL << 30));
    pt_text(&cv, x + 230, y + 2, "Size:", pt_bold, PT_BLACK);
    r_popup = (pt_rect){ x + 272, y, w - 272, PT_BUTTON_H };
    char lab[64];
    if (adv_size_gb) snprintf(lab, sizeof lab, "%d GB", adv_size_gb);
    else copy(lab, sizeof lab, "All of the space chosen");
    pt_popup(&cv, r_popup, lab, PT_ICON_NONE, popup_open, adv_target >= 0);
    y += 30;
    {
        int nd = adv_deleted_count();
        char t2[300];
        snprintf(t2, sizeof t2, "%s%sArrows choose; Command-D deletes or keeps, Command-I installs here. "
                 "EncoreOS needs at least 16 GB; deleting a partition deletes everything on it.",
                 nd ? (nd == 1 ? "1 partition will be deleted. " : "Some partitions will be deleted. ") : "", "");
        pt_paragraph(&cv, x, y, w, t2, pt_regular, PT_TEXT_GREY);
    }
}

static void draw_summary(void)
{
    const disk *d = &disks[sel_disk];
    int x = content.x + 16, y = content.y + 46, w = content.w - 32;
    if (plan_identity[0]) {
        char t[260];
        snprintf(t, sizeof t, "Disk: %s", plan_identity);
        pt_text_fit(&cv, x, y, w, t, pt_bold, PT_BLACK);
        y += 20;
    }
    y += pt_paragraph(&cv, x, y, w, summary, pt_regular, PT_BLACK) + 12;
    if (sel_mode != M_REPLACE) {
        pt_text(&cv, x, y, "Now:", pt_bold, PT_BLACK);
        disk_bar(x + 70, y - 3, w - 70, d, NULL, 0, 0, sel_mode == M_FREE);
        y += 30;
        pt_text(&cv, x, y, "After:", pt_bold, PT_BLACK);
        disk_bar(x + 70, y - 3, w - 70, d, newparts, nnew, sel_mode == M_ERASE, 0);
        y += 26;
        long long enc = 0;
        for (int i = 0; i < nnew; i++) enc += newparts[i].size;
        char t[200], sz[24], mac[64];
        human(sz, sizeof sz, enc);
        if (mac_gb) snprintf(mac, sizeof mac, "%d GB", mac_gb);
        else copy(mac, sizeof mac, "up to 128 GB");
        snprintf(t, sizeof t, "EncoreOS: %s (1 GB of it for starting up). Macintosh HD: %s.", sz, mac);
        y += pt_paragraph(&cv, x + 70, y, w - 70, t, pt_regular, PT_TEXT_GREY) + 6;
    }
    const char (*gone)[128] = deleting;
    int ngone = (sel_mode == M_ADVANCED || sel_mode == M_ERASE) ? ndeleting : 0;
    if (ngone) {
        pt_text(&cv, x, y, sel_mode == M_ERASE ? "These will be erased:" : "These will be deleted:", pt_bold, PT_BLACK);
        y += 18;
        for (int i = 0; i < ngone && i < 8; i++, y += 15)
            pt_text_fit(&cv, x + 12, y, w - 12, gone[i], pt_regular, PT_BLACK);
        y += 6;
    }
    if (d->systems[0] && sel_mode != M_ERASE)
        y += pt_paragraph(&cv, x, y, w, "Your computer will start EncoreOS when you turn it on. To start "
                          "another system, hold down the Option (Alt) key while it starts and choose it.",
                          pt_regular, PT_BLACK) + 8;
    pt_paragraph(&cv, x, y, w, sel_mode == M_REPLACE ?
        "Click Install to begin." :
        "Click Install to begin. EncoreOS is copied first (about a minute), then Mac OS is installed "
        "with Apple's own installer (about 10 minutes).", pt_regular, PT_TEXT_GREY);
    r_left = (pt_rect){ content.x + 16, content.y + content.h - PT_BUTTON_H - 14, 90, PT_BUTTON_H };
    if (sel_mode != M_REPLACE) pt_button(&cv, r_left, "Options...", 0, pressed == 5, 1);
    else r_left = (pt_rect){ 0, 0, 0, 0 };
}

static void draw_install(void)
{
    int x = content.x + 16, y = content.y + 56, w = content.w - 32;
    SDL_LockMutex(job_lock);
    int pct = job_pct;
    char line[200];
    copy(line, sizeof line, job_line);
    SDL_UnlockMutex(job_lock);
    pt_text_fit(&cv, x, y, w, line[0] ? line : "Starting", pt_bold, PT_BLACK);
    y += 24;
    pt_progress(&cv, (pt_rect){ x, y, w, 14 }, pct * 10);
    y += 34;
    pt_paragraph(&cv, x, y, w,
        "Please don't turn off the computer or remove the EncoreOS stick.", pt_regular, PT_TEXT_GREY);
}

static void draw_step2(void)
{
    int x = content.x + 16, y = content.y + 52, w = content.w - 32;
    if (carried) {
        y += pt_paragraph(&cv, x, y, w,
            "EncoreOS is installed on this computer, with the Mac OS you tried: its files, programs and "
            "settings are all there. Apple's installer does not need to run again.", pt_regular, PT_BLACK) + 12;
        y += pt_paragraph(&cv, x, y, w,
            "Click Continue to start Mac OS from this computer's disk.", pt_bold, PT_BLACK) + 12;
        pt_paragraph(&cv, x, y, w,
            "When Mac OS has started, you can remove the EncoreOS stick. Keep it to reinstall EncoreOS later.",
            pt_regular, PT_TEXT_GREY);
        return;
    }
    y += pt_paragraph(&cv, x, y, w,
        "EncoreOS is on the disk. Next, Mac OS 9 is installed from the copy of your Mac OS disc on "
        "this stick. Apple's installer appears and runs by itself.", pt_regular, PT_BLACK) + 12;
    y += pt_paragraph(&cv, x, y, w,
        "When Apple's software licence appears, read it and click Agree. That is the only thing you "
        "need to do. Then please leave the mouse and keyboard alone until Mac OS starts up (about "
        "10 minutes).", pt_bold, PT_BLACK) + 12;
    if (done_note[0]) y += pt_paragraph(&cv, x, y, w, done_note, pt_regular, PT_BLACK) + 12;
    pt_paragraph(&cv, x, y, w,
        "When Mac OS has started, you can remove the EncoreOS stick. Keep it to reinstall EncoreOS later.",
        pt_regular, PT_TEXT_GREY);
}

static void draw_failed(void)
{
    int x = content.x + 60, y = content.y + 52, w = content.w - 76;
    pt_caution(&cv, content.x + 16, y);
    y += pt_paragraph(&cv, x, y, w, "EncoreOS could not be installed.", pt_bold, PT_BLACK) + 8;
    y += pt_paragraph(&cv, x, y, w, fail_text, pt_regular, PT_BLACK) + 12;
    const char *what;
    char t[300];
    if (!strcmp(fail_stage, "restored"))
        what = "The disk was put back as it was: EncoreOS's new partitions were removed and nothing "
               "else was changed.";
    else if (!strcmp(fail_stage, "partial") && sel_disk >= 0) {
        snprintf(t, sizeof t, "\"%s\" was changed, but EncoreOS is not finished on it. Click Try "
                 "Again and choose \"Finish installing EncoreOS on this disk\".", disks[sel_disk].name);
        what = t;
    } else if (!strcmp(fail_stage, "partial"))
        what = "The disk was changed, but EncoreOS is not finished on it. Restart from the EncoreOS "
               "stick and choose \"Finish installing EncoreOS on this disk\" in Setup.";
    else
        what = "Nothing was written to the disk.";
    pt_paragraph(&cv, x, y, w, what, pt_regular, PT_BLACK);
}

static int alert_size_open;
static void draw_alert(void)
{
    pt_rect a = { win.x + (win.w - 440) / 2, win.y + 70, 440, 210 };
    pt_fill(&cv, (pt_rect){ a.x + 3, a.y + 3, a.w, a.h }, 0x333333);   /* shadow */
    pt_fill(&cv, a, PT_BODY);
    pt_frame(&cv, a, PT_BLACK);
    pt_bevel(&cv, (pt_rect){ a.x + 1, a.y + 1, a.w - 2, a.h - 2 }, 1);
    int x = a.x + 64, y = a.y + 16, w = a.w - 80;
    const char *ok = "OK", *cancel = NULL;
    int ok_default = 1;
    char t[800];
    if (alert != A_OPTIONS) pt_caution(&cv, a.x + 16, a.y + 16);
    r_opt_popup = (pt_rect){ 0, 0, 0, 0 };
    switch (alert) {
    case A_ERASE: {
        snprintf(t, sizeof t, "Erase \"%s\"?", plan_identity[0] ? plan_identity : disks[sel_disk].name);
        y += pt_paragraph(&cv, x, y, w, t, pt_bold, PT_BLACK) + 6;
        if (ndeleting) {
            snprintf(t, sizeof t, "All files on it will be lost, including %s%s. This cannot be undone.",
                     deleting[0], ndeleting > 1 ? " and the rest of the disk" : "");
        } else copy(t, sizeof t, "Anything on this disk will be lost. This cannot be undone.");
        pt_paragraph(&cv, x, y, w, t, pt_regular, PT_BLACK);
        ok = "Erase"; cancel = "Cancel"; ok_default = 0;
        break;
    }
    case A_DELETE_SYS:
        snprintf(t, sizeof t, "Delete %s?", deleting_systems);
        y += pt_paragraph(&cv, x, y, w, t, pt_bold, PT_BLACK) + 6;
        snprintf(t, sizeof t, "You chose to delete partitions holding %s. %s and everything on "
                 "those partitions will be lost, and it will no longer start. This cannot be undone.",
                 deleting_systems, deleting_systems);
        pt_paragraph(&cv, x, y, w, t, pt_regular, PT_BLACK);
        ok = "Delete"; cancel = "Cancel"; ok_default = 0;
        break;
    case A_ADV_WARN:
        y += pt_paragraph(&cv, x, y, w, "Advanced options can delete other systems and your files.",
                          pt_bold, PT_BLACK) + 6;
        pt_paragraph(&cv, x, y, w,
            "In Advanced Options you delete partitions and choose where EncoreOS goes yourself. "
            "A mistake can delete Windows, Linux or your documents, or stop another system from "
            "starting (for example by deleting its EFI system partition). Use them only if you know "
            "how partitions work and have a backup.", pt_regular, PT_BLACK);
        ok = "Show Options"; cancel = "Cancel"; ok_default = 0;
        break;
    case A_SECUREBOOT:
        y += pt_paragraph(&cv, x, y, w, "Secure Boot is turned on.", pt_bold, PT_BLACK) + 6;
        pt_paragraph(&cv, x, y, w, "An installed EncoreOS can't start while Secure Boot is on. Turn it "
                     "off in this computer's firmware settings (Windows keeps working), then start from "
                     "this stick again. If Windows uses BitLocker or device encryption, have its recovery "
                     "key ready first (aka.ms/myrecoverykey). You can still try EncoreOS without installing.",
                     pt_regular, PT_BLACK);
        ok = "OK";
        break;
    case A_BATTERY:
        y += pt_paragraph(&cv, x, y, w, "Connect the power adapter.", pt_bold, PT_BLACK) + 6;
        pt_paragraph(&cv, x, y, w, "The battery is low, and installing must not be interrupted by the "
                     "computer turning off. Connect the power adapter, then click Continue.",
                     pt_regular, PT_BLACK);
        ok = "Continue"; cancel = "Cancel";
        break;
    case A_OPTIONS: {
        y += pt_paragraph(&cv, a.x + 16, y, a.w - 32, "Installation Options", pt_bold, PT_BLACK) + 10;
        pt_text(&cv, a.x + 16, y + 2, "Size of Macintosh HD:", pt_bold, PT_BLACK);
        r_opt_popup = (pt_rect){ a.x + 176, y, 230, PT_BUTTON_H };
        char lab[64];
        extern void size_label(char *, size_t, int);
        size_label(lab, sizeof lab, opt_mac_gb);
        pt_popup(&cv, r_opt_popup, lab, PT_ICON_DRIVE, alert_size_open, 1);
        y += 32;
        pt_paragraph(&cv, a.x + 16, y, a.w - 32,
            "Mac OS 9 gets a disk of its own, \"Macintosh HD\". Automatic makes it as large as the space "
            "allows (128 GB at most, the largest disks of Mac OS 9's time) and keeps 4 GB for EncoreOS.",
            pt_regular, PT_TEXT_GREY);
        ok = "OK"; cancel = "Cancel";
        break;
    }
    }
    /* the default button is always the rightmost (Mac OS HIG); where the
     * action destroys something, Cancel is the default */
    pt_rect right = { a.x + a.w - 106, a.y + a.h - 34, 90, PT_BUTTON_H };
    pt_rect left = { a.x + a.w - 206, a.y + a.h - 34, 90, PT_BUTTON_H };
    r_alert_ok = cancel && !ok_default ? left : right;
    r_alert_cancel = cancel ? (ok_default ? left : right) : (pt_rect){ 0, 0, 0, 0 };
    pt_button(&cv, r_alert_ok, ok, ok_default, pressed == 3, 1);
    if (cancel) pt_button(&cv, r_alert_cancel, cancel, !ok_default, pressed == 4, 1);
}

static const int mac_sizes[] = { 0, 16, 32, 64, 128 };
enum { N_SIZES = 5 };
static const int adv_sizes[] = { 0, 16, 32, 64, 128, 256, 512 };
enum { N_ADV = 7 };

static long long data_space(void)
{
    long long enc = 0;
    for (int i = 0; i < nnew; i++) if (!strcmp(newparts[i].role, "data")) enc += newparts[i].size;
    return enc;
}

static int size_allowed(int gb)
{
    return gb == 0 || (long long)gb * (1LL << 30) + (4LL << 30) <= data_space();
}

void size_label(char *buf, size_t cap, int gb)
{
    if (gb) { snprintf(buf, cap, "%d GB", gb); return; }
    long long auto_gb = (data_space() - (4LL << 30)) >> 30;
    if (auto_gb > 128) auto_gb = 128;
    if (auto_gb < 2) auto_gb = 2;
    snprintf(buf, cap, "Automatic (%lld GB)", auto_gb);
}

static void draw_menu(pt_rect anchor, const int *sizes, int n, int is_adv)
{
    pt_menu_item items[8];
    char labels[8][64];
    for (int i = 0; i < n; i++) {
        int ok;
        if (is_adv) {
            if (sizes[i]) snprintf(labels[i], sizeof labels[i], "%d GB", sizes[i]);
            else copy(labels[i], sizeof labels[i], "All of the space chosen");
            ok = sizes[i] == 0 || ((long long)sizes[i] << 30) <= adv_space(adv_target);
            items[i] = (pt_menu_item){ labels[i], 0, 0, ok, sizes[i] == adv_size_gb };
        } else {
            size_label(labels[i], sizeof labels[i], sizes[i]);
            items[i] = (pt_menu_item){ labels[i], 0, 0, size_allowed(sizes[i]), sizes[i] == opt_mac_gb };
        }
    }
    pt_rect m = pt_menu_rect(anchor.x, anchor.y + anchor.h, anchor.w, n);
    pt_menu(&cv, m, items, n, -1);
}

static void draw(void)
{
    pt_fill(&cv, (pt_rect){ 0, 0, cv.w, cv.h }, PT_DESK);
    win = (pt_rect){ (cv.w - WIN_W) / 2, (cv.h - WIN_H) / 2, WIN_W, WIN_H };
    if (win.x < 0) win.x = 0;
    if (win.y < 0) win.y = 0;
    content = pt_window(&cv, win, "Install EncoreOS", 1);
    draw_heading();
    r_left = (pt_rect){ 0, 0, 0, 0 };
    switch (pane) {
    case P_WELCOME: draw_welcome(); break;
    case P_DEST: draw_dest(); break;
    case P_ADVANCED: draw_advanced(); break;
    case P_SUMMARY: draw_summary(); break;
    case P_INSTALL: draw_install(); break;
    case P_STEP2: draw_step2(); break;
    case P_FAILED: draw_failed(); break;
    }
    int by = content.y + content.h - PT_BUTTON_H - 14;
    r_cont = (pt_rect){ content.x + content.w - 16 - 130, by, 130, PT_BUTTON_H };
    r_back = (pt_rect){ content.x + content.w - 16 - 130 - 12 - 90, by, 90, PT_BUTTON_H };
    if (pane == P_DEST) {
        r_left = (pt_rect){ content.x + 16, by, 100, PT_BUTTON_H };
        pt_button(&cv, r_left, "Advanced...", 0, pressed == 5, sel_disk >= 0 && disks[sel_disk].has_opt[M_ADVANCED]);
    }
    if (pane != P_INSTALL) {
        pt_button(&cv, r_cont, continue_label(), !alert, pressed == 1, continue_enabled());
        if (pane == P_DEST || pane == P_ADVANCED || pane == P_SUMMARY)
            pt_button(&cv, r_back, "Go Back", 0, pressed == 2, 1);
        else if (pane == P_WELCOME || (pane == P_FAILED && !apply_only))
            pt_button(&cv, r_back, "Shut Down", 0, pressed == 2, 1);
        else
            r_back = (pt_rect){ 0, 0, 0, 0 };
    }
    if (pane == P_ADVANCED && popup_open) draw_menu(r_popup, adv_sizes, N_ADV, 1);
    if (alert) draw_alert();
    if (alert == A_OPTIONS && alert_size_open) draw_menu(r_opt_popup, mac_sizes, N_SIZES, 0);
}

/* ---- actions ---- */

static int quit_code = -1;

static void start_install(void)
{
    job_pct = 0;
    job_done = job_failed = job_carried = 0;
    job_line[0] = job_stage[0] = job_note[0] = 0;
    pane = P_INSTALL;
    SDL_Thread *t = SDL_CreateThread(apply_thread, "apply", NULL);
    if (t) SDL_DetachThread(t);
    else {
        copy(fail_text, sizeof fail_text, "EncoreOS Setup could not start installing.");
        copy(fail_stage, sizeof fail_stage, "nothing");
        pane = P_FAILED;
    }
}

static void plan_or_fail(void)
{
    if (make_plan()) {
        if (!fail_text[0]) copy(fail_text, sizeof fail_text, "The plan for this disk could not be made.");
        copy(fail_stage, sizeof fail_stage, "nothing");
        pane = P_FAILED;
        return;
    }
    pane = P_SUMMARY;
}

/* what must be confirmed before installing, in order */
static void try_install(void)
{
    if (battery_low()) { alert = A_BATTERY; return; }
    if (sel_mode == M_ERASE) { alert = A_ERASE; return; }
    if (sel_mode == M_ADVANCED && deleting_systems[0]) { alert = A_DELETE_SYS; return; }
    start_install();
}

static void go_continue(void)
{
    switch (pane) {
    case P_WELCOME:
        if (!install_choice) { quit_code = 3; return; }
        probe();
        if (secure_boot_on) { alert = A_SECUREBOOT; return; }
        focus_choices = 0;
        pane = P_DEST;
        break;
    case P_DEST:
        if (!dest_ready()) return;
        mac_gb = 0;
        plan_or_fail();
        break;
    case P_ADVANCED:
        if (adv_target < 0) return;
        sel_mode = M_ADVANCED;
        mac_gb = 0;
        plan_or_fail();
        break;
    case P_SUMMARY:
        try_install();
        break;
    case P_STEP2:
        printf("install %s\n", result_data);
        fflush(stdout);
        quit_code = 0;
        break;
    case P_FAILED:
        if (apply_only) { quit_code = 5; return; }      /* back to the live Mac OS */
        probe();
        pane = P_DEST;
        break;
    }
}

static void go_back(void)
{
    if (pane == P_FAILED && apply_only) return;
    if (pane == P_WELCOME || pane == P_FAILED) { quit_code = 4; return; }
    if (pane == P_DEST) pane = P_WELCOME;
    else if (pane == P_ADVANCED) { pane = P_DEST; sel_mode = -1; }
    else if (pane == P_SUMMARY) { pane = sel_mode == M_ADVANCED ? P_ADVANCED : P_DEST; }
}

static void alert_ok(void)
{
    int which = alert;
    alert = 0;
    alert_size_open = 0;
    switch (which) {
    case A_BATTERY:
        if (battery_low()) { alert = A_BATTERY; return; }
        try_install();   /* the next confirmation, if any */
        if (alert == A_BATTERY) alert = 0;
        break;
    case A_ERASE:
    case A_DELETE_SYS:
        start_install();
        break;
    case A_ADV_WARN:
        build_adv_rows();
        pane = P_ADVANCED;
        break;
    case A_OPTIONS:
        if (opt_mac_gb != mac_gb) { mac_gb = opt_mac_gb; plan_or_fail(); }
        break;
    }
}

static void adv_toggle_delete(void)
{
    if (adv_sel < 0) return;
    const disk *d = &disks[sel_disk];
    const adv_row *r = &adv_rows[adv_sel];
    if (r->is_part) {
        const part *p = &d->parts[r->idx];
        if (p->mounted || p->number <= 0 || p->number >= 129) return;
        adv_delete[p->number] = 1;
    } else if (r->ndel) {
        /* "Keep" on a joined row: the partitions in it are kept again */
        for (int i = 0; i < d->nparts; i++) {
            const part *p = &d->parts[i];
            if (p->number > 0 && p->number < 129 && adv_delete[p->number] &&
                p->start >= r->start && p->start < r->start + r->size)
                adv_delete[p->number] = 0;
        }
    } else return;
    long long at = r->start;
    layout_adv_rows();
    for (int i = 0; i < nadv; i++)
        if (at >= adv_rows[i].start && at < adv_rows[i].start + adv_rows[i].size) adv_sel = i;
}

static void adv_here(void)
{
    if (adv_sel < 0) return;
    if (adv_rows[adv_sel].is_part) {
        const part *p = &disks[sel_disk].parts[adv_rows[adv_sel].idx];
        if (p->mounted) return;
        adv_toggle_delete();             /* the partition makes way */
    }
    if (adv_sel < 0 || adv_rows[adv_sel].is_part || adv_space(adv_sel) < (16LL << 30)) return;
    adv_target_at = adv_rows[adv_sel].start;
    adv_target = adv_sel;
    adv_size_gb = 0;
}

static int adv_deleted_count(void)
{
    int n = 0;
    for (int i = 1; i < 129; i++) n += adv_delete[i];
    return n;
}

static void click(int x, int y, int down)
{
    if (alert) {
        if (alert == A_OPTIONS && alert_size_open) {
            if (down) return;
            pt_rect m = pt_menu_rect(r_opt_popup.x, r_opt_popup.y + r_opt_popup.h, r_opt_popup.w, N_SIZES);
            int i = pt_menu_hit(m, N_SIZES, x, y);
            if (i >= 0 && size_allowed(mac_sizes[i])) opt_mac_gb = mac_sizes[i];
            alert_size_open = 0;
            return;
        }
        if (down) {
            if (alert == A_OPTIONS && inside(r_opt_popup, x, y)) { alert_size_open = 1; return; }
            pressed = inside(r_alert_ok, x, y) ? 3 : inside(r_alert_cancel, x, y) ? 4 : 0;
            return;
        }
        int was = pressed;
        pressed = 0;
        if (was == 3 && inside(r_alert_ok, x, y)) alert_ok();
        else if (was == 4 && inside(r_alert_cancel, x, y)) { alert = 0; alert_size_open = 0; }
        return;
    }
    if (pane == P_ADVANCED && popup_open) {
        if (down) return;
        pt_rect m = pt_menu_rect(r_popup.x, r_popup.y + r_popup.h, r_popup.w, N_ADV);
        int i = pt_menu_hit(m, N_ADV, x, y);
        if (i >= 0 && (adv_sizes[i] == 0 || ((long long)adv_sizes[i] << 30) <= adv_space(adv_target)))
            adv_size_gb = adv_sizes[i];
        popup_open = 0;
        return;
    }
    if (down) {
        pressed = inside(r_cont, x, y) && continue_enabled() && pane != P_INSTALL ? 1 :
                  inside(r_back, x, y) ? 2 : inside(r_left, x, y) ? 5 :
                  pane == P_ADVANCED && inside(r_adv_del, x, y) ? 6 :
                  pane == P_ADVANCED && inside(r_adv_here, x, y) ? 7 : 0;
        if (pressed) return;
        if (pane == P_WELCOME) {
            if (inside(r_choice[0], x, y)) install_choice = 1;
            if (inside(r_choice[1], x, y)) install_choice = 0;
        } else if (pane == P_DEST) {
            if (inside(r_list, x, y)) {
                focus_choices = 0;
                select_disk(list_top + (y - r_list.y - 1) / ROW);
            } else if (inside(r_sb, x, y)) {
                int part = pt_scroll_hit(r_sb, list_top, DEST_ROWS, ndisks, x, y);
                if (part == PT_SB_UP || part == PT_SB_PAGE_UP) list_top--;
                if (part == PT_SB_DOWN || part == PT_SB_PAGE_DOWN) list_top++;
                if (list_top > ndisks - DEST_ROWS) list_top = ndisks - DEST_ROWS;
                if (list_top < 0) list_top = 0;
            }
            for (int m = 0; m < M_ADVANCED; m++)
                if (inside(r_choice[m], x, y)) { sel_mode = m; focus_choices = 1; }
        } else if (pane == P_ADVANCED) {
            if (inside(r_list, x, y)) {
                int i = adv_top + (y - r_list.y - 1) / AROW;
                if (i < nadv) adv_sel = i;
            } else if (inside(r_sb, x, y)) {
                int part = pt_scroll_hit(r_sb, adv_top, ADV_ROWS, nadv, x, y);
                if (part == PT_SB_UP || part == PT_SB_PAGE_UP) adv_top--;
                if (part == PT_SB_DOWN || part == PT_SB_PAGE_DOWN) adv_top++;
                if (adv_top > nadv - ADV_ROWS) adv_top = nadv - ADV_ROWS;
                if (adv_top < 0) adv_top = 0;
            } else if (inside(r_popup, x, y) && adv_target >= 0) {
                popup_open = 1;
            }
        }
        return;
    }
    int was = pressed;
    pressed = 0;
    if (was == 1 && inside(r_cont, x, y)) go_continue();
    else if (was == 2 && inside(r_back, x, y)) go_back();
    else if (was == 5 && inside(r_left, x, y)) {
        if (pane == P_DEST && sel_disk >= 0 && disks[sel_disk].has_opt[M_ADVANCED]) alert = A_ADV_WARN;
        else if (pane == P_SUMMARY) { opt_mac_gb = mac_gb; alert = A_OPTIONS; }
    } else if (was == 6 && inside(r_adv_del, x, y)) adv_toggle_delete();
    else if (was == 7 && inside(r_adv_here, x, y)) adv_here();
}

static void key(SDL_Keycode k, Uint16 mod)
{
    int enter = k == SDLK_RETURN || k == SDLK_KP_ENTER;
    int cmd = (mod & (KMOD_CTRL | KMOD_GUI)) != 0;
    if (cmd && !alert && !popup_open) {
        if (pane == P_DEST && k == SDLK_a && sel_disk >= 0 && disks[sel_disk].has_opt[M_ADVANCED]) { alert = A_ADV_WARN; return; }
        if (pane == P_ADVANCED && k == SDLK_d) { adv_toggle_delete(); return; }
        if (pane == P_ADVANCED && k == SDLK_i) { adv_here(); return; }
        if (pane == P_SUMMARY && k == SDLK_o && sel_mode != M_REPLACE) { opt_mac_gb = mac_gb; alert = A_OPTIONS; return; }
    }
    if (alert) {
        if (alert == A_OPTIONS && alert_size_open) {
            int i = 0;
            while (i < N_SIZES && mac_sizes[i] != opt_mac_gb) i++;
            if (k == SDLK_DOWN) { do i = (i + 1) % N_SIZES; while (!size_allowed(mac_sizes[i])); opt_mac_gb = mac_sizes[i]; }
            if (k == SDLK_UP) { do i = (i + N_SIZES - 1) % N_SIZES; while (!size_allowed(mac_sizes[i])); opt_mac_gb = mac_sizes[i]; }
            if (enter || k == SDLK_ESCAPE || k == SDLK_SPACE) alert_size_open = 0;
            return;
        }
        if (alert == A_OPTIONS && (k == SDLK_SPACE || k == SDLK_DOWN)) { alert_size_open = 1; return; }
        /* Return is the default button: Cancel where the action destroys */
        int destroys = alert == A_ERASE || alert == A_DELETE_SYS || alert == A_ADV_WARN;
        if (enter) { if (destroys) alert = 0; else alert_ok(); }
        else if (k == SDLK_ESCAPE) { alert = 0; alert_size_open = 0; }
        return;
    }
    if (popup_open) { if (k == SDLK_ESCAPE || enter) popup_open = 0; return; }
    if (enter && continue_enabled() && pane != P_INSTALL) { go_continue(); return; }
    if (k == SDLK_ESCAPE && pane != P_INSTALL && pane != P_WELCOME && pane != P_FAILED) { go_back(); return; }
    switch (pane) {
    case P_WELCOME:
        if (k == SDLK_UP || k == SDLK_DOWN) install_choice = !install_choice;
        break;
    case P_DEST:
        if (k == SDLK_TAB) { focus_choices = !focus_choices && sel_disk >= 0 && count_choices(&disks[sel_disk]); break; }
        if (focus_choices) {
            if (k == SDLK_UP) move_choice(-1);
            if (k == SDLK_DOWN || k == SDLK_SPACE) move_choice(k == SDLK_SPACE && sel_mode >= 0 ? 0 : 1);
        } else if ((k == SDLK_UP || k == SDLK_DOWN) && ndisks) {
            select_disk(sel_disk < 0 ? 0 : sel_disk + (k == SDLK_DOWN ? 1 : -1));
        }
        break;
    case P_ADVANCED:
        if (k == SDLK_UP && adv_sel > 0) adv_sel--;
        if (k == SDLK_DOWN && adv_sel < nadv - 1) adv_sel++;
        if (adv_sel < adv_top) adv_top = adv_sel;
        if (adv_sel >= adv_top + ADV_ROWS) adv_top = adv_sel - ADV_ROWS + 1;
        if (k == SDLK_DELETE || k == SDLK_BACKSPACE) adv_toggle_delete();
        break;
    }
}

static void poll_job(void)
{
    if (pane != P_INSTALL) return;
    SDL_LockMutex(job_lock);
    int done = job_done, failed = job_failed;
    if (failed) {
        copy(fail_text, sizeof fail_text, job_line);
        copy(fail_stage, sizeof fail_stage, job_stage[0] ? job_stage : "partial");
    }
    copy(done_note, sizeof done_note, job_note);
    carried = job_carried;
    SDL_UnlockMutex(job_lock);
    if (done) pane = P_STEP2;
    else if (failed) pane = P_FAILED;
}

/* ---- screenshots for tests and review ---- */

static int shot(const char *out, int p, const char *probe_file, int which_alert)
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
    if (which_alert == A_ERASE)
        for (int i = 0; i < ndisks; i++)
            if (disks[i].has_opt[M_ERASE]) { sel_disk = i; sel_mode = M_ERASE; }
    if (p == P_ADVANCED || which_alert == A_DELETE_SYS) {
        build_adv_rows();
        adv_sel = 3;
        adv_toggle_delete();             /* Windows recovery, next to the free space */
        adv_here();
        adv_sel = 2;
    }
    if ((p == P_SUMMARY || which_alert) && sel_disk >= 0) {
        const disk *d = &disks[sel_disk];
        if (sel_mode == M_FREE) {
            snprintf(summary, sizeof summary, "EncoreOS will use 431 GB of free space on %s. %s and its "
                     "files are not changed.", d->name, d->systems[0] ? d->systems : "Everything");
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
    if (which_alert == A_DELETE_SYS) copy(deleting_systems, sizeof deleting_systems, "Windows");
    if (which_alert == A_OPTIONS) opt_mac_gb = 0;
    if (p == P_INSTALL) { job_pct = 46; copy(job_line, sizeof job_line, "Copying EncoreOS"); }
    if (p == P_FAILED) {
        copy(fail_text, sizeof fail_text, "The disk changed since it was chosen. Choose the destination again.");
        copy(fail_stage, sizeof fail_stage, "nothing");
    }
    alert = which_alert;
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
        int which = 0;
        for (int i = 4; i < argc; i++) {
            if (!strcmp(argv[i], "--probe") && i + 1 < argc) probe_file = argv[++i];
            else if (!strcmp(argv[i], "--alert") && i + 1 < argc) which = atoi(argv[++i]);
            else if (!strcmp(argv[i], "--carried")) { carried = 1; carry_src = "/"; }
            else if (!strcmp(argv[i], "--apply-only")) apply_only = 1;
        }
        return shot(argv[2], atoi(argv[3]), probe_file, which);
    }
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--carry") && i + 1 < argc) carry_src = argv[++i];
        else if (!strcmp(argv[i], "--apply") && i + 1 < argc) {
            copy(plan_file, sizeof plan_file, argv[++i]);
            apply_only = 1;
        }
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER)) {
        fprintf(stderr, "encoreos-setup: %s\n", SDL_GetError());
        return 2;
    }
    SDL_DisplayMode dm;
    int sw = 1024, sh = 768;
    if (!SDL_GetDesktopDisplayMode(0, &dm)) { sw = dm.w; sh = dm.h; }
    /* draw at a whole fraction of the screen and let SDL scale it up, so
     * the window is the size a Mac OS 9 window looks: 2x from 1080p
     * (960x540 logical still fits the window), 3x on 4K */
    int scale = 1;
    for (int s = 4; s >= 2; s--)
        if (sw / s >= WIN_W + 40 && sh / s >= WIN_H + 40) { scale = s; break; }
    if (scale > 2 && sh < 2000) scale = 2;
    int cw = sw / scale, ch = sh / scale;
    SDL_Window *w = SDL_CreateWindow("EncoreOS Setup", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
                                     sw, sh, SDL_WINDOW_FULLSCREEN_DESKTOP);
    SDL_Renderer *r = w ? SDL_CreateRenderer(w, -1, 0) : NULL;
    if (!r) { fprintf(stderr, "encoreos-setup: %s\n", SDL_GetError()); return 2; }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_RenderSetLogicalSize(r, cw, ch);
    SDL_Texture *tex = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, cw, ch);
    uint32_t *px = calloc((size_t)cw * ch, 4);
    if (!tex || !px) return 2;
    cv = (pt_canvas){ px, cw, ch, cw };
    SDL_ShowCursor(SDL_ENABLE);
    if (apply_only) start_install();
    while (quit_code < 0) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) quit_code = pane == P_INSTALL ? -1 : apply_only ? 5 : 4;
            else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
                click(e.button.x, e.button.y, 1);
            else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
                click(e.button.x, e.button.y, 0);
            else if (e.type == SDL_KEYDOWN) key(e.key.keysym.sym, e.key.keysym.mod);
            else if (e.type == SDL_MOUSEWHEEL) {
                int *top = pane == P_DEST ? &list_top : pane == P_ADVANCED ? &adv_top : NULL;
                int n = pane == P_DEST ? ndisks - DEST_ROWS : nadv - ADV_ROWS;
                if (top) {
                    *top -= e.wheel.y;
                    if (*top > n) *top = n;
                    if (*top < 0) *top = 0;
                }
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
