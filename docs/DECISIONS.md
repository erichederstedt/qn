# Decisions

Project decisions are recorded here in reverse chronological order unless a decision explicitly belongs to a named phase.

## 2026-12-04 — Make required native test outcomes independent of the registry

The registry tells a test what the compiler *can currently do*, not what a release *must do*. Select C6/C9 grammar expectations from a tracked integration stage before running the fixture. The C1 controls may assert an exact pre-entry refusal, but the integrated positives must fail if a dependency disappears or the target falls back. Read the actual caller or declaration wrapper's entry and effects; a native callee in an interpreted wrapper does not prove the wrapper's opcode. In particular, refusing a global declaration before its function value exists does not test the lifetime of that value.

## 2026-12-04 — Withhold indexed reads rather than imitate an uncertain exception path

C7's ordinary and throwing-accessor tests passed, including receiver retention for the two-result read. On a separate BigInt typed-array fast path, source review found that the pin and generated read do not check for a boxing failure at the same point. No failed allocation or JS outcome was observed. Never route an internal exception sentinel through JS as a normal result to match that code path. Do not specialize a cached function based on the receiver in one call. Until the supported domain or upstream contract is established, keep both unconditional indexed-read registrations off `main` and use the existing pre-entry interpreter fallback. This does not affect named field reads or establish a problem in their tests.

## 2026-12-04 — Compare callback locations separately from exception locations

C7's computed-property key converter observes a different published caller PC in mem and interp. Its existing test prints the same event labels because it expects a different instruction by mode. Neither that output nor a matching later exception location proves parity inside the callback. Require a common expectation on ordinary source; distinguish exact bytecode positions from source lines if the pin maps several instructions to one line. Keep C1's valid-PC-before-effectful-helper contract. If a family cannot meet both requirements, refuse preparation before entry and document the limitation rather than replaying, patching the interpreter or accepting mode-specific results.

Disposition: the multiline computed literal subsequently showed `4:10` (interp) versus `5:13` (held native) inside key conversion, with `5:13` on the separate propagated throw in both modes. Keep `define_array_el` interpreted pending C19. With both indexed reads excluded for C18, `to_propkey2` lost its only generated witness; withhold it pending original-source proof in C20. This does not exclude the single-operand `to_propkey` or the named `get_field2`. Count the existing isolated tests as such, not as proof for unmodified templates, iterators or resumes.

## 2026-12-04 — A successful tail call still owns the caller's operands

The pin's terminal calls jump directly to `done` on success; they do not take the non-tail call's success path that immediately frees the inputs. The result is separate from the receiver/callee, updated arguments and any earlier operands still on the frame. Leave both tail opcodes interpreted until C16 can transfer that live prefix to the existing normal teardown on the generated activation actually invoked. Do not change the exceptional slot-12 handoff or simulate the order by freeing values early.

Treat C6's helper tests for construction and spread as helper tests. Require the original constructor/property caller on the C5/C7 integrated tree; do not activate spread `apply` on `main` without generated execution evidence. C17 tracks the ordinary source forms that also need the iterator family's `append`.

## 2026-12-04 — Attribute test262 artifacts to the run that produced them

The collector waits on the current plan's jobs; an output directory is not itself a manifest of those jobs. A shorter plan can leave older, higher-numbered chunk files on disk. For timed comparisons, start with a fresh capture, verify the expected stage and chunk inventory, and compare by exact identity, variant and multiline failure record. Do not silently include stale files, delete existing diagnostic evidence, or treat a flushed timing line as a verdict. The unified `check.py` log buffers a step's stdout/stderr; live streaming is outside C11.

## 2026-12-04 — Keep dense native-frame refusals separate from opcode coverage

C2 demonstrated a real wide constant-pool read; C5 demonstrated supported branches. Separately, each encountered a dense body for which TinyCC's memory link requested `__chkstk` and refused before execution. Do not resolve the symbol with a substitute, disable probing or relax the per-call QuickJS stack budget to make either family look more complete. Preserve fallback and track the compiler-frame question as deferred C15. The large 32-bit `goto` rejected by the bytecode cap is another distinct limit.

## 2026-12-04 — Do not substitute the callee realm for checked-local errors

