/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Mac OS's Open and Save for GTK 3 programs with the older dialog.
 *
 * GTK 3 has two file dialogs: GtkFileChooserNative, which asks the desktop
 * portal and so gets Mac OS's (filechooser.py in the image's usr/lib/encoreos/linux), and the older
 * GtkFileChooserDialog, a window of GTK's own, which LibreOffice, GIMP,
 * Inkscape, Geany and many others use. This library is loaded before GTK
 * (LD_PRELOAD, by linux-run). When a program shows or runs such a window, a
 * GtkFileChooserNative with the same title, folder, name and filters is run
 * in its place; the program gets the response its own button would have
 * given, and the files from the functions it asks the window with.
 *
 * What is lost: widgets a program puts into its dialog (a preview,
 * LibreOffice's "Save with password"). They keep the state they have.
 * Programs that reach GTK without the dynamic linker's help (Python and
 * other languages through GObject introspection) keep GTK's window.
 *
 * It must load into any program: no GTK headers, nothing linked but libc,
 * and everything of GTK looked up when it is there. Not a GTK 3 program, no
 * portal, a dialog it does not understand: the real function, unchanged.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void *P;
typedef struct List { P data; struct List *next, *prev; } List;     /* GSList has no prev: not read */

enum { OPEN, SAVE, SELECT_FOLDER, CREATE_FOLDER };
enum { ACCEPT = -3, DELETE_EVENT = -4, RESP_OK = -5, CANCEL = -6, CLOSE = -7, YES = -8, NO = -9, APPLY = -10 };

static P gtk3(void)
{
    static P h;
    if (!h) h = dlopen("libgtk-3.so.0", RTLD_LAZY | RTLD_NOLOAD);
    return h;
}

/* The function as the program would have had it without us */
static P real(const char *name)
{
    static const char *const libs[] = { "libgtk-3.so.0", "libgtk-4.so.1", "libgtk-x11-2.0.so.0" };
    P f = dlsym(RTLD_NEXT, name);
    for (unsigned i = 0; !f && i < sizeof libs / sizeof *libs; i++) {
        P h = dlopen(libs[i], RTLD_LAZY | RTLD_NOLOAD);
        if (h) {
            f = dlsym(h, name);
            dlclose(h);
        }
    }
    return f;
}

#define REAL(name) ({ static P f_; if (!f_) f_ = real(name); f_; })
/* GTK's, GLib's and GObject's, through GTK's handle (they are its own) */
#define G(ret, name, ...) ((ret (*)(__VA_ARGS__))({ static P f_; if (!f_) f_ = dlsym(gtk3(), #name); f_; }))

#define DATA(o, key) G(P, g_object_get_data, P, const char *)(o, key)
#define SET(o, key, v, del) G(void, g_object_set_data_full, P, const char *, P, P)(o, key, v, del)

static const char kFolder[] = "encoreos-folder", kName[] = "encoreos-name", kFile[] = "encoreos-file",
                  kFiles[] = "encoreos-files", kNative[] = "encoreos-native", kIdle[] = "encoreos-idle";

static int is_a(P o, const char *type)
{
    P t;
    if (!o || !gtk3() || !(t = dlsym(gtk3(), type))) return 0;
    return G(int, g_type_check_instance_is_a, P, size_t)(o, ((size_t (*)(void))t)());
}

static int response_of(P dlg, const int *ids, int n, P *button)
{
    for (int i = 0; i < n; i++)
        if ((*button = G(P, gtk_dialog_get_widget_for_response, P, int)(dlg, ids[i]))) return ids[i];
    return 0;
}

static int accepts(P dlg, P *button)
{
    static const int ids[] = { ACCEPT, RESP_OK, YES, APPLY };
    return response_of(dlg, ids, 4, button);
}

static int cancels(P dlg)
{
    static const int ids[] = { CANCEL, CLOSE, NO };
    P b;
    int r = response_of(dlg, ids, 3, &b);
    return r ? r : DELETE_EVENT;
}

/* A file dialog that we can stand in for */
static int ours(P w)
{
    static int portal = -1;
    P b;
    int act;
    if (portal < 0) {
        const char *e = getenv("GTK_USE_PORTAL");
        portal = e && *e == '1';
    }
    if (!portal || !w || !is_a(w, "gtk_file_chooser_dialog_get_type")) return 0;
    act = G(int, gtk_file_chooser_get_action, P)(w);
    return act >= OPEN && act <= SELECT_FOLDER && accepts(w, &b);
}

