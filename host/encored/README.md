# encored

The host side of the Encore Bridge (`docs/design/system-apps.md`): a
small Rust daemon that answers the fixed set of methods Mac OS 9
programs may call, defined in `bridge/schema.toml`. Messages are
length-prefixed CBOR maps (`src/bridge.rs`) over virtio-vsock, or a Unix
socket while developing. The guest never gets a shell: a method missing
from the dispatch table (`src/services.rs`) is answered "unknown", and a
test fails if the table and the schema disagree.

    encored --vsock PORT       # for the guest
    encored --unix PATH        # development and tests
    ENCORED_STATE=DIR          # settings and icon cache (default $XDG_STATE_HOME/encoreos)
    ENCOREOS_TOOL=PATH         # the encoreos command (icon conversion, for now)

First services:

- `bridge.version`: protocol and service versions.
- `prefs.get`, `prefs.set`: the EncoreOS control panel's settings, only
  known keys, stored in `settings.conf`; the reply says which apply at
  once and which at the next Mac OS start.
- `icons.for_app`: a classic icon family for a Linux program (converted
  and cached by `encoreos icon app`), honouring the classic-icons and
  penguin-badge switches.

Checked 2026-12-18 over a Unix socket with a Python CBOR client:
versions, settings stored and split into now/at-restart, LibreOffice
Writer's icon returned as 14 KB of `icns` data, `shell.run` refused as
unknown. The guest side (virtio-vsock driver, EncoreBridgeLib) is next.

Crates: ciborium (CBOR, Apache-2.0/MIT), serde, vsock (Apache-2.0),
toml (tests only).
