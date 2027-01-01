# A Linux app's own menus in the Mac menu bar

Built on 2026-12-31 for GTK 3 programs and LibreOffice, as planned here; the
open points are in the checklist (`docs/PROJECT.md`, M9).

Rule 9: Linux apps behave like Mac apps. Today Linux Windows shows its own
File and Edit menus for every app and sends the usual keys. The app's real
menus should be there instead. This is the plan, from what real programs do
(measured 2026-12-31, Debian 13).

## What programs export

| Program | What is needed | Interface and path on its session bus |
|---|---|---|
| LibreOffice 26.8 (GTK 3) | a bus name `com.canonical.AppMenu.Registrar`, or a desktop called Unity | `org.gtk.Menus` at `/org/libreoffice/window/N/menus/menubar`, `org.gtk.Actions` at `/org/libreoffice/window/N` |
| Geany and other GTK 3 programs | Debian's `appmenu-gtk3-module` (`GTK_MODULES=appmenu-gtk-module`) | both interfaces at `/org/appmenu/gtk/window/...` |
| FeatherPad (Qt 6) | nothing found with the registrar alone | Qt exports `com.canonical.dbusmenu` only with a platform theme that asks for it; open |

- The menus are exported under Wayland as well as under X11.
- No support of the compositor is needed for the export itself. It would
  say which window a menu belongs to (`gtk_shell1`, KDE's `appmenu`
  protocol); without it the window has to be guessed.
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
   underscores. Control becomes Command; Quit, Preferences and About go
   where a Mac program has them. Get Linux Apps and Applications stay.
4. An app that exports nothing keeps today's File and Edit.

## Reuse

`appmenu-gtk3-module` and `appmenu-registrar` (vala-panel-appmenu project,
packaged by Debian) do the exporting; the registrar is not needed as a
program, only its name on the bus.
