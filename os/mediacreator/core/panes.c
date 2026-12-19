/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EncoreOS Media Creator: panes and texts (see panes.h). */
#include "panes.h"

#include <stdio.h>
#include <string.h>

static const char *const titles[MC_PANE_COUNT] = {
    "Welcome", "Select Your Mac OS Disc", "Select Destination", "Create Install Media",
    "Creating Install Media", "Install Media Created",
};

const char *mc_title(mc_pane p) { return p < MC_PANE_COUNT ? titles[p] : ""; }

const char *mc_title_for(const mc_state *s)
{
    return s->pane == MC_DONE && s->failed ? "Install Media Not Created" : mc_title(s->pane);
}

static const mc_source *chosen(const mc_state *s)
{
    return s->source_count && s->source_sel >= 0 && s->source_sel < s->source_count
         ? &s->sources[s->source_sel] : NULL;
}

const char *mc_disc_problem(const mc_state *s)
{
    const mc_source *src = chosen(s);
    if (src && src->kind == MC_SRC_DRIVE && !src->has_disc)
        return "Put your Mac OS 9 install CD in this drive.";
    if (src && !src->checked) return "Reading the disc...";
    if (!s->disc_checked)
        return s->source_count ? "Put your Mac OS 9 install CD in a CD drive, or click Choose to use a disc image."
                               : "Choose a Mac OS disc to continue.";
    switch (s->disc.status) {
    case MC_DISC_OK: return NULL;
    case MC_DISC_UNREADABLE:
        return src && src->kind == MC_SRC_DRIVE
             ? "The CD could not be read. Clean it, or try it in another drive."
             : "The file could not be read.";
    case MC_DISC_NOT_MAC: return "This is not a Mac OS disc. Use a Mac OS 9 install CD or an image of one.";
    case MC_DISC_HFS_PLUS: return "This disc uses Mac OS Extended format, which this version of the Media Creator cannot check.";
    case MC_DISC_NO_SYSTEM: return "This disc has no System Folder. Use a Mac OS install CD.";
    case MC_DISC_NO_ROM: return "This disc's System Folder has no Mac OS ROM file. EncoreOS needs a disc for a Power Macintosh G3 or later (Mac OS 9.0.4 to 9.2.2).";
    case MC_DISC_OLD_VERSION: return "EncoreOS needs Mac OS 9.0.4 or later. Use a newer Mac OS install CD.";
    case MC_DISC_DAMAGED:
        return src && src->kind == MC_SRC_DRIVE
             ? "This CD is damaged: its Mac OS ROM file is unreadable. Try cleaning it, or use another CD."
             : "This disc image is damaged: its Mac OS ROM file is unreadable. Make a new image of the CD, or use another one.";
    case MC_DISC_COMPRESSED:
        return "This is a compressed disk image (.dmg). Open it in Disk Utility and convert it to \"DVD/CD master\" (.cdr), or put the CD itself in a CD drive.";
    }
    return "Unknown problem with this disc.";
}

void mc_disc_line(const mc_state *s, char *out, int size)
{
    if (!s->disc_checked)
        snprintf(out, size, s->source_count ? "Put your Mac OS CD in the drive, or click Choose."
                                            : "Click Choose to select your Mac OS disc image.");
    else if (s->disc.volume[0] && s->disc.version[0])
        snprintf(out, size, "%s  (Mac OS %s)", s->disc.volume, s->disc.version);
    else if (s->disc.volume[0])
        snprintf(out, size, "%s", s->disc.volume);
    else {
        const char *slash = strrchr(s->disc_path, '/');
        const char *bs = strrchr(s->disc_path, '\\');
        if (bs > slash) slash = bs;
        snprintf(out, size, "%s", slash ? slash + 1 : s->disc_path);
    }
}

void mc_size_text(uint64_t bytes, char *out, int size)
{
    double v = (double)bytes;
    const char *unit = "bytes";
    if (bytes >= 1000000000ULL) { v /= 1e9; unit = "GB"; }
    else if (bytes >= 1000000ULL) { v /= 1e6; unit = "MB"; }
    else if (bytes >= 1000ULL) { v /= 1e3; unit = "KB"; }
    else { snprintf(out, size, "%u bytes", (unsigned)bytes); return; }
    snprintf(out, size, "%.*f %s", v < 10 ? 1 : 0, v, unit);
}

void mc_source_line(const mc_source *src, char *out, int size)
{
    if (src->kind == MC_SRC_DRIVE && !src->has_disc) {
        snprintf(out, size, "%s: no disc", src->name);
        return;
    }
    if (!src->checked) {
        snprintf(out, size, "%s: reading...", src->name);
        return;
    }
    if (src->disc.volume[0] && src->disc.version[0])
        snprintf(out, size, "%s  (Mac OS %s)", src->disc.volume, src->disc.version);
    else if (src->disc.volume[0])
        snprintf(out, size, "%s", src->disc.volume);
    else
        snprintf(out, size, "%s", src->name);
}

void mc_source_detail(const mc_source *src, char *out, int size)
{
    if (src->kind == MC_SRC_FILE) snprintf(out, size, "Disc image");
    else if (src->has_disc && src->checked && src->disc.volume[0]) snprintf(out, size, "CD in %s", src->name);
    else snprintf(out, size, "CD drive");
}

