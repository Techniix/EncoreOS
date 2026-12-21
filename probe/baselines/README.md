# Probe baselines

Results of running the probe suites on real Mac OS under the oracle VM
(`encoreos oracle run`). Each `.jsonl` file holds one line per case: the
inputs are fixed by the suite, and the recorded fields are the values Mac
OS returned.

| Folder | System | Disc | Notes |
| --- | --- | --- | --- |
| `9.2.2-emac/` | Mac OS 9.2.2 | eMac Install CD, booted from its own System Folder | 292 cases; identical across two separate boots (2026-12-17). Plus `probe-mathlib` (175 cases, Apple MathLib bit patterns and exception flags); its numbers come from QEMU's software FPU, so they show MathLib's behaviour on the emulated G4, not yet on real hardware. Plus `probe-resources` (26 cases, Resource Manager on a scratch file on the Results volume), `probe-files` (29 cases, File Manager in a scratch folder there), `probe-menus` (41 cases, Menu Manager state), `probe-appearance` (27 cases, theme drawing hashed from a 32-bit GWorld), `probe-desktopdb` (8 cases, the Results volume's desktop database) and `probe-controls` (45 cases, Window and Control Manager state; the scroll bar's part codes follow the disc's Appearance setting, both arrows at the bottom); each identical across two runs, 2026-12-21 |

These files are observed behaviour (return values, error codes, structure
contents and region data for given inputs) and contain no Apple code. They
are what EncoreOS's own implementations must reproduce. See
[../../docs/clean-room.md](../../docs/clean-room.md).

Compare a new run against a baseline with:

    encoreos probe diff probe/baselines/9.2.2-emac/probe-regions.jsonl run/probe-regions.jsonl

On macrt's `paravirt` machine (2026-12-21, `ENCOREOS_QEMU` = the macrt
QEMU build, `ENCOREOS_MACHINE=paravirt`, booted from the same disc image):
`probe-resources`, `probe-files`, `probe-menus`, `probe-controls`,
`probe-appearance` and `probe-desktopdb` all match these baselines (176 of
176 cases).

`probe-keys.jsonl` (2026-12-21): `probe/keys` while `encoreos oracle run
--type 'Hello, World 123! Az-=[];,./`{alt-g}'` typed over QMP: each
event's Mac OS Roman character, virtual key code and modifiers. The same on
mac99's USB keyboard, on paravirt, and on paravirt with the virtio keyboard
and EncoreOS's driver (`ENCOREOS_VIRTIO_KEYBOARD=1`).
