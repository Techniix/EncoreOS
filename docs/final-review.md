# Final review and polish (the last milestone)

When the roadmap in `docs/PROJECT.md` is done, EncoreOS goes through one independent review and polish pass before release.

The owner asked for this on 2026-12-18. The idea came from another agent's proposal: three independent reviewers in Freebuff, a consolidated report, then Claude verifies the findings and finishes the work. This document is the plan, so the step can start without more preparation.

**Do not start it before the roadmap is complete.** A review of moving code goes stale within days.

## What gets reviewed

As of 2026-12-19 the repository has about 540 files and 195,000 lines:

| Area | Where | Notes for reviewers |
|---|---|---|
| macrt, the PowerPC runtime | `macrt/patches/` (QEMU 10.2.4 + numbered patches) | Patches only; reviewers apply them with `os/buildroot/prepare-macrt.sh` to read the result |
| Firmware | `guest/firmware/` | Freestanding C, PowerPC |
| Mac-side drivers and programs | `guest/` (classicvirtio patches, Bridge, display, web proxy, hypercall), `os/controlpanel`, `os/installer`, `os/mediacreator` | Retro68; some need Apple's Universal Interfaces to build |
| Host services | `host/encored`, `host/webgate` (Rust), `host/native` | |
| Base system | `os/buildroot`, `iso/` | Full build about 4 hours cold, about 30 minutes from CI cache |
| Tools and tests | `tools/` (Python), `probe/`, `.github/workflows/` | `cd tools && python -m pytest -q` |
| Design | `docs/` | `PROJECT.md` is the source of truth for state and decisions |

## Feasibility of the Freebuff plan

Checked against Freebuff's public repository and README on 2026-12-19. Everything below is from its documentation; none of it was tested.

| Need | What Freebuff says | Verdict |
|---|---|---|
| Parallel, isolated reviewers | Freebuff Desktop runs parallel agents in separate git worktrees | Fits |
| Whole-repository inspection | File-finding agents; 1M-token context on DeepSeek V4.1 Flash | Fits for code and docs |
| Run builds and tests | Agents run commands | Fits on Linux. On Windows, only through WSL2 or a Linux machine: Buildroot, Retro68 and macrt do not build natively on Windows |
| Screenshots and visual review | "Test applications in a real browser" | **Not for EncoreOS.** EncoreOS is not a web page. The visual reviewer works from screenshots our own harness makes (below). Text-only models (the Solar models) cannot do this review, so check that the chosen model accepts images |
| Different models per reviewer | Model picker per chat | Fits |
| Cost | Free, ad-funded | Fits, but see privacy |

**Privacy.** Freebuff's data-use notice says some models collect data for training and ads. The rules for the review:

- Use Freebuff Desktop on a local clone, not Freebuff Cloud.
- For each chat, pick a model whose notice in the picker says it does not train on your data.
- Never put anything from Apple into a Freebuff project: the Mac OS disc, ROM files, installed Macintosh HD images, or screenshots that show Apple's copyrighted text at length. The repository itself has none of these (`docs/clean-room.md`). Keep test images outside the cloned folder.

**One day is realistic for the code, documentation and screenshot review, plus low-risk polish.** It is not realistic for running every compatibility test inside the day. Make the test runs and screenshots beforehand (the prerequisites below), so the reviewers read evidence rather than produce it.

## Prerequisites (make them the day before)

1. **A current image:** the newest green `buildroot.yml` artifact, and install media built from it (`iso/build-proto.sh`).
2. **Test evidence**, in `docs/final-audit/evidence/` (no Apple content):
   - `tools` pytest output, `os/session-tools/test.sh`, `cargo test` in each host crate, and the CI run links.
   - The probe suite on the oracle and on macrt (`encoreos oracle run`); compatibility tables.
   - Benchmarks with their method: Quake III `timedemo` (the method is in `PROJECT.md`), hypercall `hctest`, idle CPU, boot time.
3. **Screenshots** made by the QMP harness, a fixed set taken on the owner's real hardware where possible:
   - first start
   - installer
   - Finder at 1080p and ultrawide
   - each control panel section
   - alerts
   - Linux apps in the Finder
   - a 3D game
   - the startup chooser

   Name each screenshot after what it shows and keep a list in `evidence/screenshots.md`.
4. **A clean clone** on the review machine, with a branch `review/base` at the commit under review.

## The three reviewers

Each reviewer works in its own worktree and branch: `review/a-architecture`, `review/b-function`, `review/c-design`.

Each writes only into its own folder: `docs/final-audit/a/`, `b/` or `c/`. **None reads the other folders before consolidation.** That keeps them independent: duplicates are resolved later, and disagreements stay visible.

| Reviewer | Scope | Evidence it uses |
|---|---|---|
| **A: Architecture, code and security** | macrt patches, firmware, guest drivers, Bridge and hypercall (guest pointers, bounds, native module trust), host services (webgate, encored: input handling, privileges, systemd hardening), build system, unfinished or placeholder code | Source, build logs |
| **B: Function, compatibility and performance** | Every claim in `README.md` and `PROJECT.md` checked against tests and evidence: working, partial, experimental, broken, documented but missing. Benchmarks counted only when they can be reproduced | Evidence folder, test runs it can repeat |
| **C: Design, usability and Mac authenticity** | Platinum fidelity, alerts, control panels, installer and first start, scaling and high-resolution screens, how the Linux side shows through. Only from screenshots and recordings, never from source alone | Screenshots, the design rules in `PROJECT.md` (rules 8–10) |

### Findings format

Each finding gets a block like this:

```
ID:          A-017 (reviewer letter, number)
Category:    security | bug | performance | incomplete | docs | design | ...
Severity:    CRITICAL | HIGH | MEDIUM | LOW | INFO
Status:      confirmed (reproduced) | suspected | recommendation
Where:       file:function or screen
Evidence:    command and output, test, screenshot name
Actual / expected:
Suggested fix, and its size (S/M/L):
```

## Schedule (one working day)

| Time | Work |
|---|---|
| 0:00–1:00 | Set up: worktrees, a quick check that the evidence matches the commit, and each reviewer reads `PROJECT.md` and its scope |
| 1:00–4:00 | The three reviews in parallel |
| 4:00–5:30 | Consolidation in a fourth chat: merge duplicates (keep each reviewer's view where they disagree), drop unsupported findings, rank the rest |
| 5:30–7:30 | Low-risk polish on `review/polish`: typos, comments, error messages, docs, README draft, diagrams as SVG. No changes to macrt, firmware, drivers or the Bridge |
| 7:30–8:00 | Write the handoff |

If time runs short, cut from the end of the polish work, never from the reviews. Say in the report what was not examined.

## Deliverables

All of these go in `docs/final-audit/`:

- `EXECUTIVE_SUMMARY.md`
- `a/`, `b/`, `c/`: each reviewer's findings, untouched after consolidation
- `FINDINGS.md`: the consolidated, de-duplicated list with IDs
- `INCOMPLETE.md`: documented or planned, but not working
- `OPPORTUNITIES.md`: only with a stated practical value
- `README_DRAFT.md` and `graphics/`: SVG diagrams of the real architecture, plus real screenshots
- `CLAUDE_HANDOFF.md`, in these groups:
  - immediate fixes
  - high priority
  - medium
  - polish
  - optional
  - decisions for the owner
  
  Each item has the finding IDs, the files involved and a suggested order.

## Master prompts

These go to Freebuff. The bracketed parts are filled in on the day.

### Shared preamble (all reviewers)

> You are reviewing EncoreOS at commit [SHA] in this worktree. EncoreOS runs the user's own Mac OS 9 on x86-64 PCs: a Linux base system (os/buildroot) runs macrt (QEMU with the patches in macrt/patches), EncoreOS's own firmware (guest/firmware) and Mac-side drivers. Read docs/PROJECT.md first: it lists decisions, rules 1–10 and the state of every feature. The repository must never contain Apple binaries, ROMs, resources or disassembly (docs/clean-room.md); do not add any. Work only inside this worktree and write only into docs/final-audit/[letter]/. Do not read docs/final-audit/ folders of other reviewers. Do not change code outside your folder. Every finding must cite evidence (file and line, command output, test, or screenshot name). Mark anything you did not reproduce as "suspected". If you run out of time, list what you did not examine.

### Reviewer A

> Scope: architecture, code quality and security. Read the actual code, not the docs. Priorities in order:
> 1. Guest-to-host boundaries: target/ppc/encore_hcall.c in macrt (apply the patches with os/buildroot/prepare-macrt.sh), host/encored, host/webgate, guest/bridge. Check address and length checks, integer overflow, what a hostile Mac program could make the host do, and native module trust.
> 2. macrt patches: correctness, thread safety under MTTCG, leaks.
> 3. Firmware and guest drivers: bounds and error paths.
> 4. The session script and systemd units: privileges, failure handling.
> 5. Build system and CI: reproducibility, pinned versions.
> 6. Dead, placeholder or unreachable code.
> 
> Run what you can: `cd tools && python -m pytest -q`, `sh os/session-tools/test.sh`, `cargo test` in host/encored and host/webgate.

### Reviewer B

> Scope: does EncoreOS do what it says? Build a table of every feature claimed in README.md and docs/PROJECT.md (items marked [x]) and give each one a status from the evidence in docs/final-audit/evidence/: working, partial, experimental, broken, or documented but missing. Repeat the tests you can run. Treat a benchmark as valid only if its method is written down and the result can be repeated. Then list the most valuable performance improvements: translation, graphics presentation, host/guest calls, I/O. Give measurements, not opinions.

### Reviewer C

> Scope: does EncoreOS look and behave like Mac OS 9, and is it easy to use? Work only from the screenshots and recordings in docs/final-audit/evidence/ (list in screenshots.md) and the design rules in docs/PROJECT.md (rules 8–10: everything looks like Mac OS 9, Linux apps behave like Mac apps, everything is configured inside EncoreOS). For each screen, note anything that breaks the Platinum look, anything that reveals Linux or an emulator, unclear wording, alignment and spacing, and first-time user confusion. Cite the screenshot and the region for each finding. Do not infer visual problems from source code.

### Consolidation

> Read docs/final-audit/a, b and c. Merge findings that describe the same problem, keeping each reviewer's ID and any disagreement. Drop findings without evidence, or move them to "suspected". Rank by severity, then by user impact. Write FINDINGS.md, INCOMPLETE.md, OPPORTUNITIES.md, EXECUTIVE_SUMMARY.md and CLAUDE_HANDOFF.md as described in docs/final-review.md.

### Polish

> On branch review/polish, fix only low-risk items from FINDINGS.md: documentation, comments, error-message wording, README draft, SVG diagrams of the architecture as it really is (macrt, firmware, the Bridge, the hypercall, host services). Do not touch macrt/, guest/firmware, guest drivers, host services' logic or CI. Make one commit per finding ID.

## What Claude does afterwards

Claude does these steps in order:

1. Verifies every CRITICAL and HIGH finding against the code, and samples the rest.
2. Marks false positives, and lists what the reviewers missed.
3. Merges `review/polish` after its own review.
4. Writes the remediation plan into `PROJECT.md`.
5. Fixes the findings, testing each fix (rule 7 for speed changes).
6. Finishes the README from the draft, describing only what was tested.
7. Runs a final clean build and the full regression set: probes, session tests, CI, and an image boot on real hardware.