void mc_select_source(mc_state *s, int i)
{
    if (i < 0 || i >= s->source_count) return;
    const mc_source *src = &s->sources[i];
    s->source_sel = i;
    snprintf(s->disc_path, sizeof s->disc_path, "%s", src->path);
    s->disc = src->disc;
    s->disc_checked = src->checked && (src->kind == MC_SRC_FILE || src->has_disc);
}

const char *mc_dest_problem(const mc_state *s)
{
    if (!s->dest_count) return "Plug in a USB stick.";
    const mc_dest *d = &s->dests[s->dest_sel];
    if (d->holds_source)
        return d->is_device
             ? "This stick holds the Mac OS disc image or the Media Creator itself, which would be erased. Copy them elsewhere first, or choose another stick."
             : NULL;
    if (s->need_bytes && d->size && d->size < s->need_bytes)
        return d->is_device ? "This stick is too small for EncoreOS. Use one of 2 GB or more."
                            : "There is not enough free space for the ISO image in your home folder.";
    return NULL;
}

void mc_body(const mc_state *s, char *out, int size)
{
    const mc_dest *d = s->dest_count ? &s->dests[s->dest_sel] : NULL;
    switch (s->pane) {
    case MC_WELCOME:
        snprintf(out, size,
                 "Welcome to the EncoreOS Media Creator.\n\n"
                 "This program makes a USB stick or an ISO image that installs EncoreOS on "
                 "a PC: Mac OS 9 from your own install disc, running on the PC with its "
                 "graphics, sound, network and disks.\n\n"
                 "You need a Mac OS 9 install CD (9.0.4 to 9.2.2) in a CD drive, or a disc "
                 "image of one, and a USB stick of 2 GB or more or 2 GB of free disk space.\n\n"
                 "Click Continue to go on.");
        break;
    case MC_DISC:
        if (s->source_count)
            snprintf(out, size,
                     "Put your Mac OS 9 install CD in a CD drive, or click Choose to use a disc "
                     "image (.iso, .img, .toast, .cdr, BIN/CUE). EncoreOS copies the disc to the "
                     "install media unchanged; Mac OS is installed from it when the PC first starts.");
        else
            snprintf(out, size,
                     "Choose the Mac OS install disc to use. EncoreOS copies it to the install "
                     "media unchanged; Mac OS is installed from it when the PC first starts.");
        break;
    case MC_DEST:
        snprintf(out, size,
                 "Choose where to put EncoreOS: a USB stick (everything on it will be "
                 "erased; only removable disks are listed), or an ISO image file to burn "
                 "to a DVD or to start a virtual machine from.");
        break;
    case MC_READY:
        if (d && !d->is_device) {
            const char *a = strrchr(d->path, '/'), *b = strrchr(d->path, '\\');
            const char *file = a > b ? a : b;
            snprintf(out, size,
                     "Click Create to save EncoreOS install media as the ISO image \"%s\", from \"%s\" (Mac OS %s).",
                     file ? file + 1 : d->path, s->disc.volume, s->disc.version);
        } else {
            snprintf(out, size,
                     "Click Create to make EncoreOS install media on \"%s\" from \"%s\" (Mac OS %s).\n\n"
                     "Everything on this disk will be erased.",
                     d ? d->name : "?", s->disc.volume, s->disc.version);
        }
        break;
    case MC_CREATING:
        snprintf(out, size, "Please wait while the install media is created and checked.");
        break;
    case MC_DONE:
        if (s->failed)
            snprintf(out, size, "The install media could not be created.\n\n%s", s->error);
        else if (d && d->is_device)
            snprintf(out, size,
                     "EncoreOS install media is ready on \"%s\", and was checked by reading "
                     "it back.\n\n"
                     "To install EncoreOS, put the stick in the PC and start it from the stick "
                     "(the PC's boot menu key is usually F12, F11, F8 or Esc). Hold down the "
                     "Option (Alt) key while it starts to see the Startup Disk window.",
                     d->name);
        else
            snprintf(out, size,
                     "The ISO image was saved as \"%s\" and checked.\n\n"
                     "Burn it to a DVD, write it to a USB stick, or start a virtual machine "
                     "from it. It starts PCs with BIOS and with UEFI.",
                     d ? d->path : "");
        break;
    default:
        out[0] = 0;
    }
}

const char *mc_continue_label(mc_pane p)
{
    switch (p) {
    case MC_READY: return "Create";
    case MC_CREATING: return "Stop";
    case MC_DONE: return "Quit";
    default: return "Continue";
    }
}

int mc_can_continue(const mc_state *s)
{
    switch (s->pane) {
    case MC_DISC: return s->disc_checked && s->disc.status == MC_DISC_OK;
    case MC_DEST: return s->dest_count > 0 && !mc_dest_problem(s);
    default: return 1;
    }
}

int mc_can_go_back(mc_pane p) { return p == MC_DISC || p == MC_DEST || p == MC_READY; }

void mc_next(mc_state *s)
{
    if (mc_can_continue(s) && s->pane < MC_DONE) s->pane++;
}

void mc_back(mc_state *s)
{
    if (mc_can_go_back(s->pane)) s->pane--;
}

void mc_erase_warning(const mc_state *s, char *out, int size)
{
    snprintf(out, size, "All information on the disk \"%s\" will be lost.",
             s->dest_count ? s->dests[s->dest_sel].name : "?");
}