static void drop_files(P l)
{
    G(void, g_slist_free_full, P, P)(l, dlsym(gtk3(), "g_object_unref"));
}

/* Does a filter take a file with this ending? */
static int takes(P filter, const char *ending)
{
    char name[80], uri[96];
    struct { int contains; const char *filename, *uri, *display_name, *mime_type; } info = { 1 | 2 | 4, name, uri, name + 1, NULL };
    snprintf(name, sizeof name, "/x.%s", ending);
    snprintf(uri, sizeof uri, "file://%s", name);
    return G(int, gtk_file_filter_filter, P, P)(filter, &info);
}

/* A filter that the portal understands. One that is a function of the
   program's own (LibreOffice's all are) tells nothing and the portal turns
   the question down; it is asked about every ending the system knows. NULL
   if it takes none of them. */
static P readable(P filter)
{
    P v = G(P, gtk_file_filter_to_gvariant, P)(filter), rules = v ? G(P, g_variant_get_child_value, P, size_t)(v, 1) : NULL;
    size_t n = rules ? G(size_t, g_variant_n_children, P)(rules) : 1;
    P f = filter;
    if (rules) G(void, g_variant_unref, P)(rules);
    if (v) G(void, g_variant_unref, P)(v);
    if (n) return f;
    f = G(P, gtk_file_filter_new, void)();
    G(void, gtk_file_filter_set_name, P, const char *)(f, G(const char *, gtk_file_filter_get_name, P)(filter));
    if (takes(filter, "q7x-none")) {
        G(void, gtk_file_filter_add_pattern, P, const char *)(f, "*");
        return f;
    }
    FILE *list = fopen("/usr/share/mime/globs2", "re");                 /* "50:text/plain:*.txt" */
    char line[256], *e;
    while (list && fgets(line, sizeof line, list)) {
        line[strcspn(line, "\n")] = 0;
        if (!(e = strstr(line, ":*.")) || strlen(e + 3) > 40 || strpbrk(e + 3, "*?[:")) continue;
        if (takes(filter, e + 3)) G(void, gtk_file_filter_add_pattern, P, const char *)(f, e + 1), n++;
    }
    if (list) fclose(list);
    if (n) return f;
    G(void, g_object_unref, P)(G(P, g_object_ref_sink, P)(f));
    return NULL;
}

/* --- what the program adds to its dialog: LibreOffice's "Save with
   password", for one. Its check boxes are shown in Mac OS's dialog, by their
   place among them, and get the answers; anything else stays away. */

enum { CHOICES = 8, FOUND = 24 };
struct choices { int n; P box[FOUND]; };

static void find_boxes(P w, struct choices *c)
{
    if (!w || !G(int, gtk_widget_get_visible, P)(w)) return;
    if (is_a(w, "gtk_check_button_get_type") && !is_a(w, "gtk_radio_button_get_type")) {
        const char *s = G(const char *, gtk_button_get_label, P)(w);
        if (s && *s && c->n < FOUND) c->box[c->n++] = w;
    } else if (is_a(w, "gtk_container_get_type"))
        G(void, gtk_container_foreach, P, P, P)(w, (P)find_boxes, c);
}

static void boxes_of(P dlg, struct choices *c)
{
    c->n = 0;
    find_boxes(G(P, gtk_file_chooser_get_extra_widget, P)(dlg), c);
}

/* Which of them can be used with some kind of document: LibreOffice turns
   them off and on as another is chosen, so all are tried. */
static unsigned usable(P dlg, const struct choices *c)
{
    unsigned on = 0, all = (1u << c->n) - 1;
    P was = G(P, gtk_file_chooser_get_filter, P)(dlg), name = DATA(dlg, kName);
    List *l = NULL, *i;
    for (int b = 0; b < c->n; b++) if (G(int, gtk_widget_is_sensitive, P)(c->box[b])) on |= 1u << b;
    if (on == all || !was) return on;
    if (name) name = G(P, g_strdup, const char *)(name);
    G(P, g_object_ref, P)(was);
    for (i = l = G(P, gtk_file_chooser_list_filters, P)(dlg); i && on != all; i = i->next) {
        G(void, gtk_file_chooser_set_filter, P, P)(dlg, i->data);
        for (int b = 0; b < c->n; b++) if (G(int, gtk_widget_is_sensitive, P)(c->box[b])) on |= 1u << b;
    }
    G(void, g_slist_free, P)(l);
    G(void, gtk_file_chooser_set_filter, P, P)(dlg, was);
    G(void, g_object_unref, P)(was);
    if (name) SET(dlg, kName, name, dlsym(gtk3(), "g_free"));
    return on;
}