The pin creates `get_loc_check`, `put_loc_check` and duplicate `put_loc_check_init` errors with `caller_ctx`, even though the body runs with `ctx = b->realm`. A cross-realm host call makes that distinction observable without a previous JS frame. In contrast, the captured-reference checks use the callee `ctx`. Keep the three local checks interpreted until C13 exposes the real caller context per generated activation and C14 proves the opcode paths. Do not repurpose the public entry's context, change the frame layout, cache a context on the function, or replay a call.

## 2026-12-04 — Stale artifact cleanup requires evidence for each file

A dead PID and a directory marker identify a previous qn output directory, not every file now inside it. A legitimate user comparison file can also have a generated-looking DLL or `.def` name. D1 must retain evidence of the files it actually reserved and skip ambiguous directories rather than infer ownership from filename shape. Retaining stale files is preferable to deleting someone else's output. Also document that a raw pointer to a previously replaced generated entry is not a supported way to restore a cache; clear it and let the driver recompile.

## 2026-12-04 — Temporarily cap implementation workers at three during the review queue

`MAX_WORKERS=3` while the C11 timed comparison and the independent C4, C8 and D1 reviews are pending. Four simultaneous worker branches each reported a first quick invocation exceeding its outer 120–180 s shell allowance, then passed on rerun; these were not conformance failures. There are also multiple fresh verifier builds on this 6-core host. Limit verifier builds to two in flight, cap per-build parallelism, and do not overlap multi-hour full gates. Keep ready work going up to the reduced cap; restore four when the heavy comparison and review queue clear. The actual C11 full comparison still uses the original eight runner jobs.

## 2026-12-04 — Distribute the slow full-mem tests without changing what is checked

The bounded C10 pair made 120 real clang-cl calls for 120 generated units. Startup/driver cost is substantial; validating a captured unit took about as long as `clang-cl --version` in the small probe. Separation into two jobs reduced the three-trial median by 14.9% at equal work. Try the runner-only change first: submit the two executable Unicode-comment identities early and independently for parallel full mem. Keep the same `-a` variants, runner diagnostics, real pre-entry lint and exact baseline, and measure the full gate before stating a speedup. One observed distinct C input is not a license to skip future per-unit validation.

## 2026-12-04 — C1 contract released for memory mode and family authors

- Compile only whole, eligible ordinary functions; a pre-entry rejection may interpret, but an entered function returns or throws exactly once through QuickJS. Keep the public by-value `QnEntry` and real frame. Helper ABI **v2** has slots 0–12 after `abi_version`. `call` (11) consumes on success only; `exception_stack` (12) exposes the exact surviving prefix to the existing engine unwinder. No native catch/finally or coroutine handling at this stage.
- The memory cache retains the relocated libtcc image; each invocation pins the image through reentry and code replacement. Serialize libtcc operations, not JS execution. Memory images are released on final ownership loss; D1's future DLLs have a different never-unload contract. D1 must identify the generated image **actually invoked** for both per-call guards and exceptional handoff.
- Count compile attempts, distinct installed functions and completed native calls separately. Installed-opcode rows count static occurrences, and blocker-opcode rows count fallback calls. The stock test262 runner reports test identities, not a function denominator. Use the independent lint/strict memory probes to claim native execution, not raw parity or test262 pass counts alone.

## 2026-12-03 — Measure full-gate wall time without weakening the gate

Finish the current run unchanged. Use its artifacts as C10's baseline; do not make someone wait hours to recreate timing data we already have. Compare bounded experiments at equal coverage and settings. Gate throughput is test infrastructure, not an invitation to optimize JS execution ahead of Phase I. Do not trade away a real lint failure, a variant, or an exact baseline check for a better time.

## 2026-12-03 — An ordinary native exception must preserve interpreter release timing (C1)

The static depth at a failing helper identifies which values remain owned. It does **not** establish when to release them. The pin can invoke `Error.prepareStackTrace` before the catchable operand walk; an uncatchable interrupt instead reaches var-ref closure and forward frame cleanup. The candidate's generated reverse-free tail bypassed those distinctions. Keep the §8 C1 static per-depth exit, but transfer the actual live operands to the existing engine exception/teardown code to discharge ownership at the interpreter's point. This is ordinary exception propagation, not Phase E native handlers. Keep the fixed entry ABI, no post-entry replay and no duplicated unwinder. An existing helper ownership change requires an ABI version bump.

