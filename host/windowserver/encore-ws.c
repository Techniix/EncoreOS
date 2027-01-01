/*
 * encore-ws — the EncoreOS window server for Linux apps.
 *
 * Copyright (c) 2026 Techniix. MIT licence (see LICENSE).
 *
 * Linux apps on EncoreOS appear as ordinary Mac OS 9 windows: the frame,
 * title bar, close box, zoom box and grow box are drawn by Apple's own
 * WDEF inside Mac OS, and only the app's content comes from Linux
 * (docs/design/seamless-linux-apps.md, stage 1). This program is the
 * Linux half of that. It is a Wayland compositor built on wlroots that
 * never shows anything itself:
 *
 *   - every xdg toplevel and every popup is a separate "window" with its
 *     own headless wlr_output, sized to the window's geometry (CSD
 *     shadows are cropped away) and scaled by EncoreOS's "Size of items";
 *     clients therefore render at the physical resolution the PC screen
 *     will show, and the scene graph tells each surface which scale to
 *     use (wl_surface.preferred_buffer_scale and fractional-scale-v1);
 *   - each output's frames are copied into a shared-memory file
 *     (/dev/shm/encore-ws.<id>, format below) that macrt composites
 *     straight onto the PC screen inside the Mac proxy window's content
 *     rectangle;
 *   - a line-based control socket tells the Mac side about windows
 *     (new, title, app id, size, damage, cursor, close) and takes input,
 *     focus, resize and placement back.
 *
 * Server-side decorations are requested through both xdg-decoration and
 * the KDE server-decoration protocol so toolkits that honour them (Qt,
 * GTK 3, SDL, most others) draw no title bar of their own; the Mac WDEF
 * is the only frame. Toolkits that insist on client-side decorations are
 * cropped to their window geometry.
 *
 * Window frame file (all fields little-endian uint32):
 *   0 magic 'EWS1'   4 width px   8 height px   12 stride bytes
 *   16 sequence      20 scale*1000  24..31 reserved
 *   32.. pixels, B G R A per pixel (DRM ARGB8888), premultiplied
 * The sequence is bumped after the pixels are written; a reader copies
 * the damage rectangle reported on the socket after it sees the bump.
 *
 * Control protocol: one command or event per line, fields separated by
 * single spaces, text fields last and percent-encoded (%25, %0A, %20).
 *
 * Events (server -> Mac):
 *   hello 1
 *   new ID toplevel
 *   new ID popup PARENT X Y          position in points relative to the
 *                                    parent's content origin
 *   title ID TEXT                    app ID TEXT [SESSION]
 *   size ID WIDTH HEIGHT PXW PXH PATH
 *   menubar ID BUS PATH [WINDOW]     the window's menus on the app's own
 *                                    D-Bus session (org.gtk.Menus)
 *   frame ID SEQ X Y W H             damaged pixel rectangle
 *   cursor ID NAME                   a cursor-shape-v1 name, or "none"
 *   cursor ID image HX HY PIXELS     the app's own picture (wscursor.h)
 *   wants ID minimise|maximise|fullscreen|move|resize
 *   gone ID
 *   focused ID                       after "hello": the window in front, for
 *                                    a Mac side that starts anew
 *   dragging files PATH ...          an app's drag has begun, with these files
 *   dragging text TEXT               or this text, for when it leaves the
 *                                    Linux windows
 *   refused ID                       nothing there took what was dropped
 *   failed DESKTOP-ID REASON         a launch did not start
 *   clip TEXT                        a Linux app copied text
 *   styled TEXT                      the same, and how it looks is in
 *                                    $XDG_RUNTIME_DIR/clip-linux.html
 *   picture                          a Linux app copied a picture: it is in
 *                                    $XDG_RUNTIME_DIR/picture-linux.png
 *
 * Commands (Mac -> server):
 *   screen W H                       Mac screen size in points
 *   scale S                          points -> pixels (e.g. 1.5)
 *   place ID X Y                     content origin on the Mac screen
 *   configure ID W H                 Mac resized the window
 *   focus ID                         window became frontmost (0 = none)
 *   close ID                         close box clicked
 *   kill ID                          end the app that has this window, now
 *                                    (Force Quit)
 *   motion ID X Y                    pointer in points, content-relative
 *   button CODE 0|1                  Linux button code (BTN_LEFT = 272)
 *   axis DX DY                       scroll, in lines
 *   key CODE 0|1                     Linux key code (KEY_A = 30)
 *   leave                            pointer left all Linux windows
 *   launch DESKTOP-ID [FILE ...]     start an installed app (its
 *                                    .desktop file's Exec=), with
 *                                    documents to open (absolute paths)
 *
 *   drop ID X Y files FILE ...       files dragged onto the window (absolute
 *   drop ID X Y text TEXT            paths), or text, let go there; "refused
 *                                    ID" comes back when the app takes
 *                                    neither
 *   char CODE                        type this character (Unicode), which
 *                                    Mac OS composed (dead keys, Option)
 *   clip TEXT                        text copied in Mac OS
 *   styled TEXT                      the same, and how it looks is in
 *                                    $XDG_RUNTIME_DIR/clip-mac.html
 *   picture                          a picture copied in Mac OS, in
 *                                    $XDG_RUNTIME_DIR/picture-mac.png
 *
 * Native surfaces (the native-surface socket, -n): EncoreOS's native
 * x86-64 applications draw with the GPU into a Wayland toplevel of their
 * own and show it inside their own Mac window (docs/design/native-apps.md,
 * "Native surfaces"). Each program connects to the native socket and
 * claims a token; its toplevels whose app id is "encoreos.native.TOKEN"
 * are then never announced to the Mac side (no proxy window): their
 * events (new, size, frame, gone...) go to the claiming connection, which
 * places and sizes them itself with the same commands:
 *   claim TOKEN                      (native socket only, first line;
 *                                    answered "claimed" or "taken")
 *   place ID X Y   configure ID W H   close ID
 * Any other command on the native socket is ignored, and so is a command
 * for a window the connection does not own.
 */
#define _GNU_SOURCE
#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <signal.h>
#include <dirent.h>
#include <math.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <drm_fourcc.h>
#include <wayland-server-core.h>
#include <xkbcommon/xkbcommon.h>

#include <wlr/backend.h>
#include <wlr/backend/headless.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor_shape_v1.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_fractional_scale_v1.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_primary_selection.h>
#include <wlr/types/wlr_primary_selection_v1.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_server_decoration.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_viewporter.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/log.h>
#ifdef ENCORE_WS_XWAYLAND
#include <wlr/xwayland.h>
#endif

#include "gtkshell.h"
#include "wscursor.h"
#include "wsproto.h"

/* Each window gets its own stretch of scene space so outputs never
 * overlap; 1 << 15 points leaves room for any real window. */
#define REGION 32768
#define FRAME_HEADER 32

struct server;

struct win {
	struct wl_list link;
	struct server *srv;
	unsigned id;
	bool popup;
	struct wlr_xdg_surface *xs;
	struct win *parent;              /* popups only */
	/* of its own: a scene takes no more than 64 outputs (wlroots asserts
	 * it), and X11 apps make dozens of windows that are never shown */
	struct wlr_scene *scene;
	struct wlr_scene_tree *holder;   /* ours: places the window's region */
	struct wlr_scene_tree *tree;     /* wlroots': origin = window geometry */
	struct wlr_output *output;
	struct wlr_scene_output *so;
	int ox, oy;                      /* region origin, scene points */
	struct wlr_box geo;              /* last reported window geometry */
	int pw, ph;                      /* output size in pixels */
	int place_x, place_y;            /* content origin on Mac screen */
	bool placed;                     /* the Mac side has placed it */
	bool mapped, announced;
	bool full;                       /* next copy must be the whole frame */
	int fd;
	uint8_t *map;
	size_t map_len;
	uint32_t seq;
	char path[128];
	char menubar[660];               /* "BUS PATH" or "BUS PATH WINDOW", encoded: where the app's menus are */

	struct wl_listener map_l, unmap_l, commit_l, destroy_l;
	struct wl_listener title_l, appid_l, frame_l;
	struct wl_listener parent_l; /* a dialog: its toplevel has a parent */
	struct wl_listener req_min_l, req_max_l, req_full_l, req_move_l,
		req_resize_l, tl_destroy_l;
	bool tl_gone; /* the toplevel role went before the surface */

#ifdef ENCORE_WS_XWAYLAND
	/* X11 windows (Xwayland): xs is NULL and xw is set instead */
	struct wlr_xwayland_surface *xw;
	struct wl_listener x_assoc_l, x_dissoc_l, x_destroy_l, x_conf_l,
		x_title_l, x_class_l, x_geo_l;
	bool x_surface_listening;        /* map/unmap/commit attached */
	bool x_announced;                /* "new" sent */
	int x_dx, x_dy;                  /* popup: offset announced */
#endif
};

#ifdef ENCORE_WS_XWAYLAND
#define IS_X(w) ((w)->xw != NULL)
#else
#define IS_X(w) false
#endif

/* F13 to F24: keys Mac OS never sends, for characters it composed */
#define N_SPARE 12
#define SPARE_CODE 183

struct server {
#ifdef ENCORE_WS_XWAYLAND
	struct wlr_output *screen_output; /* the Mac screen's size, for X's root */
#endif
	struct wl_display *display;
	struct wl_event_loop *loop;
	struct wlr_backend *backend;
	struct wlr_renderer *renderer;
	struct wlr_allocator *allocator;
	struct wlr_xdg_shell *xdg;
	struct wlr_seat *seat;
	struct wlr_keyboard kb;
	struct wl_list wins;
	unsigned next_id;
	float scale;
	int screen_w, screen_h;
	struct win *pointer_win;
	struct win *focus_win;

	int listen_fd, client_fd;
	struct wl_event_source *listen_src, *client_src;
	/* native surfaces (-n): connections of native applications */
	int nlisten_fd;
	struct wl_event_source *nlisten_src;
	struct native_client {
		int fd;
		struct wl_event_source *src;
		char token[64];
		char in[1024];
		size_t inlen;
	} native[16];
	/* the display side (macrt): where windows are and when they change */
	int dlisten_fd, dclient_fd;
	struct wl_event_source *dlisten_src, *dclient_src;
	char dinbuf[256];
	size_t dinlen;
	/* Mac commands; big enough for a "clip" line (WS_CLIP_MAX bytes of
	 * text, up to three bytes each once encoded) */
	char inbuf[3 * WS_CLIP_MAX + 64];
	size_t inlen;
	/* the clipboard: a Linux app's selection being read for Mac OS */
	struct wlr_data_source *clip_reading;

	/* the keyboard layout, and the characters on its spare keys */
	char layout[128];
	uint32_t spare[N_SPARE];
	int spare_next;
	int clip_fd;
	struct wl_event_source *clip_src;
	char *clip_buf;
	size_t clip_len, clip_cap;
	bool clip_picture;      /* a PNG file, not text */
	bool clip_html;         /* the text's HTML, read after it */
	const char *clip_rich;  /* how the app offers it: as HTML, or RTF */
	char *clip_text;        /* the text, encoded, while its HTML is read */
	struct wl_event_source *clip_timer;
	struct wl_listener set_sel, clip_reading_destroy;

#ifdef ENCORE_WS_XWAYLAND
	struct wlr_xwayland *xwayland;
	struct wl_listener new_xsurface;
#endif
	struct wl_listener new_toplevel, new_popup, new_deco, kb_key, kb_mods,
		set_cursor, set_shape, req_set_sel, req_set_psel;
	struct wlr_cursor_shape_manager_v1 *shapes;
	/* the pointer picture of the app under the pointer */
	struct wlr_surface *cursor_surface;
	struct wl_listener cursor_commit, cursor_destroy;
	struct wl_event_source *cursor_timer;
	bool cursor_waiting;
	/* something of Mac OS's being dropped on a window */
	struct wlr_drag *drag;
	struct wl_listener drag_destroy;
	/* a drag that an app started, in its own windows or to another's */
	struct wlr_drag *app_drag;
	struct wl_listener req_start_drag, app_drag_destroy;
	int give_fd;                    /* what it carries, being read */
	struct wl_event_source *give_src;
	char *give_buf;
	size_t give_len;
	bool give_files;
	struct wl_event_source *drag_timer;
	unsigned drag_win;
	double drag_x, drag_y;
	int drag_tries;
	int cursor_hx, cursor_hy;
	uint32_t cursor_ms;             /* when the last one was sent */
	char cursor_sent[WSC_MAX + 32]; /* that event */
	struct wlr_xdg_decoration_manager_v1 *deco;
};

static uint32_t now_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

/* ---------------------------------------------------------------- events */

static void write_line(int fd, const char *line, int n) {
	/* Both readers read continuously; a short or failed write means the
	 * reader went away, which its read side notices and handles. */
	ssize_t off = 0;
	while (off < n) {
		ssize_t w = write(fd, line + off, n - off);
		if (w < 0 && errno == EINTR)
			continue;
		if (w < 0 && errno == EAGAIN) {
			/* a long line (the clipboard) filled the socket: give
			 * the reader a moment rather than cut the line */
			struct pollfd pf = { .fd = fd, .events = POLLOUT };
			if (poll(&pf, 1, 2000) > 0)
				continue;
			break;
		}
		if (w <= 0)
			break;
		off += w;
	}
}

static int format_line(char *line, size_t cap, const char *fmt, va_list ap) {
	int n = vsnprintf(line, cap - 1, fmt, ap);
	if (n < 0)
		return 0;
	if (n > (int)cap - 2)
		n = cap - 2;
	line[n++] = '\n';
	return n;
}

static int native_owner(struct server *s, unsigned id);

/* An event for the Mac side (control socket), or for the native
 * application that owns the window it is about. */
static void emit(struct server *s, const char *fmt, ...) {
	char line[1024];
	va_list ap;
	va_start(ap, fmt);
	int n = format_line(line, sizeof line, fmt, ap);
	va_end(ap);
	if (getenv("ENCORE_WS_TRACE"))
		fwrite(line, 1, n, stderr);
	/* window events name the window second: "new 7 toplevel" */
	unsigned id = 0;
	const char *sp = strchr(line, ' ');
	if (sp && strncmp(line, "hello", 5) && strncmp(line, "failed", 6) &&
	    strncmp(line, "clip", 4) && strncmp(line, "styled", 6) &&
	    strncmp(line, "picture", 7))
		id = (unsigned)strtoul(sp + 1, NULL, 10);
	int nc = id ? native_owner(s, id) : -1;
	if (nc >= 0) {
		write_line(s->native[nc].fd, line, n);
		return;
	}
	if (s->client_fd >= 0)
		write_line(s->client_fd, line, n);
}

/* An event for the display side (macrt's compositor). */
static void emit_display(struct server *s, const char *fmt, ...) {
	char line[512];
	va_list ap;
	if (s->dclient_fd < 0)
		return;
	va_start(ap, fmt);
	int n = format_line(line, sizeof line, fmt, ap);
	va_end(ap);
	write_line(s->dclient_fd, line, n);
}

/* Where a placed window is for the compositor: content origin on the Mac
 * screen and size in points, and its frame file. */
static void show_window(struct win *w) {
	if (w->placed && w->announced)
		emit_display(w->srv, "show %u %d %d %d %d %s", w->id, w->place_x,
			w->place_y, w->geo.width, w->geo.height, w->path);
}

static void emit_text(struct server *s, const char *ev, unsigned id,
		const char *text) {
	char enc[768];
	ws_encode(text ? text : "", enc, sizeof enc);
	emit(s, "%s %u %s", ev, id, enc);
}

static pid_t pid_of(struct win *w);

/* "app ID TEXT SESSION": what the window calls its app, and the app that was
 * opened (linux-run's ENCOREOS_APP), which is often all there is to go by:
 * GTK 3 names a window after the program's file. */
