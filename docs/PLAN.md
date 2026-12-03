# qn: a native backend for QuickJS, built by a coordinator and parallel workers

## Goal

Build, from scratch, a backend for **quickjs-ng** that translates each function's QuickJS bytecode into C and compiles it with **libtcc**. The result is a **Windows x64** engine where JS functions:
- are compiled into **DLLs with PDBs**;
- are loaded at runtime with `LoadLibrary`;
- can be debugged **as JavaScript** (breakpoints, stepping by JS line, JS variable names) in Visual Studio, RemedyBG and RAD Debugger.

QuickJS keeps doing everything else: parsing, scope analysis, `eval`, built-ins, GC. Any function the backend can't compile runs in the interpreter, and compiled and interpreted functions call each other freely.

Working name: **qn**. Use the prefix `qn_` / `QN_` everywhere.

Prior art, for reference only (check licenses before copying anything):
- QuickJIT (bnoordhuis/quickjit): bytecode → C → tcc, in-memory, Linux.
- ChowJS: QuickJS frontend + custom backend; closed source.

---

## 1. Agents and roles

Three agent definitions live in `.opencode/agents/`.

### `qn-coordinator` (primary)

Owns the project:
- this plan, the task board (`tasks/`), `docs/DECISIONS.md` and `docs/PROGRESS.md`;
- merging into `main`;
- phase gates.

How it works:
- It **does not implement features itself.** It plans, writes worker briefs, spawns workers, reviews reports, merges, and runs gates. Its own edits are limited to:
  - docs and task files;
  - merge-conflict resolution;
  - small glue fixes (under ~50 lines) needed to get `main` green after a merge.
- **It keeps its own context small.** It reads reports and diffs (`git diff --stat`, targeted hunks), not whole files. Details live in the repo, not in its memory.
- **It runs at most `MAX_WORKERS` workers at once** (default **4**). Lower this if the machine struggles with parallel builds and tests; record changes in `DECISIONS.md`.

### `qn-worker` (subagent)

- Does **exactly one task** from the board, in its **own git worktree and branch**, with its own build and output directories.
- Never spawns subagents.
- Never touches `main` or other worktrees.
- Ends with a report (format in §3.6).

### `qn-verifier` (subagent, may not edit files)

Independent reviewer with fresh context. It's used:
- at every phase gate;
- for any merge the coordinator considers risky (it touches engine patches, frame teardown, exception unwinding, or the helper ABI).

It:
- runs the checks on the branch or `main`;
- reviews diffs against `docs/ARCHITECTURE.md`. In particular, it compares refcount/ownership behaviour of each changed opcode with the interpreter's `case` body in `JS_CallInternal`;
- reports findings by severity. It never fixes anything; the coordinator turns findings into tasks.

---

## 2. Coordinator startup checklist

Do these before Phase A:

1. **Probe the agent runtime.** Spawn two trivial `qn-worker` tasks at the same time. Each one records its start time, end time and `pwd` into a file and sleeps 60 s.
   - If they didn't overlap, OpenCode isn't running subagents in parallel here. Set `MAX_WORKERS=1` and continue: the structure still helps, because each worker gets a fresh context.
   - If both report the same `pwd` as the coordinator, workers must `cd` into their worktree themselves. The brief always gives the absolute worktree path.
   - Record the findings in `DECISIONS.md`.
2. Create the repo skeleton (§5), `tasks/README.md` (the board format, §3.3), and empty `docs/DECISIONS.md` and `docs/PROGRESS.md`. Commit to `main`.
3. Create the Phase A tasks and start them.

---

## 3. Parallel-work mechanics

### 3.1 Worktrees, branches, directories

For each task, the coordinator creates:
```
git worktree add ../qn-wt/<task-id> -b task/<task-id> main
```
- The worker builds in `<worktree>/build`.
- The worker uses `QN_DIR=<worktree>/out/qn` and `TEMP`/`TMP` inside `<worktree>/out/tmp`.
- Nothing is shared between worktrees except read-only third-party sources, if that saves time. Vendored sources live in the repo, so each worktree already has them.