The full run on the held snapshot is historical evidence only. Reopen C1 and require a normal language-conformance event-order test, independent re-review and a fresh full run. Isolate the intentionally missing registration in the negative test rather than coupling a sticky-rejection assertion to an opcode that a family is meant to implement.

## 2026-12-03 — Counting coroutine calls without changing resume behavior (B4)

In mem/dll the three coroutine class-call entries record `generator`, `async_function` (also direct `JS_EVAL_FLAG_ASYNC`) or `async_generator` **once per initial activation**. In strict mode they refuse before parameter evaluation, frame/promise allocation or observable JS work. `module_init` is the separate ordinary-class wrapper at linking; do not count module evaluation or saved resumes again. Interpreter mode records no fallback. Checking at `async_func_resume` or after promise creation is too late. Keep negatives out of `QN_THRESHOLD` before unsigned conversion, including after leading whitespace.

## 2026-12-03 — Incremental registration and shared lowering

The generated-file dependency records both **membership** and contents of the globbed inputs. An empty table has one inert C storage slot but logical count zero. A dummy proof looks up the one expected symbol instead of prescribing the order/size of the whole registry. These are build/test properties, not a change to the runtime ABI.

C1 can reuse C lowering logic for short opcode variants, but must preserve duplicate rejection for ordinary `QN_REGISTER_OP` declarations and keep B6's incremental tests as meaningful checks under the typed helper ABI. Do not equate reuse of an algorithm with accidentally registering the same symbol twice. Reserve final C1 acceptance until rebase and independent semantic review.

## 2026-12-03 — Counting decode grammars (B5)

Schema 2 keeps `inputs` and `summary` to one primary record per selected path. `--auto` uses the real qjs-compatible grammar for qn fixtures. A separate `supplemental` section retains the former forced-Script checks; its failure fails the sweep, but its successes never inflate the primary totals. A pinned rejection is specific to the path, requested grammar, actual grammar, counts and diagnostic: the qn generator's unreachable PC is 75 as a Module and 77 as a Script.

## 2026-12-03 — Hold the Phase B tag on a strict-policy false pass

The original 930 mem/dll counts measure calls **seen by the B1 hook**, not all interpreter activations. The 59 `generator` reasons in that corpus run are module initialization calls; initial generator/async object calls took a different path. B4 must count/deny each such activation once in native modes without routing saved frames to native code or counting each resume. Its success is required even if normal non-strict output was already identical.

Use the execution grammar for the primary decode sweep and retain the forced-Script coverage separately (B5). Fix registry removal/empty/multi-family handling before integrating C1 (B6). Leave C1 developing in isolation; do not tag a tree containing unreviewed C code to close Phase B. Schedule CLI aliases together when all runtime and debug options exist (D5); environment variables remain the supported Phase B interface.

## 2026-12-03 — What the B2 decoder proves

- For compiler-produced bytecode the decoder uses the pinned final opcode table, resolves jump targets to instruction boundaries, and requires consistent depths and control markers at merges and an exact match to `b->stack_size`. The result is a whole-function analysis. Reject a function with an unsized instruction rather than manufacturing a depth; C1 must not emit it.
- Handler and `gosub` continuation seeds reproduce sizing, not executable transfers. A `ret` selects its actual caller's continuation; a coroutine resume edge describes shape, not a resumption implementation. Catch/iterator region slots describe **instruction entry**; they do not prove which values are still owned after a helper throws.
- The engine adapter borrows real bytecode from compile-only roots and nested constant pools. It neither links nor evaluates modules. Report unavailable bytecode, rejected functions, known parser mismatches and actual native compilations separately. Neither successful analysis nor an interpreter call counts as native coverage.

## 2026-12-03 — A decode-only success requires the complete source