static void emit_app(struct server *s, struct win *w, const char *text) {
	static const char want[] = "ENCOREOS_APP=";
	char path[40], name[768], session[300] = "", *line = NULL;
	size_t size = 0;
	pid_t pid = pid_of(w);
	snprintf(path, sizeof path, "/proc/%d/environ", (int)pid);
	FILE *f = pid > 1 ? fopen(path, "re") : NULL;
	while (f && !session[0] && getdelim(&line, &size, 0, f) > 0)
		if (!strncmp(line, want, sizeof want - 1))
			ws_encode(line + sizeof want - 1, session, sizeof session);
	free(line);
	if (f)
		fclose(f);
	ws_encode(text ? text : "", name, sizeof name);
	emit(s, "app %u %s%s%s", w->id, name, session[0] ? " " : "", session);
}

/* --------------------------------------------------------- frame buffers */

static void unmap_frames(struct win *w) {
	if (w->map)
		munmap(w->map, w->map_len);
	if (w->fd >= 0)
		close(w->fd);
	w->map = NULL;
	w->fd = -1;
}

static bool map_frames(struct win *w, int pw, int ph) {
	size_t stride = (size_t)pw * 4;
	size_t len = FRAME_HEADER + stride * ph;
	if (w->fd < 0) {
		/* ENCORE_WS_FRAMES: another directory for the frame files
		 * (tests across containers); /dev/shm normally */
		const char *dir = getenv("ENCORE_WS_FRAMES");
		snprintf(w->path, sizeof w->path, "%s/encore-ws.%d.%u",
			dir ? dir : "/dev/shm", (int)getpid(), w->id);
		w->fd = open(w->path, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
		if (w->fd < 0)
			return false;
	}
	if (w->map)
		munmap(w->map, w->map_len);
	w->map = NULL;
	if (ftruncate(w->fd, len) < 0)
		return false;
	/* Reserve the pages now: on a full /dev/shm a write into a sparse
	 * frame file would kill the window server with SIGBUS (found with
	 * stale test files); without the room the window is just not
	 * shown. File systems that cannot reserve are taken as they are. */
	int fe = posix_fallocate(w->fd, 0, (off_t)len);
	if (fe != 0 && fe != EOPNOTSUPP && fe != EINVAL) {
		fprintf(stderr, "encore-ws: no room for window %u's frames (%s)\n", w->id, strerror(fe));
		return false;
	}
	w->map = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, w->fd, 0);
	if (w->map == MAP_FAILED) {
		w->map = NULL;
		return false;
	}
	w->map_len = len;
	/* The scene's damage is relative to its own last frame; a new file
	 * holds nothing yet, so the next copy must be complete. */
	w->full = true;
	uint32_t *h = (uint32_t *)w->map;
	h[0] = 0x31535745; /* "EWS1" */
	h[1] = pw;
	h[2] = ph;
	h[3] = stride;
	h[4] = w->seq;
	h[5] = (uint32_t)lroundf(w->srv->scale * 1000);
	return true;
}

/* ---------------------------------------------------------------- sizing */

/* The window's region in scene space. wlroots' xdg scene tree already
 * puts the window geometry (not the CSD shadow) at the tree's origin, and
 * moves a popup's tree to its position in the parent; our holder tree
 * cancels that so every window's geometry starts exactly at its region
 * origin, and the output covers only that geometry. */
static void layout_window(struct win *w) {
	struct wlr_box g = { 0 };
	if (!w->tree)
		return;
#ifdef ENCORE_WS_XWAYLAND
	if (IS_X(w)) {
		/* an X window's surface is its whole window: no CSD margin */
		g.width = w->xw->width;
		g.height = w->xw->height;
		if (w->xw->surface && (g.width <= 0 || g.height <= 0)) {
			g.width = w->xw->surface->current.width;
			g.height = w->xw->surface->current.height;
		}
	} else
#endif
	{
		g = w->xs->geometry;
		if (g.width <= 0 || g.height <= 0) {
			g.width = w->xs->surface->current.width;
			g.height = w->xs->surface->current.height;
		}
	}
	if (g.width <= 0 || g.height <= 0)
		return;
#ifdef ENCORE_WS_XWAYLAND
	if (IS_X(w) && !w->x_announced)
		return; /* a helper window the Mac never hears of */
#endif
	int hx = w->ox - w->tree->node.x, hy = w->oy - w->tree->node.y;
	if (hx != w->holder->node.x || hy != w->holder->node.y) {
		wlr_scene_node_set_position(&w->holder->node, hx, hy);
		w->full = true;
	}

	int pw = (int)ceilf(g.width * w->srv->scale);
	int ph = (int)ceilf(g.height * w->srv->scale);
	bool resized = pw != w->pw || ph != w->ph ||
		g.width != w->geo.width || g.height != w->geo.height;
	w->geo = g;
	if (!resized && w->announced)
		return;

	struct wlr_output_state st;
	wlr_output_state_init(&st);
	wlr_output_state_set_custom_mode(&st, pw, ph, 0);
	wlr_output_state_set_scale(&st, w->srv->scale);
	wlr_output_state_set_enabled(&st, true);
	bool ok = wlr_output_commit_state(w->output, &st);
	wlr_output_state_finish(&st);
	if (!ok) {
		wlr_log(WLR_ERROR, "window %u: cannot size output %dx%d", w->id,
			pw, ph);
		return;
	}
	w->pw = pw;
	w->ph = ph;
	if (!map_frames(w, pw, ph)) {
		wlr_log(WLR_ERROR, "window %u: cannot map %s", w->id, w->path);
		return;
	}
	emit(w->srv, "size %u %d %d %d %d %s", w->id, g.width, g.height, pw, ph,
		w->path);
	w->announced = true;
	show_window(w);
	wlr_output_schedule_frame(w->output);
}

/* Popups may go anywhere on the Mac screen but not off it. */
static void unconstrain_popup(struct win *w) {
	struct win *top = w;
	while (top->parent)
		top = top->parent;
	struct server *s = w->srv;
	if (s->screen_w <= 0 || !w->xs->popup)
		return;
	struct wlr_box box = { -top->place_x, -top->place_y, s->screen_w,
		s->screen_h };
	wlr_xdg_popup_unconstrain_from_box(w->xs->popup, &box);
}

/* ------------------------------------------------------- output frames */

static void on_frame(struct wl_listener *l, void *data) {
	(void)data;
	struct win *w = wl_container_of(l, w, frame_l);
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);

	if (!w->mapped || !w->map || !wlr_scene_output_needs_frame(w->so)) {
		wlr_scene_output_send_frame_done(w->so, &now);
		return;
	}
	struct wlr_output_state st;
	wlr_output_state_init(&st);
	if (!wlr_scene_output_build_state(w->so, &st, NULL) || !st.buffer) {
		wlr_output_state_finish(&st);
		return;
	}

	pixman_box32_t ext = { 0, 0, w->pw, w->ph };
	if ((st.committed & WLR_OUTPUT_STATE_DAMAGE) && !w->full)
		ext = *pixman_region32_extents(&st.damage);
	w->full = false;
	if (ext.x1 < 0) ext.x1 = 0;
	if (ext.y1 < 0) ext.y1 = 0;
	if (ext.x2 > w->pw) ext.x2 = w->pw;
	if (ext.y2 > w->ph) ext.y2 = w->ph;

	void *src;
	uint32_t fmt;
	size_t sstride;
	if (ext.x2 > ext.x1 && ext.y2 > ext.y1 &&
			wlr_buffer_begin_data_ptr_access(st.buffer,
				WLR_BUFFER_DATA_PTR_ACCESS_READ, &src, &fmt, &sstride)) {
		int bw = st.buffer->width < w->pw ? st.buffer->width : w->pw;
		int bh = st.buffer->height < w->ph ? st.buffer->height : w->ph;
		if (ext.x2 > bw) ext.x2 = bw;
		if (ext.y2 > bh) ext.y2 = bh;
		size_t dstride = (size_t)w->pw * 4;
		uint8_t *dst = w->map + FRAME_HEADER;
		bool argb = fmt == DRM_FORMAT_ARGB8888 || fmt == DRM_FORMAT_XRGB8888;
		for (int y = ext.y1; y < ext.y2; y++) {
			const uint8_t *sr = (const uint8_t *)src + y * sstride + ext.x1 * 4;
			uint8_t *dr = dst + y * dstride + ext.x1 * 4;
			int n = ext.x2 - ext.x1;
			if (argb) {
				memcpy(dr, sr, (size_t)n * 4);
				if (fmt == DRM_FORMAT_XRGB8888)
					for (int x = 0; x < n; x++)
						dr[x * 4 + 3] = 0xff;
			} else { /* ABGR/XBGR: swap red and blue */
				for (int x = 0; x < n; x++) {
					dr[x * 4 + 0] = sr[x * 4 + 2];
					dr[x * 4 + 1] = sr[x * 4 + 1];
					dr[x * 4 + 2] = sr[x * 4 + 0];
					dr[x * 4 + 3] = fmt == DRM_FORMAT_XBGR8888 ? 0xff
						: sr[x * 4 + 3];
				}
			}
		}
		wlr_buffer_end_data_ptr_access(st.buffer);
		__atomic_store_n(&((uint32_t *)w->map)[4], ++w->seq, __ATOMIC_RELEASE);
		/* Frames matter to the compositor only; the Mac side has
		 * nothing to do with them. */
		emit_display(w->srv, "frame %u %u %d %d %d %d", w->id, w->seq,
			ext.x1, ext.y1, ext.x2 - ext.x1, ext.y2 - ext.y1);
	}
	wlr_output_commit_state(w->output, &st);
	wlr_output_state_finish(&st);
	wlr_scene_output_send_frame_done(w->so, &now);
}

/* ------------------------------------------------------------- windows */

static struct win *find_win(struct server *s, unsigned id) {
	struct win *w;
	wl_list_for_each(w, &s->wins, link)
		if (w->id == id)
			return w;
	return NULL;
}

#define NATIVE_PREFIX "encoreos.native."

/* The native connection that owns window id (its app id is
 * "encoreos.native.TOKEN" for a token that connection claimed), or -1. */
static int native_owner(struct server *s, unsigned id) {
	struct win *w = find_win(s, id);
	while (w && w->popup && w->parent)
		w = w->parent;
	if (!w || IS_X(w) || !w->xs || w->popup || w->tl_gone ||
	    !w->xs->toplevel || !w->xs->toplevel->app_id)
		return -1;
	const char *a = w->xs->toplevel->app_id;
	if (strncmp(a, NATIVE_PREFIX, strlen(NATIVE_PREFIX)))
		return -1;
	a += strlen(NATIVE_PREFIX);
	for (int i = 0; i < (int)(sizeof s->native / sizeof s->native[0]); i++)
		if (s->native[i].fd >= 0 && s->native[i].token[0] &&
		    !strcmp(s->native[i].token, a))
			return i;
	return -1;
}

static struct win *win_for_surface(struct server *s, struct wlr_surface *surf) {
#ifdef ENCORE_WS_XWAYLAND
	struct wlr_xwayland_surface *xws = surf ?
		wlr_xwayland_surface_try_from_wlr_surface(surf) : NULL;
	if (xws)
		return xws->data;
#endif
	struct wlr_xdg_surface *xs =
		wlr_xdg_surface_try_from_wlr_surface(surf);
	if (!xs) {
		struct wlr_subsurface *sub;
		while (surf && (sub = wlr_subsurface_try_from_wlr_surface(surf)))
			surf = sub->parent;
		xs = surf ? wlr_xdg_surface_try_from_wlr_surface(surf) : NULL;
	}
	if (!xs)
		return NULL;
	struct win *w;
	wl_list_for_each(w, &s->wins, link)
		if (w->xs == xs)
			return w;
	return NULL;
}

#ifdef ENCORE_WS_XWAYLAND
static void x_announce(struct win *w);
#endif

static void on_map(struct wl_listener *l, void *data) {
	(void)data;
	struct win *w = wl_container_of(l, w, map_l);
#ifdef ENCORE_WS_XWAYLAND
	if (IS_X(w) && !w->x_announced)
		x_announce(w);
#endif
	w->mapped = true;
	layout_window(w);
}

static void on_unmap(struct wl_listener *l, void *data) {
	(void)data;
	struct win *w = wl_container_of(l, w, unmap_l);
	w->mapped = false;
	if (w->srv->pointer_win == w)
		w->srv->pointer_win = NULL;
}

/* The most a window takes by itself: the Mac screen without its menu bar,
 * the title bar and a strip that leaves the desktop's icons in reach, and
 * on a large screen no more than is of use. */
static void room(struct server *s, int *w, int *h) {
	int sw = s->screen_w > 0 ? s->screen_w : 1024;
	int sh = s->screen_h > 0 ? s->screen_h : 768;
	*w = sw - 100 < 1400 ? sw - 100 : 1400;
	*h = sh - 100 < 1000 ? sh - 100 : 1000;
	if (*w < 320)
		*w = 320;
	if (*h < 240)
		*h = 240;
}

/* A window that wants to open maximised (a browser's first start) opens
 * large. Mac OS has no maximised state, and left to itself such an app
 * opens at its smallest size. */
static void open_large(struct win *w) {
	int rw, rh;
	room(w->srv, &rw, &rh);
	wlr_xdg_toplevel_set_size(w->xs->toplevel, rw, rh);
}

static void on_commit(struct wl_listener *l, void *data) {
	(void)data;
	struct win *w = wl_container_of(l, w, commit_l);
	if (IS_X(w)) {
		if (w->mapped)
			layout_window(w);
		return;
	}
	if (w->xs->initial_commit) {
		if (w->popup) {
			unconstrain_popup(w);
		} else {
			/* Decorations are settled by deco_commit. No size: let the app choose, as on a Mac where the app
			 * opens its window at the size it wants. */
			if (!w->tl_gone) {
				struct wlr_xdg_toplevel *t = w->xs->toplevel;
				/* xdg_toplevel.configure_bounds came with version 4 */
				if (wl_resource_get_version(t->resource) >= 4) {
					int rw, rh;
					room(w->srv, &rw, &rh);
					wlr_xdg_toplevel_set_bounds(t, rw, rh);
				}
				if (t->requested.maximized || t->requested.fullscreen)
					open_large(w);
				else
					wlr_xdg_toplevel_set_size(t, 0, 0);
			}
		}
		return;
	}
	if (w->mapped)
		layout_window(w);
}

static void on_title(struct wl_listener *l, void *data) {
	(void)data;
	struct win *w = wl_container_of(l, w, title_l);
	emit_text(w->srv, "title", w->id, w->xs->toplevel->title);
}

static void on_appid(struct wl_listener *l, void *data) {
	(void)data;
	struct win *w = wl_container_of(l, w, appid_l);
	emit_app(w->srv, w, w->xs->toplevel->app_id);
}

#define WANTS(fn, field, word) \
	static void fn(struct wl_listener *l, void *data) { \
		(void)data; \
		struct win *w = wl_container_of(l, w, field); \
		emit(w->srv, "wants %u " word, w->id); \
		/* xdg-shell needs a configure reply even when we decline. */ \
		if (w->xs->initialized) \
			wlr_xdg_surface_schedule_configure(w->xs); \
	}
WANTS(on_req_min, req_min_l, "minimise")
static void on_req_max(struct wl_listener *l, void *data) {
	(void)data;
	struct win *w = wl_container_of(l, w, req_max_l);
	emit(w->srv, "wants %u maximise", w->id);
	if (!w->xs->initialized)
		return; /* the first commit looks at it */
	if (!w->mapped && w->xs->toplevel->requested.maximized)
		open_large(w);
	else
		wlr_xdg_surface_schedule_configure(w->xs);
}
WANTS(on_req_full, req_full_l, "fullscreen")
WANTS(on_req_move, req_move_l, "move")
WANTS(on_req_resize, req_resize_l, "resize")

/* The listeners on the toplevel role. wlroots destroys the role first
 * when a client destroys its xdg_toplevel before the xdg_surface (as
 * wl-clipboard does), and checks that nothing still listens to it; the
 * surface's own destroy comes later. */
