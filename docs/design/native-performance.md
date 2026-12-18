# Linux and native x86-64 programs at full hardware speed

*Owner requirement, 2026-12-18: "Mac OS apps won't run at full speed
because of the translation layer, but Linux programs and x86-64 programs
for EncoreOS should get all the benefits of the real hardware —
multi-core, RAM, etc. — if possible."*

Only Mac OS 9 and its PowerPC/68K programs run inside `macrt`'s
translated machine. Everything else is an ordinary process on the PC's
Linux kernel and must be treated that way, so it gets what the hardware
has. Looking like a Mac app (rules 8 and 9) must never cost a Linux or
native program speed.

## Linux programs

- **CPU:** every Linux program is a normal host process with its own
  threads, scheduled by Linux across all cores and SMT threads, with the
  CPU's full instruction set (SSE4, AVX2, AVX-512 where present). Nothing
  about it is translated or emulated. `macrt` must not pin cores away
  from it: its vCPU and JIT threads are ordinary threads in their own
  cgroup with a normal weight, so a busy Mac doesn't starve Linux apps
  and a busy Linux app doesn't freeze the Mac's interface (the Mac's
  interactive thread gets a modest boost, not exclusive cores).
- **Memory:** a Linux program can use all the PC's RAM. Mac OS 9 only
  sees its own fixed allotment (it cannot address more than about 1.5 GB
  anyway); the rest belongs to Linux programs and the page cache. The
  Mac's Memory control panel and "About This Computer" describe the Mac
  side; Linux programs are not squeezed into Mac partitions. (Get Info's
  Memory box for a Linux program is advisory, `seamless-linux-apps.md`.)
  Per-program cgroups (systemd user scopes) only protect the system from
  a runaway program; they set no ordinary limit.
- **Graphics:** the app renders with the PC's GPU through Mesa or the
  vendor driver (Vulkan, OpenGL, VA-API video decode), and its buffers
  are scanned out into the Platinum window without copies
  (`system-apps.md`, zero-copy proxy windows). The Mac's frame around it
  costs nothing per frame.
- **Disks, network, sound:** direct host access (the host's file
  systems, network stack and PipeWire); the Mac-facing integration
  (Finder updates, Open/Save dialogs, clipboard) runs alongside, not in
  the data path.
- **Games:** full-screen Linux and SDL games go straight to the display
  (direct scan-out, variable refresh where the display supports it) and
  read gamepads through the host.

## Native x86-64 programs for EncoreOS (M11)

Native programs written for EncoreOS (and native fragments inside Mac
programs) run as host x86-64 code, not translated:

- in their own host process by default (`platform-roadmap.md` §5), with
  as many threads as they like on all cores, a 64-bit address space and
  all RAM, the full instruction set, and direct GPU access (Vulkan,
  OpenGL) for their windows' content;
- Toolbox calls go to the Mac side over the Encore Bridge; the SDK makes
  the expensive part (drawing, computation, I/O) stay native and the
  Toolbox part small (windows, menus, events, files);
- Mac OS 9's cooperative scheduling applies only to the Toolbox calls,
  not to the program's own threads, so a native program never waits for
  `WaitNextEvent` to compute;
- Multiprocessing Services tasks created by Mac programs map to host
  threads where the design in `multicore.md` allows.

## How it is checked

Release benchmarks on the test PCs, comparing each Linux program with
the same program on a plain Linux desktop of the same kernel and Mesa:
multi-threaded CPU (all cores busy), memory (allocating most of RAM),
GPU (a Vulkan benchmark in a Platinum window and full screen), disk
throughput. Target: within 5% of plain Linux, with the Mac running and
idle. A Linux program slower under EncoreOS than on plain Linux is a
bug.