After merging, or after abandoning a task: `git worktree remove` and delete the branch.

### 3.2 Conflict-free layout (rules all workers follow)

Parallel work only stays cheap if two tasks rarely edit the same file. So:

- **Opcode families get their own files:**
  - `src/qn/ops/<family>.inc`: runtime helpers;
  - `src/qn/emit/<family>.c`: emitter cases;
  - `src/qn/helpers/<family>.def`: helper-table entries;
  - `tests/js/<family>/`: tests.
- **Registries are collected automatically, never edited by hand:**
  - CMake globs `src/qn/emit/*.c`, `src/qn/helpers/*.def` and `src/qn/ops/*.inc`;
  - a generator script produces `qn_helpers_all.def`, `qn_ops_all.inc` and the opcode→emitter dispatch table into the build dir;
  - each emitter file registers its opcodes with a macro the generator scans for.
- **Ownership:** every opcode belongs to exactly one family. The coordinator keeps the assignment in `tasks/opcode_families.md`, generated from quickjs-ng's `quickjs-opcode.h` and the fallback histogram.
- **Shared core files** (`qn_emit_core.c`, `qn_decode.c`, `qn_driver.c`, `qn_glue.inc`, engine patches, `ARCHITECTURE.md`) may only be changed by a task whose brief explicitly lists them under **Owns**.
  - Opcode-family workers that need a core change **don't make it**. They put a "core change request" in their report, and work around it or defer the opcode.
  - The coordinator batches such requests into a dedicated core task.
- **Helper ABI:** appending entries to the helper table is fine. Changing or removing existing entries is a core task only, and must bump `abi_version`.

### 3.3 Task board

The task board is one file per task, `tasks/<id>.md`, on `main` only. Only the coordinator edits it. Template:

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

`tasks/BOARD.md` is a generated one-line-per-task summary. The coordinator regenerates it after every change.

### 3.4 Scheduling

- A task is **ready** when every task it depends on is `merged`.
- Start ready tasks until `MAX_WORKERS` are running. Prefer tasks on the critical path, which is marked ★ in §8.
- **Heavy tests** (the full test262 run, the 1000-DLL stress test) are not run by workers. Workers run the **quick** check (§6) plus their own focused tests. Full runs happen at merge time for risky merges, and at gates.

### 3.5 Worker brief

The prompt the coordinator passes when spawning a worker:

```
You are qn-worker. Task: tasks/<id>.md (read it first; it is authoritative).
Worktree: <absolute path> (cd there; work only there). Branch: task/<id>.
Read: docs/ARCHITECTURE.md (if it exists), docs/ADDING_AN_OPCODE.md (opcode tasks),
      docs/NOTES.md sections: <list>.
Build: <exact commands>.  Quick check: python scripts/check.py --quick
Owns: <...>   Must not edit: <...>
Acceptance: <...>
Commit your work on your branch (small commits fine). Do not merge, rebase onto
main, or touch other worktrees. Do not ask questions; decide, and record decisions
in your report. If something resists ~5 distinct fix attempts, defer that part
(leave it falling back to the interpreter), and report it.
Finish with the report format in docs/PLAN.md §3.6.
```

### 3.6 Worker report (the worker's final message, also committed as `reports/<id>.md` on its branch)

```markdown
# Report <id>
Result: done | partial | failed
Summary: <3–6 lines>
Acceptance results: <each command → pass/fail, with key numbers>
Decisions: <decision — reason>  (coordinator copies into DECISIONS.md)
Deferred: <item — reason — suggested follow-up>
Core change requests: <file — change — why>
New/changed tests: <list>
Risks for reviewer: <anything touching ownership, unwinding, ABI, frame layout>
```

### 3.7 Merge protocol (coordinator)

