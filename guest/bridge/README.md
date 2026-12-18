# EncoreBridgeLib

The guest side of the Encore Bridge: how Mac OS 9 programs (the EncoreOS
control panel, the installer, Repertoire...) call `encored` on the host
(`docs/design/system-apps.md`, `bridge/schema.toml`).

| File | What it is |
|---|---|
| `eb.h`, `eb.c` | The core: framing (4-byte big-endian length + CBOR map), request ids, reply and error parsing, over a transport the caller supplies |
| `eb_methods.h`, `eb_methods.c` | One typed C function per schema method, **generated**: `encoreos bridge-gen bridge/schema.toml guest/bridge` (CI fails if they are out of date) |
| `vendor/tinycbor` | TinyCBOR 7.1 (Intel, MIT), encoder and parser, unchanged |
| `tests/ebtest.c` | The library against a running `encored` on a Unix socket |

Builds with Retro68 for Mac OS 9 (static library) and with gcc on Linux
for the tests. The Mac OS 9 transport is virtio-vsock, whose guest
driver is next; calls are synchronous for now, the asynchronous form
(completion at deferred-task time) comes with it.

Checked 2026-12-18: `ebtest` against `encored` - versions, settings
set (split into applied now / at restart) and read back, an unknown key
refused with the host's error code, LibreOffice Writer's classic icon
returned (14,452 bytes of `icns`). Built for PowerPC with Retro68.
