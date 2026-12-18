# Clean-room rules

EncoreOS runs Apple's own code from the user's disc, the same way
SheepShaver and Apple's Classic environment did. Any code the project
writes to *replace* Apple behaviour (native Toolbox overlays, shims, the
probe's specs) must be independent of Apple's implementation. These rules
apply to every contributor, human or tool.

## Never

- Commit Apple binaries, ROM images, resources, fonts, sounds or icons, or
  anything extracted from them, to the repository, CI artifacts, issues or
  releases.
- Use leaked Mac OS source code (the "SuperMario" tree and similar) for
  anything, including as a reference.
- Paste disassembly, decompiler output or byte sequences from Apple code
  into source files, specs, commit messages or tickets.
- Ship or upload translated Apple code. Any future ahead-of-time or
  cached translation of the user's Mac OS code (see
  `docs/design/translation-roadmap.md`) is derived from their disc and
  stays on their machine, like the ROM.

## Allowed

- Published Apple documentation (Inside Macintosh, Technical Notes,
  Mac OS Runtime Architectures, Universal Interfaces headers).
- Clean-room interface definitions such as Multiversal.
- Apple's Universal Interfaces *as a build input in CI*, downloaded at build
  time from a URL the project owner keeps in a repository secret (the
  9P and block drivers). They are never committed or uploaded as
  artifacts; only our compiled drivers are.
- **Names and counts** from the audit: which libraries and symbols a
  binary imports, how often a trap appears. `encoreos audit` records no
  code bytes or offsets for this reason.
- **Black-box behaviour** observed by the probe suite: inputs, return
  values, error codes, struct contents and pixels, from running Apple's
  code on the user's own disc in a VM. Probe results may be committed as
  baselines (`probe/baselines/`): they are facts about behaviour, not code.

## Two roles

When a native replacement for a Toolbox function is written:

1. A *spec author* may look at traces, the audit and probe results, and
   writes a prose specification plus probe cases.
2. An *implementer* works only from that specification and the probe
   results, never from traces of Apple's code or from disassembly.

The probe suite is the acceptance test: a native overlay is switched on
only when it matches Apple's behaviour on every probe case.
