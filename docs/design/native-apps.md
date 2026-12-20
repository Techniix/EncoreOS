# Native x86-64 applications for EncoreOS (M11)

Status: design, first implementation in progress (2026-12-20). Tracked in
[PROJECT.md](../PROJECT.md), milestone M11. The developer-facing guide is
[native-sdk.md](../native-sdk.md); this file is the design behind it.

## What a native application is

A program written for EncoreOS whose own code is x86-64, running on the
PC at full speed (all cores, 64-bit address space, all RAM, the full
instruction set, the GPU: `native-performance.md`), while its user
interface is real Mac OS 9: its windows, menus, dialogs and controls are
made by Mac OS 9's own Toolbox, so it looks and behaves like any Mac
program (rules 8 and 9) and the person cannot tell it from a PowerPC one,
except that it is fast.

To the person it is a Mac application file like any other: a Finder icon,
a creator code, double-click to open, drag documents onto it, Get Info,
the Application menu, Apple events. It is installed by copying it.

To the developer it is a C or C++ (or anything with a C ABI) program that
calls the Mac Toolbox by its documented names (`NewCWindow`,
`WaitNextEvent`, `DrawString`, `GetNewDialog`...), with resources made by
Rez, built with one CMake call, in the spirit of Retro68.

## The pieces

```
 Mac OS 9 (macrt)                                PC (Linux)
 ----------------                                ----------
 "Hello" (application file)                      hello (x86-64 ELF, from
   PEF: the EncoreOS app host (PowerPC,            the file's 'ELF ' 128)
        the same for every native app)               |
   'ELF ' 128: the program                           |  libencore: the Toolbox
   'MENU', 'WIND', 'DLOG', 'icns'...:                |  as C functions; each call
        its resources (used by Mac OS)               |  is marshalled into a frame
                                                     |
   app host loop:                                    |
     hcall app.recv --> frames ------------------ socketpair (SEQPACKET)
     run each Toolbox call for real                  |
     hcall app.send --> results ----------------->   |
                                                     |
 macrt: native module encore.app (trusted, ours): starts the program in a
 sandbox (bubblewrap), moves frames between its socket and Mac memory
```

1. **The application file.** A normal PEF application whose code is the
   *app host*, a small PowerPC program shared by every native app (the
   SDK links a copy into each, so an app needs nothing installed), plus
   resource `'ELF ' 128`: the x86-64 program. Everything else in the
   resource fork is the app's own (menus, windows, dialogs, icons,
   strings, `'SIZE'`, `'BNDL'`), used by Mac OS directly.
2. **The app host** (PowerPC, Retro68). Started by the Finder like any
   app. It loads `'ELF ' 128`, asks the `encore.app` module to start it,
   then loops: fetch request frames from the program, perform each
   Toolbox call in Mac OS on the program's behalf, send results back.
   Being the Mac process, it owns the app's Application-menu entry,
   heap, resource chain and event queue, exactly as if the program were
   PowerPC code.
3. **`encore.app`**, a native module in macrt (`docs/design/hypercall.md`).
   It writes the ELF to a cache keyed by its hash, starts it in a
   bubblewrap sandbox with a `SOCK_SEQPACKET` socket pair as its channel,
   and moves frames between that socket and Mac memory without blocking
   the Mac (recv returns at once when nothing is waiting).
4. **libencore** (x86-64, linked into the program). The Toolbox as C
   functions with the classic names and types, generated from Multiversal
   Interfaces' machine-readable definitions (MIT; the same definitions
   Retro68's headers come from). Each call becomes a frame; calls that
   return nothing are batched and sent with the next call that needs an
   answer, so a burst of drawing costs one round trip.
5. **The SDK** (`sdk/`): headers, libencore, the prebuilt app host, a
   CMake toolchain file with `add_application()`, Retro68's Rez for
   resources, samples, and the guide.

## Why this shape

