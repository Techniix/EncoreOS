# EncoreOS Wi-Fi (Mac OS 9 side)

The PC's Wi-Fi, managed from inside Mac OS 9. Mac OS itself keeps an
ordinary Ethernet link the whole time; the radio belongs to the Linux
side (NetworkManager), reached through encored's `wifi` Bridge service
(`host/encored/src/wifi.rs`, `bridge/schema.toml`).

| Folder | What it is |
|---|---|
| `strip/` | **EncoreOS Wi-Fi**, a Control Strip module: the signal in the strip; a menu with Turn Wi-Fi Off/On, the networks in range (signal and padlock icons, the current one marked), Other Network... A new secured network asks for its password (bullets as typed); a wrong one comes back as a Mac OS notification. |
| `panel/` | **Wi-Fi**, the control panel: status and address, Turn Wi-Fi Off/On, the networks in range with band and saved state, Join, Forget, Other Network..., Refresh |
| `core/wifimac.c` | Toolbox code shared by both: the Bridge connection (with a rest after failures), the glyphs as icon suites, the join dialog |
| `core/` | Portable C shared by the module and (next) the control panel: network lines from `wifi.scan`, UTF-8 to and from Mac OS Roman, EncoreOS's own 16x16 Wi-Fi glyphs as `ics#`/`ics8` data |
| `tests/` | `wificore_test` (Linux, in CI) |
| `tools/pef-set-main.py` | Points a PEF's main at its exported `ControlStripModule`, as the Control Strip requires |

Build with Retro68 (`retroppc`): `cmake -S os/wifi/strip -B build/wifistrip
-DCMAKE_TOOLCHAIN_FILE=.../retroppc.toolchain.cmake && cmake --build
build/wifistrip`; the result, `WifiStrip.bin` (MacBinary, type `sdev`),
goes in System Folder:Control Strip Modules as "EncoreOS Wi-Fi".

The glyphs are drawn by hand for EncoreOS (`core/wificore.c`); no Apple
art or resources (`docs/clean-room.md`). The module's structure follows
the lessons UnexpectedBomb's MacOS9-Airport-Extreme (GPL-2) documented for
Control Strip modules (state in one system-heap block, no writable
globals, self-redraw only through a port checked to be alive, menu on
mouse-down); none of its code or art is used.

**Checked 2026-12-19** in Mac OS 9.2.2 under macrt with encored and
`guest/bridge/tests/fake-nmcli.sh`: the module loads into the Control
Strip and shows the signal; the menu lists the networks sorted by signal
with their icons; choosing a new WPA3 network asks for its password,
which arrives on the PC unchanged in a 0600 NetworkManager keyfile; a
wrong password ends in the notification; a connected network shows full
bars; with encored restarted under it, the module picked up the new state
and redrew its cell by itself. Not yet checked: real radios.
