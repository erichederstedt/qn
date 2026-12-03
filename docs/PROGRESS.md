# Progress

## Current state

Project startup is in progress. No implementation phase has started yet.

## Startup log

- Created the repository skeleton, task-board format and initial Phase A task definitions (A1–A5).
- Launched two isolated 60-second worker probes to establish concurrency and working-directory behavior before scheduling Phase A.
- Defined Phase B tasks B1–B3 with dependencies and isolated ownership; they remain blocked until their Phase A/B prerequisites merge.
- Defined critical-path task C1; it remains blocked on B2.
- Runtime probes passed: workers overlapped for about 25.4 seconds and used distinct assigned working directories. Kept `MAX_WORKERS=4`; details are in `DECISIONS.md`.
- Started A1 (toolchain + quickjs-ng), A2 (TinyCC) and A4 (JS corpus) in isolated worktrees.

## Phase A

- **A4 merged.** Added 60 deterministic programs across 11 topic directories. Coordinator reran the two-pass validation: 60/60 exited 0, with identical raw stdout, stderr and exit codes in both runs; all four async completion checks passed. Report: `reports/A4.md`.
- Corpus coverage: arithmetic 4; strings 4; objects/arrays 5; functions/closures 6; classes 5; destructuring/spread 4; control flow 5; exceptions 5; generators/async 7; eval/dynamic 4; modern syntax 11.
- **A1 merged.** Pinned unmodified quickjs-ng v0.18.0 at `d7215b0ad3fc2c562e8317fd9bca058fd4863804`; established the clang-cl/lld-link Debug build and leak-enabled CTest integration. Coordinator configure/build and CTest runs passed on the rebased branch and on `main` (4/4: API, regexp, upstream JS suite, CLI leak check). Upstream suite result: 0/122 errors, 9 excluded. Report: `reports/A1.md`.
- **A5 started** after its A1 dependency merged. A2 remains running; A3 remains blocked on A2.
