# Code-reuse audit, 2026-12-18

Eleven projects inspected at the source level (shallow clones of each
default branch on 2026-12-18; commit and date below). Scope: what EncoreOS
can take, port or learn from, against what it already has. Nothing in
EncoreOS was changed by this audit; recommendations go into the
PROJECT.md checklist only when picked up.

**Principle (owner, 2026-12-18):** nothing here replaces EncoreOS's own work wholesale. Each item is compared with what EncoreOS already has and taken only where it makes EncoreOS better, measured where it can be (rule 7 for speed). Where ours is as good or better (our firmware, the Bridge, webgate, our classicvirtio patches, macrt's FP and TLB patches), ours stays and at most borrows an idea.

Constraints kept: QEMU TCG stays the CPU (macrt, M3 roadmap unchanged, no
second CPU runtime); rule 7 (speed changes need bit-exact parity and a
measured gain); clean room (no Apple binaries, ROMs or resources in the
repository); everything looks like Mac OS 9.

| Project | Commit | Licence | What it is | Source in repo? |
|---|---|---|---|---|
| dadanobel/ptolemy | 38e5607, 2026-12-16 | GPL-2.0-or-later (own code), OpenBIOS GPL-2 | PowerPC Mac emulator for Apple silicon: PPC→ARM64 JIT under Hypervisor.framework, emulated Radeon 9700/9000 and Voodoo 5 on Metal, guest tools | yes (~163k lines) |
| elliotnunn/classicvirtio | fc401b4, 2025-02-04 | MIT | virtio drivers for classic Mac OS (9P, input, block) and the NDRV loader | yes |
| minorbug/certainly | 1cb5848, 2026-05-17 | MIT (BearSSL MIT) | TLS 1.3 (+1.2 fallback) library for Mac OS 9 over Open Transport, Retro68 | yes (~5k lines + BearSSL) |
| mplsllc/macQJS | 4238a50, 2026-06-28 | MIT | QuickJS ported to Mac OS 9 (CodeWarrior 8, C89) | yes |
| mplsllc/macTLS | 36596d3, 2026-11-05 | MIT (BearSSL MIT) | TLS 1.2/1.3 for Mac OS 9 over Open Transport, blocking and async APIs; used by MacSurf | yes |
| mplsllc/macMAKE | de6fe8c, 2026-10-18 | **proprietary binary licence** | Linux-native CodeWarrior-semantics build tool for PEF/CFM apps | **no** (docs and examples only) |
| mplsllc/macsurf | a67cda7, 2026-10-22 | GPL-2 (NetSurf) | NetSurf port for Mac OS 8.6–10.6 with macTLS and JavaScript | **no** (README and screenshots only) |
| amcchord/ClassicMac | 8572400, 2026-12-18 | MIT (own), QEMU patches GPL-2 | QEMU 11.0.2-based classic Mac emulator app (macOS/Windows/Linux): ATI R100 3D on host GL, faster PPC TCG, classicvirtio fixes, web proxy | yes (patch sets + app) |
| UnexpectedBomb/MacOS9-USB2-EHCI | a3beaa8, 2026-09-09 | MIT, but carries Apple USL static libraries and binaries | EHCI USB 2.0 mass-storage stack for real G4 hardware | yes (~11.6k lines) + Apple `.a` files |
| UnexpectedBomb/MacOS9-Airport-Extreme | d47e48a, 2026-12-07 | GPL-2 | Broadcom BCM4306/4318 Wi-Fi driver, WPA2 supplicant, control panel, Control Strip module | yes (~34k lines) |
| SeanFDZ/agentbridge | 26b0305, 2026-04-20 | GPL-3 | Classic Mac app + MCP server letting AI agents drive Mac OS 7–9 through shared-folder files | yes (Mac app ~3.3k lines, TS server) |

Also found while auditing: **amcchord/RetroBoot** (a25b6a2, 2026-12-17), the
appliance sibling of ClassicMac: boots spare PCs straight into Mac OS 9 with
a chime, close to EncoreOS's own goal. Its repository has **no licence**
("no repository-wide license yet"), so nothing can be taken from it
directly; its QEMU patches reach us through ClassicMac, which redistributes
them under GPL-2.0-or-later.