| Choice | Alternatives | Why |
|---|---|---|
| Program in its own host process | Load x86-64 code into macrt (the hypercall native modules) | A crash or bug in a third-party program must not take Mac OS down, and the program gets real threads, memory and the GPU without touching the emulator. Native modules stay for EncoreOS's own vetted code (`platform-roadmap.md` §5) |
| Real Mac OS Toolbox does the UI, called remotely | A native reimplementation of the Toolbox (Executor 2000's approach) | Rule 8: the windows must be Mac OS 9's own, with the person's Appearance, fonts and extensions, and behave identically. A reimplementation drifts |
| Each Toolbox call executed by a PowerPC app host | A CFM container plug-in that loads x86-64 fragments into any process | The app host is ordinary documented Mac programming and works now; a CFM plug-in needs undocumented interfaces. Kept for later (x86-64 shared libraries callable from PowerPC apps) |
| API generated from Multiversal | Hand-written wrappers; Apple's headers | Multiversal covers the whole pre-Carbon Toolbox with types, struct layouts and traps, under MIT; Apple's headers may not be used (clean-room rule) |
| Opaque Mac objects with accessor functions (Carbon style) | Native code reading Mac structures directly | Mac structures live in Mac memory, big-endian, and move (handles). Carbon already defined accessors (`GetWindowPort`, `GetPortBounds`...) for exactly this, so code written this way is familiar and ports to and from Carbon |
| Hypercall channel | The Encore Bridge (virtio console, encored) | A Bridge round trip is a device round trip; the hypercall costs 32 ns and reads Mac memory in place. Toolbox calls are frequent and small |
| Resources by Rez, files in MacBinary | A new format | Mac developers know them; Retro68 already has a Rez that runs on Linux |

## Calls, frames and types

A **frame** is one message on the channel: a 12-byte header (magic,
kind, sequence number, length) and a body.

| Kind | Direction | Body |
|---|---|---|
| CALL | program → Mac | function number, arguments |
| CALL_ASYNC | program → Mac | same, no answer wanted (void functions) |
| RESULT | Mac → program | return value, output arguments |
| CALLBACK | Mac → program | a procedure pointer the program passed in, with its arguments |
| CALLBACK_RESULT | program → Mac | its result |
| EXIT | either | the program or the app ended |

Arguments travel **big-endian**, in the Mac's layout, so the app host can
pass them to the Toolbox as they are; libencore does all conversion on
the PC side. Generated per function from the definitions:

- **Scalars** (`short`, `long`, `Boolean`, `OSType`, `Fixed`...) by value.
- **Mac objects** (`WindowPtr`, `Handle`, `ControlHandle`, `MenuHandle`,
  `DialogPtr`, `GrafPtr`, `RgnHandle`...) are opaque on the PC: a 32-bit
  Mac address in a pointer-sized handle, passed back unchanged. Native
  code never dereferences them; accessors (`GetWindowPortBounds`,
  `GetHandleSize`, `EncoreGetHandleData`...) do the reading.
- **Structures passed by pointer** (`const Rect*`, `Point`,
  `EventRecord*`) are copied in, out or both, field by field, using the
  layouts in the definitions; direction comes from `const` and from an
  annotation file for the cases the types cannot tell
  (`sdk/toolbox/annotations.yaml`).
- **Strings and buffers** (`ConstStr255Param`, `StringPtr` for output,
  `Ptr` with a length argument) are copied with their length.
- **Procedure pointers** (`ModalFilterUPP`, `ControlActionUPP`, Apple
  event handlers) are replaced on the Mac side by a stub that sends a
  CALLBACK frame and runs a nested loop until the program answers, so a
  callback may itself call the Toolbox (this is the "reverse Mixed Mode
  thunk" of the checklist).
  As built (2026-12-20): the callback types the program may pass are
  listed in `annotations.yaml` (`callbacks`; their order is their number
  in the frames). The program sends a function as a small ID (libencore
  numbers its functions as they are first passed); the app host keeps 16
  trampolines per type, each a routine descriptor made with the type's
  `NewXxxUPP`, and binds one to each ID. A CALLBACK body is type, ID and
  the arguments in the same encoding as a record's; CALLBACK_RESULT is a
  status, the result and every non-const pointer argument again. Each
  nesting level gets its own pair of frame buffers on the Mac side (the
  call that caused the callback is still using the outer ones), up to
  four levels. Calls that may run callbacks but answer nothing
  (`callback_calls`) are sent unbatched, so callbacks run in program
  order.

A function the generator cannot marshal safely is left out of the headers
(listed in the guide as not yet available) rather than half-working.

## Events and time

The app host never takes events for itself: while the program computes,
it yields to other Mac programs with `WaitNextEvent` and an event mask of
zero, which gives time away without consuming anything. When the program
calls `WaitNextEvent`, that call is made for real with the program's own
mask and sleep, so the Mac schedules the program exactly like a PowerPC
one. The program's own threads keep running on the PC meanwhile;
cooperative scheduling applies only to its Toolbox calls
(`native-performance.md`).

Toolbox calls are only made from one thread of the program at a time
(libencore holds a lock), matching the Toolbox's own rule; other threads
compute freely.

## Graphics beyond QuickDraw

QuickDraw is for the interface. Fast drawing (games, video, 3D) uses the
PC's GPU: a native app can ask for a *native surface* covering a
window's content, which it draws with Vulkan or OpenGL and which the
screen shows through the same path that shows Linux apps' windows inside
Mac windows (encore-ws and macrt's compositing, `seamless-linux-apps.md`).
SDL3's EncoreOS backend builds on it (M12).

As built (2026-12-20): the program makes an ordinary Wayland toplevel on
encore-ws with the app id `encoreos.native.TOKEN`, after claiming TOKEN
on encore-ws's native socket (`-n`, `/run/encoreos-linux/native.sock`).
encore-ws then sends that window's events to the claiming connection
instead of the Mac side, so no proxy window is made, and takes `place`
and `configure` for it from that connection only. libencore
(`libencore/surface.c`, `Encore/Surface.h`) places it over the area of
the program's Mac window in Mac points, sizes it with wp_viewporter so
the program renders at the screen's scale, and paints the area with the
key colour; macrt shows the window's pixels wherever the key is
(`ui/sdl2-ws.c`), so Mac OS's own drawing covers it exactly. native-run
binds the two sockets into the sandbox (`/run/encoreos-ws`). Input stays
with the Mac window.

## Files, documents and Apple events

The program uses the File Manager through the Toolbox like any Mac app
(its files are on Mac volumes). For bulk data it can also use the PC's
file system through POSIX calls on the paths EncoreOS shares (the Linux
home folder, PC disks); the guide says which Mac volumes have PC paths.
Apple events (open documents, quit) arrive through the app host's
handlers, which forward them as callbacks.

## Security

- The program runs as its own process under bubblewrap: the PC's file
  system read-only except its own data folder and the shared folders, no
  other process's memory, the GPU and sound through their normal device
  nodes, network as a Linux app has. Sandbox options can widen per app
  later (a "Native Apps" section in the EncoreOS control panel).
- macrt only ever reads and writes Mac memory the app host hands to the
  module for one frame; the program never receives a host pointer into
  the Mac.
- The ELF in the cache is keyed by its SHA-256, so two apps never share
  a stale copy.

## Versioning

Frames carry an ABI number; libencore and the app host agree on it at
start. Function numbers are stable once published (new functions get new
numbers); the generator keeps a registry (`sdk/toolbox/numbers.txt`).

## Milestones within M11

1. Channel, app host, generator for a core set (windows, QuickDraw,
   events, menus, controls, dialogs, resources, memory, files), the
   Hello sample: **an x86-64 program opens a Toolbox window** (the gate).
2. Callbacks, Apple events, the whole generated Toolbox, measured costs.
3. Native surfaces (GPU), SDL3 backend (with M12), threads guide.
4. CFM plug-in for x86-64 shared libraries called from PowerPC apps.
5. Two independent reviews of SDK and guide (owner request).