static void remove_toplevel_listeners(struct win *w) {
	if (w->popup || w->tl_gone)
		return;
	w->tl_gone = true;
	wl_list_remove(&w->title_l.link);
	wl_list_remove(&w->appid_l.link);
	wl_list_remove(&w->req_min_l.link);
	wl_list_remove(&w->req_max_l.link);
	wl_list_remove(&w->req_full_l.link);
	wl_list_remove(&w->parent_l.link);
	wl_list_remove(&w->req_move_l.link);
	wl_list_remove(&w->req_resize_l.link);
	wl_list_remove(&w->tl_destroy_l.link);
}

/* A toplevel with a parent is a dialog (GTK and Qt give their dialogs
 * the window they belong to): "dialog ID PARENT", after "new", so the Mac
 * side can make it a movable modal window in front of its parent. Mac
 * sides that do not know the event ignore it and show a document window
 * as before. */
static void on_set_parent(struct wl_listener *l, void *data) {
	(void)data;
	struct win *w = wl_container_of(l, w, parent_l);
	struct wlr_xdg_toplevel *p = w->xs->toplevel->parent;
	struct win *pw = p ? win_for_surface(w->srv, p->base->surface) : NULL;
	if (pw)
		emit(w->srv, "dialog %u %u", w->id, pw->id);
}

static void on_tl_destroy(struct wl_listener *l, void *data) {
	(void)data;
	struct win *w = wl_container_of(l, w, tl_destroy_l);
	remove_toplevel_listeners(w);
	/* no window any more as far as Mac OS is concerned */
	emit(w->srv, "gone %u", w->id);
	emit_display(w->srv, "gone %u", w->id);
}

static void on_destroy(struct wl_listener *l, void *data) {
	(void)data;
	struct win *w = wl_container_of(l, w, destroy_l);
	struct server *s = w->srv;
	if (!w->tl_gone || w->popup) {
		emit(s, "gone %u", w->id);
		emit_display(s, "gone %u", w->id);
	}
	if (s->pointer_win == w)
		s->pointer_win = NULL;
	if (s->focus_win == w)
		s->focus_win = NULL;
	struct win *o;
	wl_list_for_each(o, &s->wins, link)
		if (o->parent == w)
			o->parent = NULL;
	wl_list_remove(&w->map_l.link);
	wl_list_remove(&w->unmap_l.link);
	wl_list_remove(&w->commit_l.link);
	wl_list_remove(&w->destroy_l.link);
	wl_list_remove(&w->frame_l.link);
	remove_toplevel_listeners(w);
	wl_list_remove(&w->link);
	wlr_scene_output_destroy(w->so);
	wlr_scene_node_destroy(&w->scene->tree.node);
	wlr_output_destroy(w->output);
	unmap_frames(w);
	unlink(w->path);
	free(w);
}

static struct win *new_win(struct server *s, struct wlr_xdg_surface *xs,
		bool popup) {
	struct win *w = calloc(1, sizeof *w);
	if (!w)
		return NULL;
	w->srv = s;
	w->id = s->next_id++;
	w->popup = popup;
	w->xs = xs;
	w->fd = -1;
	w->ox = (int)(w->id % 60) * REGION;
	w->oy = (int)(w->id / 60) * REGION;
	xs->data = w;

	w->scene = wlr_scene_create();
	w->holder = wlr_scene_tree_create(&w->scene->tree);
	w->tree = wlr_scene_xdg_surface_create(w->holder, xs);
	w->output = wlr_headless_add_output(s->backend, 64, 64);
	wlr_output_init_render(w->output, s->allocator, s->renderer);
	wlr_output_create_global(w->output, s->display);
	w->so = wlr_scene_output_create(w->scene, w->output);
	wlr_scene_output_set_position(w->so, w->ox, w->oy);

	w->map_l.notify = on_map;
	wl_signal_add(&xs->surface->events.map, &w->map_l);
	w->unmap_l.notify = on_unmap;
	wl_signal_add(&xs->surface->events.unmap, &w->unmap_l);
	w->commit_l.notify = on_commit;
	wl_signal_add(&xs->surface->events.commit, &w->commit_l);
	w->destroy_l.notify = on_destroy;
	wl_signal_add(&xs->events.destroy, &w->destroy_l);
	w->frame_l.notify = on_frame;
	wl_signal_add(&w->output->events.frame, &w->frame_l);
	wl_list_insert(&s->wins, &w->link);
	return w;
}

static void on_new_toplevel(struct wl_listener *l, void *data) {
	struct server *s = wl_container_of(l, s, new_toplevel);
	struct wlr_xdg_toplevel *tl = data;
	struct win *w = new_win(s, tl->base, false);
	if (!w)
		return;
	w->title_l.notify = on_title;
	wl_signal_add(&tl->events.set_title, &w->title_l);
	w->appid_l.notify = on_appid;
	wl_signal_add(&tl->events.set_app_id, &w->appid_l);
	w->req_min_l.notify = on_req_min;
	wl_signal_add(&tl->events.request_minimize, &w->req_min_l);
	w->req_max_l.notify = on_req_max;
	wl_signal_add(&tl->events.request_maximize, &w->req_max_l);
	w->req_full_l.notify = on_req_full;
	wl_signal_add(&tl->events.request_fullscreen, &w->req_full_l);
	w->parent_l.notify = on_set_parent;
	wl_signal_add(&tl->events.set_parent, &w->parent_l);
	w->req_move_l.notify = on_req_move;
	wl_signal_add(&tl->events.request_move, &w->req_move_l);
	w->req_resize_l.notify = on_req_resize;
	wl_signal_add(&tl->events.request_resize, &w->req_resize_l);
	w->tl_destroy_l.notify = on_tl_destroy;
	wl_signal_add(&tl->events.destroy, &w->tl_destroy_l);
	emit(s, "new %u toplevel", w->id);
	if (tl->title)
		emit_text(s, "title", w->id, tl->title);
	if (tl->app_id)
		emit_app(s, w, tl->app_id);
}

/* gtkshell.c: a window says where its menu bar is on D-Bus. GTK can do so
 * before it is a window here, and then says it again. */
static void on_menubar(void *data, struct wl_resource *surface, const char *bus,
		const char *path, const char *window) {
	struct server *s = data;
	struct win *w = win_for_surface(s, wlr_surface_from_resource(surface));
	char b[128], p[256], o[256] = "";
	if (!w || w->popup)
		return;
	ws_encode(bus, b, sizeof b);
	ws_encode(path, p, sizeof p);
	if (window)
		ws_encode(window, o, sizeof o);
	snprintf(w->menubar, sizeof w->menubar, "%s %s%s%s", b, p, window ? " " : "", o);
	emit(s, "menubar %u %s", w->id, w->menubar);
}

static void on_new_popup(struct wl_listener *l, void *data) {
	struct server *s = wl_container_of(l, s, new_popup);
	struct wlr_xdg_popup *p = data;
	struct win *parent = p->parent ? win_for_surface(s, p->parent) : NULL;
	struct win *w = new_win(s, p->base, true);
	if (!w)
		return;
	w->parent = parent;
	struct wlr_box g = p->scheduled.geometry;
	emit(s, "new %u popup %u %d %d", w->id, parent ? parent->id : 0, g.x,
		g.y);
}


/* --------------------------------------------------- X11 apps (Xwayland)
 *
 * Apps that only speak X11 run under Xwayland, started on demand by
 * wlroots (lazy) with DISPLAY set for everything launched here. Each X
 * window becomes a window like any other: a normal one a Mac document
 * window, an override-redirect one (menus, tooltips, drop-down lists) a
 * popup of the window it opens from. X windows share one root, so a
 * normal window is moved there to where the Mac shows its content; a
 * popup's absolute position then gives its offset from its window. */
#ifdef ENCORE_WS_XWAYLAND

/* Xwayland makes X's root window as large as the outputs it is told
 * about, and every Linux window here has its own output of its own size:
 * the root came out as wide as the widest window and as tall as the
 * tallest, so X menus (laid out to fit the root) became one row of
 * columns, and windows lower on the Mac screen were outside the root. An
 * output of the Mac screen's size, never drawn, makes the root the Mac
 * screen. */
static void x_screen_output(struct server *s) {
	if (s->screen_w <= 0 || s->screen_h <= 0)
		return;
	if (!s->screen_output) {
		s->screen_output = wlr_headless_add_output(s->backend, s->screen_w, s->screen_h);
		if (!s->screen_output)
			return;
		wlr_output_init_render(s->screen_output, s->allocator, s->renderer);
		wlr_output_create_global(s->screen_output, s->display);
	}
	struct wlr_output_state st;
	wlr_output_state_init(&st);
	wlr_output_state_set_enabled(&st, true);
	wlr_output_state_set_custom_mode(&st, s->screen_w, s->screen_h, 0);
	wlr_output_commit_state(s->screen_output, &st);
	wlr_output_state_finish(&st);
}

static struct win *x_parent_for(struct win *w) {
	struct server *s = w->srv;
	struct wlr_xwayland_surface *p = w->xw->parent;
	for (; p; p = p->parent) {
		struct win *pw = p->data;
		if (pw && !pw->popup)
			return pw;
	}
	/* no transient parent: the window it lies over, else the focused one */
	struct win *o;
	wl_list_for_each(o, &s->wins, link)
		if (o != w && IS_X(o) && !o->popup && o->placed &&
				w->xw->x >= o->place_x && w->xw->y >= o->place_y &&
				w->xw->x < o->place_x + o->geo.width &&
				w->xw->y < o->place_y + o->geo.height)
			return o;
	return s->focus_win && !s->focus_win->popup ? s->focus_win : NULL;
}

static void x_announce(struct win *w) {
	struct server *s = w->srv;
	/* X clients keep 1x1 override-redirect helper windows mapped (focus
	 * proxies, selection owners): nothing to show for those */
	if (w->xw->override_redirect && (w->xw->width <= 1 || w->xw->height <= 1))
		return;
	w->x_announced = true;
	w->popup = w->xw->override_redirect;
	if (w->popup) {
		w->parent = x_parent_for(w);
		int dx = w->xw->x - (w->parent ? w->parent->place_x : 0);
		int dy = w->xw->y - (w->parent ? w->parent->place_y : 0);
		w->x_dx = dx;
		w->x_dy = dy;
		emit(s, "new %u popup %u %d %d", w->id,
			w->parent ? w->parent->id : 0, dx, dy);
		return;
	}
	emit(s, "new %u toplevel", w->id);
	{
		/* an X window "transient for" another (dialogs) */
		struct win *pw = w->xw->parent ? x_parent_for(w) : NULL;
		if (pw)
			emit(s, "dialog %u %u", w->id, pw->id);
	}
	if (w->xw->title)
		emit_text(s, "title", w->id, w->xw->title);
	if (w->xw->class)
		emit_app(s, w, w->xw->class);
	/* an X program gives its menus under the number of its window (the
	 * registrar in appmenu.py) */
	emit(s, "menubar %u x11 /%u", w->id, (unsigned)w->xw->window_id);
}

static void x_surface_unlisten(struct win *w) {
	if (!w->x_surface_listening)
		return;
	wl_list_remove(&w->map_l.link);
	wl_list_remove(&w->unmap_l.link);
	wl_list_remove(&w->commit_l.link);
	w->x_surface_listening = false;
}

static void on_x_assoc(struct wl_listener *l, void *data) {
	(void)data;
	struct win *w = wl_container_of(l, w, x_assoc_l);
	struct wlr_surface *surf = w->xw->surface;
	w->tree = wlr_scene_subsurface_tree_create(w->holder, surf);
	w->map_l.notify = on_map;
	wl_signal_add(&surf->events.map, &w->map_l);
	w->unmap_l.notify = on_unmap;
	wl_signal_add(&surf->events.unmap, &w->unmap_l);
	w->commit_l.notify = on_commit;
	wl_signal_add(&surf->events.commit, &w->commit_l);
	w->x_surface_listening = true;
	if (surf->mapped && !w->mapped)
		on_map(&w->map_l, NULL);
}

static void on_x_dissoc(struct wl_listener *l, void *data) {
	(void)data;
	struct win *w = wl_container_of(l, w, x_dissoc_l);
	struct server *s = w->srv;
	x_surface_unlisten(w);
	if (w->tree)
		wlr_scene_node_destroy(&w->tree->node);
	w->tree = NULL;
	w->mapped = false;
	if (s->pointer_win == w)
		s->pointer_win = NULL;
	if (s->focus_win == w) {
		s->focus_win = NULL;
		wlr_seat_keyboard_notify_clear_focus(s->seat);
	}
	/* withdrawn: gone for the Mac until it maps again (X windows are
	 * often unmapped and mapped again, e.g. menus) */
	if (w->x_announced) {
		emit(s, "gone %u", w->id);
		emit_display(s, "gone %u", w->id);
		w->x_announced = false;
		w->announced = false;
		w->placed = false;
		w->pw = w->ph = -1;
	}
}

static void on_x_destroy(struct wl_listener *l, void *data) {
	(void)data;
	struct win *w = wl_container_of(l, w, x_destroy_l);
	struct server *s = w->srv;
	if (w->x_announced) {
		emit(s, "gone %u", w->id);
		emit_display(s, "gone %u", w->id);
	}
	if (s->pointer_win == w)
		s->pointer_win = NULL;
	if (s->focus_win == w)
		s->focus_win = NULL;
	struct win *o;
	wl_list_for_each(o, &s->wins, link)
		if (o->parent == w)
			o->parent = NULL;
	x_surface_unlisten(w);
	wl_list_remove(&w->x_assoc_l.link);
	wl_list_remove(&w->x_dissoc_l.link);
	wl_list_remove(&w->x_destroy_l.link);
	wl_list_remove(&w->x_conf_l.link);
	wl_list_remove(&w->x_title_l.link);
	wl_list_remove(&w->x_class_l.link);
	wl_list_remove(&w->x_geo_l.link);
	wl_list_remove(&w->frame_l.link);
	wl_list_remove(&w->link);
	w->xw->data = NULL;
	wlr_scene_output_destroy(w->so);
	wlr_scene_node_destroy(&w->scene->tree.node);
	wlr_output_destroy(w->output);
	unmap_frames(w);
	unlink(w->path);
	free(w);
}

/* The app asks for a size (and a place we only honour for windows not
 * yet shown: once on the Mac, the Mac decides where it is). */
static void on_x_conf(struct wl_listener *l, void *data) {
	struct win *w = wl_container_of(l, w, x_conf_l);
	struct wlr_xwayland_surface_configure_event *e = data;
	int16_t x = w->placed ? w->place_x : e->x, y = w->placed ? w->place_y : e->y;
	wlr_xwayland_surface_configure(w->xw, x, y, e->width, e->height);
}

/* An override-redirect window (a menu) is often mapped first and placed
 * just after; the Mac places a popup once, so it is announced again at
 * its real place and size. */
static void on_x_geo(struct wl_listener *l, void *data) {
	(void)data;
	struct win *w = wl_container_of(l, w, x_geo_l);
	struct server *s = w->srv;
	if (!w->xw->override_redirect || !w->mapped)
		return;
	if (w->x_announced) {
		int dx = w->xw->x - (w->parent ? w->parent->place_x : 0);
		int dy = w->xw->y - (w->parent ? w->parent->place_y : 0);
		if (dx == w->x_dx && dy == w->x_dy && w->xw->width == w->geo.width &&
				w->xw->height == w->geo.height)
			return;
		emit(s, "gone %u", w->id);
		emit_display(s, "gone %u", w->id);
		w->x_announced = false;
		w->announced = false;
		w->placed = false;
		w->pw = w->ph = -1;
	}
	x_announce(w);
	layout_window(w);
}

static void on_x_title(struct wl_listener *l, void *data) {
	(void)data;
	struct win *w = wl_container_of(l, w, x_title_l);
	if (w->x_announced && !w->popup && w->xw->title)
		emit_text(w->srv, "title", w->id, w->xw->title);
}