---

## Summary: the shortest path to a much more capable EncoreOS

1. **3D, almost for free: ClassicMac's emulated ATI Radeon R100 (QEMU
   `hw/display/ati*`, GPL-2) with host GL through EGL on Linux.** Mac OS
   9's *own* ATI extensions drive it, and they are already installed from
   the user's disc: the 9.2.2 disk we install from the eMac CD has *ATI
   Driver Update, ATI Radeon 3D Accelerator, ATI Resource Manager,
   OpenGLRendererATI, OpenGLLibrary, QuickDraw 3D RAVE* (checked with
   hfsutils). Nothing to ship, no shims, RAVE + OpenGL + QuickDraw 3D at
   once. This replaces the pass-through-shim plan for Mac OS programs.
2. **ClassicMac's classicvirtio 9P patches** (dates, Finder info, move,
   names, share cache, local time): exactly the gaps that block "seamless
   files" (M5/M9), MIT, small.
3. **The PowerPC speed patches from RetroBoot via ClassicMac** (idle `sc`
   detection, MMU contexts, branch cache, FP/VMX fast paths), evaluated one
   by one under rule 7 against what macrt already has.
4. **Certainly or macTLS as the guest-side fallback TLS** (instead of
   porting Mbed TLS ourselves), behind the EncoreTLS API, for when Mac OS
   runs without the Bridge.
5. **Slirp transparent HTTP redirect** (Ptolemy → ClassicMac,
   `net/ptolemy-slirp-web-redirect.patch`) so old browsers reach webgate
   with no proxy setting at all.

---

## A. Direct code reuse (limited adaptation)

### A1. ATI Radeon R100 3D (ClassicMac `ati/`) — highest value
- **Files:** `ati/retroboot-ati-r100.patch` (the R100 model: registers,
  PLL/CRTC, EDID, command processor with ring/indirect buffers/PCI GART,
  2D engine, 3D engine on a host GL thread; adds
  `hw/display/ati_{2d,3d,cp,gl,glr}.c`), `ati/retroboot-ati-{wait-until-idle,
  2d-sync-range,track-retire,gl-present,lazy-readback,tex-alpha}.patch`,
  `ati/classicmac-texture-eviction.patch`; tests `ati/tests/*`
  (qtest texture regression, GL smoke test, guest harness). ~8.8k lines of
  patches. Linux back end: EGL + GLES2 (`libEGL.so.1`, `libGLESv2.so.2`),
  which our image has (Mesa GBM/EGL/GLES).
- **Licence:** GPL-2.0-or-later (QEMU files, "RetroBoot contributors"),
  same as macrt.
- **Adaptation:**
  - rebase from QEMU 11.0.2 to macrt's QEMU 10.2.4 (`hw/display/ati*` is
    upstream QEMU's ati-vga, moderate drift);
  - our firmware is not OpenBIOS: port `ati/openbios-ati-radeon.patch`'s
    effect to `guest/firmware` (device node `ATY,Rage6p`, bus mastering,
    program the boot mode through the CRTC, no QEMU VGA NDRV property for
    that device);
  - present the card's output through macrt's SDL/KMS path (zero-copy
    later: EGL image of the scanout);
  - the `paravirt` machine needs an AGP/PCI slot for the card (it trimmed
    mac99).
- **Difficulty:** medium (1–2 weeks). **Recommend:** yes, as the M7 3D
  path for Mac OS programs; keep `display-gpu` as its switch. Update
  `docs/design/secure-networking.md`'s sibling plan for 3D accordingly.

### A2. classicvirtio 9P and input fixes (ClassicMac `classicvirtio/`)
- **Files:** `retroboot-folder-dates.patch`, `retroboot-folder-finfo.patch`,
  `retroboot-folder-move.patch` (CatMove, which upstream lacks),
  `retroboot-names.patch` (name mapping, 571 lines),
  `retroboot-share-cache.patch`, `retroboot-local-time.patch`,
  `tools-mount.patch`, `display-aware-input.patch`, `display-control.patch`,
  `powermac-fixed-disks.patch`. All against classicvirtio, MIT.
