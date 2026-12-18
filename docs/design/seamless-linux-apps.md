# Linux apps as if they were Mac OS 9 apps

*Owner requirement, 2026-12-18: "It should be a seamless experience. It
should be like the Linux programs are really running on Mac OS 9. Files
and interoperation and everything should be seamless and fluid and
accessible as if running natively."*

`system-apps.md` covers how a Linux window becomes a Platinum window.
This document lists **every place a user could notice that an app is
not a Mac app**, and what EncoreOS does there. The test for each row:
a Mac OS 9 user who has never heard of Linux does the thing the Mac way
and it works, with nothing Linux-looking on the way. Anything left on
the "known limits" list is a bug to close, not a feature to skip.

## The app itself

| Where | Mac OS 9 behaviour EncoreOS gives a Linux app |
|---|---|
| Installing | Drag from Repertoire (or its installer) to a folder; the app appears as a normal application icon (classic icon family, `linux-integration-extras.md` §1). It can be moved, renamed, given an alias, put in the Apple menu, Launcher or Startup Items, and its Get Info shows version, size and a Memory box (advisory: the host limit for that app). Throwing it in the Trash and emptying it uninstalls it. |
| Finder and Application menu | Every installed Linux program is a Finder application icon (in `Applications (Linux)` by default, movable anywhere) and, while running, an entry in the Application menu with its small icon, exactly like a Mac program. A small penguin badge at the bottom right of its icon (bottom left is the alias arrow) shows it is a Linux program, at every size and depth; Get Info's Kind says "Linux application". The badge can be turned off in the EncoreOS control panel (owner request, 2026-12-18). |
| Launching | Double-click, an alias, Startup Items, Apple menu, Recent Applications, Launcher, Control Strip, or an Apple event from another app. The stub is a real Process Manager process from the first moment, so the Application menu, Command-Tab switching and "About This Computer" list it. Startup is shown the Mac way: the icon zooms open and the menu bar switches; no splash from Linux. |
| Windows | Platinum frames from Apple's own WDEF; layering, Window Shade, Hide/Show Others, Command-click on the title for the path of a document window; windows come forward with their application. |
| Menus | The app's menus are in the Mac menu bar (DBusMenu for Qt/KDE and GTK through appmenu; for apps without exported menus, a generated File/Edit menu that sends the standard actions). Command-key equivalents shown in the Mac menus. **Required, not a stretch goal.** |
| Keyboard | Command acts as the app's Ctrl for shortcuts (Command-C copies, Command-Q quits, Command-W closes) while Control stays Control; Option is Alt; the Mac keyboard layout and dead keys (Option-e e = é) work in every Linux app through the host input method. |
| Quitting | Quit in the Application menu, Command-Q, and Shut Down / Restart ask each Linux app to quit the way they ask Mac apps (the "save changes?" alerts come from the app). |
| Crashes | "The application 'Firefox' has unexpectedly quit." Mac alert; nothing else. Hangs leave the rest of the Mac usable (Command-Option-Esc offers Force Quit for the Linux app too). |
| Alerts and notifications | Desktop notifications become Notification Manager alerts / a Platinum floating notice with the Mac alert sound; Linux apps' own dialogs use the Platinum GTK/Qt theme. |
| Sound | Linux apps' sound mixes with Mac OS sound and follows the Sound control panel's output device and volume; the alert sound and Mute apply to both. |

## Files: one set of files, not two

The user must never see two worlds of files.

| Where | Behaviour |
|---|---|
| Where files live | One home for both: the user's Mac volume *is* where Linux apps save. The Mac side sees it as a normal HFS-semantics volume (filesystem bridge, `platform-roadmap.md` §7, netatalk-compatible metadata), the Linux side as ordinary files. A file saved by a Linux app appears in its Finder window at once (inotify → Finder notification), and a file the Finder moves or renames is where the Linux app expects it. |
| Names | Mac names (up to 31 characters, any character but ':') and Linux names are translated losslessly both ways; nothing like `%2F` or `._` files is ever shown on either side. |
| Kinds and icons | Linux files get type/creator from their MIME type and extension (File Exchange's own mappings, `system-apps.md`), so they have the right Kind and document icon in the Finder; Mac files carry a MIME type for Linux apps. |
| Opening | Double-clicking any document opens it in the app that owns it, Mac or Linux: the Finder's binding (creator code) for Mac files, the MIME default for others, and the user's choice ("Open with …" in the Finder) is shared by both. A Linux app's "open file" receives Mac documents with their data fork; resource-fork-only files are not offered to it. |
| Open and Save dialogs | Linux apps use Navigation Services (portal → Mac dialog), starting in the same folder a Mac app would. |
| Drag and drop | Finder → Linux app window opens or inserts the file; Linux app → Finder saves a file (portal "save to" path); text and pictures drag between Mac and Linux apps. **Required, not later.** |
| Clipboard | Text, styled text (↔ HTML/RTF), pictures (PICT ↔ PNG) and file references in both directions, kept as one clipboard. |
| Removable disks and network volumes | A USB stick, CD or SMB/AFP share mounts once and is a Finder volume for Mac apps and a normal path for Linux apps; Put Away / Eject unmounts it for both. |
| Trash | One Trash: files a Linux app deletes through the trash portal appear in it; emptying it empties both. |
| Aliases | A Mac alias to a Linux app or document works; a Linux symlink appears as an alias. |

## Working together

- **Apple events and AppleScript:** the stub answers the required
  events (open application, open documents, print documents, quit) and
  maps them to the app (D-Bus activation / command line). Scriptable
  Linux apps (D-Bus interfaces) get a basic AppleScript dictionary
  later.
- **Printing:** the Mac Print dialog and Chooser printers and the Linux
  apps' print dialogs reach the same CUPS printers.
- **Fonts:** fonts the user installs on the Mac side (TrueType, OpenType
  in the Fonts folder) are visible to Linux apps; Linux apps' fonts don't
  clutter Mac font menus.
- **Help:** the Help menu of a Linux app opens its help in the app or
  the browser, not a terminal.

## Accessible and fluid

- Every Linux interaction above is reachable by keyboard the Mac way
  (Full Keyboard Access style), and works with the Mac's Easy Access /
  CloseView equivalents (sticky keys, zoom), which act on Linux windows
  too.
- Smoothness budgets (checked on the release test PCs): a Linux app's
  window appears within 0.3 s of its toolkit drawing; drag, resize and
  Window Shade follow the mouse at the display's refresh rate (zero-copy
  scan-out, `system-apps.md`); clipboard and drag-and-drop transfers of
  ordinary sizes take under 100 ms.

## Known limits (bugs to close)

- libadwaita apps draw their own header bar inside the frame (Platinum
  GTK theme narrows the gap).
- Apps with neither exported menus nor standard shortcuts get only the
  generated File/Edit menus.