1. Read the report. If the result is `failed`, go to §3.8.
2. In the worker's worktree: `git rebase main`. If there are conflicts, resolve them if they're trivial; otherwise spawn a short follow-up worker task to rebase.
3. Run `python scripts/check.py --quick` in the worktree. For risky merges (§1), also spawn `qn-verifier` on the branch and run the full check.
4. `git checkout main && git merge --no-ff task/<id>`, then `python scripts/check.py --quick` on `main`.
5. If `main` is red, either:
   - fix it yourself if it's a glue fix under ~50 lines, or
   - `git revert -m 1` the merge, set the task back to `todo` with notes, and continue with other work.

   **`main` must stay green.**
6. Update the task file, `BOARD.md`, `DECISIONS.md` and `PROGRESS.md`. Remove the worktree.

### 3.8 Failures and retries

- **`partial`:** merge what works (deferred items stay interpreted), and create follow-up tasks for the deferred items if they're worth doing in this phase.
- **`failed`:** retry once with a revised brief that includes the failure notes, and split the task smaller if possible.
  - After 2 failed attempts, mark it `deferred`, record it in `PROGRESS.md` under "Deferred", and move on.
  - **Exception:** a ★ task can't simply be deferred. Redesign the approach (record why in `DECISIONS.md`) and try again with a different split.
- **Don't block on one task while others are ready.**

---

## 4. Autonomy rules (all agents)

- **Never ask the human questions.** Decide, record the decision (worker → report; coordinator → `DECISIONS.md`), continue.
- The coordinator may stop and ask the human **only** if:
  1. a required tool can't be installed without admin rights or a licence the machine doesn't have;
  2. continuing would mean destructive actions outside the repo and its worktrees;
  3. a problem blocks **every** remaining task.
- **Correctness first, speed second.** No optimization until Phase I.
- **Never make tests pass by deleting or weakening them.** An "expected fail" needs a linked `PROGRESS.md` entry.
- **One command checks everything:** `python scripts/check.py` (full) and `python scripts/check.py --quick`. Both exit non-zero on any failure, and both must keep working at all times.

---

## 5. Fixed decisions (don't revisit without strong evidence; record any change)