static void add_choices(P dlg, P n)
{
    struct choices c;
    unsigned on;
    int given = 0;
    boxes_of(dlg, &c);
    on = c.n ? usable(dlg, &c) : 0;
    for (int i = 0; i < c.n && given < CHOICES; i++) {
        char id[16];
        if (!(on & 1u << i)) continue;
        given++;
        snprintf(id, sizeof id, "box%d", i);
        G(void, gtk_file_chooser_add_choice, P, const char *, const char *, const char **, const char **)
            (n, id, G(const char *, gtk_button_get_label, P)(c.box[i]), NULL, NULL);
        G(void, gtk_file_chooser_set_choice, P, const char *, const char *)
            (n, id, G(int, gtk_toggle_button_get_active, P)(c.box[i]) ? "true" : "false");
    }
}

/* The answers, and which of the program's filters was on */
static void take_choices(P dlg, P n)
{
    struct choices c;
    P now = G(P, gtk_file_chooser_get_filter, P)(n);
    const char *name = now ? G(const char *, gtk_file_filter_get_name, P)(now) : NULL;
    List *l = G(P, gtk_file_chooser_list_filters, P)(dlg);
    for (List *i = l; i && name; i = i->next) {
        const char *s = G(const char *, gtk_file_filter_get_name, P)(i->data);
        if (i->data == now || (s && !strcmp(s, name))) {
            if (G(P, gtk_file_chooser_get_filter, P)(dlg) != i->data) G(void, gtk_file_chooser_set_filter, P, P)(dlg, i->data);
            break;
        }
    }
    G(void, g_slist_free, P)(l);
    boxes_of(dlg, &c);
    for (int i = 0; i < c.n; i++) {
        char id[16];
        const char *v;
        snprintf(id, sizeof id, "box%d", i);
        /* not with the kind that was chosen: as if it had not been asked */
        if ((v = G(const char *, gtk_file_chooser_get_choice, P, const char *)(n, id)) && G(int, gtk_widget_is_sensitive, P)(c.box[i]))
            G(void, gtk_toggle_button_set_active, P, int)(c.box[i], !strcmp(v, "true"));
    }
}

static P make(P dlg, int modal)
{
    P button, n, x, l;
    int multiple = 0, act = G(int, gtk_file_chooser_get_action, P)(dlg);
    const char *label;
    accepts(dlg, &button);
    label = is_a(button, "gtk_button_get_type") ? G(const char *, gtk_button_get_label, P)(button) : NULL;
    if (label && !strncmp(label, "gtk-", 4)) label = NULL;              /* a stock name, not words */
    n = G(P, gtk_file_chooser_native_new, const char *, P, int, const char *, const char *)
        (G(const char *, gtk_window_get_title, P)(dlg), G(P, gtk_window_get_transient_for, P)(dlg), act, label, NULL);
    if (!n) return NULL;
    G(void, gtk_native_dialog_set_modal, P, int)(n, modal || G(int, gtk_window_get_modal, P)(dlg));
    G(void, g_object_get, P, const char *, ...)(dlg, "select-multiple", &multiple, NULL);
    G(void, gtk_file_chooser_set_select_multiple, P, int)(n, multiple);
    G(void, gtk_file_chooser_set_local_only, P, int)(n, 1);
    if ((x = DATA(dlg, kFolder))) G(int, gtk_file_chooser_set_current_folder_file, P, P, P)(n, x, NULL);
    if ((x = DATA(dlg, kFile))) G(int, gtk_file_chooser_set_file, P, P, P)(n, x, NULL);
    if (act == SAVE && (x = DATA(dlg, kName))) G(void, gtk_file_chooser_set_current_name, P, const char *)(n, x);
    add_choices(dlg, n);
    l = G(P, gtk_file_chooser_list_filters, P)(dlg);
    x = G(P, gtk_file_chooser_get_filter, P)(dlg);
    for (List *i = l; i; i = i->next) {
        P f = readable(i->data);
        if (!f) continue;
        G(void, gtk_file_chooser_add_filter, P, P)(n, f);
        if (i->data == x) G(void, gtk_file_chooser_set_filter, P, P)(n, f);
    }
    G(void, g_slist_free, P)(l);
    return n;
}

