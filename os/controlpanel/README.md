# EncoreOS control panel

Settings Mac OS 9 never had, in a Mac OS 9 control panel. Like Mac OS 9's
own Appearance panel it is an application kept in the Control Panels
folder (type 'APPC'), built with Retro68 and using the system's
Appearance controls (group boxes, checkboxes).

First settings:

- **Linux Applications:** "Use classic icons for Linux applications" (on
  by default; owner requirement 2026-12-18). Off: Linux apps show their
  own icons.
- **Startup:** "Show the Startup Disk chooser at every start" (off; hold
  Option to see it once) and "Play the startup sound" (on).

Changes apply at once and are written to "EncoreOS Preferences" in the
Preferences folder as `key=value` lines, for `encored` to read over the
Bridge (M5). Until the Bridge exists the panel only records them.

Checked 2026-12-18 on Mac OS 9.2.2: the panel draws in Platinum, a click
toggles a setting, and after Shut Down the preferences file reads
`classic-linux-icons=0`, `always-show-chooser=0`, `startup-sound=1`.