| Topic | Decision |
|---|---|
| Platform | Windows x64 only. Keep code portable where it's free; don't spend time on Linux. |
| JS engine | **quickjs-ng**, latest release tag at project start, pinned. No upgrades during the project. |
| Backend compiler | **libtcc** from TinyCC `mob` (https://repo.or.cz/tinycc.git), vendored, built as a static lib. Commit recorded. |
| Engine toolchain | **clang-cl + lld-link**, CMake + Ninja, `/Zi` + `/DEBUG`. Python 3 for scripts. |
| Engine patching | Minimal. Every patch also lives in `patches/quickjs-ng/*.patch`. |
| Access to internals | qn `.inc` files are `#include`d **at the end of `quickjs.c`**, giving them access to `static` internals without editing their definitions. |
| Frame model | Native code **reuses QuickJS's `JSStackFrame`** (`arg_buf`/`var_buf`/`var_ref_list`) set up by `JS_CallInternal`, so closures, backtraces, `Error.stack`, generators and GC stay compatible. |
| Calling helpers | Generated C calls runtime helpers **only through a function-pointer table** `const QnHelpers *H`, in both memory and DLL modes. |
| Generated C | Self-contained, with **no** system headers: one generated prelude declaring `JSValue`, the frame structs it touches, and `QnHelpers`. |
| DLL lifetime | Unique names; **never unload**; no reuse across process runs (generated code may embed process-specific pointers). |

### Repository layout

```
third_party/quickjs-ng/   third_party/tinycc/
patches/quickjs-ng/       patches/tinycc/
src/qn/
  qn_decode.c  qn_emit_core.c  qn_driver.c  qn_policy.c  qn_glue.inc
  emit/<family>.c    ops/<family>.inc    helpers/<family>.def
include/qn.h
tools/qn-run/          qjs-like runner
tools/gen/             registry/prelude generators
tests/js/<family>/     differential tests     tests/c/   C unit tests
tests/pdb_smoke/       tests/test262_baseline.txt   tests/test262_sample.txt
scripts/check.py  scripts/run_js_tests.py
tasks/  reports/ (on branches)
docs/PLAN.md DECISIONS.md PROGRESS.md NOTES.md ARCHITECTURE.md ADDING_AN_OPCODE.md DEBUGGING.md
.opencode/agents/
```

### Runtime switches (environment variables, also `qn-run` flags)

- `QN_MODE=interp|mem|dll`
- `QN_THRESHOLD=N`: `0` means compile on the first call.
- `QN_STRICT=1`: any fallback is an error (prints the function and opcode).
- `QN_STATS=1`: compiled vs. fallen back, a histogram of fallback reasons, compile time.
- `QN_DEBUG_LEVEL=none|c|js`
- `QN_KEEP_C=1`
- `QN_DIR=path`: default `%TEMP%\qn\<pid>\`.
- `QN_LINT=1`: also run each generated `.c` through `clang-cl /W4 -fsyntax-only`.
- `QN_DUMP=1`: bytecode disassembly and analysis dump.

---

## 6. Test strategy

1. **Differential JS tests.** `run_js_tests.py` runs `tests/js/**/*.js` under `interp`, `mem` and (once it exists) `dll`, with `QN_THRESHOLD=0`, and compares stdout, stderr and exit code.
   - Header comments set expectations: `// qn: strict` means no fallbacks allowed; `// qn: min-compiled=N` sets a minimum number of compiled functions.
2. **Leak checking.** quickjs-ng debug build with leak detection: `JS_FreeRuntime` must report no leaked objects or atoms, in any mode.
3. **quickjs-ng's own tests** in all modes with `QN_THRESHOLD=0`.
4. **test262 no-regression.**
   - Record the interpreter's pass list once (`test262_baseline.txt`).
   - In compiled modes, every baseline pass must still pass.
   - The quick check runs a fixed ~300-test sample. The full check runs a ~2000-test sample in `dll` mode and the whole suite in `mem` mode.
5. **Opcode coverage table** from `QN_STATS` across the corpus. It's printed by `check.py`.
6. **C unit tests** (`tests/c/`) via CMake/ctest.

The two check levels:
- `check.py --quick`: build, C unit tests, the differential suite in all available modes, quickjs-ng tests in `mem`, and the 300-test sample. **Target: under ~10 minutes.**
- `check.py`: everything above plus the full test262 run, the stress tests and `QN_LINT=1`.

---

## 7. Phase gates

When every task in a phase is `merged` or `deferred`, the coordinator:
1. runs the full `check.py` on `main`;
2. spawns `qn-verifier` for a review of everything merged in the phase;
3. creates fix tasks for any high-severity findings and runs them before closing the gate;
4. updates `PROGRESS.md` (phase summary, deferred list, coverage table, test262 compiled-share);
5. tags `phase-<X>-done`.

---

## 8. Phases and tasks

★ marks the critical path. Within a phase, tasks with no dependency between them run in parallel. The coordinator may split tasks further, but should not merge them.

### Phase A: Foundations (parallel: A1, A2, A4; then A3, A5)

- **A1 ★ Toolchain + quickjs-ng.**
  - Check for, and non-interactively install, clang-cl, lld-link, llvm-pdbutil, cmake, ninja, python and git. Record versions in `NOTES.md`.
  - Vendor quickjs-ng at the latest release tag and build `qjs` and its tests with clang-cl via CMake, with debug leak checking on.
  - Run its own tests.
  - Owns: `third_party/quickjs-ng/`, root `CMakeLists.txt`, `NOTES.md` §Toolchain.
- **A2 ★ TinyCC.**
  - Vendor `mob`; build libtcc static (PE x86_64) and tcc's Windows runtime pieces.
  - Document what libtcc needs at runtime for `TCC_OUTPUT_DLL`. Prefer generated DLLs that import **nothing**, with a minimal entry point; provide `memcpy`/`memset` if tcc emits implicit calls to them.
  - Add `tests/c/tcc_mem_test.c`: compile a C string in memory, call it, check the result.
  - Owns: `third_party/tinycc/`, `patches/tinycc/`, `cmake/tinycc.cmake`, `NOTES.md` §TinyCC.
- **A3 ★ PDB risk check** (depends on A2).
  - In `tests/pdb_smoke/`, hand-write a C file with:
    - several locals of different types;
    - a struct with named fields and a pointer-to-struct local;
    - a 16-byte struct passed and returned by value;
    - a function under `#line 10 "fake_source.js"`;
    - a host callback through a function pointer.
  - Compile it to a DLL with libtcc and `-g.pdb`. Write a DbgHelp test (clang-cl) that `LoadLibrary`s it and checks:
    1. the PDB is found and matched (`SymType == SymPdb`);
    2. `SymGetLineFromAddr64` gives the correct file and line, including `fake_source.js`;
    3. locals enumerate by name;
    4. struct field names are visible through `SymGetTypeInfo`;
    5. `RtlLookupFunctionEntry` is non-NULL inside tcc functions;
    6. a host callback's stack walk reaches `main` through the DLL frame;
    7. `RaiseException` in a callback is caught by `__try/__except` in the host, across the DLL frame;
    8. 16-byte by-value structs match between tcc and clang-cl.
  - Save `llvm-pdbutil dump -all` output. Put the results table in `NOTES.md` §PDB.
  - **If checks 5–8 fail**, time-box a fix in tcc (`patches/tinycc/`). If that fails, the coordinator records a design workaround: e.g. no by-value structs in the helper ABI.
  - **If checks 3–4 fail**, continue: line-level stepping is still worth having.
  - **If checks 1–2 fail**, time-box a tcc fix, then continue with the non-PDB work.
  - Every check that passes goes into `check.py`.
- **A4 Initial JS test corpus** (no dependencies: only needs an existing `qjs` binary or a download).
  - About 60 deterministic programs under `tests/js/<topic>/`, covering:
    - arithmetic (int overflow → float), strings, objects/arrays;
    - closures (including captured loop vars), recursion, `arguments`, getters/setters, classes, private fields, `super`;
    - destructuring, spread/rest, for-of/for-in, labeled break/continue, switch;
    - try/catch/finally with control flow inside `finally`, throws through frames, `err.stack` printing;
    - generators, async/await, async generators;
    - direct/indirect `eval`, `new Function`, `with`;
    - optional chaining, templates, tagged templates, regexp literals.
- **A5 test262 + check scripts** (depends on A1).
  - Fetch test262 at the commit quickjs-ng expects, wire up its runner, and record `test262_baseline.txt`.
  - Choose the 300- and 2000-test samples, stratified by directory.
  - Write the first `scripts/check.py` (`--quick` and full) and `run_js_tests.py`. Only the `interp` mode exists so far, but the multi-mode comparison should be written now.

### Phase B: Engine hook and analysis (B1 first; then B2 ∥ B3)

- **B1 ★ Engine hook + glue skeleton** (depends A1, A5).
  - Patch quickjs-ng:
    - add `void *qn_native; uint32_t qn_state;` to `JSFunctionBytecode`;
    - in `JS_CallInternal`, after frame setup, consult the policy and call the native entry, then run the **same** teardown path the interpreter uses on normal return and on exception. Use one shared path, not a copy;
    - generator resumes always use the interpreter, until Phase G;
    - `#include` `qn_glue.inc` and the generated `qn_ops_all.inc` at the end of `quickjs.c`.
  - Write `tools/gen/` (registry generator) and the CMake globbing from §3.2, with one dummy family to prove the mechanism.
  - Fix the native entry signature and record it in `DECISIONS.md`. Default:
    ```c
    typedef JSValue QnEntry(JSContext*, JSStackFrame*, JSValueConst this_obj,
                            JSValueConst new_target, int argc, JSValueConst *argv, int flags);
    ```
    If A3 check 8 failed, return through an out pointer instead.
  - Add `tests/c/hook_test.c`: a hand-written native entry is called with the right this/args, can read and modify `var_buf`, an interpreter-created closure in the same function sees the change, and nothing leaks.
  - Implement `QN_MODE`, `QN_THRESHOLD` and `QN_STATS` plumbing.
  - Owns: the engine patches, `qn_glue.inc`, `qn_policy.c`, `tools/gen/`, CMake.
- **B2 ★ Decoder + analysis** (depends B1).
  - In `qn_decode.c`, decode using quickjs-ng's opcode tables. Build:
    - basic blocks and the CFG;
    - static stack depth per pc (consistent at merges; max == `b->stack_size`);
    - catch regions (marker slot and handler per pc);
    - `gosub`/`ret` sites.
  - Implement `QN_DUMP`. Add a `qn-run --decode-only` sweep over the corpus, quickjs-ng's tests and the 2000-test sample, and add it to `check.py`.
  - Owns: `qn_decode.c` and its header.
- **B3 Differential runner with modes** (depends B1). Turn on the `mem` mode comparison (everything falls back for now), header-comment expectations, the opcode coverage report, and leak-check failure detection.

### Phase C: Code generator core, then opcode fan-out

- **C1 ★ Emitter framework + memory driver + first opcodes** (depends B2). A single worker does this, because everything else builds on it.
  - `qn_emit_core.c`:
    - one C function per bytecode function, with a label per basic block;
    - operand stack slots become C locals `stk0…`, assigned statically from the stack-depth analysis;
    - `sf->cur_pc` is set before any helper that can throw, allocate or call user code;
    - `goto qn_exception` frees the live slots (known statically) and returns `JS_EXCEPTION`. Phase E replaces this with real unwinding;
    - the prelude generator;
    - `QnHelpers` from the collected `.def` files, with `abi_version` first.
  - `qn_driver.c` memory mode:
    - compile, relocate, call the exported `qn_set_helpers`, then cache the entry;
    - compile errors mark the function ineligible and log the reason. **They never crash.**
  - First opcodes, enough for `function f(a,b){return a+b}` and a simple loop: push constants, get/put locals and args, `add`/`sub`/`lt`, `if_false`/`goto`, `return`, and `call`.
  - Copy each opcode's semantics, with **identical refcount ownership**, from the interpreter's `case` body into a helper. Simple stack ops may be inline C.
  - **Also write `docs/ARCHITECTURE.md` and `docs/ADDING_AN_OPCODE.md`.** The second is a step-by-step guide covering:
    - finding the interpreter `case`;
    - writing the helper in `ops/<family>.inc`;
    - adding the helper entry in `helpers/<family>.def`;
    - adding the emitter case in `emit/<family>.c` with the registration macro;
    - the ownership checklist;
    - writing tests in `tests/js/<family>/` with `// qn: strict`;
    - the commands to run.

    The coordinator reviews both docs, and should spawn the verifier on them, before starting C2.
  - Owns: the core emitter/driver files, the first families, and the docs.
- **C2…Cn Opcode families, core subset** (all depend on C1, parallel with each other). Before starting them, the coordinator generates `tasks/opcode_families.md`. Suggested families:
  - `consts` (constants and literals);
  - `locals` (locals/args incl. TDZ checks);
  - `arith` (arithmetic/bitwise/compare/`typeof`/`not`, with the interpreter's int32 fast paths inlined for parity);
  - `control` (branches, `return` variants);
  - `calls` (`call`/`call_method`/`call_constructor`/`apply`/`array_from`);
  - `props` (`get_field`/`put_field`/`get_array_el`/`put_array_el`/`get_length`/`object`/`define_field`);
  - `closures` (`fclosure`, var refs and their check variants, `close_loc`);
  - `globals`.

  Each task's acceptance:
  - its tests pass in `interp` vs `mem` under `QN_STRICT=1` where marked;
  - no leaks;
  - `QN_LINT=1` is clean for its tests;
  - every opcode it owns is covered;
  - the quick check is green.

### Phase D: DLLs, PDBs and JS-level debugging (runs in parallel with C2…Cn once C1 is merged)

- **D1 ★ DLL driver** (depends C1).
  - `QN_MODE=dll`: compile to `QN_DIR\m_<counter>_<hash8>.dll` (`TCC_OUTPUT_DLL`), `LoadLibrary`, `qn_set_helpers`, `GetProcAddress`.
  - Never unload; best-effort cleanup of stale `QN_DIR`s from dead PIDs.
  - One DLL per function at first. Measure and record times.
  - Enable the `dll` mode in the runner.
  - Owns: the `qn_driver.c` DLL path.
- **D2 ★ PDB + JS line mapping + named locals** (depends D1). Owns: the debug-info parts of `qn_emit_core.c`; coordinate with no other emitter-core task in flight.
  - `-g.pdb` when `QN_DEBUG_LEVEL` is `c` or `js`. `QN_KEEP_C` writes the `.c` file.
  - `js` level: `#line <line> "<abs .js path>"` from `pc2line` at each new line. Source without a file (`eval`, `new Function`, strings) is written to `QN_DIR\src\<hash>.js`.
  - Named-locals structs from `vardefs`/argument names (sanitized, disambiguated), cast over `arg_buf`/`var_buf`, with the generated code using `L->name`/`A->name`.
  - `c` level: no `#line`.
- **D3 ABI, reentrancy and stress tests** (depends D1).
  - `tests/c/abi_test.c`: `JSValue` round trips of every tag through the real helper ABI.
  - `tests/c/reentrancy_test.c`: interp → native → helper → interp → native, 50 deep, with an exception propagating out and no leaks.
  - `tests/c/stress_dll_test.c`: 1000 single-function DLLs in one process. Run in the full check only.
- **D4 DbgHelp tests on real qn DLLs** (depends D2). Using whichever A3 checks passed:
  - lines map to the right `.js` path, for a multi-line function and for an `eval`'d function whose source file must exist;
  - locals and JS names are visible as struct fields;
  - unwind info is present;
  - stack walks reach `main`.

  Also check that `QN_DEBUG_LEVEL=none` in `dll` mode writes no PDB and behaves identically.

### Phase E: Exceptions (E1 first; then E2 ∥ E3 ∥ E4)

- **E1 ★ Static unwinding** (depends C phase core families merged). For each (catch region, depth) pair, generate a landing pad that:
  - frees the live slots above the marker;
  - fetches the pending exception;
  - stores it in the handler's slot;
  - jumps to the handler. With no enclosing region, free everything and return `JS_EXCEPTION`.

  Also covers `catch`, `nip_catch`, marker drops, `throw` and `throw_error`. Owns: the exception parts of `qn_emit_core.c` and the `exceptions` family.
- **E2 finally** (depends E1): `gosub` stores a small return index; `ret` becomes a `switch` over the known indexes. Tests: `return`/`break`/`continue` inside `finally` and `catch`, and nesting.
- **E3 Iterator close on abrupt exit** (depends E1): for-of with break/throw/return, and destructuring, all calling `return()` on the iterator.
- **E4 Stack-trace parity + cross-frame tests** (depends E1): `err.stack` text identical across modes from many throw sites; throws crossing interpreted ↔ native frames in both directions; throws from getters, `eval` and built-ins.

### Phase F: Remaining opcodes (fan-out)

- **F0 (coordinator):** run the 2000-test sample with `QN_STATS`, generate the fallback histogram, and refresh `tasks/opcode_families.md`. Create one task per remaining family, highest frequency first. Expected families:
  - `scope_eval` (`with_*`, the scope lookups emitted for direct `eval`);
  - `classes` (classes, `super`, private fields/brands, `home_object`, `define_method`, accessors, computed keys);
  - `iter` (for-in/for-of ops, spread/rest, destructuring helpers);
  - `misc` (templates, tagged templates, regexp literals, `import.meta`, dynamic `import()`, `special_object`, `new.target`, optional chaining, `in`/`instanceof`/`delete`, `typeof` variants);
  - `short` (short/variant opcodes, handled through the tables where possible).
- **Fx Interrupt checks** (core, small): at backward branches, emit the interpreter's interrupt-counter check.
- **Phase F gate:** `QN_STRICT=1` passes for every non-generator, non-async test. The coverage table lists every non-generator opcode as covered, or as unreachable with a reason. The full test262 run shows no regressions. Record the compiled share of functions across test262.

### Phase G: Generators and async (G1 first; then G2 ∥ G3; then G4)

- **G1 ★ Suspend/resume design + framework.**
  - Write how quickjs-ng suspends and resumes (saved frame, `cur_pc`/`cur_sp`, `JS_CALL_FLAG_GENERATOR`) into `NOTES.md`.
  - Implement native resume via an entry `switch` on the saved resume point.
  - At each suspend point, spill the live slots into the frame's stack buffer exactly as the interpreter would leave them; reload on resume.
  - Decide and document whether native and interpreted suspend formats are interchangeable.
  - Remove the "resumes always interpreted" rule.
- **G2 Generators:** `yield`, `yield*`, `return()`/`throw()`, try/finally inside generators.
- **G3 Async functions:** await in loops and in try/catch/finally; rejections.
- **G4 Async generators and `for await`** (depends G2, G3).
- **Phase G gate:** every `tests/js` test passes `QN_STRICT=1` except documented deferrals; the full test262 run shows no regressions.

### Phase H: Debugging polish and handover (all parallel)

- **H1 Closure variable names:** named access to captured variables (`closure_var` names) so they show up in watch windows.
- **H2 `qn.natvis`:**
  - display `JSValue` by tag: numbers, bools, null and undefined directly; strings as text (8-bit and 16-bit representations); objects with class ID and, where practical, their own property names;
  - embed it in the PDBs if tcc supports that, otherwise document how to load it.
- **H3 `qn_dbg`:** `const char *qn_dbg(JSValue)` and a `JSValue*` variant, exported for watch-window evaluation.
- **H4 Demo + docs:**
  - `examples/debug_demo/` with a loop, a closure, a caught exception, an `eval`, a class method and an `async` function, plus `run_debug_demo.bat`;
  - `docs/DEBUGGING.md` for VS, RemedyBG and RAD Debugger, including known limitations from A3;
  - `docs/MANUAL_CHECKLIST.md`, with rows per debugger: breakpoints in `.js` bind, stepping follows JS lines, locals and closure vars visible by name, `JSValue` readable, call stack complete through native and interpreted frames, first-chance exceptions shown, DLLs compiled after attaching picked up, `eval` source opens.

    **This checklist is the only thing handed to the human.**
- **Phase H gate:** the final full check plus the verifier's review. Then the coordinator writes a final summary in `PROGRESS.md`: what works, coverage, compiled share, deferred items, and suggested next steps.

### Phase I (optional, only if everything above is done): performance basics

- I1: a benchmark set and `docs/PERF.md`, with interp vs. mem vs. dll timings.
- I2…: low-risk wins: more inline fast paths, per-script batching, a default `QN_THRESHOLD`.
- Every change keeps the full check green in all modes.

---

## 9. Out of scope / Future work (record ideas in `PROGRESS.md`, don't start)

- Reusing DLLs across runs (needs relocatable references).
- A clang-cl/LLVM backend for optimized code or richer PDBs.
- Column-level debug info.
- Type feedback / speculative optimization.
- Platforms other than Windows x64.