static void on_x_class(struct wl_listener *l, void *data) {
	(void)data;
	struct win *w = wl_container_of(l, w, x_class_l);
	if (w->x_announced && !w->popup && w->xw->class)
		emit_app(w->srv, w, w->xw->class);
}

static void on_new_xsurface(struct wl_listener *l, void *data) {
	struct server *s = wl_container_of(l, s, new_xsurface);
	struct wlr_xwayland_surface *xs = data;
	struct win *w = calloc(1, sizeof *w);
	if (!w)
		return;
	w->srv = s;
	w->id = s->next_id++;
	w->xw = xs;
	w->fd = -1;
	w->pw = w->ph = -1;
	w->ox = (int)(w->id % 60) * REGION;
	w->oy = (int)(w->id / 60) * REGION;
	xs->data = w;
	w->scene = wlr_scene_create();
	w->holder = wlr_scene_tree_create(&w->scene->tree);
	w->output = wlr_headless_add_output(s->backend, 64, 64);
	wlr_output_init_render(w->output, s->allocator, s->renderer);
	wlr_output_create_global(w->output, s->display);
	w->so = wlr_scene_output_create(w->scene, w->output);
	wlr_scene_output_set_position(w->so, w->ox, w->oy);
	w->frame_l.notify = on_frame;
	wl_signal_add(&w->output->events.frame, &w->frame_l);
	w->x_assoc_l.notify = on_x_assoc;
	wl_signal_add(&xs->events.associate, &w->x_assoc_l);
	w->x_dissoc_l.notify = on_x_dissoc;
	wl_signal_add(&xs->events.dissociate, &w->x_dissoc_l);
	w->x_destroy_l.notify = on_x_destroy;
	wl_signal_add(&xs->events.destroy, &w->x_destroy_l);
	w->x_conf_l.notify = on_x_conf;
	wl_signal_add(&xs->events.request_configure, &w->x_conf_l);
	w->x_title_l.notify = on_x_title;
	wl_signal_add(&xs->events.set_title, &w->x_title_l);
	w->x_class_l.notify = on_x_class;
	wl_signal_add(&xs->events.set_class, &w->x_class_l);
	w->x_geo_l.notify = on_x_geo;
	wl_signal_add(&xs->events.set_geometry, &w->x_geo_l);
	wl_list_insert(&s->wins, &w->link);
}
#endif

/* ---------------------------------------------------------- decorations */

struct deco {
	struct wlr_xdg_toplevel_decoration_v1 *d;
	struct wl_listener req, destroy, commit;
};

static void deco_apply(struct deco *dc) {
	if (dc->d->toplevel->base->initialized)
		wlr_xdg_toplevel_decoration_v1_set_mode(dc->d,
			WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
}

static void deco_req(struct wl_listener *l, void *data) {
	(void)data;
	struct deco *dc = wl_container_of(l, dc, req);
	deco_apply(dc);
}

static void deco_commit(struct wl_listener *l, void *data) {
	(void)data;
	struct deco *dc = wl_container_of(l, dc, commit);
	if (dc->d->toplevel->base->initial_commit)
		deco_apply(dc);
}

static void deco_destroy(struct wl_listener *l, void *data) {
	(void)data;
	struct deco *dc = wl_container_of(l, dc, destroy);
	wl_list_remove(&dc->req.link);
	wl_list_remove(&dc->destroy.link);
	wl_list_remove(&dc->commit.link);
	free(dc);
}

static void on_new_deco(struct wl_listener *l, void *data) {
	(void)l;
	struct wlr_xdg_toplevel_decoration_v1 *d = data;
	struct deco *dc = calloc(1, sizeof *dc);
	if (!dc)
		return;
	dc->d = d;
	dc->req.notify = deco_req;
	wl_signal_add(&d->events.request_mode, &dc->req);
	dc->destroy.notify = deco_destroy;
	wl_signal_add(&d->events.destroy, &dc->destroy);
	dc->commit.notify = deco_commit;
	wl_signal_add(&d->toplevel->base->surface->events.commit, &dc->commit);
	deco_apply(dc);
}

/* --------------------------------------------------------------- input */

static void on_kb_key(struct wl_listener *l, void *data) {
	struct server *s = wl_container_of(l, s, kb_key);
	struct wlr_keyboard_key_event *e = data;
	wlr_seat_set_keyboard(s->seat, &s->kb);
	wlr_seat_keyboard_notify_key(s->seat, e->time_msec, e->keycode, e->state);
}

static void on_kb_mods(struct wl_listener *l, void *data) {
	(void)data;
	struct server *s = wl_container_of(l, s, kb_mods);
	wlr_seat_set_keyboard(s->seat, &s->kb);
	wlr_seat_keyboard_notify_modifiers(s->seat, &s->kb.modifiers);
}

/* The pointer picture an app shows (X11 apps, games, older toolkits), as
 * it is now. Animated ones change often; Mac OS gets at most 20 a second,
 * the last one always. */
#define CURSOR_EVERY_MS 50

static void forget_cursor(struct server *s) {
	if (!s->cursor_surface)
		return;
	wl_list_remove(&s->cursor_commit.link);
	wl_list_remove(&s->cursor_destroy.link);
	s->cursor_surface = NULL;
}

static void send_cursor(struct server *s, const char *what) {
	char line[WSC_MAX + 32];
	snprintf(line, sizeof line, "cursor %u %s", s->pointer_win->id, what);
	if (!strcmp(line, s->cursor_sent))
		return;
	strcpy(s->cursor_sent, line);
	s->cursor_ms = now_ms();
	emit(s, "%s", line);
}

static void read_cursor(struct server *s) {
	struct wlr_surface *f = s->cursor_surface;
	if (!f || !s->pointer_win)
		return;
	struct wlr_texture *t = wlr_surface_get_texture(f);
	/* no picture yet: its commit comes next */
	if (!t || t->width > 1024 || t->height > 1024)
		return;
	uint32_t *px = malloc((size_t)t->width * t->height * 4);
	if (!px)
		return;
	char what[WSC_MAX];
	if (wlr_texture_read_pixels(t, &(struct wlr_texture_read_pixels_options){
			.data = px, .format = DRM_FORMAT_ARGB8888,
			.stride = t->width * 4 })) {
		double scale = f->current.width > 0 ?
			(double)t->width / f->current.width : 1;
		wsc_describe(px, t->width, t->height, t->width, scale,
			s->cursor_hx, s->cursor_hy, what);
		send_cursor(s, what);
	}
	free(px);
}

static int on_cursor_timer(void *data) {
	struct server *s = data;
	s->cursor_waiting = false;
	read_cursor(s);
	return 0;
}

static void on_cursor_commit(struct wl_listener *l, void *data) {
	(void)data;
	struct server *s = wl_container_of(l, s, cursor_commit);
	uint32_t ago = now_ms() - s->cursor_ms;
	if (s->cursor_waiting)
		return;
	if (ago >= CURSOR_EVERY_MS) {
		read_cursor(s);
		return;
	}
	s->cursor_waiting = true;
	wl_event_source_timer_update(s->cursor_timer, CURSOR_EVERY_MS - ago);
}

static void on_cursor_destroy(struct wl_listener *l, void *data) {
	(void)data;
	struct server *s = wl_container_of(l, s, cursor_destroy);
	forget_cursor(s);
}

static void on_set_cursor(struct wl_listener *l, void *data) {
	struct server *s = wl_container_of(l, s, set_cursor);
	struct wlr_seat_pointer_request_set_cursor_event *e = data;
	if (e->seat_client != s->seat->pointer_state.focused_client ||
			!s->pointer_win)
		return;
	s->cursor_hx = e->hotspot_x;
	s->cursor_hy = e->hotspot_y;
	if (e->surface != s->cursor_surface) {
		forget_cursor(s);
		if (e->surface) {
			s->cursor_surface = e->surface;
			s->cursor_commit.notify = on_cursor_commit;
			wl_signal_add(&e->surface->events.commit, &s->cursor_commit);
			s->cursor_destroy.notify = on_cursor_destroy;
			wl_signal_add(&e->surface->events.destroy, &s->cursor_destroy);
		}
	}
	if (e->surface)
		read_cursor(s);
	else
		send_cursor(s, "none");
}

static void on_set_shape(struct wl_listener *l, void *data) {
	struct server *s = wl_container_of(l, s, set_shape);
	struct wlr_cursor_shape_manager_v1_request_set_shape_event *e = data;
	if (!s->pointer_win)
		return;
	forget_cursor(s);
	send_cursor(s, wlr_cursor_shape_v1_name(e->shape));
}

static void on_req_sel(struct wl_listener *l, void *data) {
	struct server *s = wl_container_of(l, s, req_set_sel);
	struct wlr_seat_request_set_selection_event *e = data;
	wlr_seat_set_selection(s->seat, e->source, e->serial);
}

static void on_req_psel(struct wl_listener *l, void *data) {
	struct server *s = wl_container_of(l, s, req_set_psel);
	struct wlr_seat_request_set_primary_selection_event *e = data;
	wlr_seat_set_primary_selection(s->seat, e->source, e->serial);
}

/* ------------------------------------------------------------ clipboard
 *
 * One clipboard for both sides (docs/design/seamless-linux-apps.md):
 *
 * Mac OS -> Linux: Linux Windows sends "clip TEXT" when it comes to the
 * front and the Mac clipboard has changed. The text becomes the seat's
 * selection, offered as UTF-8 text, so the app with the keyboard can
 * paste it.
 *
 * Linux -> Mac OS: whenever a Linux app sets the selection, its text is
 * read at once (through a pipe, in the event loop) and sent as the event
 * "clip TEXT"; Linux Windows puts it on the Mac clipboard. Reading at
 * once, not on paste, is what Mac OS expects: its clipboard holds data,
 * not a promise, and the app may quit before the user pastes.
 *
 * Pictures cross the same way as PNG files in the runtime directory, which
 * encored turns into Mac OS's PICT and back: a line of the protocol is no
 * place for megabytes. An app that offers text and a picture of it
 * (a spreadsheet) is taken at its text.
 *
 * Styled text is text with HTML beside it, as Linux apps offer it: the text
 * crosses as ever, and the HTML in a file, for encored to turn into Mac
 * OS's style runs and back (host/encored/src/style.rs). An app that is slow
 * to give its HTML has its text pasted plain. */

/* What is being pasted; shared by the selection and every paste of it that
 * is still being written. */
struct clip_data {
	int refs;
	char *bytes;
	size_t len;
	char *html;             /* the same text as HTML, or NULL */
	size_t html_len;
};

struct mac_clip {
	struct wlr_data_source base;
	struct server *server;
	struct clip_data *data;
};

struct clip_paste {
	struct clip_data *data;
	const char *bytes;      /* data's text or HTML */
	size_t len;
	size_t off;
	int fd;
	struct wl_event_source *src;
	struct wl_listener display_gone;
};

static void clip_data_drop(struct clip_data *d) {
	if (--d->refs == 0) {
		free(d->bytes);
		free(d->html);
		free(d);
	}
}

static const char *const clip_types[] = {
	"text/plain;charset=utf-8", "UTF8_STRING", "text/plain", "TEXT", "STRING",
};

static void clip_paste_end(struct clip_paste *p) {
	if (p->src)
		wl_event_source_remove(p->src);
	wl_list_remove(&p->display_gone.link);
	close(p->fd);
	clip_data_drop(p->data);
	free(p);
}

static void on_clip_display_gone(struct wl_listener *l, void *data) {
	(void)data;
	struct clip_paste *p = wl_container_of(l, p, display_gone);
	clip_paste_end(p);
}

static int on_clip_writable(int fd, uint32_t mask, void *data) {
	(void)mask;
	struct clip_paste *p = data;
	while (p->off < p->len) {
		ssize_t w = write(fd, p->bytes + p->off, p->len - p->off);
		if (w < 0 && errno == EINTR)
			continue;
		if (w < 0 && errno == EAGAIN)
			return 0;
		if (w <= 0)
			break; /* the app stopped reading */
		p->off += (size_t)w;
	}
	clip_paste_end(p);
	return 0;
}

/* A picture is far larger than a pipe holds, and the app that reads it may
 * be waiting for the window server at the same time: so the event loop
 * writes, whenever the pipe has room. */
static void mac_clip_send(struct wlr_data_source *src, const char *mime,
		int32_t fd) {
	struct mac_clip *c = wl_container_of(src, c, base);
	struct clip_paste *p = calloc(1, sizeof *p);
	if (!p) {
		close(fd);
		return;
	}
	int fl = fcntl(fd, F_GETFL);
	if (fl >= 0)
		fcntl(fd, F_SETFL, fl | O_NONBLOCK);
	p->fd = fd;
	p->data = c->data;
	p->data->refs++;
	bool html = p->data->html && !strcmp(mime, "text/html");
	p->bytes = html ? p->data->html : p->data->bytes;
	p->len = html ? p->data->html_len : p->data->len;
	p->display_gone.notify = on_clip_display_gone;
	wl_display_add_destroy_listener(c->server->display, &p->display_gone);
	p->src = wl_event_loop_add_fd(c->server->loop, fd, WL_EVENT_WRITABLE,
		on_clip_writable, p);
	if (!p->src)
		clip_paste_end(p);
}

static void mac_clip_destroy(struct wlr_data_source *src) {
	struct mac_clip *c = wl_container_of(src, c, base);
	clip_data_drop(c->data);
	free(c);
}

static const struct wlr_data_source_impl mac_clip_impl = {
	.send = mac_clip_send,
	.destroy = mac_clip_destroy,
};

/* $XDG_RUNTIME_DIR/NAME, where encored finds and leaves pictures */
static bool picture_path(char *out, size_t cap, const char *name) {
	const char *dir = getenv("XDG_RUNTIME_DIR");
	int n = dir ? snprintf(out, cap, "%s/%s", dir, name) : 0;
	return n > 0 && (size_t)n < cap;
}

/* The picture or HTML in the buffer becomes the file, whole or not at all. */
static bool save_copied(struct server *s, const char *name, const char *tmpname) {
	char path[256], tmp[256];
	if (!picture_path(path, sizeof path, name) ||
			!picture_path(tmp, sizeof tmp, tmpname))
		return false;
	int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
	if (fd < 0)
		return false;
	size_t off = 0;
	while (off < s->clip_len) {
		ssize_t w = write(fd, s->clip_buf + off, s->clip_len - off);
		if (w < 0 && errno == EINTR)
			continue;
		if (w <= 0)
			break;
		off += (size_t)w;
	}
	return close(fd) == 0 && off == s->clip_len && rename(tmp, path) == 0;
}

static bool save_picture(struct server *s) {
	return s->clip_len >= 8 && !memcmp(s->clip_buf, "\x89PNG\r\n\x1a\n", 8) &&
		save_copied(s, "picture-linux.png", "picture-linux.new");
}

/* "clip TEXT" or "styled TEXT", from the text already encoded */
static void send_clip(struct server *s, const char *word, const char *enc) {
	size_t n = strlen(word), m = strlen(enc);
	char *line = s->client_fd >= 0 ? malloc(n + m + 2) : NULL;
	if (!line)
		return;
	memcpy(line, word, n);
	line[n] = ' ';
	memcpy(line + n + 1, enc, m);
	line[n + 1 + m] = '\n';
	write_line(s->client_fd, line, (int)(n + m + 2));
	free(line);
}

static bool clip_read(struct server *s, struct wlr_data_source *src, const char *mime);

static void clip_read_done(struct server *s, bool ok) {
	struct wlr_data_source *src = s->clip_reading;
	if (s->clip_src)
		wl_event_source_remove(s->clip_src);
	if (s->clip_fd >= 0)
		close(s->clip_fd);
	s->clip_src = NULL;
	s->clip_fd = -1;
	if (s->clip_reading)
		wl_list_remove(&s->clip_reading_destroy.link);
	s->clip_reading = NULL;
	if (ok && s->clip_picture) {
		if (save_picture(s))
			emit(s, "picture");
	} else if (s->clip_html) {
		ok = ok && s->clip_len && save_copied(s, "clip-linux.html", "clip-linux.new");
		send_clip(s, ok ? "styled" : "clip", s->clip_text);
	} else if (ok && s->client_fd >= 0) {
		s->clip_buf[s->clip_len] = 0;
		size_t cap = 3 * s->clip_len + 1;
		s->clip_text = malloc(cap);
		if (s->clip_text)
			ws_encode(s->clip_buf, s->clip_text, cap);
	}
	free(s->clip_buf);
	s->clip_buf = NULL;
	s->clip_len = 0;
	if (s->clip_text && !s->clip_html) {
		/* the text is here: its HTML next, unless the app is gone */
		if (s->clip_rich && src) {
			s->clip_html = true;
			if (clip_read(s, src, s->clip_rich))
				return;
		}
		send_clip(s, "clip", s->clip_text);
	}
	free(s->clip_text);
	s->clip_text = NULL;
	s->clip_html = false;
	if (s->clip_timer)
		wl_event_source_timer_update(s->clip_timer, 0);
}

/* A newer copy: what was being read does not matter any more. */
static void clip_forget(struct server *s) {
	free(s->clip_text);
	s->clip_text = NULL;
	s->clip_html = false;
	s->clip_rich = NULL;
	if (s->clip_fd >= 0)
		clip_read_done(s, false);
}

static int on_clip_slow(void *data) {
	struct server *s = data;
	if (s->clip_html && s->clip_fd >= 0)
		clip_read_done(s, false);
	return 0;
}

static int on_clip_data(int fd, uint32_t mask, void *data) {
	(void)mask;
	struct server *s = data;
	for (;;) {
		if (s->clip_len == s->clip_cap && s->clip_cap <
				(s->clip_picture ? WS_PICTURE_MAX : s->clip_html ? WS_HTML_MAX : 0)) {
			char *more = realloc(s->clip_buf, 2 * s->clip_cap + 1);
			if (more) {
				s->clip_buf = more;
				s->clip_cap *= 2;
			}
		}
		if (s->clip_len >= s->clip_cap) {
			/* text too long for the Mac clipboard: keep what fits;
			 * half a picture is none, nor is half the HTML */
			clip_read_done(s, !s->clip_picture && !s->clip_html);
			return 0;
		}
		ssize_t n = read(fd, s->clip_buf + s->clip_len,
			s->clip_cap - s->clip_len);
		if (n > 0) {
			s->clip_len += (size_t)n;
			continue;
		}
		if (n < 0 && errno == EINTR)
			continue;
		if (n < 0 && errno == EAGAIN)
			return 0;
		/* end of the text (or the app gave up) */
		clip_read_done(s, n == 0);
		return 0;
	}
}

static void on_clip_reading_destroy(struct wl_listener *l, void *data) {
	(void)data;
	struct server *s = wl_container_of(l, s, clip_reading_destroy);
	/* the app replaced or withdrew the selection; the pipe still ends
	 * with what it wrote, so only forget the source */
	wl_list_remove(&s->clip_reading_destroy.link);
	s->clip_reading = NULL;
}

/* Starts reading what the app copied, as this type. */
static bool clip_read(struct server *s, struct wlr_data_source *src, const char *mime) {
	int p[2];
	if (pipe2(p, O_CLOEXEC | O_NONBLOCK) < 0)
		return false;
	s->clip_buf = malloc(WS_CLIP_MAX + 1);
	if (!s->clip_buf) {
		close(p[0]);
		close(p[1]);
		return false;
	}
	s->clip_len = 0;
	s->clip_cap = WS_CLIP_MAX;
	s->clip_fd = p[0];
	s->clip_reading = src;
	s->clip_reading_destroy.notify = on_clip_reading_destroy;
	wl_signal_add(&src->events.destroy, &s->clip_reading_destroy);
	s->clip_src = wl_event_loop_add_fd(s->loop, p[0], WL_EVENT_READABLE,
		on_clip_data, s);
	if (s->clip_html) {
		if (!s->clip_timer)
			s->clip_timer = wl_event_loop_add_timer(s->loop, on_clip_slow, s);
		if (s->clip_timer)
			wl_event_source_timer_update(s->clip_timer, 1000);
	}
	wlr_data_source_send(src, mime, p[1]); /* closes p[1] */
	return true;
}

static void on_set_sel(struct wl_listener *l, void *data) {
	(void)data;
	struct server *s = wl_container_of(l, s, set_sel);
	struct wlr_data_source *src = s->seat->selection_source;
	if (!src || src->impl == &mac_clip_impl)
		return; /* cleared, or the Mac's own text coming back */
	const char *mime = NULL;
	for (size_t i = 0; i < sizeof clip_types / sizeof clip_types[0] && !mime; i++) {
		char **t;
		wl_array_for_each(t, &src->mime_types)
			if (!strcmp(*t, clip_types[i])) {
				mime = clip_types[i];
				break;
			}
	}
	bool picture = false;
	if (!mime) {
		char **t;
		wl_array_for_each(t, &src->mime_types)
			if (!strcmp(*t, "image/png"))
				mime = "image/png";
		if (!mime)
			return; /* neither: the Mac clipboard keeps what it has */
		picture = true;
	}
	clip_forget(s); /* a newer copy wins */
	s->clip_picture = picture;
	char **t;
	wl_array_for_each(t, &src->mime_types)
		if (!picture && !strcmp(*t, "text/html"))
			s->clip_rich = "text/html";
	/* programs without HTML may have RTF; encored tells them apart */
	static const char *const rtf[] = { "text/rtf", "application/rtf", "text/richtext" };
	for (size_t i = 0; i < 3 && !picture && !s->clip_rich; i++)
		wl_array_for_each(t, &src->mime_types)
			if (!strcmp(*t, rtf[i]))
				s->clip_rich = rtf[i];
	clip_read(s, src, mime);
}

/* What was copied in Mac OS becomes the Linux selection; takes bytes and
 * html (which may be NULL). */
static struct wlr_data_source *new_source(struct server *s, char *bytes, size_t len,
		char *html, size_t html_len,
		const char *const *types, size_t n_types) {
	struct mac_clip *c = calloc(1, sizeof *c);
	struct clip_data *d = calloc(1, sizeof *d);
	if (!c || !d) {
		free(c);
		free(d);
		free(bytes);
		free(html);
		return NULL;
	}
	*d = (struct clip_data){ .refs = 1, .bytes = bytes, .len = len,
		.html = html, .html_len = html_len };
	c->server = s;
	c->data = d;
	wlr_data_source_init(&c->base, &mac_clip_impl);
	/* the HTML first: an app that takes the first type it knows gets it */
	for (size_t i = html ? 0 : 1; i <= n_types; i++) {
		char **t = wl_array_add(&c->base.mime_types, sizeof *t);
		if (t)
			*t = strdup(i ? types[i - 1] : "text/html");
		if (!t || !*t) {
			if (t)
				c->base.mime_types.size -= sizeof *t;
			wlr_data_source_destroy(&c->base);
			return NULL;
		}
	}
	return &c->base;
}

static void offer(struct server *s, char *bytes, size_t len,
		char *html, size_t html_len,
		const char *const *types, size_t n_types) {
	struct wlr_data_source *c = new_source(s, bytes, len, html, html_len,
		types, n_types);
	if (c)
		wlr_seat_set_selection(s->seat, c, wl_display_next_serial(s->display));
}

/* A file encored has just written, at most max bytes; NULL without one. */
static char *read_mac_file(const char *name, size_t max, size_t *len) {
	char path[256], *bytes = NULL;
	struct stat st;
	int fd = picture_path(path, sizeof path, name)
		? open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW) : -1;
	if (fd < 0)
		return NULL;
	if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0 &&
			(size_t)st.st_size <= max) {
		size_t off = 0;
		*len = (size_t)st.st_size;
		bytes = malloc(*len);
		while (bytes && off < *len) {
			ssize_t n = read(fd, bytes + off, *len - off);
			if (n < 0 && errno == EINTR)
				continue;
			if (n <= 0)
				break;
			off += (size_t)n;
		}
		if (off != *len) {
			free(bytes);
			bytes = NULL;
		}
	}
	close(fd);
	return bytes;
}

