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

## Phase C family handoff

The `tasks/opcode_families.md` row is the ownership boundary, not a promise that every opcode is currently compilable. Do not dispatch C2–C9 until C1 is merged and its guides accepted. Each worker may add its named emitter, private helpers, numbered helper definitions, family JS fixtures and family-specific tests. If a compiled CTest is needed, keep the target and test declaration in `tests/c/families/<family>/tests.cmake`; only an additive include of that file in the test section of root CMake is shared. Do not edit the registry rules or another family's tests.

Keep new helper slots contiguous after the existing prefix. Sibling branches may provisionally use the same next slot; at integration, reassign **only the incoming, never-merged suffix**. No gaps, no renumbering merged helpers, no duplicate opcode or registered emitter symbols. Share lowering code behind distinct registered shims.

Each family's focused `qn_family.<family>` CTest(s) must exercise its real supported JS under `QN_THRESHOLD=0`, `QN_STRICT=1` in mem and `QN_LINT=1`, with interpreter reference output and leak checks. Until DLL/module-wrapper support permits shared strict annotations, use a selected `interp,mem` fixture or directly call a real bytecode child from a compile-only wrapper, as in C1. Keep ordinary all-mode parity tests. Record which paths reach each assigned opcode; a static install row, a successful decode or matching output alone is insufficient. Report precise unsupported cases and core requests rather than weakening a check.
