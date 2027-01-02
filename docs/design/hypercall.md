# EncoreOS hypercall: Mac OS 9 code calling native code

EncoreOS has two ways for Mac-side code to reach Linux.

| | Encore Bridge | Hypercall |
|---|---|---|
| Path | virtio console, CBOR messages, `encored` (Rust, separate process) | one reserved PowerPC instruction, decoded by macrt's translator into a direct call of native code in macrt |
| Cost of a call | 160 to 220 us (measured 2027-01-02, `guest/bridge/macos9test/bridgebench.c`) | **32 ns** (measured, Mac OS 9.2.2) |
| Data | copied into messages | Mac buffers read and written in place (guest RAM is host memory) |
| Suits | settings, disks, notifications, anything that may block | work called often or on large buffers: Toolbox acceleration, codecs, checksums, copies |
| Failure isolation | a crash takes down encored only | a crash takes down macrt: native modules must be trusted code |

## The instruction

`0x18454E43`, which is primary opcode 6 followed by "ENC". Every 32-bit PowerPC that Mac OS 9 runs on reserves opcode 6, so no Mac program contains this word. ISA 3.1 uses opcode 6 only for 64-bit `lxvp`/`stxvp`.

On anything other than macrt with the hypercall enabled, the word is an illegal instruction. Mac code therefore checks first: the EncoreOS firmware adds `encoreos,hypercall` to the device tree's root, and the code reads that property from the Name Registry (`EncoreHCallAvailable`).

## Calling convention

| Register | In | Out |
|---|---|---|
| r3 | service number | status: 0, or a negative error (-1 no service, -2 bad arguments, -3 fault) |
| r4–r10 | arguments | r4, r5: results |

Guest addresses are Mac OS logical addresses, translated with the guest's own MMU, so they work with virtual memory on. No other register, flag or memory changes.

A call runs to completion before the next guest instruction, and interrupts are taken after it.

## Services

| Number | Name | What it does |
|---|---|---|
| 0 | `encore.version` | r4 version (1), r5 number of services |
| 1 | `encore.crc32` | buffer, length, running CRC → CRC-32 (zlib's) |
| 2 | `encore.memmove` | dst, src, length (overlap allowed) |
| 3 | `encore.memset` | dst, byte, length |
| 4 | `encore.lookup` | C string name → service number |
| 0x100+ | native modules | looked up by name |

Built-in services fault safely. They first touch every page of their buffers with faulting probes, so Mac OS VM pages them in and the instruction restarts before anything is written. Writes go through QEMU's `probe_access`, which keeps translated code coherent if the buffer held PowerPC code.

## Native modules (the dual-component extension)

A native module is the x86-64 half of an EncoreOS extension:

- It is a shared library in `/usr/lib/encoreos/native` (or `ENCOREOS_NATIVE_DIR`), built against `host/native/encore_native.h` (MIT, ABI 1).
- It exports `encore_native_init(abi, reg)` and registers services by name (`vendor.name`).
- Modules load on the first lookup.
- They reach Mac memory only through non-faulting accessors: `read`, `write`, and `each`, which hands over zero-copy host pointers one page at a time. A missing page comes back as an error, so Mac callers hold their buffers in memory first (`HoldMemory`).
- Services run on the vCPU thread while the Mac waits. Long jobs belong on a module thread, with the Mac polling for the result.

The PowerPC half is any Mac program or extension: it calls `EncoreHCallLookup("vendor.name")` once, then `EncoreHCall(svc, ...)` (`guest/hypercall/encore_hcall.h`, MIT).

`host/native/demo.c` is the smallest example. `demo.hostinfo` writes the PC's `uname` into a Mac buffer.

## Proof (2026-12-19)

`guest/hypercall/test/hctest.c` runs in Mac OS 9.2.2 on macrt and checks every answer against the same work done by PowerPC code in Mac OS:

| Check | Native | PowerPC in Mac OS |
|---|---|---|
| One call | 32 ns | – |
| CRC-32 of 8 MB | 1.5 ms (same result) | 94.7 ms (61× slower) |
| Copy 8 MB | 3.9 ms (direct page-to-page copy, macrt 0017; 4.7 ms before) | 11.5–13.3 ms (BlockMoveData) |
| Overlapping memmove, both directions | identical to BlockMoveData | – |
| demo.hostinfo | "Linux … x86_64" in a Mac buffer | – |

## What this opens up

- **Toolbox acceleration (M8):** extensions patch hot calls (BlockMove, CopyBits, region arithmetic, decompression) and hand them to native code. Rule 7 applies: results must be bit-identical (checked by the probes against the original) and the gain must be measured.
- **New Encore APIs** for programs written for EncoreOS: modern codecs, cryptography, compression, host-side large memory, through native modules.
- **Faster Bridge calls:** looked at and not made (2027-01-02): a doorbell hypercall could replace the virtio round trip, but an idle Mac OS makes only about five Bridge calls a second.

## Limits

- **Trust:** native modules run inside macrt, so a crash in one is a macrt crash. Only modules shipped with EncoreOS, or that the user installs on purpose, are loaded. Anything untrusted belongs in encored, behind the Bridge.
- **32-bit addresses:** one call covers at most 1 GiB, within the Mac's 32-bit logical space.
- **Mac Memory Manager rules still apply:** handles can move between calls, so callers lock them.
