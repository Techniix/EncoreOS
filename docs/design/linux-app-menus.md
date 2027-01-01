# A Linux app's own menus in the Mac menu bar

Built on 2026-12-31 for GTK 3 programs and LibreOffice, as planned here, and
on 2027-01-01 for Qt and KDE programs and Firefox; the open points are in the checklist (`docs/PROJECT.md`, M9).

Rule 9: Linux apps behave like Mac apps. Today Linux Windows shows its own
File and Edit menus for every app and sends the usual keys. The app's real
menus should be there instead. This is the plan, from what real programs do
(measured 2026-12-31, Debian 13).

## What programs export

| Program | What is needed | Interface and path on its session bus |
|---|---|---|
| LibreOffice 26.8 (GTK 3) | a bus name `com.canonical.AppMenu.Registrar`, or a desktop called Unity | `org.gtk.Menus` at `/org/libreoffice/window/N/menus/menubar`, `org.gtk.Actions` at `/org/libreoffice/window/N` |
| Geany and other GTK 3 programs | Debian's `appmenu-gtk3-module` (`GTK_MODULES=appmenu-gtk-module`) | both interfaces at `/org/appmenu/gtk/window/...` |
| Qt 6 programs (Qt 5 not tried) | the registrar; any platform theme on the generic one (`xdgdesktopportal`, which linux-run sets) | `com.canonical.dbusmenu` at `/MenuBar/N`, told to the registrar with the window's number (on Wayland a number of Qt's own) |
| Firefox | `libdbusmenu-gtk3-4` and `widget.gtk.global-menu.enabled` (on Wayland also `.wayland.enabled`), set by policy | `com.canonical.dbusmenu` at `/com/canonical/menu/N`, told to the registrar on X11 and with KDE's `appmenu` protocol on Wayland |

- The menus are exported under Wayland as well as under X11.
- No support of the compositor is needed for the export itself. It would
  say which window a menu belongs to (`gtk_shell1`, KDE's `appmenu`
  protocol); without it the window has to be guessed.
- Qt registers a menu with a call that waits for the answer. The registrar
  therefore is a process of its own: in the agent, which at that moment may
  be waiting for the program, both would wait.
- Programs fill some menus only as they open. `AboutToShow` is sent for the
  titles when Mac OS fetches the menus, and "closed" after it.
- The menu bar in the window goes when the registrar's name is there before
  the program starts.
- Sizes: Geany 155 menus and sections with 456 actions; LibreOffice Writer
  583 and 749. Reading everything at once and keeping only what the menu
  bar reaches is necessary; some of LibreOffice's menus are empty until
  they are opened.
- Every app has a session bus of its own (`linux-run`), so whatever is found
  on a bus belongs to that app.

## Parts

1. **Agent** in the app's session (Python like `filechooser.py`, started by
   `linux-run` before the app): owns the registrar's name, finds
   `org.gtk.Menus` objects, reads and follows them, and sends encored the
   finished tree: titles, items, separators, submenus, checks, disabled
   items, keys.
2. **encored**: keeps the newest tree of each app; a poll event says it
   changed; one method to fetch it, one to choose an item (`org.gtk.Actions
   .Activate` by the agent). The connection is `menus` in the folder apps
   already have (`/run/encoreos/root`).
3. **Linux Windows**: while one of the app's windows is in front, its menus
   stand where File and Edit are. Mac limits: hierarchical menus have IDs
   up to 255, names without the
   underscores. Control becomes Command; About is the
   first item of the Apple menu, and the app's Help follows Mac OS's own items
   in the Help menu. Get Linux Apps and Applications stay.
4. An app that exports nothing keeps today's File and Edit.

## Reuse

`appmenu-gtk3-module` and `appmenu-registrar` (vala-panel-appmenu project,
packaged by Debian) do the exporting; the registrar is not needed as a
program, only its name on the bus.

## GtkApplication and sessions (2027-01-01)

`gtk_shell1` tells GTK 3 and 4 that the desktop shows menu bars only when the
client has `ENCOREOS_MENUS=1` in its environment, which linux-run sets once
`appmenu.py` has its name on the bus. Otherwise a program without the agent
would hide its bar for nobody. `set_dbus_properties` also names the window's
own object, where "win." actions are; encore-ws passes it on in
`menubar ID BUS PATH WINDOW`.

Menus belong to a session (one `linux-run`, one agent), windows to an app. They
differ for programs started from the Terminal, and for those whose window
names no installed app. So encore-ws says both, `app ID TEXT SESSION`, with
ENCOREOS_APP of the window's process, and encored looks up the session's menus.

Some connections of a program never answer (GTK 3 has one for
accessibility). The agent greets each new one without waiting, and reads only
those that have answered.
