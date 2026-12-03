# Task board

One file per task lives at `tasks/<id>.md` on `main`. Only the coordinator edits task files. `BOARD.md` is generated from those files after every status change.

Render the header and its delimiter from the same five columns (`ID`, `Status`, `Phase`, `Depends on`, `Title`). The delimiter must be `|---|---|---|---|---|`. Check that every table row has five cells and every task ID appears once; a short delimiter makes GitHub display the table as plain text.

## Task format

```markdown
# <id>: <title>
Status: todo | running | review | merged | deferred | failed
Phase: <letter>    Depends on: <ids>    Branch: task/<id>
Owns (may edit): <files/globs>
Must not edit: <files/globs, default: everything not under Owns except new test files>
Goal: <1–3 sentences>
Acceptance: <exact commands + expected results>
Context: <pointers: docs sections, interpreter case names, related tasks>
Time box: <rough number of fix attempts / scope before deferring parts>
Attempts: <n>   Notes: <coordinator notes, previous failure reasons>
```

## Scheduling and completion

- A task is ready only when all its dependencies are `merged`.
- At most `MAX_WORKERS` tasks run concurrently; critical-path tasks (★) have priority.
- Workers commit their implementation and `reports/<id>.md` on `task/<id>` and never merge into `main`.
- The coordinator follows `docs/PLAN.md` §3.7 for review and merging and §3.8 for failures.
- Heavy tests run at merge time for risky changes and at phase gates, not in ordinary worker acceptance runs.
