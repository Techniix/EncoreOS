# Long-term architecture

Owner's direction, 2026-12-31. It changes no milestone, gate or priority:
where it and the checklist in [PROJECT.md](../PROJECT.md) disagree before
the release, the checklist wins. Nothing here is a release task.

## Where EncoreOS may go

An independent, modern, 64-bit continuation of Mac OS 9: its look, its
manner and its programs, without its old limits. Today Mac OS 9 itself runs
in `macrt` on Linux, and that stays the foundation, the reference and the
fallback. Over time:

- more of the Toolbox and of the system made by EncoreOS, natively;
- native x86-64 Mac programs and services, beside PowerPC and 68K ones;
- memory protection, many processors and hardware acceleration where Mac
  OS 9 had none;
- perhaps a kernel other than Linux, or Linux kept as the part that knows
  hardware and Linux programs. Open, and not decided here;
- perhaps EncoreOS's programs and services on real Power Macs.

Two ways to run are kept: *most compatible*, with Apple's components from
the owner's disc, and *more independent*, with EncoreOS's.

## The rules that follow for work today

1. **A boundary goes where there is one already.** New work uses the
   boundaries below. No layer is added for a platform nobody runs yet.
2. **Mac programs know services, not Linux.** Names, paths and errors that
   reach a Mac program are the Mac's or neutral ones. How Linux does it
   stays in `encored`.
3. **New Bridge methods describe what is wanted**, not the tool that does
   it, so that another system could answer them.
4. **Bulk data stays off the Bridge**: pictures, sound and disks have their
   own paths.
5. **Native replacements say what they need** (memory, resources, files) as
   arguments or through one small table, so that they do not depend on
   being called from Apple's code. They keep Mac semantics exactly and are
   switched on only when the probes agree and a measurement shows a gain
   (rule 7 of PROJECT.md).
6. **What is learned is kept**: a behaviour of Mac OS found on the way
   becomes a probe case or a line in "Mac OS 9 internals".
7. **Linux is used fully.** Portability never costs speed or a feature.

## Assessment, 2026-12-31

| Boundary | State |
|---|---|
| Mac programs and Linux | Good. Control panels and system programs hold no Linux path or command; everything goes through the Bridge. (Media Creator has a file per system: it runs on all of them.) |
| Bridge (`bridge/schema.toml`, 608 lines, code generated for both sides) | Good. The Mac library takes its transport as two functions and is tested over a plain socket; methods are named for what they do. |
| Native programs and the Toolbox | Good. A program calls Toolbox names; how the call travels is libencore's. Linux shows in one file of it (`surface.c`, shared memory). |
| Native replacements in `macrt` | Early. The hypercall and its library exist; no Toolbox replacement does yet, so rule 5 costs nothing now. |
| `encored` and Linux | Coupled, and rightly: it is the Linux implementation. Paths can be given (`ENCORED_SYSFS`, `ENCORED_RUN`...), so it is tested without the hardware. |
| `encored` and QEMU | In one place but for small exceptions: the QMP commands are in `realhw.rs`. |
| Session | A shell script that starts `macrt` with its devices. A second machine type or kernel would need its own; nothing else would. |
| Switching parts off | One switch: Translation, "Most compatible". Single optimisations cannot be switched off by themselves. |

### Cheap, and done along with work that is due

- The Bridge doorbell and the first overlay (M8) are written to rule 5.
- A new device or service takes a neutral name in the schema.
- Translation shortcuts get names as they are touched, so that a fault can
  be narrowed down to one (a developer's switch, not a setting).

### Left for later on purpose

A platform layer inside `encored`, other transports, a kernel of any kind,
a public SDK apart from today's, and a port to Power Macs. Each would be a
guess today, and would cost time or speed.

## Where the direction needed a correction

- **The Bridge trusts whoever is at the other end.** It can install
  updates, start programs and change the PC's settings. That is right
  inside one PC. Before it goes over a network, to a companion computer or
  a real Mac, it needs pairing, encryption and rights per caller. A new
  transport is therefore not only a transport.
- **Clean room needs two parties.** `clean-room.md` separates who observes
  from who implements. One author in one session is not two. Larger
  replacements need the roles split, with the specification written down
  between them; the handful of small overlays of M8 rest on published
  documentation and probe results.
- **Independence is not a gain by itself.** A replacement is made for
  speed, for a missing feature or to work without a component of Apple's;
  the share of native code is no goal.
- **"Memory protection" and "works with every old program" pull against
  each other.** Classic programs share memory and change the system's own.
  Protection is for native programs; classic ones stay together in one
  place, as they were under Mac OS X's Classic.
- **Portability to Power Macs has a limit**: programs that ask the PC for
  something need a PC at the other end. Control panels for a PC's hardware
  have no use there.

## Open questions

- Whose memory do native replacements work in, once Mac programs and native
  ones are apart?
- Which parts of the system folder must come from Apple's disc for a first
  "more independent" start to the Finder, and is there a Finder without it?
- Is a kernel of EncoreOS's own worth its drivers, or is Linux underneath,
  out of sight, the better answer for good?
- How are specification and implementation kept apart in practice?

## After the release

The backlog is in PROJECT.md, "Post-release backlog". Encore Observatory,
the study of Mac OS's behaviour on a larger scale, is part of it: with the
owner's own disc, by choice only, and never with Apple's code, documents or
memory contents leaving the computer.
