# Working on EncoreOS

**Before doing anything else, read `docs/PROJECT.md`.** It holds the
decisions, conventions, current state and the milestone checklist.

While working:

- Re-read the milestone you are working on before starting a task.
- Mark checklist items `[x]` (with the date) in the same commit as the
  work, and add newly discovered tasks immediately.
- Log decisions in the decision log with a reason.
- **Reuse first:** before building anything, look for an existing project
  that already does it and use as much of it as licences allow. Keep the
  "Reuse audit" table in `docs/PROJECT.md` current: for each project we
  use, check that we use the best option, the latest version, and its full
  feature set, adapted properly to EncoreOS.
- Update "Current state" before ending a session.
- Follow `docs/clean-room.md`: no Apple binaries, ROMs, resources or
  disassembly in the repository, ever.
- Use the handle Techniix for authorship. Write detailed commit messages.
- Run `cd tools && python -m pyflakes encoreos tests && python -m pytest -q`
  before every commit that touches `tools/`.
- Long-term direction: `docs/design/long-term-architecture.md`. Keep its
  boundaries when adding something; it adds no release task, and the
  checklist goes first.