/* "clip TEXT" and "styled TEXT" from Mac OS */
static void set_mac_clip(struct server *s, const char *enc, bool styled) {
	char *text = strdup(enc);
	size_t html_len = 0;
	if (!text)
		return;
	ws_decode(text);
	char *html = styled ? read_mac_file("clip-mac.html", WS_HTML_MAX, &html_len) : NULL;
	offer(s, text, strlen(text), html, html_len,
		clip_types, sizeof clip_types / sizeof clip_types[0]);
}

/* "picture" from Mac OS: the file encored has just written */
static void set_mac_picture(struct server *s) {
	static const char *const type[] = { "image/png" };
	size_t len = 0;
	char *bytes = read_mac_file("picture-mac.png", WS_PICTURE_MAX, &len);
	if (bytes)
		offer(s, bytes, len, NULL, 0, type, 1);
}

static void pointer_to(struct server *s, struct win *w, double x, double y) {
	double sx, sy;
	struct wlr_scene_node *n = wlr_scene_node_at(&w->tree->node,
		w->ox + x, w->oy + y, &sx, &sy);
	struct wlr_surface *surf = NULL;
	if (n && n->type == WLR_SCENE_NODE_BUFFER) {
		struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(
			wlr_scene_buffer_from_node(n));
		if (ss)
			surf = ss->surface;
	}
	s->pointer_win = w;
	if (!surf) {
		/* Over the cropped-away CSD margin: keep the last surface so a
		 * drag that leaves the content still reaches the app. */
		if (s->seat->pointer_state.button_count == 0)
			wlr_seat_pointer_clear_focus(s->seat);
		return;
	}
	wlr_seat_pointer_notify_enter(s->seat, surf, sx, sy);
	wlr_seat_pointer_notify_motion(s->seat, now_ms(), sx, sy);
	/* toolkits hold movements back until the frame event after them */
	wlr_seat_pointer_notify_frame(s->seat);
}

static void focus(struct server *s, struct win *w) {
	if (s->focus_win == w)
		return;
	struct win *old = s->focus_win;
	if (old && IS_X(old)) {
#ifdef ENCORE_WS_XWAYLAND
		if (!old->popup)
			wlr_xwayland_surface_activate(old->xw, false);
#endif
	} else if (old && !old->popup && !old->tl_gone)
		wlr_xdg_toplevel_set_activated(old->xs->toplevel, false);
	s->focus_win = w;
	if (!w) {
		wlr_seat_keyboard_notify_clear_focus(s->seat);
		return;
	}
	struct wlr_surface *surf = NULL;
#ifdef ENCORE_WS_XWAYLAND
	if (IS_X(w)) {
		if (!w->popup)
			wlr_xwayland_surface_activate(w->xw, true);
		surf = w->xw->surface;
	} else
#endif
	{
		if (!w->popup && !w->tl_gone)
			wlr_xdg_toplevel_set_activated(w->xs->toplevel, true);
		surf = w->xs->surface;
	}
	if (!surf)
		return;
	wlr_seat_set_keyboard(s->seat, &s->kb);
	wlr_seat_keyboard_notify_enter(s->seat, surf, s->kb.keycodes,
		s->kb.num_keycodes, &s->kb.modifiers);
}

static void relayout_all(struct server *s) {
	struct win *w;
	wl_list_for_each(w, &s->wins, link) {
		w->pw = w->ph = -1; /* force a new output size and scale */
		if (w->mapped)
			layout_window(w);
	}
}

/* --------------------------------------------------------- launching apps */

/* The Exec= line of an installed app's desktop file, found by ID in the
 * XDG data directories (Flatpak's exports included). Only installed apps
 * can be started this way: the Mac side names an ID, never a command. */
static bool desktop_exec(const char *id, char *out, size_t cap, bool *in_sysroot) {
	char dirs[2048], path[1024], line[1024];
	const char *home = getenv("HOME"), *xdg = getenv("XDG_DATA_DIRS");
	/* ENCORE_WS_SYSROOT: the Linux system apps are installed into
	 * (EncoreOS: Debian with Flatpak); its apps are run through
	 * ENCORE_WS_SYSRUN, which enters it */
	const char *sys = getenv("ENCORE_WS_SYSROOT");
	*in_sysroot = false;
	snprintf(dirs, sizeof dirs, "%s/.local/share:%s:/var/lib/flatpak/exports/share%s%s%s%s",
		home ? home : "/nonexistent",
		xdg && *xdg ? xdg : "/usr/local/share:/usr/share",
		sys ? ":" : "", sys ? sys : "", sys ? "/var/lib/flatpak/exports/share:" : "",
		sys ? sys : "");
	if (sys) {
		size_t n = strlen(dirs);
		/* what `sudo apt install` puts there, too */
		snprintf(dirs + n, sizeof dirs - n, "/usr/local/share:%s/usr/share", sys);
	}
	for (char *save = NULL, *d = strtok_r(dirs, ":", &save); d;
			d = strtok_r(NULL, ":", &save)) {
		snprintf(path, sizeof path, "%s/applications/%s.desktop", d, id);
		FILE *f = fopen(path, "r");
		if (!f)
			continue;
		bool entry = false, found = false;
		while (fgets(line, sizeof line, f)) {
			line[strcspn(line, "\r\n")] = 0;
			if (line[0] == '[')
				entry = !strcmp(line, "[Desktop Entry]");
			else if (entry && !strncmp(line, "Exec=", 5)) {
				snprintf(out, cap, "%s", line + 5);
				found = true;
				break;
			}
		}
		fclose(f);
		if (found) {
			*in_sysroot = sys && !strncmp(d, sys, strlen(sys));
			return true;
		}
	}
	return false;
}

/* Splits an Exec= value into argv (desktop entry quoting: double quotes,
 * backslash escapes). The field codes %f and %u become the first of the
 * documents to open, %F and %U all of them; the others are dropped and %%
 * stays a percent sign. */
static int split_exec(char *s, char **argv, int max, char **files, int nfiles) {
	int n = 0;
	char *o = s;
	while (*s && n < max - 1) {
		while (*s == ' ')
			s++;
		if (!*s)
			break;
		char *start = o;
		bool quoted = false;
		int take = 0;
		while (*s && (quoted || *s != ' ')) {
			if (*s == '"') { quoted = !quoted; s++; continue; }
			if (*s == '\\' && s[1]) { s++; *o++ = *s++; continue; }
			if (*s == '@' && s[1] == '@') {
				/* Flatpak's file-forwarding markers (@@ @@u @@f) */
				s += 2;
				while (*s && *s != ' ')
					s++;
				continue;
			}
			if (*s == '%' && s[1]) {
				if (s[1] == '%')
					*o++ = '%';
				else if (s[1] == 'f' || s[1] == 'u')
					take = nfiles > 0 ? 1 : 0;
				else if (s[1] == 'F' || s[1] == 'U')
					take = nfiles;
				s += 2;
				continue;
			}
			*o++ = *s++;
		}
		if (*s)
			s++;
		*o++ = 0;
		if (*start)
			argv[n++] = start;
		for (int i = 0; i < take && n < max - 1; i++)
			argv[n++] = files[i];
	}
	argv[n] = NULL;
	return n;
}

/* Apps started with "launch", so a crash can be reported by name. */
#define MAX_LAUNCHED 64
static struct { pid_t pid; char id[128]; } launched[MAX_LAUNCHED];
static struct server *reap_server;

/* How a launched app ended: the fatal signal of a crash (segmentation
 * fault, bus error, illegal instruction, arithmetic error, abort), else 0.
 * Started through the Linux system's wrapper (bwrap and the shells in
 * between), a crash arrives as exit status 128 + the signal. */
static int crash_signal(int status) {
	int sig = 0;
	if (WIFSIGNALED(status))
		sig = WTERMSIG(status);
	else if (WIFEXITED(status) && WEXITSTATUS(status) > 128)
		sig = WEXITSTATUS(status) - 128;
	switch (sig) {
	case SIGSEGV: case SIGBUS: case SIGILL: case SIGFPE: case SIGABRT:
		return sig;
	default:
		return 0;
	}
}