The pinned quickjs-ng file helper can treat a stream read error as end-of-file and hand its caller a syntactically valid prefix. The B2 CLI must reject that case for both roots and dependencies; the normal qjs loader and the pinned parser need no change. Also pin the visited-function counts for the four documented sweep exceptions, along with their reasons. Correct depth analysis of the functions that were visited is not proof that all were visited.

## 2026-12-03 — Prove memory compilation separately from DLL support

C1 will test strict native execution on an explicitly selected `interp,mem` pair or a real JS function in a focused native CTest. A global corpus annotation already applies to **all** selected native modes; changing its meaning or quietly skipping `dll` until D1 would weaken the differential check. The shared corpus must continue to match in every mode. C1 owns the minimum policy/build and code-lifetime integration needed for a real memory driver; D1 owns the DLL path and must show calls into an actual loaded module.

## 2026-12-03 — JS parity and statistics are separate measurements (B3)

Compare qjs's stdout, stderr and exit code against each requested qn-run mode with statistics disabled and threshold zero. Use separate `QN_STATS=1` invocations for each fixture in differential runs, including an interpreter-mode control. Require a valid stderr statistics trailer; a missing probe is a failure, not zero compilations. On strict fixtures, a fallback still fails the test even if JS catches the exception.

Preserve the schema-1 `coverage` string used by `check.py`; `coverage_by_mode` and per-fixture `stats` carry the numeric evidence. Fallback reasons count **calls**, not functions or opcodes. An absent opcode histogram is `null` (uninstrumented). Future emitters can supply `compiled_opcode.<name>` and `fallback_opcode.<name>` rows once they actually measure those events.

## 2026-12-03 — Resuming interrupted Phase B workers

The provider quota stopped both workers before either changed files or made a task commit. Continue the same implementation attempts in the existing B2/B3 worktrees with fresh workers using the repository's configured OpenAI models (`e1944ffc`); this is not a failed implementation or a reason to defer either task. B2 owns only the decoder-specific engine adapter and CTest wiring; B3 owns the Python differential reporting path. Neither needs to change B1's execution semantics.

## 2026-12-03 — Native entry ABI, frame and policy invariants (B1)

- Native entry is exactly `JSValue (*)(JSContext *, JSStackFrame *, JSValueConst this_obj, JSValueConst new_target, int argc, JSValueConst *argv, int flags)`. It returns an owned value like OP_return; JS_EXCEPTION requires a pending exception. A3's by-value ABI check passed, so no out pointer is used.
- `JSStackFrame` has one layout-identical definition in `include/qn.h`; native entries borrow, never free, the frame/buffers. Native entry starts with `sp == stack_buf`; normal results use the interpreter's existing `done` label and exceptions its existing `exception` label, with no copied var-ref/stack teardown. Generator/async resumes branch to restart before policy and defensively reject native entry until Phase G.
- Native entry installs `sf->cur_pc = b->byte_code_buf + 1` immediately before the actual call, yielding valid bytecode offset 0/entry source information. Native exception handling copies any refined PC into local `pc` before shared teardown. Interpreter fallback leaves PC untouched. Generated code must refine cur_pc before throwing/allocating/user-code helpers; complete stack parity remains E4.
- `JSFunctionBytecode` appends `qn_native`/`qn_state`; parser/deserialization zero them and serialization excludes process-local native pointers. Future compiled-code lifetime must exceed every bytecode user and DLLs must never unload.
- The low 31 state bits are a saturating call counter and the high bit is sticky unique compiled accounting. `QN_THRESHOLD=0` enters on call 1, N on call N+1; maximum accepted threshold is `0x7ffffffe`, so N+1 remains representable. Strict empty/null function names print `<anonymous>`.
- qn-run exposes interp/mem/dll with universal safe fallback in B1. Exposing both native modes is necessary because A5 auto-detects qn-run, but compile/native counts remain zero until real C1/D1 drivers exist. qn-run embeds upstream qjs behavior under a renamed main and emits one cumulative QN_STATS summary to stderr only when requested.
- Policy initialization and process-global counters use C11 atomics for concurrent runtimes; stats dumps are not transactional snapshots. Registries are generated into `build/` from CONFIGURE_DEPENDS globs and QN_REGISTER_OP scans, never source-edited central lists.
- Hook tests compile with ENABLE_DUMPS and assert JS_ABORT_ON_LEAKS after setting it. They cover normal/exception teardown, surviving closures, nested prepareStackTrace, generator bypass, thresholds and anonymous strict fallback.