- **Overlap:** we pin the same upstream commit (fc401b4) with our patches
  0001–0008 (keyboard, block writes, wide positions, virtqueue fixes). No
  conflict expected except `device-input.c` (our keyboard hook) and the
  block patches.
- **Difficulty:** low–medium (days). **Recommend:** yes, for M5 shared
  folders and M9 seamless files; review each against our clean-room rule
  (they are original MIT code).

### A3. Guest-side TLS library: Certainly or macTLS
- **Certainly** (`src/certainly.c`, `tls13_*.c`, `ot_transport.c`,
  `entropy.c`, `ca_roots.c`; vendored BearSSL): Retro68 + CMake (our
  toolchain), non-blocking pump API that fits cooperative Mac apps, TLS 1.3
  with 1.2 fallback, small hand-picked root set. Self-described as
  unaudited research software.
- **macTLS** (`os9/ostls_*.c`, vendored BearSSL, full Mozilla roots,
  blocking `OSTLS_Fetch` and async API): verified on a real G3, used by
  MacSurf; builds with CodeWarrior 8 (C89) or macMAKE (`os9/macmake.toml`),
  not Retro68, so it needs a CMake build of our own.
- **Licence:** both MIT; BearSSL MIT.
- **Use in EncoreOS:** the fallback behind EncoreTLS when the Bridge is
  absent (layer 2 in `docs/design/secure-networking.md`), replacing "port
  Mbed TLS from KernelExEx". Primary TLS stays on the Linux side (native
  speed, maintained trust store).
- **Difficulty:** low (Certainly) / medium (macTLS: build system).
  **Recommend:** Certainly first (Retro68), enforce our fixed policy in
  the wrapper; take macTLS's entropy approach and root set if better.

### A4. Transparent HTTP redirect in slirp (ClassicMac `net/ptolemy-slirp-web-redirect.patch`)
- 379 lines, GPL-2 (QEMU/libslirp side): intercepts guest TCP to port 80
  and legacy proxy addresses and sends them to a host proxy. With webgate,
  old browsers need no proxy setting at all.
- **Difficulty:** low. **Recommend:** yes, after webgate is in the image;
  HTTPS (port 443) stays untouched.

### A5. Mac OS 9 idle detection (ClassicMac `cpu/ptolemy-ppc-os9-idle-sc.patch`)
- 219 lines in `target/ppc`: detects the Mac OS 9 idle task's `sc` loop
  and yields the host CPU (reported ~100% → ~38% host CPU at idle). Pure
  power/heat win on laptops; no guest-visible change.
- **Difficulty:** low. **Recommend:** yes, first of the CPU patches
  (measure idle CPU and probe parity per rule 7).

### A6. classicvirtio itself
- Already fully used (same commit). Upstream has no newer work; its notes
  on the removed GPU driver and the `qemu-9p-xattr.patch` (Apple xattrs on
  macOS hosts) are not needed on Linux hosts. Keep as is.

---

## B. Porting and adaptation (meaningful engineering)

### B1. RetroBoot's PowerPC TCG speed patches (via ClassicMac `cpu/`)
- `retroboot-ppc-mmu-contexts.patch` (keeps up to 5 address spaces' TLB
  contexts: Mac OS 9 switches on every interrupt), `retroboot-ppc-branch-cache.patch`
  (cross-page branch cache, return-address stack, indirect slots),
  `retroboot-ppc-fpu-fast.patch`, `-fpu-r17`, `-ff-fma-hot`, `-ff-lazy-exact`,
  `-vmx-fma3` (host FP when provably bit-exact), `retroboot-tcg-notdirty-fast.patch`,
  `retroboot-tcg-hot-data-pages.patch`, `retroboot-tcg-split-i128.patch`.
  GPL-2.0-or-later. Each defaults on and has an `-cpu ...,prop=off` switch.
- **Overlap:** macrt patches 0001 (TCG host FP opcodes), 0002 (jump-cache
  probe), 0003 (host FPU fast path), 0004 (AltiVec on SSE/FMA), 0005 (TLB
  flush for BATs), 0006 (SMC slow path), 0007 (icbi per page). Expect
  conflicts and duplicated ideas in FP and branch caching.