static int reap(int sig, void *data) {
	(void)sig;
	(void)data;
	int status;
	pid_t pid;
	while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
		for (int i = 0; i < MAX_LAUNCHED; i++) {
			if (launched[i].pid != pid)
				continue;
			int fatal = crash_signal(status);
			/* "crashed ID SIGNAL": Mac OS says the application
			 * unexpectedly quit */
			if (fatal && reap_server)
				emit(reap_server, "crashed %s %d", launched[i].id, fatal);
			launched[i].pid = 0;
		}
	}
	return 0;
}

/* A document's path as the Linux system's apps see it. ENCORE_WS_SYSPATHS
 * has what is where in there: "FROM=TO:FROM=TO". */
static void inside_path(char *path, size_t cap) {
	const char *m = getenv("ENCORE_WS_SYSPATHS");
	while (m && *m) {
		size_t n = strcspn(m, ":"), from = strcspn(m, "=:");
		if (from < n && !strncmp(path, m, from) &&
				(path[from] == '/' || !path[from])) {
			char out[4096];
			snprintf(out, sizeof out, "%.*s%s", (int)(n - from - 1),
				m + from + 1, path + from);
			snprintf(path, cap, "%s", out);
			return;
		}
		m += n + (m[n] == ':');
	}
}

#define MAX_DOCUMENTS 32

/* Flatpak apps see little of the disk: this one gets the folder each
 * document is in (its file alone in the home folder itself), as if it had
 * been chosen in an Open dialog. */
static int allow_flatpak(char **argv, int argc, int max, char **files,
		int nfiles, char allow[][4200]) {
	const char *base = argc > 1 ? strrchr(argv[0], '/') : NULL;
	base = base ? base + 1 : argv[0];
	if (argc < 3 || strcmp(base, "flatpak") || strcmp(argv[1], "run"))
		return argc;
	for (int i = 0; i < nfiles && argc < max - 1; i++) {
		char dir[4096];
		if (files[i][0] != '/')
			continue;	/* an address, not a file */
		snprintf(dir, sizeof dir, "%s", files[i]);
		char *slash = strrchr(dir, '/');
		int depth = 0;
		for (char *c = dir; c < slash; c++)
			depth += *c == '/';
		if (slash > dir && depth > 2)
			*slash = 0;
		snprintf(allow[i], sizeof allow[i], "--filesystem=%s", dir);
		memmove(argv + 3, argv + 2, (argc - 1) * sizeof *argv);
		argv[2] = allow[i];
		argc++;
	}
	return argc;
}

static void launch(struct server *s, const char *id, const char *encoded) {
	static char paths[MAX_DOCUMENTS][4096], allow[MAX_DOCUMENTS][4200];
	char exec[1024], *argv[64 + 2 * MAX_DOCUMENTS], *full[66 + 2 * MAX_DOCUMENTS];
	char *files[MAX_DOCUMENTS];
	int nfiles = 0;
	bool in_sys;
	if (!desktop_exec(id, exec, sizeof exec, &in_sys)) {
		emit(s, "failed %s not-installed", id);
		return;
	}
	while (encoded && *encoded && nfiles < MAX_DOCUMENTS) {
		size_t n = strcspn(encoded, " ");
		if (n && n < sizeof paths[0]) {
			memcpy(paths[nfiles], encoded, n);
			paths[nfiles][n] = 0;
			ws_decode(paths[nfiles]);
			if (in_sys)
				inside_path(paths[nfiles], sizeof paths[0]);
			files[nfiles] = paths[nfiles];
			nfiles++;
		}
		encoded += n + (encoded[n] == ' ');
	}
	int max = (int)(sizeof argv / sizeof *argv);
	int argc = split_exec(exec, argv, max, files, nfiles);
	argc = allow_flatpak(argv, argc, max, files, nfiles, allow);
	if (argc == 0) {
		emit(s, "failed %s bad-entry", id);
		return;
	}
	char **run = argv;
	const char *wrap = getenv("ENCORE_WS_SYSRUN");
	if (in_sys && wrap) {
		full[0] = (char *)wrap;
		memcpy(full + 1, argv, (argc + 1) * sizeof *argv);
		run = full;
	}
	pid_t pid = fork();
	if (pid == 0) {
		setsid();
		sigset_t none;
		sigemptyset(&none);
		sigprocmask(SIG_SETMASK, &none, NULL);
		signal(SIGPIPE, SIG_DFL);
		/* linux-run: started again while it runs, it is the same app */
		setenv("ENCOREOS_APP", id, 1);
		execvp(run[0], run);
		_exit(127);
	}
	if (pid < 0) {
		emit(s, "failed %s no-process", id);
		return;
	}
	reap_server = s;
	for (int i = 0; i < MAX_LAUNCHED; i++)
		if (!launched[i].pid) {
			launched[i].pid = pid;
			snprintf(launched[i].id, sizeof launched[i].id, "%s", id);
			break;
		}
}

/* -------------------------------------------------------- control socket */

static void greet(struct server *s);

/* The keymap with the characters of s->spare on <FK13> to <FK24>, or NULL
 * when there are none. */
static struct xkb_keymap *with_spare_keys(struct server *s,
		struct xkb_context *xc, struct xkb_keymap *km) {
	bool any = false;
	for (int i = 0; i < N_SPARE; i++)
		any = any || s->spare[i];
	char *text = any ? xkb_keymap_get_as_string(km, XKB_KEYMAP_FORMAT_TEXT_V1) : NULL;
	/* "xkb_symbols" is the last section but one: its end is the first
	 * line that is only "};" after it */
	char *sym = text ? strstr(text, "xkb_symbols ") : NULL;
	char *end = sym ? strstr(sym, "\n};") : NULL;
	size_t cap = text ? strlen(text) + N_SPARE * 96 + 1 : 0;
	char *out = end ? malloc(cap) : NULL;
	struct xkb_keymap *with = NULL;
	if (out) {
		size_t n = (size_t)(end - text);
		memcpy(out, text, n);
		for (int i = 0; i < N_SPARE; i++)
			if (s->spare[i])
				n += (size_t)snprintf(out + n, cap - n,
					"\n\toverride key <FK%d> { type= \"ONE_LEVEL\", symbols[1]= [ U%04X ] };",
					13 + i, s->spare[i]);
		snprintf(out + n, cap - n, "%s", end);
		with = xkb_keymap_new_from_string(xc, out, XKB_KEYMAP_FORMAT_TEXT_V1,
			XKB_KEYMAP_COMPILE_NO_FLAGS);
	}
	free(out);
	free(text);
	return with;
}

/* The keyboard layout Linux applications see: Mac OS sends key positions
 * (Linux key codes), and this layout turns them into characters, so it
 * must be the one chosen in Mac OS's Keyboard control panel ("keymap fr",
 * "keymap ch:fr"). Wayland clients and Xwayland get the new keymap from
 * the seat. A layout XKB does not know leaves the current one. */
static bool set_keymap(struct server *s, const char *spec) {
	char layout[sizeof ((struct ws_cmd *)0)->name], *variant;
	snprintf(layout, sizeof layout, "%s", spec);
	variant = strchr(layout, ':');
	if (variant)
		*variant++ = 0;
	struct xkb_rule_names names = { .layout = layout, .variant = variant };
	struct xkb_context *xc = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	struct xkb_keymap *km = xc ? xkb_keymap_new_from_names(xc, &names,
		XKB_KEYMAP_COMPILE_NO_FLAGS) : NULL;
	bool ok = km != NULL;
	if (km) {
		struct xkb_keymap *with = with_spare_keys(s, xc, km);
		wlr_keyboard_set_keymap(&s->kb, with ? with : km);
		if (with)
			xkb_keymap_unref(with);
		xkb_keymap_unref(km);
	} else {
		fprintf(stderr, "encore-ws: no keyboard layout %s\n", spec);
	}
	if (xc)
		xkb_context_unref(xc);
	return ok;
}

static void press(struct server *s, uint32_t code, bool down) {
	bool held = false;
	for (size_t i = 0; i < s->kb.num_keycodes; i++)
		held |= s->kb.keycodes[i] == code;
	if (held == down)
		return;
	struct wlr_keyboard_key_event e = {
		.time_msec = now_ms(), .keycode = code, .update_state = true,
		.state = down ? WL_KEYBOARD_KEY_STATE_PRESSED
		              : WL_KEYBOARD_KEY_STATE_RELEASED,
	};
	wlr_keyboard_notify_key(&s->kb, &e);
}

/* Mac OS composes accents itself: Option-e and then e arrives as "e with an
 * acute accent", and no key of the layout may have that. It goes on one of
 * the keys F13 to F24, which Mac OS never sends, and that key is pressed.
 * The last twelve such characters stay, so typing one again costs nothing. */
static void type_char(struct server *s, uint32_t c) {
	int i = 0;
	while (i < N_SPARE && s->spare[i] != c)
		i++;
	if (i == N_SPARE) {
		i = s->spare_next;
		s->spare_next = (i + 1) % N_SPARE;
		s->spare[i] = c;
		if (!set_keymap(s, s->layout)) {
			s->spare[i] = 0;
			return;
		}
	}
	press(s, SPARE_CODE + (uint32_t)i, true);
	press(s, SPARE_CODE + (uint32_t)i, false);
}

/* Wheel steps (positive: right, down) to the app under the pointer. */
static void scroll(struct server *s, double x, double y) {
	uint32_t t = now_ms();
	if (y != 0)
		wlr_seat_pointer_notify_axis(s->seat, t,
			WL_POINTER_AXIS_VERTICAL_SCROLL, y * 15,
			(int32_t)lround(y * 120), WL_POINTER_AXIS_SOURCE_WHEEL,
			WL_POINTER_AXIS_RELATIVE_DIRECTION_IDENTICAL);
	if (x != 0)
		wlr_seat_pointer_notify_axis(s->seat, t,
			WL_POINTER_AXIS_HORIZONTAL_SCROLL, x * 15,
			(int32_t)lround(x * 120), WL_POINTER_AXIS_SOURCE_WHEEL,
			WL_POINTER_AXIS_RELATIVE_DIRECTION_IDENTICAL);
	wlr_seat_pointer_notify_frame(s->seat);
}

/* Dropping what was dragged from the Finder or a Mac program: Mac OS had
 * the drag, so the app sees all of it at once: the pointer arrives with
 * it, the app says what it takes, and the button goes up. */
#define DROP_EVERY_MS 40
#define DROP_TRIES 40

/* The way back: a path of the Linux system's apps as the PC's. */
static void outside_path(char *path, size_t cap) {
	const char *m = getenv("ENCORE_WS_SYSPATHS");
	while (m && *m) {
		size_t n = strcspn(m, ":"), from = strcspn(m, "=:");
		const char *to = m + from + 1;
		size_t tl = from < n ? n - from - 1 : 0;
		if (tl && !strncmp(path, to, tl) && (path[tl] == '/' || !path[tl])) {
			char out[4096];
			snprintf(out, sizeof out, "%.*s%s", (int)from, m, path + tl);
			snprintf(path, cap, "%s", out);
			return;
		}
		m += n + (m[n] == ':');
	}
}

static void give_end(struct server *s) {
	if (s->give_src)
		wl_event_source_remove(s->give_src);
	if (s->give_buf)
		close(s->give_fd);
	free(s->give_buf);
	s->give_src = NULL;
	s->give_buf = NULL;
}

/* All of it has come: tell the Mac side. */
static void give(struct server *s) {
	char *line = NULL;
	size_t len = 0;
	int files = 0;
	FILE *f = open_memstream(&line, &len);
	if (!f)
		return;
	s->give_buf[s->give_len] = 0;
	fputs(s->give_files ? "dragging files" : "dragging text ", f);
	if (s->give_files) {
		/* text/uri-list: a line each, "#" for comments */
		for (char *save = NULL, *u = strtok_r(s->give_buf, "\r\n", &save); u;
				u = strtok_r(NULL, "\r\n", &save)) {
			char path[4096], enc[3 * sizeof path];
			if (strncmp(u, "file://", 7))
				continue;
			u = strchr(u + 7, '/');         /* a host name may be there */
			if (!u || strlen(u) >= sizeof path)
				continue;
			strcpy(path, u);
			ws_decode(path);
			outside_path(path, sizeof path);
			ws_encode(path, enc, sizeof enc);
			fprintf(f, " %s", enc);
			files++;
		}
	} else {
		char *enc = malloc(3 * s->give_len + 1);
		if (enc) {
			ws_encode(s->give_buf, enc, 3 * s->give_len + 1);
			fputs(enc, f);
		}
		free(enc);
	}
	fputc('\n', f);
	fclose(f);
	if (line && s->client_fd >= 0 && (files || (!s->give_files && s->give_len))) {
		if (getenv("ENCORE_WS_TRACE"))
			fwrite(line, 1, len, stderr);
		write_line(s->client_fd, line, (int)len);
	}
	free(line);
}

static int on_give(int fd, uint32_t mask, void *data) {
	struct server *s = data;
	(void)mask;
	for (;;) {
		ssize_t n = read(fd, s->give_buf + s->give_len, WS_CLIP_MAX - s->give_len);
		if (n < 0 && errno == EINTR)
			continue;
		if (n < 0 && errno == EAGAIN)
			return 0;
		if (n > 0) {
			s->give_len += n;
			continue;               /* full: the next read returns 0 */
		}
		if (n == 0)
			give(s);
		give_end(s);
		return 0;
	}
}

/* What an app drags is read as soon as the drag begins, so that Mac OS has
 * it when the pointer leaves the Linux windows. */
static void take(struct server *s, struct wlr_data_source *src) {
	static const char *const types[] = { "text/uri-list",
		"text/plain;charset=utf-8", "UTF8_STRING", "text/plain" };
	int fds[2];
	give_end(s);
	for (size_t i = 0; i < sizeof types / sizeof types[0]; i++) {
		char **t;
		bool has = false;
		wl_array_for_each(t, &src->mime_types)
			has = has || !strcmp(*t, types[i]);
		if (!has)
			continue;
		if (pipe2(fds, O_CLOEXEC) < 0)
			return;
		if (!(s->give_buf = malloc(WS_CLIP_MAX + 1))) {
			close(fds[0]);
			close(fds[1]);
			return;
		}
		fcntl(fds[0], F_SETFL, O_NONBLOCK);
		s->give_fd = fds[0];
		s->give_len = 0;
		s->give_files = i == 0;
		s->give_src = wl_event_loop_add_fd(s->loop, fds[0],
			WL_EVENT_READABLE, on_give, s);
		wlr_data_source_send(src, types[i], fds[1]);    /* closes it */
		return;
	}
}

static void on_app_drag_destroy(struct wl_listener *l, void *data) {
	(void)data;
	struct server *s = wl_container_of(l, s, app_drag_destroy);
	give_end(s);
	wl_list_remove(&s->app_drag_destroy.link);
	s->app_drag = NULL;
}

static void on_start_drag(struct wl_listener *l, void *data) {
	struct server *s = wl_container_of(l, s, req_start_drag);
	struct wlr_seat_request_start_drag_event *e = data;
	if (s->drag || s->app_drag || !wlr_seat_validate_pointer_grab_serial(
			s->seat, e->origin, e->serial)) {
		if (e->drag->source)
			wlr_data_source_destroy(e->drag->source);
		return;
	}
	s->app_drag = e->drag;
	s->app_drag_destroy.notify = on_app_drag_destroy;
	wl_signal_add(&e->drag->events.destroy, &s->app_drag_destroy);
	wlr_seat_start_pointer_drag(s->seat, e->drag, e->serial);
	if (e->drag->source)
		take(s, e->drag->source);
}

/* An app's drag at a point of window w, where it began and which the Mac
 * side goes on naming: the window that is under the pointer now gets it,
 * or none (the pointer is over something of Mac OS's). The one it began in
 * is looked at first, then the one last in front. */
