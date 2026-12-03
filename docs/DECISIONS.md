# Decisions

Project decisions are recorded here in reverse chronological order unless a decision explicitly belongs to a named phase.

## 2026-12-03 — A4 corpus conventions

- A4 validation used the official quickjs-ng **v0.18.0** Windows x64 binary (SHA-256 `FF03398D74EA6E6BD3A8E58058F7003225ABCAC229D7D57775B7AAAE812A49C7`), stored only in ignored output. A1 independently pins the source release used by the project.
- The initial corpus contains exactly 60 files grouped by language topic. Fixtures avoid clocks, randomness, locale dependence, network and machine-specific paths; async tests print explicit completion markers.
- Initial corpus files intentionally have no `qn: strict` or minimum-compiled annotations. Those guarantees will be added by opcode/backend tasks when native support exists.
- Differential determinism was checked using raw stdout/stderr bytes and exit codes across two runs; no golden-output files or vendored qjs binary were added.

## 2026-12-03 — Worker runtime and concurrency

- `MAX_WORKERS=4` (the default). Two 60-second probes overlapped from 14:54:29.614Z to 14:54:55.025Z (about 25.4 seconds), proving that subagents execute concurrently in this runtime.
- Workers start in their assigned worktree when given an absolute path; probe working directories were `D:\Projects\qn-wt\probe-1` and `D:\Projects\qn-wt\probe-2`, not the coordinator directory. Briefs will still require an explicit `cd` and absolute path.
- Probe evidence is retained in commits `5c5d61e56ebea4fb4bfa168bb0f8ec91b2179429` and `019f81f0116c0210ae795ba48fef44cb65a44c31`; the temporary worktrees and branches were removed after inspection.
