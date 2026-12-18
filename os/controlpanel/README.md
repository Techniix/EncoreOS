# EncoreOS control panel

Settings Mac OS 9 never had, in a Mac OS 9 control panel. Like Mac OS 9's
own Appearance panel it is an application kept in the Control Panels
folder (type 'APPC'), built with Retro68 and using the system's
Appearance controls (group boxes, checkboxes).

Laid out like Mac OS 9's Sound control panel: sections on the left,
settings on the right. Sections: **Mac OS** (Memory, Processor,
Translation, Multiprocessing on all processors), **Display**,
**Network**, **PC Disks**, **Linux Apps** (classic icons, penguin badge),
**Startup**. Settings that take effect when Mac OS restarts light the
**Restart Now** button. The full list with keys, defaults and what
applies them: `docs/design/encoreos-settings.md` (rule 10: everything
is configured inside EncoreOS).

Changes apply at once and are written to "EncoreOS Preferences" in the
Preferences folder as `key=value` lines, for `encored` to read over the
Bridge (M5). Until the Bridge exists the panel only records them.

Checked 2026-12-18 on Mac OS 9.2.2: the panel draws in Platinum; the
section list switches panes; the Memory pop-up set to 1 GB lights
Restart Now, which restarts Mac OS; the preferences file then holds
every key (`mac-memory-mb=1024`, `mac-processor=g4`, ...).