static void drag_to(struct server *s, struct win *w, double x, double y) {
	double sx = w->place_x + x, sy = w->place_y + y;
	struct win *in = NULL, *o;
	if (x >= 0 && y >= 0 && x < w->geo.width && y < w->geo.height)
		in = w;
	if (!in)
		wl_list_for_each(o, &s->wins, link)
			if (o->mapped && o->placed && sx >= o->place_x && sy >= o->place_y &&
					sx < o->place_x + o->geo.width &&
					sy < o->place_y + o->geo.height &&
					(!in || o == s->focus_win))
				in = o;
	if (in)
		pointer_to(s, in, sx - in->place_x, sy - in->place_y);
	else
		wlr_seat_pointer_notify_clear_focus(s->seat);
}

static void on_drag_destroy(struct wl_listener *l, void *data) {
	(void)data;
	struct server *s = wl_container_of(l, s, drag_destroy);
	wl_list_remove(&s->drag_destroy.link);
	s->drag = NULL;
}

static int on_drag_timer(void *data) {
	struct server *s = data;
	struct win *w = find_win(s, s->drag_win);
	if (!s->drag)
		return 0;
	struct wlr_data_source *src = s->drag->source;
	bool taken = src && src->accepted && src->current_dnd_action;
	if (!taken && w && ++s->drag_tries < DROP_TRIES) {
		/* X11 apps answer to movement */
		pointer_to(s, w, s->drag_x + (s->drag_tries & 1), s->drag_y);
		wl_event_source_timer_update(s->drag_timer, DROP_EVERY_MS);
		return 0;
	}
	if (!taken)
		emit(s, "refused %u", s->drag_win);
	wlr_seat_pointer_notify_button(s->seat, now_ms(), 0x110,
		WL_POINTER_BUTTON_STATE_RELEASED);
	wlr_seat_pointer_notify_frame(s->seat);
	return 0;
}

static pid_t pid_of(struct win *w) {
	pid_t pid = 0;
#ifdef ENCORE_WS_XWAYLAND
	if (IS_X(w))
		return w->xw->pid;
#endif
	if (w->xs)
		wl_client_get_credentials(wl_resource_get_client(
			w->xs->surface->resource), &pid, NULL, NULL);
	return pid;
}

/* Force Quit: the app's whole process group when it was launched from here
 * (each has its own), else the process that has the window. */
static void kill_app(struct win *w) {
	pid_t pid = pid_of(w);
	if (pid <= 1 || pid == getpid())
		return;
	pid_t group = getpgid(pid);
	for (int i = 0; i < MAX_LAUNCHED; i++)
		if (group > 1 && launched[i].pid == group) {
			kill(-group, SIGKILL);
			break;
		}
	kill(pid, SIGKILL);
}

static struct wlr_surface *surface_of(struct win *w) {
#ifdef ENCORE_WS_XWAYLAND
	if (IS_X(w))
		return w->xw->surface;
#endif
	return w->xs->surface;
}

static void drop(struct server *s, struct win *w, const struct ws_cmd *c) {
	static const char *const file_types[] = { "text/uri-list" };
	struct wlr_surface *surf = surface_of(w);
	struct wlr_seat_client *sc = surf ? wlr_seat_client_for_wl_client(s->seat,
		wl_resource_get_client(surf->resource)) : NULL;
	if (s->drag || !sc)
		return;
	char *bytes = NULL;
	size_t len = 0;
	if (c->text) {
		if (!(bytes = strdup(c->text)))
			return;
		ws_decode(bytes);
		len = strlen(bytes);
	} else {
		/* "file:///home/linux/a%20b\r\n" for each */
		FILE *f = open_memstream(&bytes, &len);
		if (!f)
			return;
		for (const char *p = c->files; *p; ) {
			char path[4096];
			size_t n = strcspn(p, " ");
			if (n && n < sizeof path) {
				memcpy(path, p, n);
				path[n] = 0;
				ws_decode(path);
				inside_path(path, sizeof path);
				fputs("file://", f);
				for (const unsigned char *u = (unsigned char *)path; *u; u++)
					fprintf(f, isalnum(*u) || strchr("/._-~", *u) ? "%c" : "%%%02X", *u);
				fputs("\r\n", f);
			}
			p += n + (p[n] == ' ');
		}
		fclose(f);
	}
	struct wlr_data_source *src = new_source(s, bytes, len, NULL, 0,
		c->text ? clip_types : file_types,
		c->text ? sizeof clip_types / sizeof clip_types[0] : 1);
	if (!src)
		return;
	src->actions = WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY;
	struct wlr_drag *drag = wlr_drag_create(sc, src, NULL);
	if (!drag) {
		wlr_data_source_destroy(src);
		return;
	}
	s->drag = drag;
	s->drag_win = w->id;
	s->drag_x = c->x;
	s->drag_y = c->y;
	s->drag_tries = 0;
	s->drag_destroy.notify = on_drag_destroy;
	wl_signal_add(&drag->events.destroy, &s->drag_destroy);
	wlr_seat_pointer_clear_focus(s->seat);
	wlr_seat_start_pointer_drag(s->seat, drag, wl_display_next_serial(s->display));
	/* the button that holds it: the drag ends when it goes up */
	wlr_seat_pointer_notify_button(s->seat, now_ms(), 0x110,
		WL_POINTER_BUTTON_STATE_PRESSED);
	pointer_to(s, w, c->x, c->y);
	wl_event_source_timer_update(s->drag_timer, DROP_EVERY_MS);
}

static void command(struct server *s, char *line) {
	struct ws_cmd c;
	if (!ws_parse(line, &c)) {
		wlr_log(WLR_INFO, "ignored command: %s", line);
		return;
	}
	struct win *w = c.id ? find_win(s, c.id) : NULL;
	switch (c.op) {
	case WS_SCREEN:
		s->screen_w = c.a;
		s->screen_h = c.b;
#ifdef ENCORE_WS_XWAYLAND
		x_screen_output(s);
#endif
		break;
	case WS_SCALE:
		if (c.f > 0.5 && c.f <= 4 && fabs(c.f - s->scale) > 0.001) {
			s->scale = (float)c.f;
			relayout_all(s);
		}
		emit_display(s, "scale %.3f", s->scale);
		break;
	case WS_PLACE:
		if (w) {
			w->place_x = c.a;
			w->place_y = c.b;
			w->placed = true;
#ifdef ENCORE_WS_XWAYLAND
			/* X windows live in one shared root: put the window where
			 * the Mac shows it, so its menus (absolute positions)
			 * land next to it */
			if (IS_X(w) && !w->popup)
				wlr_xwayland_surface_configure(w->xw, c.a, c.b,
					w->xw->width, w->xw->height);
#endif
			show_window(w);
		}
		break;
	case WS_CONFIGURE:
#ifdef ENCORE_WS_XWAYLAND
		if (w && IS_X(w)) {
			if (!w->popup && c.a > 0 && c.b > 0)
				wlr_xwayland_surface_configure(w->xw, w->place_x,
					w->place_y, c.a, c.b);
			break;
		}
#endif
		if (w && !w->popup && !w->tl_gone && c.a > 0 && c.b > 0)
			wlr_xdg_toplevel_set_size(w->xs->toplevel, c.a, c.b);
		break;
	case WS_FOCUS:
		focus(s, w);
		break;
	case WS_CLOSE:
#ifdef ENCORE_WS_XWAYLAND
		if (w && IS_X(w)) {
			wlr_xwayland_surface_close(w->xw);
			break;
		}
#endif
		if (w && !w->popup && !w->tl_gone)
			wlr_xdg_toplevel_send_close(w->xs->toplevel);
		else if (w && w->popup)
			wlr_xdg_popup_destroy(w->xs->popup);
		break;
	case WS_KILL:
		if (w)
			kill_app(w);
		break;
	case WS_DROP:
		if (w && w->mapped)
			drop(s, w, &c);
		break;
	case WS_MOTION:
		/* a drop goes on by itself for a moment */
		if (w && w->mapped && s->app_drag)
			drag_to(s, w, c.x, c.y);
		else if (w && w->mapped && !s->drag)
			pointer_to(s, w, c.x, c.y);
		break;
	case WS_LEAVE:
		if (s->seat->pointer_state.button_count == 0 && !s->drag) {
			wlr_seat_pointer_clear_focus(s->seat);
			s->pointer_win = NULL;
		}
		break;
	case WS_BUTTON:
		if (s->drag)
			break;
		wlr_seat_pointer_notify_button(s->seat, now_ms(), c.a,
			c.b ? WL_POINTER_BUTTON_STATE_PRESSED
			    : WL_POINTER_BUTTON_STATE_RELEASED);
		wlr_seat_pointer_notify_frame(s->seat);
		break;
	case WS_AXIS:
		scroll(s, c.x, c.y);
		break;
	case WS_LAUNCH:
		launch(s, c.name, c.files);
		break;
	case WS_CLIP:
	case WS_STYLED:
		set_mac_clip(s, c.text, c.op == WS_STYLED);
		break;
	case WS_PICTURE:
		set_mac_picture(s);
		break;
	case WS_HELLO:
		greet(s);
		break;
	case WS_KEYMAP:
		if (set_keymap(s, c.name))
			snprintf(s->layout, sizeof s->layout, "%s", c.name);
		break;
	case WS_CHAR:
		type_char(s, (uint32_t)c.a);
		break;
	case WS_REPEAT:
		/* the Keyboard control panel's Key Repeat Rate and Delay Until
		 * Repeat; clients repeat keys themselves from these */
		wlr_keyboard_set_repeat_info(&s->kb, c.a, c.b);
		break;
	case WS_KEY:
		press(s, (uint32_t)c.a, c.b != 0);
		break;
	}
}

static void drop_client(struct server *s) {
	if (s->client_src)
		wl_event_source_remove(s->client_src);
	if (s->client_fd >= 0)
		close(s->client_fd);
	s->client_src = NULL;
	s->client_fd = -1;
	s->inlen = 0;
}

static int on_client(int fd, uint32_t mask, void *data) {
	struct server *s = data;
	if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) {
		drop_client(s);
		return 0;
	}
	ssize_t n = read(fd, s->inbuf + s->inlen, sizeof s->inbuf - 1 - s->inlen);
	if (n <= 0) {
		if (n < 0 && (errno == EINTR || errno == EAGAIN))
			return 0;
		drop_client(s);
		return 0;
	}
	s->inlen += n;
	s->inbuf[s->inlen] = 0;
	char *start = s->inbuf, *nl;
	while ((nl = strchr(start, '\n'))) {
		*nl = 0;
		command(s, start);
		start = nl + 1;
	}
	s->inlen -= start - s->inbuf;
	memmove(s->inbuf, start, s->inlen);
	if (s->inlen == sizeof s->inbuf - 1)
		s->inlen = 0; /* a line longer than the buffer: discard it */
	return 0;
}

/* "hello" and every window as it stands, for a Mac side that is new or
 * started afresh (Linux Windows asks with "hello" when it starts, as
 * Mac OS may have restarted while this connection stayed up), and the
 * text a Linux app has on the clipboard. */
static void greet(struct server *s) {
	emit(s, "hello 1");
	struct win *w;
	wl_list_for_each_reverse(w, &s->wins, link) {
#ifdef ENCORE_WS_XWAYLAND
		if (IS_X(w)) {
			if (w->x_announced) {
				w->x_announced = false;
				x_announce(w);
				if (w->announced)
					emit(s, "size %u %d %d %d %d %s", w->id,
						w->geo.width, w->geo.height, w->pw,
						w->ph, w->path);
			}
			continue;
		}
#endif
		if (w->popup ? !w->xs->popup : w->tl_gone)
			continue; /* the role is gone; the surface soon will be */
		if (w->popup)
			emit(s, "new %u popup %u %d %d", w->id,
				w->parent ? w->parent->id : 0,
				w->xs->popup->current.geometry.x,
				w->xs->popup->current.geometry.y);
		else {
			emit(s, "new %u toplevel", w->id);
			if (w->xs->toplevel->parent) {
				struct win *pw = win_for_surface(s, w->xs->toplevel->parent->base->surface);
				if (pw)
					emit(s, "dialog %u %u", w->id, pw->id);
			}
			emit_text(s, "title", w->id, w->xs->toplevel->title);
			emit_app(s, w, w->xs->toplevel->app_id);
			if (w->menubar[0])
				emit(s, "menubar %u %s", w->id, w->menubar);
		}
		if (w->announced)
			emit(s, "size %u %d %d %d %d %s", w->id, w->geo.width,
				w->geo.height, w->pw, w->ph, w->path);
	}
	if (s->focus_win && !s->focus_win->popup)
		emit(s, "focused %u", s->focus_win->id);
	on_set_sel(&s->set_sel, NULL);
}

static int on_listen(int fd, uint32_t mask, void *data) {
	(void)mask;
	struct server *s = data;
	int c = accept4(fd, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
	if (c < 0)
		return 0;
	drop_client(s); /* one Mac at a time; the newest wins */
	s->client_fd = c;
	s->cursor_sent[0] = 0;
	s->client_src = wl_event_loop_add_fd(s->loop, c, WL_EVENT_READABLE,
		on_client, s);
	greet(s);
	return 0;
}

static void drop_display(struct server *s) {
	if (s->dclient_src)
		wl_event_source_remove(s->dclient_src);
	if (s->dclient_fd >= 0)
		close(s->dclient_fd);
	s->dclient_src = NULL;
	s->dclient_fd = -1;
	s->dinlen = 0;
}

static int on_display_client(int fd, uint32_t mask, void *data) {
	struct server *s = data;
	if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) {
		drop_display(s);
		return 0;
	}
	ssize_t n = read(fd, s->dinbuf + s->dinlen, sizeof s->dinbuf - 1 - s->dinlen);
	if (n <= 0) {
		if (n < 0 && (errno == EINTR || errno == EAGAIN))
			return 0;
		drop_display(s);
		return 0;
	}
	s->dinlen += n;
	s->dinbuf[s->dinlen] = 0;
	char *start = s->dinbuf, *nl;
	while ((nl = strchr(start, '\n'))) {
		*nl = 0;
		/* The compositor sends only the PC mouse's wheel over a Linux
		 * window ("axis DX DY"; Mac OS 9 has no wheel events). Nothing
		 * else is taken from it. */
		struct ws_cmd c;
		if (ws_parse(start, &c) && c.op == WS_AXIS)
			scroll(s, c.x, c.y);
		start = nl + 1;
	}
	s->dinlen -= start - s->dinbuf;
	memmove(s->dinbuf, start, s->dinlen);
	if (s->dinlen == sizeof s->dinbuf - 1)
		s->dinlen = 0;
	return 0;
}