- **Plan:** take the ones without an equivalent (MMU contexts, branch
  cache/RAS, notdirty, hot data pages), measure each alone with our probe
  suites and benchmarks; compare their FP fast paths with ours and keep the
  better per case. They require `-ffp-contract=off` (we should check our
  build does too).
- **Difficulty:** medium–high (rebase to 10.2.4, parity work).
  **Recommend:** yes, as a dedicated performance-track item, not in M3.

### B2. Ptolemy's Radeon 9000/9700 model (Optics) and Voodoo 5
- `src/optics/` (~18k lines: `frontend.c` PM4 command processing,
  `draw.c`, `r200.c` R200 fixed function translated into the R300 path,
  shader translation, `timeline.c`), `src/vsa100*.c` (Voodoo 5). GPL-2.
- Higher fidelity than the R100 (Radeon 9000 is what Mac OS 9's later ATI
  drivers and more games expect; R300 for Mac OS X), but the back end is
  **Metal only**, and the device models are not QEMU devices.
- **Port:** wrap as a QEMU device in macrt and write a Vulkan or GL back
  end for the draw/shader layer. Large.
- **Difficulty:** high (weeks to months). **Recommend:** later, only if
  the R100 path (A1) proves insufficient for important games. The Voodoo 5
  path depends on 3dfx's proprietary Mac drivers, which we cannot ship
  (Ptolemy ships them knowingly beyond their licence): not for EncoreOS.

### B3. Ptolemy's display NDRV and guest tools
- `guest/ndrv/display.c` (one build for Mac OS 9 and X): firmware mode plus
  17 sizes up to 3840×2160 at 8/16/32 bits, 64×64 ARGB hardware cursor,
  gamma tables, VBL service. `guest/tools-classic`: clipboard both ways,
  files, orderly restart/shutdown. GPL-2, Ptolemy's private call interface.
- **Overlap:** our display NDRV (qemu_vga), Bridge services, Shut
  Down/Restart via the PMU (done today). The NDRV's mode list, cursor and
  gamma are the useful parts for "native resolution" (macrt currently takes
  one `-g` size).
- **Port:** to our firmware's display and macrt's VGA; replace the private
  calls with the Bridge. **Difficulty:** medium. **Recommend:** yes, for
  display modes/cursor/gamma (M5 Monitors panel), clipboard (M9).

### B4. AirPort Extreme control panel and Control Strip module
- `cpanel/ap_panel.c` (1.7k lines), `csm/ap_csm.c`: a native Mac OS 9 Wi-Fi
  panel and Control Strip module (scan list, join, password, signal). GPL-2.
- The driver itself (Broadcom bring-up, 802.11 stack, WPA2 supplicant) is
  irrelevant: EncoreOS's Wi-Fi is Linux (NetworkManager, WPA3, Wi-Fi 7).
- **Port:** keep the UI, replace the driver calls with a Bridge `wifi`
  service backed by NetworkManager. **Difficulty:** medium.
  **Recommend:** yes, as the base for the Wi-Fi control panel (M10) —
  saves designing the panel and strip from scratch.

### B5. AgentBridge for test automation
- `classic-mac-src/src/*.c` (window/menu introspection, input, Apple
  events, clipboard, files) + Node MCP server; file-based protocol over a
  shared folder. GPL-3 (fine as a separate test tool; never linked into our
  GPL-2 drivers).
- **Use:** replace parts of our OCR-and-click test harness with structured
  introspection (window titles, controls, menus) for CI end-to-end tests;
  carry its commands over the Bridge instead of shared-folder files, and
  expose an MCP server from encored for AI-assisted debugging.
- **Difficulty:** medium. **Recommend:** yes, as a test tool (not shipped
  to users by default).

### B6. macQJS (QuickJS for Mac OS 9)
- Full QuickJS (`quickjs.c`, `libregexp.c`, `libunicode.c`, `dtoa.c`) made
  C89/CodeWarrior-clean, with `QuickJSPrefix.h` polyfills. MIT.
