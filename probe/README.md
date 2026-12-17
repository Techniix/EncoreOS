# probe/

Milestone M2. The differential API probe:

- a Retro68-built PEF application that reads a test plan from a 9P-shared
  folder, calls Toolbox functions with controlled inputs, and writes
  JSON-lines results (return values, OSErr, out-parameters, low-memory
  and handle hashes, GWorld pixels);
- a host harness that boots Mac OS 9.2.2 (installed from the user's disc)
  in QEMU `mac99` from a saved snapshot, runs the plan, and diffs the
  results against the Ninefold runtime.

Test plans are generated from YAML specs, one per function, prioritised by
the Finder import audit (`ninefold audit`).