/* The answer: the files stay with the program's dialog */
static int answer(P dlg, P n, int response)
{
    P b;
    if (response != ACCEPT) return cancels(dlg);
    take_choices(dlg, n);
    SET(dlg, kFiles, ((P (*)(P))REAL("gtk_file_chooser_get_files"))(n), (P)drop_files);
    return accepts(dlg, &b);
}

static void responded(P n, int response, P dlg)
{
    int r;
    if (DATA(dlg, kNative) != n) return;
    r = answer(dlg, n, response);
    G(P, g_object_ref, P)(dlg);
    SET(dlg, kNative, NULL, NULL);                                      /* lets go of n */
    G(void, gtk_dialog_response, P, int)(dlg, r);
    G(void, g_object_unref, P)(dlg);
}

static void gone(P n)
{
    G(void, gtk_native_dialog_destroy, P)(n);
    G(void, g_object_unref, P)(n);
}

static int start(P dlg)
{
    P n;
    SET(dlg, kIdle, NULL, NULL);
    if (DATA(dlg, kNative) || !(n = make(dlg, 0))) return 0;
    SET(dlg, kFiles, NULL, NULL);
    SET(dlg, kNative, n, (P)gone);
    G(unsigned long, g_signal_connect_data, P, const char *, P, P, P, int)(n, "response", (P)responded, dlg, NULL, 0);
    G(void, gtk_native_dialog_show, P)(n);
    return 0;                                                           /* G_SOURCE_REMOVE */
}

/* Shown without gtk_dialog_run, or before it: a moment later, when it is
   known which */
static int shown(P w)
{
    if (!ours(w)) return 0;
    if (!DATA(w, kIdle) && !DATA(w, kNative)) {
        /* the dialog lives until then: the source holds it */
        unsigned id = G(unsigned, g_idle_add_full, int, P, P, P)(0, (P)start, G(P, g_object_ref, P)(w), dlsym(gtk3(), "g_object_unref"));
        SET(w, kIdle, (P)(size_t)id, NULL);
    }
    return 1;
}

int gtk_dialog_run(P dlg)
{
    P n;
    int r;
    if (!ours(dlg) || !(n = make(dlg, 1))) return ((int (*)(P))REAL("gtk_dialog_run"))(dlg);
    if (DATA(dlg, kIdle)) {
        G(int, g_source_remove, unsigned)((unsigned)(size_t)DATA(dlg, kIdle));
        SET(dlg, kIdle, NULL, NULL);
    }
    SET(dlg, kFiles, NULL, NULL);
    G(P, g_object_ref, P)(dlg);
    r = answer(dlg, n, G(int, gtk_native_dialog_run, P)(n));
    gone(n);
    /* as gtk_dialog_run does, for who listens to it */
    G(void, gtk_dialog_response, P, int)(dlg, r);
    G(void, g_object_unref, P)(dlg);
    return r;
}

void gtk_widget_show(P w)
{
    if (!shown(w)) ((void (*)(P))REAL("gtk_widget_show"))(w);
}

void gtk_widget_show_all(P w)
{
    if (!shown(w)) ((void (*)(P))REAL("gtk_widget_show_all"))(w);
}

void gtk_window_present(P w)
{
    if (!shown(w)) ((void (*)(P))REAL("gtk_window_present"))(w);
}

void gtk_window_present_with_time(P w, unsigned t)
{
    if (!shown(w)) ((void (*)(P, unsigned))REAL("gtk_window_present_with_time"))(w, t);
}

/* --- what the program tells its dialog: GTK reads it from a window that is
   never shown only in part, so it is noted here, too ------------------------ */

static void note(P c, const char *key, P file)
{
    if (is_a(c, "gtk_file_chooser_dialog_get_type")) SET(c, key, file, file ? dlsym(gtk3(), "g_object_unref") : NULL);
    else if (file) G(void, g_object_unref, P)(file);
}

