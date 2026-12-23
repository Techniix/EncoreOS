# guest/

What runs inside Mac OS 9 (built with Retro68) or starts it. EncoreOS's
own applications and control panels are in `../os/`.

| Folder | What |
| --- | --- |
| `firmware/` | The Open Firmware stand-in that loads the Mac OS ROM file from the person's disc in `macrt` |
| `classicvirtio/` | Display, keyboard, mouse, 9P and disk drivers: Elliot Nunn's classicvirtio with EncoreOS's patches |
| `qemu-vga/` | QEMU's own display driver, rebuilt with the PC display's modes |
| `virtio-net/` | Open Transport driver for the network |
| `virtio-sound/` | Sound output for the Sound Manager |
| `virtio-bridge/` | The connection to `encored` on the Linux side |
| `bridge/` | The library programs use to call `encored`; `eb_methods.*` is generated from `../bridge/schema.toml` |
| `display/` | EncoreOS Display: the screen's size with the emulated ATI Radeon |
| `hypercall/` | Calls from Mac OS into native code in `macrt` |
| `webproxy/`, `web/` | Points old browsers to EncoreOS's web gateway; Archaic, a browser for the full web |

3D uses the ATI drivers of the person's own disc with an emulated Radeon.

`display/`, `classicvirtio/`, `qemu-vga/` and the `virtio-*` drivers need
Apple's Universal Interfaces, which are not in this repository.