## 2026-12-03 — Differential corpus fails closed

- Every nonzero reference qjs exit is an unconditional differential-suite failure. No implicit intentional-nonzero fixture mechanism exists; any future need must use an explicit per-test expectation.
- Failed reference executions preserve exact raw stdout/stderr files and show only bounded `repr(bytes)` excerpts (512 bytes per stream), leaving comparison bytes untouched.
- `run_js_tests.py` rejects an empty selected corpus; `check.py` additionally requires at least the established 60 fixtures while permitting growth. This supports alternate nonempty corpora without allowing the main corpus to disappear silently.
- Python unittest discovery runs immediately after build in both quick and full checks, including parser strictness and negative runner/check orchestration tests.

## 2026-12-03 — Multiline test262 failure records

- run-test262 error files are records, not guaranteed single-line rows. Blank/whitespace-only lines have no structural meaning; arbitrary non-header exception text is accepted only after a valid error header.
- Any continuation beginning `test262/test/` must still be a valid header. This prevents malformed/error-looking headers from being smuggled through as exception text. Orphan continuations, invalid identities, unknown selected tests, header/variant count mismatches, exit mismatches, leaks and missing output remain hard failures.
- A6 added nine focused tests and a real multiline Function.prototype.toString reproduction. Atomic baseline semantics remain unchanged.

## 2026-12-03 — test262 and unified-check conventions

- test262 is pinned at `5ef1e5723be95296f36afb0386676fed0205869c`, the exact gitlink in quickjs-ng v0.18.0. Codeload archive SHA-256: `d67ff29d7bcee3493f38b3ef54db068ea5ad6d5a67b67b3f505dfee581dd3879`; provenance is retained in `third_party/test262/QN_PROVENANCE.md`.
- Fixed 300/2000-test samples are stratified by the first two directories below `test262/test`, proportionally allocated with minimum representation where possible, and stably ordered by SHA-256. The 300-test sample is a subset of the 2000-test sample; generation is deterministic and checked by quick mode.
- The baseline is an exact interpreter pass-identity list, never a count-only approximation. Skips, failed chunks, malformed rows, count mismatches, timeouts and leaks cannot become passes; baseline updates are interp-only and atomic. A5 seeded 300 quick-sample passes; the coordinator expands this to the full suite at merge time.
- test262 uses bounded parallel `run-test262 -f` chunks with per-chunk config `errorfile` entries. This avoids upstream Windows directory-progress hangs and CLI `-e` ownership problems without an engine patch.
- Native capability is marked by `qn-run`, not by qjs/run-test262. Explicit requests for unavailable mem/dll modes fail non-zero; automatic all-mode runs clearly report them as skipped. QN_STATS is collected in a second native invocation so annotations cannot contaminate raw stdout/stderr differential comparisons.

## 2026-12-03 — PDB/ABI feasibility and native return ABI

- A3 checks **1–8 all pass**: matched SymPdb, native and `fake_source.js` lines, six named locals, direct/pointer struct fields, RtlLookupFunctionEntry, stack walk through a DLL callback to `main`, SEH propagation across the DLL, and direct/callback 16-byte `Pair16` ABI parity. Therefore B1 keeps the default `JSValue`-returning native entry signature; no out-pointer workaround is required by A3 check 8.
- TinyCC's global preprocessor `#line` accounting is corrected by `patches/tinycc/0001-line-directive-names-following-line.patch` and the identical vendored `tccpp.c` edit. Set `-g.pdb` before `tcc_set_output_type`; reversing that order crashed the initial harness.
- PDB generation uses pinned **cv2pdb 0.54**, downloaded only into `build/` with SHA-256 verification; `QN_CV2PDB_DIR` supports an offline/existing tool. DbgHelp tests use eager symbol loading and recursive SymSearch. D2 must retest source rows on real qn DLLs because a shared function-entry boundary can map to the preceding closing line.
- LLVM 22 `llvm-pdbutil dump -all` exits 1 on cv2pdb PDBs because image section headers are absent. Partial stdout, full stderr and exit status are preserved as diagnostics; this is not a hidden pass and does not invalidate the independently passing DbgHelp checks. Callback function-pointer types are degraded to `int**`; required locals and struct fields remain available.

