# Working on EncoreOS

**Before doing anything else, read `docs/PROJECT.md`.** It holds the
decisions, conventions, current state and the milestone checklist.

While working:

- Re-read the milestone you are working on before starting a task.
- Mark checklist items `[x]` (with the date) in the same commit as the
  work, and add newly discovered tasks immediately.
- Log decisions in the decision log with a reason.
- Update "Current state" before ending a session.
- Follow `docs/clean-room.md`: no Apple binaries, ROMs, resources or
  disassembly in the repository, ever.
- Use the handle Techniix for authorship. Write detailed commit messages.
- Run `cd tools && python -m pyflakes encoreos tests && python -m pytest -q`
  before every commit that touches `tools/`.
