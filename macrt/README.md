# macrt/

Milestone M3 onward. The runtime: a fork of QEMU's PowerPC TCG target with
a new `paravirt` machine (RAM, interrupt controller, timebase and virtio
only), booting the user's `Mac OS ROM` after scripted tbxi patches.

Performance work (direct-mapped guest memory, an OS 9-tuned JIT, AltiVec
on SSE/AVX) lands here from P2 on. QEMU is GPL-2.0-only, so no GPL-3 code
may be linked into this directory's binaries.
