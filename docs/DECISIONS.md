# Decisions

Project decisions are recorded here in reverse chronological order unless a decision explicitly belongs to a named phase.

## 2026-12-03 — Worker runtime and concurrency

- `MAX_WORKERS=4` (the default). Two 60-second probes overlapped from 14:54:29.614Z to 14:54:55.025Z (about 25.4 seconds), proving that subagents execute concurrently in this runtime.
- Workers start in their assigned worktree when given an absolute path; probe working directories were `D:\Projects\qn-wt\probe-1` and `D:\Projects\qn-wt\probe-2`, not the coordinator directory. Briefs will still require an explicit `cd` and absolute path.
- Probe evidence is retained in commits `5c5d61e56ebea4fb4bfa168bb0f8ec91b2179429` and `019f81f0116c0210ae795ba48fef44cb65a44c31`; the temporary worktrees and branches were removed after inspection.
