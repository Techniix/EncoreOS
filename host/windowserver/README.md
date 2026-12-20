# encore-ws — the window server for Linux apps

Linux apps on EncoreOS show up as ordinary Mac OS 9 windows: Apple's own
window definition draws the frame, and only the app's content comes from
Linux (`docs/design/seamless-linux-apps.md`). encore-ws is the Linux half:
a headless Wayland compositor built on wlroots 0.20 that never draws to a
screen itself.

- Every toplevel and every popup gets its own headless output, sized to
  the window geometry (client-side shadows are cropped) and scaled by the
  EncoreOS "Size of items" setting, so apps render at the PC screen's
  real resolution.
- Each window's pixels go to `/dev/shm/encore-ws.PID.ID` (32-byte header,
  then BGRA rows) and a `frame` event names the damaged rectangle;
  `macrt` composites it inside the Mac window's content area.
- The Mac side drives everything over a line protocol on a Unix socket:
  placement, size, focus, pointer, scroll and keys in, window life cycle,
  titles, app ids, cursor shapes and requests out. The protocol is
  documented at the top of `encore-ws.c`; `wsproto.c` parses it.
- Server-side decorations are requested through xdg-decoration and the
  KDE protocol, so most toolkits draw no frame of their own.

## Building

    meson setup build && ninja -C build && meson test -C build

`-Dserver=disabled` builds only the protocol library, `ws-probe` and the
tests (for systems without wlroots 0.20).

## Trying it

    encore-ws -s 1.5 -c /tmp/ctl -- gtk3-demo &
    ws-probe /tmp/ctl          # type commands; events are printed

`tests/gtk-smoke.sh` runs gtk3-demo, clicks through two windows and a
menu, and saves the frames.