static int on_display_listen(int fd, uint32_t mask, void *data) {
	(void)mask;
	struct server *s = data;
	int c = accept4(fd, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
	if (c < 0)
		return 0;
	drop_display(s);
	s->dclient_fd = c;
	s->dclient_src = wl_event_loop_add_fd(s->loop, c, WL_EVENT_READABLE,
		on_display_client, s);
	emit_display(s, "hello 1");
	emit_display(s, "scale %.3f", s->scale);
	struct win *w;
	wl_list_for_each_reverse(w, &s->wins, link) {
		show_window(w);
		w->full = true; /* the compositor has no pixels yet */
		if (w->mapped)
			wlr_output_schedule_frame(w->output);
	}
	return 0;
}

/* ------------------------------------------------- native surfaces (-n) */

static void drop_native(struct server *s, int i) {
	struct native_client *c = &s->native[i];
	if (c->src)
		wl_event_source_remove(c->src);
	if (c->fd >= 0)
		close(c->fd);
	c->src = NULL;
	c->fd = -1;
	c->token[0] = 0;
	c->inlen = 0;
}

static void native_command(struct server *s, int i, char *line) {
	struct native_client *c = &s->native[i];
	if (!strncmp(line, "claim ", 6)) {
		const char *t = line + 6;
		size_t n = strlen(t);
		/* letters, digits, '-' and '_': it ends an app id */
		/* tokens are long and random (libencore: 128 bits), so one
		   program cannot guess another's; one claim a connection */
		if (n < 16 || n >= sizeof c->token || c->token[0] || strspn(t,
		    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") != n) {
			write_line(c->fd, "taken\n", 6);
			return;
		}
		for (int j = 0; j < (int)(sizeof s->native / sizeof s->native[0]); j++)
			if (j != i && s->native[j].fd >= 0 && !strcmp(s->native[j].token, t)) {
				write_line(c->fd, "taken\n", 6);
				return;
			}
		strcpy(c->token, t);
		write_line(c->fd, "claimed\n", 8);
		/* windows that were already there: announce them to their owner */
		struct win *w;
		wl_list_for_each_reverse(w, &s->wins, link)
			if (w->announced && native_owner(s, w->id) == i)
				emit(s, "size %u %d %d %d %d %s", w->id, w->geo.width,
					w->geo.height, w->pw, w->ph, w->path);
		return;
	}
	struct ws_cmd cmd;
	if (!ws_parse(line, &cmd) || !cmd.id || native_owner(s, cmd.id) != i)
		return;
	if (cmd.op == WS_PLACE || cmd.op == WS_CONFIGURE || cmd.op == WS_CLOSE)
		command(s, line);
}

static int on_native_client(int fd, uint32_t mask, void *data) {
	struct server *s = data;
	int i;
	for (i = 0; i < (int)(sizeof s->native / sizeof s->native[0]); i++)
		if (s->native[i].fd == fd)
			break;
	if (i == (int)(sizeof s->native / sizeof s->native[0]))
		return 0;
	struct native_client *c = &s->native[i];
	if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) {
		drop_native(s, i);
		return 0;
	}
	ssize_t n = read(fd, c->in + c->inlen, sizeof c->in - 1 - c->inlen);
	if (n <= 0) {
		if (n < 0 && (errno == EINTR || errno == EAGAIN))
			return 0;
		drop_native(s, i);
		return 0;
	}
	c->inlen += n;
	c->in[c->inlen] = 0;
	char *start = c->in, *nl;
	while ((nl = strchr(start, '\n'))) {
		*nl = 0;
		native_command(s, i, start);
		start = nl + 1;
	}
	c->inlen -= start - c->in;
	memmove(c->in, start, c->inlen);
	if (c->inlen == sizeof c->in - 1)
		c->inlen = 0;             /* a line too long: dropped */
	return 0;
}

static int on_native_listen(int fd, uint32_t mask, void *data) {
	(void)mask;
	struct server *s = data;
	int c = accept4(fd, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
	if (c < 0)
		return 0;
	for (int i = 0; i < (int)(sizeof s->native / sizeof s->native[0]); i++)
		if (s->native[i].fd < 0) {
			s->native[i].fd = c;
			s->native[i].src = wl_event_loop_add_fd(s->loop, c,
				WL_EVENT_READABLE, on_native_client, s);
			write_line(c, "hello 1\n", 8);
			char line[32];
			int n = snprintf(line, sizeof line, "scale %.3f\n", s->scale);
			write_line(c, line, n);
			return 0;
		}
	close(c);                         /* sixteen native programs at once */
	return 0;
}

static int listen_on(const char *path) {
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	if (strlen(path) >= sizeof a.sun_path)
		return -1;
	strcpy(a.sun_path, path);
	unlink(path);
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	if (fd < 0)
		return -1;
	if (bind(fd, (struct sockaddr *)&a, sizeof a) < 0 || listen(fd, 2) < 0) {
		close(fd);
		return -1;
	}
	chmod(path, 0600);
	return fd;
}

static int open_display(struct server *s, const char *path) {
	int fd = listen_on(path);
	if (fd < 0)
		return -1;
	s->dlisten_fd = fd;
	s->dlisten_src = wl_event_loop_add_fd(s->loop, fd, WL_EVENT_READABLE,
		on_display_listen, s);
	return 0;
}

static int open_control(struct server *s, const char *path) {
	int fd = listen_on(path);
	if (fd < 0)
		return -1;
	s->listen_fd = fd;
	s->listen_src = wl_event_loop_add_fd(s->loop, fd, WL_EVENT_READABLE,
		on_listen, s);
	return 0;
}

static int open_native(struct server *s, const char *path) {
	int fd = listen_on(path);
	if (fd < 0)
		return -1;
	/* native applications run as their own users (sandboxed); what one
	 * can do here is limited to the windows it made itself */
	chmod(path, 0666);
	s->nlisten_fd = fd;
	s->nlisten_src = wl_event_loop_add_fd(s->loop, fd, WL_EVENT_READABLE,
		on_native_listen, s);
	return 0;
}

/* ---------------------------------------------------------------- main */

static const struct wlr_keyboard_impl kb_impl = { .name = "encore-keyboard" };

static void usage(void) {
	fprintf(stderr,
		"usage: encore-ws [-c control.sock] [-d display.sock] [-n native.sock]\n"
		"                [-s scale]\n"
		"                [-- command ...]\n"
		"       encore-ws -T DIR   writes the pointer theme for Linux apps\n"
		"Runs the EncoreOS window server; with a command, starts it with\n"
		"WAYLAND_DISPLAY set.\n");
}

/* Frame files left by window servers that are gone (a crash, a kill):
 * they would fill /dev/shm over time. Only files named encore-ws.PID.N
 * whose process no longer exists. */
static void remove_stale_frames(void) {
	const char *dir = getenv("ENCORE_WS_FRAMES");
	if (!dir)
		dir = "/dev/shm";
	DIR *d = opendir(dir);
	if (!d)
		return;
	struct dirent *e;
	while ((e = readdir(d))) {
		int pid;
		unsigned id;
		char path[512];
		if (sscanf(e->d_name, "encore-ws.%d.%u", &pid, &id) != 2 || pid <= 0)
			continue;
		if (kill(pid, 0) == 0 || errno != ESRCH)
			continue;
		snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
		unlink(path);
	}
	closedir(d);
}

int main(int argc, char **argv) {
	remove_stale_frames();
	struct server s = { .scale = 1, .client_fd = -1, .listen_fd = -1,
		.dclient_fd = -1, .dlisten_fd = -1, .clip_fd = -1, .next_id = 1, .layout = "us" };
	const char *ctl = getenv("ENCORE_WS_CONTROL");
	/* ENCORE_WS_SCALE: the default scale, so a service can be told it
	 * without a command line of its own (-s wins) */
	if (getenv("ENCORE_WS_SCALE"))
		s.scale = strtof(getenv("ENCORE_WS_SCALE"), NULL);
	const char *disp = getenv("ENCORE_WS_DISPLAY");
	const char *nat = getenv("ENCORE_WS_NATIVE");
	char ctlbuf[256], dispbuf[256];
	int opt;
	s.nlisten_fd = -1;
	for (int i = 0; i < (int)(sizeof s.native / sizeof s.native[0]); i++)
		s.native[i].fd = -1;
	while ((opt = getopt(argc, argv, "c:d:n:s:T:hv")) != -1) {
		switch (opt) {
		case 'c': ctl = optarg; break;
		case 'd': disp = optarg; break;
		case 'n': nat = optarg; break;
		case 'T': return wsc_write_theme(optarg) ? 0 : 1;
		case 's': s.scale = strtof(optarg, NULL); break;
		case 'v': wlr_log_init(WLR_DEBUG, NULL); break;
		default: usage(); return opt == 'h' ? 0 : 2;
		}
	}
	if (s.scale < 0.5f || s.scale > 4)
		s.scale = 1;
	if (!ctl) {
		const char *rt = getenv("XDG_RUNTIME_DIR");
		snprintf(ctlbuf, sizeof ctlbuf, "%s/encore-ws.sock", rt ? rt : "/tmp");
		ctl = ctlbuf;
	}
	if (!disp) {
		const char *rt = getenv("XDG_RUNTIME_DIR");
		snprintf(dispbuf, sizeof dispbuf, "%s/encore-ws-display.sock",
			rt ? rt : "/tmp");
		disp = dispbuf;
	}
	wlr_log_init(getenv("ENCORE_WS_DEBUG") ? WLR_DEBUG : WLR_ERROR, NULL);
	wl_list_init(&s.wins);

	s.display = wl_display_create();
	s.loop = wl_display_get_event_loop(s.display);
	s.backend = wlr_headless_backend_create(s.loop);
	if (!s.backend) {
		fprintf(stderr, "encore-ws: no headless backend\n");
		return 1;
	}
	s.renderer = wlr_renderer_autocreate(s.backend);
	if (!s.renderer) {
		fprintf(stderr, "encore-ws: no renderer\n");
		return 1;
	}
	wlr_renderer_init_wl_display(s.renderer, s.display);
	s.allocator = wlr_allocator_autocreate(s.backend, s.renderer);
	if (!s.allocator) {
		fprintf(stderr, "encore-ws: no allocator\n");
		return 1;
	}

	struct wlr_compositor *comp = wlr_compositor_create(s.display, 6,
		s.renderer);
	wlr_subcompositor_create(s.display);
	wlr_data_device_manager_create(s.display);
	wlr_primary_selection_v1_device_manager_create(s.display);
	wlr_viewporter_create(s.display);
	wlr_fractional_scale_manager_v1_create(s.display, 1);
	(void)comp;

	/* Direct scan-out would hand on_frame the client's own buffer, CSD
	 * shadow and all, ignoring the crop; every frame is composed instead.
	 * (Zero-copy for windows without CSD is a later speed step.) Read by
	 * wlr_scene_create. */
	setenv("WLR_SCENE_DISABLE_DIRECT_SCANOUT", "1", true);
	s.xdg = wlr_xdg_shell_create(s.display, 6);
	s.new_toplevel.notify = on_new_toplevel;
	wl_signal_add(&s.xdg->events.new_toplevel, &s.new_toplevel);
	s.new_popup.notify = on_new_popup;
	wl_signal_add(&s.xdg->events.new_popup, &s.new_popup);

	gtkshell_create(s.display, on_menubar, &s);

	s.deco = wlr_xdg_decoration_manager_v1_create(s.display);
	s.new_deco.notify = on_new_deco;
	wl_signal_add(&s.deco->events.new_toplevel_decoration, &s.new_deco);
	wlr_server_decoration_manager_set_default_mode(
		wlr_server_decoration_manager_create(s.display),
		WLR_SERVER_DECORATION_MANAGER_MODE_SERVER);

	s.seat = wlr_seat_create(s.display, "seat0");
	wlr_seat_set_capabilities(s.seat,
		WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD);
	s.cursor_timer = wl_event_loop_add_timer(s.loop, on_cursor_timer, &s);
	s.req_start_drag.notify = on_start_drag;
	wl_signal_add(&s.seat->events.request_start_drag, &s.req_start_drag);
	s.drag_timer = wl_event_loop_add_timer(s.loop, on_drag_timer, &s);
	s.set_cursor.notify = on_set_cursor;
	wl_signal_add(&s.seat->events.request_set_cursor, &s.set_cursor);
	s.set_sel.notify = on_set_sel;
	wl_signal_add(&s.seat->events.set_selection, &s.set_sel);
	s.req_set_sel.notify = on_req_sel;
	wl_signal_add(&s.seat->events.request_set_selection, &s.req_set_sel);
	s.req_set_psel.notify = on_req_psel;
	wl_signal_add(&s.seat->events.request_set_primary_selection,
		&s.req_set_psel);
	s.shapes = wlr_cursor_shape_manager_v1_create(s.display, 1);
	s.set_shape.notify = on_set_shape;
	wl_signal_add(&s.shapes->events.request_set_shape, &s.set_shape);

	wlr_keyboard_init(&s.kb, &kb_impl, "encore-keyboard");
	struct xkb_context *xc = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	struct xkb_keymap *km = xc ? xkb_keymap_new_from_names(xc, NULL,
		XKB_KEYMAP_COMPILE_NO_FLAGS) : NULL;
	if (!km) {
		fprintf(stderr, "encore-ws: no keyboard layouts (xkeyboard-config is not installed)\n");
		return 1;
	}
	wlr_keyboard_set_keymap(&s.kb, km);
	xkb_keymap_unref(km);
	xkb_context_unref(xc);
	s.kb_key.notify = on_kb_key;
	wl_signal_add(&s.kb.events.key, &s.kb_key);
	s.kb_mods.notify = on_kb_mods;
	wl_signal_add(&s.kb.events.modifiers, &s.kb_mods);
	wlr_seat_set_keyboard(s.seat, &s.kb);

#ifdef ENCORE_WS_XWAYLAND
	/* X11 apps: Xwayland, started by wlroots when the first one connects
	 * (ENCORE_WS_XWAYLAND=0 turns it off) */
	const char *xon = getenv("ENCORE_WS_XWAYLAND");
	if (!xon || strcmp(xon, "0")) {
		s.xwayland = wlr_xwayland_create(s.display, comp, true);
		if (s.xwayland) {
			s.new_xsurface.notify = on_new_xsurface;
			wl_signal_add(&s.xwayland->events.new_surface, &s.new_xsurface);
			wlr_xwayland_set_seat(s.xwayland, s.seat);
			setenv("DISPLAY", s.xwayland->display_name, true);
		} else {
			wlr_log(WLR_ERROR, "Xwayland is not available: X11 apps will not start");
		}
	}
#endif

	const char *sock = wl_display_add_socket_auto(s.display);
	if (!sock) {
		fprintf(stderr, "encore-ws: no Wayland socket\n");
		return 1;
	}
	if (open_control(&s, ctl) < 0) {
		fprintf(stderr, "encore-ws: cannot listen on %s: %s\n", ctl,
			strerror(errno));
		return 1;
	}
	if (open_display(&s, disp) < 0) {
		fprintf(stderr, "encore-ws: cannot listen on %s: %s\n", disp,
			strerror(errno));
		return 1;
	}
	if (nat && open_native(&s, nat) < 0) {
		fprintf(stderr, "encore-ws: cannot listen on %s: %s\n", nat,
			strerror(errno));
		return 1;
	}
	if (!wlr_backend_start(s.backend)) {
		fprintf(stderr, "encore-ws: backend did not start\n");
		return 1;
	}
	setenv("WAYLAND_DISPLAY", sock, true);
	/* Apps choose Wayland and server-side frames where they can. */
	setenv("GDK_BACKEND", "wayland", true);
	setenv("QT_QPA_PLATFORM", "wayland", true);
	setenv("QT_WAYLAND_DISABLE_WINDOWDECORATION", "1", true);
	setenv("SDL_VIDEODRIVER", "wayland", true);
	setenv("MOZ_ENABLE_WAYLAND", "1", true);
	fprintf(stderr, "encore-ws: WAYLAND_DISPLAY=%s control=%s scale=%.2f\n",
		sock, ctl, s.scale);

	/* A reader that goes away while a line is written to it (encored
	 * restarting, an app that stops pasting) is an error of that write, not
	 * the end of the window server and of every app in it. The apps
	 * themselves start with the usual behaviour (`yes | head` ends). */
	signal(SIGPIPE, SIG_IGN);
	/* Apps started here are reaped as they exit. (Not SIG_IGN: that is
	 * inherited across exec and breaks apps that wait for their own
	 * children, e.g. GTK's image loaders.) */
	wl_event_loop_add_signal(s.loop, SIGCHLD, reap, NULL);
	if (optind < argc) {
		pid_t pid = fork();
		if (pid == 0) {
			sigset_t none;
			sigemptyset(&none);
			sigprocmask(SIG_SETMASK, &none, NULL);
			signal(SIGPIPE, SIG_DFL);
			execvp(argv[optind], argv + optind);
			_exit(127);
		}
	}
	wl_display_run(s.display);

	wl_display_destroy_clients(s.display);
	wlr_keyboard_finish(&s.kb);
	wl_display_destroy(s.display);
	unlink(ctl);
	unlink(disp);
	return 0;
}