## 2026-12-03 — TinyCC pin and generated-DLL runtime

- TinyCC `mob` is pinned at `79ba990875c3c316f8cd06672896063e38f40887` (`0.9.28rc`), vendored unmodified with LGPL-2.1-or-later license files. No patches were needed in A2; future source edits must retain equivalent patches. Final packaging must preserve applicable static-linking/distribution obligations.
- `cmake/tinycc.cmake` builds `qn_tcc`/`qn::tcc` with `ONE_SOURCE=1`, `TCC_TARGET_X86_64`, `TCC_TARGET_PE`, and `CONFIG_TCC_PREDEFS=0`; it stages `tcc.exe` with executable-relative include/lib runtime data. The coordinator added the root `include(cmake/tinycc.cmake)` glue after A1/A2 merged.
- TCC's runtime archive/support objects are intentionally ELF64 x86-64 even though the host static library and final DLLs are PE/COFF. Embedders must call `tcc_set_lib_path` with the staged runtime directory.
- Prefer qn DLLs built with `-nostdlib -Wl,-entry=DllMain` and a generated no-op `DllMain`. This bypasses CRT startup and unused imports. The generated prelude must supply `memset` and `memcpy`; probes observed an implicit `memset`, while tested x64 struct copies were inline. No-import code must avoid unresolved CRT/bounds-checking helpers.

## 2026-12-03 — Engine and toolchain pin

- quickjs-ng is pinned to release **v0.18.0**, commit `d7215b0ad3fc2c562e8317fd9bca058fd4863804`, vendored byte-for-byte from the release archive (SHA-256 `28bcd89aa3683fd2a946537e5ce3f11cc46b5cbf3383c7561aaef3df5ff9f1dd`). No engine submodule or source modifications were introduced in A1.
- Root CMake owns `/Zi`, `/DEBUG`, install defaults and CTest integration. quickjs-ng's `qjs` target uses `ENABLE_DUMPS`; leak checks cover API, upstream JS suite and CLI teardown.
- Builds use the VS 2022 x64 developer environment, clang-cl/lld-link 22.1.7, CMake 4.2.1 and Ninja 1.13.2. Ninja was installed per-user non-interactively; no admin action was needed. Exact versions and commands live in `docs/NOTES.md` §Toolchain.
- Upstream `.gitmodules` metadata is retained as release metadata only; test262 is separately pinned and vendored by A5.

## 2026-12-03 — A4 corpus conventions

- A4 validation used the official quickjs-ng **v0.18.0** Windows x64 binary (SHA-256 `FF03398D74EA6E6BD3A8E58058F7003225ABCAC229D7D57775B7AAAE812A49C7`), stored only in ignored output. A1 independently pins the source release used by the project.
- The initial corpus contains exactly 60 files grouped by language topic. Fixtures avoid clocks, randomness, locale dependence, network and machine-specific paths; async tests print explicit completion markers.
- Initial corpus files intentionally have no `qn: strict` or minimum-compiled annotations. Those guarantees will be added by opcode/backend tasks when native support exists.
- Differential determinism was checked using raw stdout/stderr bytes and exit codes across two runs; no golden-output files or vendored qjs binary were added.

## 2026-12-03 — Worker runtime and concurrency

- `MAX_WORKERS=4` (the default). Two 60-second probes overlapped from 14:54:29.614Z to 14:54:55.025Z (about 25.4 seconds), proving that subagents execute concurrently in this runtime.
- Workers start in their assigned worktree when given an absolute path; probe working directories were `D:\Projects\qn-wt\probe-1` and `D:\Projects\qn-wt\probe-2`, not the coordinator directory. Briefs will still require an explicit `cd` and absolute path.
- Probe evidence is retained in commits `5c5d61e56ebea4fb4bfa168bb0f8ec91b2179429` and `019f81f0116c0210ae795ba48fef44cb65a44c31`; the temporary worktrees and branches were removed after inspection.