#define PATH(s) (gtk3() && (s) ? G(P, g_file_new_for_path, const char *)(s) : NULL)
#define URI(s) (gtk3() && (s) ? G(P, g_file_new_for_uri, const char *)(s) : NULL)
#define REF(o) (gtk3() && (o) ? G(P, g_object_ref, P)(o) : NULL)

/* GTK 4 has set_current_folder with other arguments, a GFile and where to put
   an error: nothing is read from them there, and the third is handed on */
#define SETTER(name, key, arg, file) \
    int name(P c, arg v, P e) { note(c, key, file(v)); return ((int (*)(P, arg, P))REAL(#name))(c, v, e); }
SETTER(gtk_file_chooser_set_current_folder, kFolder, const char *, PATH)
SETTER(gtk_file_chooser_set_current_folder_uri, kFolder, const char *, URI)
SETTER(gtk_file_chooser_set_filename, kFile, const char *, PATH)
SETTER(gtk_file_chooser_set_uri, kFile, const char *, URI)
SETTER(gtk_file_chooser_select_filename, kFile, const char *, PATH)
SETTER(gtk_file_chooser_select_uri, kFile, const char *, URI)

int gtk_file_chooser_set_current_folder_file(P c, P f, P e)
{
    note(c, kFolder, REF(f));
    return ((int (*)(P, P, P))REAL("gtk_file_chooser_set_current_folder_file"))(c, f, e);
}

int gtk_file_chooser_set_file(P c, P f, P e)
{
    /* GTK 4 has one of this name, with the same arguments */
    note(c, kFile, REF(f));
    return ((int (*)(P, P, P))REAL("gtk_file_chooser_set_file"))(c, f, e);
}

void gtk_file_chooser_set_current_name(P c, const char *s)
{
    if (s && is_a(c, "gtk_file_chooser_dialog_get_type"))
        SET(c, kName, G(P, g_strdup, const char *)(s), dlsym(gtk3(), "g_free"));
    ((void (*)(P, const char *))REAL("gtk_file_chooser_set_current_name"))(c, s);
}

/* --- what it asks ----------------------------------------------------------- */

static List *chosen(P c)
{
    return c && gtk3() && is_a(c, "gtk_file_chooser_dialog_get_type") ? DATA(c, kFiles) : NULL;
}

static P path_of(P f) { return G(P, g_file_get_path, P)(f); }
static P uri_of(P f) { return G(P, g_file_get_uri, P)(f); }
static P file_of(P f) { return G(P, g_object_ref, P)(f); }

static P all(List *l, P (*of)(P))
{
    P out = NULL;
    for (; l; l = l->next) out = G(P, g_slist_append, P, P)(out, of(l->data));
    return out;
}

static P folder(List *l, P (*of)(P))
{
    P up = G(P, g_file_get_parent, P)(l->data), r = NULL;
    if (up) {
        r = of(up);
        G(void, g_object_unref, P)(up);
    }
    return r;
}

#define GETTER(name, answer) \
    P name(P c) { List *l = chosen(c); return l ? answer : ((P (*)(P))REAL(#name))(c); }
GETTER(gtk_file_chooser_get_filename, path_of(l->data))
GETTER(gtk_file_chooser_get_uri, uri_of(l->data))
GETTER(gtk_file_chooser_get_file, file_of(l->data))
GETTER(gtk_file_chooser_get_filenames, all(l, path_of))
GETTER(gtk_file_chooser_get_uris, all(l, uri_of))
GETTER(gtk_file_chooser_get_files, all(l, file_of))

/* After Cancel too: GTK's window knows its folder only once it was shown */
static P where(P c, P known, P (*of)(P))
{
    P f;
    if (!known && is_a(c, "gtk_file_chooser_dialog_get_type") && (f = DATA(c, kFolder))) return of(f);
    return known;
}

#define WHERE(name, of) \
    P name(P c) { List *l = chosen(c); return l ? folder(l, of) : where(c, ((P (*)(P))REAL(#name))(c), of); }
WHERE(gtk_file_chooser_get_current_folder, path_of)
WHERE(gtk_file_chooser_get_current_folder_uri, uri_of)
WHERE(gtk_file_chooser_get_current_folder_file, file_of)

P gtk_file_chooser_get_current_name(P c)
{
    List *l = chosen(c);
    return l ? G(P, g_file_get_basename, P)(l->data) : ((P (*)(P))REAL("gtk_file_chooser_get_current_name"))(c);
}