- **Use:** a scripting engine for EncoreOS's own Mac apps (e.g. a
  JavaScript OSA component alongside AppleScript, or scripting in the
  installer/settings). Upstream QuickJS builds with Retro68 GCC directly,
  so the C89 port matters only if we use CodeWarrior.
- **Difficulty:** low–medium. **Recommend:** later; no milestone needs a
  JS engine yet. Note: MacSurf's JavaScript presumably uses it.

---

## C. Architectural inspiration (ideas, our own implementation)

1. **Differential CPU testing (Ptolemy `tests/epicycle/`):** a JIT-vs-
   interpreter check mode (`PT_CHECK=1`), bare-metal supervisor tests
   (`sys1.S`–`sys9.S`: exceptions, MMU, DEC, icbi aliasing, FP/VMX
   unavailable) with reference journals, and `lab.py` random-program
   testing against Unicorn with ddmin minimisation. EncoreOS has the
   oracle/probe differential framework (M2/M4); adding bare-metal
   supervisor tests and a TCG-vs-interpreter mode (QEMU's `-accel
   tcg,one-insn-per-tb` as reference) would strengthen rule 7.
2. **Ptolemy Epicycle's design** (registers kept in host registers per
   block, direct block linking, cmp+bc fusion, AltiVec in SIMD, MMU done by
   hardware virtualisation): not reusable (ARM64 + Hypervisor.framework
   only), but a roadmap for TCG work: block linking and branch prediction
   (overlaps RetroBoot's branch cache), and a much later option of
   KVM-assisted memory translation on x86 hosts. No second CPU runtime now.
3. **Ptolemy dual-G4 (`epicycle/smp.c`):** two guest CPUs on two host
   threads with an engine lock and barrier mapping. Mac OS 9 MP tasks
   (Multiprocessing Services) could use a second CPU; QEMU MTTCG for PPC
   would be the route. Evaluate in the performance track.
4. **Ptolemy's web gateway (`src/web.c`):** request parsing of untrusted
   guest bytes and https→http body rewriting; ClassicMac's proxy adds
   WebP/AVIF→JPEG/PNG transcoding, `<noscript>`/lazy-image unwrapping and
   SSRF protection. Worth matching in webgate/WebOne configuration
   (WebOne has transcoding; add SSRF guards: no requests to the host's
   own services or private ranges unless the user allows).
5. **USB 2.0 EHCI stack (UnexpectedBomb):** real-hardware driver; EncoreOS
   gives USB storage to Mac OS through Linux (mounted volumes via
   9P/virtio), so no EHCI in the guest. Useful as documentation of Mac OS
   9's USB/disk-driver contracts (Driver Gestalt queries, surprise-removal
   warnings, System Profiler bookkeeping). **Do not copy:** the repo
   carries Apple's USL static libraries (`usl_import/*.a`) and binaries,
   incompatible with our clean-room rule.
6. **MacSurf:** a modern-web browser for Mac OS 9 would be a strong bundled
   app, but **the repository has no source code** (README and screenshots
   only); it is GPL-2 NetSurf, so source must be available to whoever gets
   binaries. Ask the maintainer for the source/licensing of a bundled
   build before considering it; until then, old browsers + webgate/WebOne.
7. **macMAKE:** proprietary binary licence, no source. Not usable in
   EncoreOS's build (our toolchain is Retro68, open). The idea of
   reproducing CodeWarrior project semantics on Linux matters only if we
   port CodeWarrior-era projects (e.g. macTLS, MacSurf); then evaluate.
8. **ClassicMac/RetroBoot product ideas:** portable machine bundles,
   checkpoints/snapshots, sharp-bilinear scaling for non-integer display
   scaling, hot-plug USB transfer disk, privacy-sanitised diagnostics
   export, live mute, idle throttling. Several map onto EncoreOS features
   (diagnostics in the HAL app, sharp scaling in macrt's SDL output,
   snapshots for a "Restore" feature). RetroBoot's appliance (boot to Mac
   OS 9 on PCs) is the closest prior art to EncoreOS; no licence, so ideas
   only.

---

## Overlap with what EncoreOS already has

| Area | EncoreOS today | Overlapping project | Verdict |
|---|---|---|---|
| virtio drivers, NDRV loader | classicvirtio fc401b4 + patches 0001–0008 | classicvirtio (same), ClassicMac patches | keep ours; add ClassicMac's 9P/input patches (A2) |
| PPC speed | macrt patches 0001–0007 | RetroBoot/ClassicMac CPU patches, Ptolemy ideas | measure and merge per rule 7 (A5, B1) |
| Firmware | own EncoreOS firmware (no OpenBIOS) | Ptolemy/ClassicMac OpenBIOS forks | keep ours; port their device-node conventions (A1) |
| HTTPS for old browsers | webgate + WebOne prototype | Ptolemy web gateway, ClassicMac proxy | keep; adopt slirp redirect (A4) and their content fixes (C4) |
| Guest TLS | planned Mbed TLS fallback | Certainly, macTLS | use Certainly/macTLS instead (A3) |
| 3D | planned API pass-through shims | ClassicMac R100 (QEMU), Ptolemy Radeon/Voodoo | switch to emulated Radeon with the user's ATI drivers (A1) |
| Shut Down/Restart, clipboard, files | PMU + qmpwatch; Bridge | Ptolemy guest tools | Bridge stays; borrow UI behaviours |
| Test automation | QMP + OCR harness | AgentBridge, ClassicMac `guest_run.py` | add structured introspection (B5) |

## Licensing notes

- GPL-2.0-or-later code (Ptolemy, ClassicMac's QEMU patches, AirPort) fits
  macrt (QEMU, GPL-2) and our GPL-2.0-or-later guest code.
- MIT (classicvirtio, Certainly, macTLS, macQJS, ClassicMac's own code)
  fits anywhere; keep notices.
- GPL-3 (AgentBridge): only as a separate tool; not linked with GPL-2-only
  code.
- No reuse: macMAKE (proprietary), MacSurf (no source published),
  RetroBoot's own programs (no licence; its emulator patches are
  GPL-2.0-or-later like QEMU, see the note of 2026-12-24), EHCI's Apple libraries, Ptolemy's bundled 3dfx
  drivers.

## Proposed order

1. A1 ATI R100 3D (M7 3D path) — biggest capability gain.
2. A2 classicvirtio 9P/input patches — seamless files (M5/M9).
3. A5 idle `sc`, then B1 CPU patches one by one (performance track).
4. A4 slirp HTTP redirect with webgate (M7 networking).
5. A3 Certainly as EncoreTLS fallback.
6. B3 display modes/cursor/gamma from Ptolemy's NDRV.
7. B4 Wi-Fi panel/strip UI on a Bridge `wifi` service; B5 AgentBridge in CI.
8. Later: B2 Radeon 9000/9700, B6 macQJS, MacSurf if its source appears.

## Looked at again on 2026-12-24

RetroBoot at c115b8b (7.7.1), ClassicMac at 980eb68 (6.0.1).

RetroBoot still has no licence for the whole. Its `emulator/` folder carries
QEMU's GPL (`COPYING.QEMU`), its new device files say GPL-2.0-or-later, and
ClassicMac ships the PowerPC and Radeon patches as GPL-2.0-or-later and the
classicvirtio ones in its MIT repository. Those may be used with credit;
the launcher, presenter and web parts may not.

| Part | Taken | Why |
|---|---|---|
| Address-space contexts | macrt 0038 | 22 % less idle processor time, faster calls |
| Cheaper guarded store | macrt 0037 | Same bits, fewer atomic operations |
| Render to texture | macrt 0039 | Ours sampled stale memory: their test failed here |
| Hot data pages | no | Our icbi mode (0007) removes those traps altogether |
| Radeon read-back, 2D range, retire, presentation, texture alpha | had them | From ClassicMac on 2026-12-18 and after |
| classicvirtio 9P (folder moves, dates, names, cache) | no | We share files through netatalk; 9P is for tests only |
| Branch cache | macrt 0040, changed | Slots yes, with a site keeping its first destination; the return-address stack lost against our probe |
| FP fast paths | not yet | Overlap with ours (0003, 0035); to be measured |
| Voodoo 2, Windows 98 Radeon, 68k, G5, Pippin, Wi-Fi cards | no | Not Mac OS 9 on a PC |
