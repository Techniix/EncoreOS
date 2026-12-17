# Long-term platform capabilities

Status: architectural review (2026-12-17). Not scheduled ahead of the
milestones. For each capability: where it fits the current design, what it
depends on, and decisions that could block it later (flagged **⚑**).
Authenticity (Apple's own code runs), modularity, and differential testing
against the Mac OS 9 oracle stay non-negotiable.

## 1. 68k and PowerPC translation, mixed mode

Mac OS 9 runs 68k code through **Apple's own 68k emulator, which is
PowerPC code in the ROM**. Mixed Mode (also in the ROM) switches between
the two via routine descriptors. EncoreOS runs both as translated
PowerPC, so 68k code is "a translator running under a translator". That
is fully authentic, but slow wherever 68k code is hot (older apps, parts
of the Toolbox, many INITs).

Options, in order of authenticity:

* **Accelerate Apple's emulator as code** (tier-1/AOT on the ROM's
  emulator; see translation-roadmap.md). Same bits by construction.
* **A native 68k translator for application code**, entered where
  Mixed Mode would enter Apple's emulator, with Apple's emulator kept as
  the fallback and the oracle. Needs a 68k differential suite (68k probe
  apps exist via Retro68's 68k toolchain).

Dependencies: a measured profile of 68k share in real workloads
(Toolbox calls barely sped up in `cpubench`; Mixed Mode is the suspect),
and the ROM's Mixed Mode entry points from the audit.
**⚑** None blocking. Keep the ROM unmodified on disk (patches applied at
load) so either path can hook Mixed Mode later.

## 2. Modern hardware

Covered by existing plans: host FP/SIMD (done), host-CPU usage (done in
part), multicore (`multicore.md`), GPU remoting and per-game profiles
(Performance track P3), NVMe/virtio-blk storage, large RAM. Mac OS 9's
limits stay real: about 1.5 GB usable RAM, 32-bit addresses. Use host
memory for host-side caches (AOT cache, disk cache, GPU textures), not
by pretending the guest has more.

## 3. Modular device abstraction

Already the shape of the design: the `paravirt` machine exposes **only
virtio devices** to the guest, guest drivers (`classicvirtio` and our
own) talk virtio, and host backends sit behind QEMU and `encored`, each
replaceable on its own (graphics, sound, network, block, input, USB
pass-through as virtio or USB/IP).
**⚑** The `classicvirtio` build gap (needs Apple interface
declarations) is the one dependency to close before M5. Keep every guest
driver speaking a published virtio device type, not a private protocol,
so backends can change without guest changes.

## 4. Displays

* **Resolutions and refresh:** the guest display driver (an NDRV for
  virtio-gpu) must report arbitrary modes from the host, plus timing
  info for VBL tasks. Mac OS 9 handles any mode its driver lists.
* **Multiple monitors:** Mac OS 9 supports several displays natively
  (Monitors control panel, one driver instance per display). With
  virtio-gpu multihead, each scanout is one Mac display.
* **Scaling:** Mac OS 9 has no HiDPI concept. Integer or high-quality
  scaling happens in the host compositor, per display, with Platinum
  pixels kept crisp. The games design already scales game modes there.
* **Windowed/fullscreen and desktop integration:** the compositor
  (M9) owns it; Linux apps in Mac windows is the reverse direction.

**⚑** Design the display NDRV for N heads and host-supplied mode lists
from the first version (M5). A single-head driver is the decision that
would be expensive to undo.

## 5. Native x86-64 extensions

Planned as M11 (native fragments) plus the Encore Bridge RPC. For safety:

* **Out-of-process by default.** Native code runs in a host process
  (`encored` or a per-extension sandbox) and is called over the Bridge,
  so a crash can't take Mac OS down and the guest can't reach host
  memory.
* **In-process fast path only for vetted code.** That means EncoreOS's
  own overlays, checked by the probe suites, that replace a guest
  function with a host function at a CFM import or export
  (`translation-roadmap.md`, PEF hooks).
* **ABI:** guest pointers are big-endian 32-bit guest addresses. The
  Bridge marshals data; native code never receives raw host pointers to
  guest memory unless it is in-process and vetted.

**⚑** Keep the Bridge transport (virtio-vsock + CBOR) versioned and
capability-based, so third-party native extensions can be added without
widening every extension's access.

## 6. Networking, including AppleTalk

* **Modern IP:** virtio-net to a host backend; Open Transport TCP/IP sees
  ordinary Ethernet.
* **AppleTalk (EtherTalk)** needs real Ethernet frames, so the default
  backend must carry layer 2. QEMU's user-mode networking (slirp)
  forwards IP only. The plan is a network service in `encored` that
  bridges virtio-net frames to:
  * a local tap/bridge (LAN AppleTalk, real vintage Macs, netatalk);
  * **SheepShaver / Basilisk II**, which tunnel Ethernet frames over a
    simple UDP protocol (`udptunnel`; open-source bridges exist);
  * **Infinite Mac**, which relays Ethernet frames per named zone through
    a WebSocket service;
  * GlobalTalk-style routed AppleTalk (via an AppleTalk router such as
    TashRouter on the host).
* Multiplayer games use AppleTalk, TCP/IP, or NetSprocket over either;
  game discovery over NBP works once frames flow.

**⚑** Don't make slirp the only network backend. Specify the guest NIC
as plain virtio-net with no IP-only assumptions in the guest driver or
the host service.

## 7. Filesystem bridge

* **Host folders in the Finder:** a virtio file-system driver (9P in
  `classicvirtio`, or virtio-fs later) mounted as a Mac volume, with
  type/creator, Finder info and resource forks stored host-side.
* **Metadata format:** use what netatalk uses, AppleDouble v2 (`._`
  files) or the `org.netatalk.Metadata` / resource-fork xattrs, so the
  same folder can also be served to real Macs over AFP. The repo already
  reads AppleDouble and MacBinary.
* **Network sharing:** old Macs speak AFP (over AppleTalk or TCP). Modern
  systems speak SMB. Mac OS 9 has no SMB client of its own, so the host
  mounts SMB and the guest sees it through the file-system bridge; for
  the reverse, netatalk on the host serves AFP to vintage Macs.

**⚑** Pick the metadata format once (netatalk-compatible) and use it
everywhere: the bridge, the disc extractor's output, and imports.

## 8. Compatibility database

A separate repository (for example `Techniix/EncoreOS-compat`) with:

* one YAML/JSON record per title and version: identifiers (name,
  version, creator code, file hash), status, issues, workarounds, and
  performance figures with the EncoreOS version and host;
* a JSON Schema checked in CI; community reports as pull requests;
* **automated results** from the oracle harness (`encoreos oracle run`
  already produces machine-readable JSONL).

**⚑** Records must never include application binaries, disc images or
screenshots of copyrighted content. Names, versions, hashes and our own
measurements only (clean-room rules).

## 9. Self-optimizing development assistant

Most of this session's speed work followed one loop: profile
(perf, the `fpcount` plugin, in-OS benchmarks), find the top cost, change,
verify, measure. That loop can be a tool:

* `encoreos profile` (planned) runs a workload under the oracle with
  sampling on, and collects:
  * host profile by symbol;
  * share of time in helpers versus generated code;
  * jump-cache miss rate, TLB/BAT flush rate;
  * FP fast-path hit rate;
  * executed instruction mix (plugin);
  * in-OS benchmark results;
  * host CPU time.
* It writes a JSON report plus a Markdown summary, with the hotspots and
  the deltas against the previous report.
* That report is what Claude (or anyone) reads to propose the next
  change. Rule 7 still gates every change: differential parity first,
  then a measured gain.

**⚑** Keep counters cheap enough to stay compiled in (off by default,
switchable at run time). Reports may name fragments and symbols from the
user's disc but never include code bytes.
