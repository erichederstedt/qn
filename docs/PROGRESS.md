# Progress

## Current state

Phase A is complete and tagged. B1 is merged; B2 decoder/analysis and B3 differential modes are running in parallel.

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
- **A5 started** after its A1 dependency merged and remains running.
- **A2 merged.** Pinned pristine TinyCC `mob` at `79ba990875c3c316f8cd06672896063e38f40887`; added static AMD64 COFF libtcc, native tcc and staged runtime builds, plus `tests/c/tcc_mem_test.c`. Coordinator reran the memory test (`qn_mem_test(19, 23) = 58`) and standalone CTest (1/1), added the one-line root CMake integration, then passed root `main` CTest 5/5. Import-free DLL/load/call and generated-memset probes also passed. Report: `reports/A2.md`; runtime details: `docs/NOTES.md` §TinyCC.
- **A3 merged.** All eight PDB/unwind/SEH/ABI checks passed. Added a standalone eight-check DbgHelp project, one mirrored TinyCC #line fix, pinned/hash-checked cv2pdb 0.54 acquisition, and persistent pdbutil diagnostics. Coordinator reran standalone CTest 9/9, added one-line root integration, and passed root `main` CTest 13/13. Report: `reports/A3.md`; complete matrix and limitations: `docs/NOTES.md` §PDB.
- Known diagnostic limitation: LLVM 22 pdbutil `dump -all` reports missing image section headers in cv2pdb output; artifacts preserve stdout/stderr/exit 1. DbgHelp checks pass independently. Shared function-entry boundaries and degraded callback pointer types are documented for D2.
- **A5 merged.** Vendored test262 at `5ef1e5723be95296f36afb0386676fed0205869c`; added deterministic 300/2000 samples (208 strata), exact pass-identity baseline support, raw differential JS execution, strict/min-compiled and leak handling, and quick/full `check.py`. Coordinator quick checks passed on the rebased branch and on `main`: 13/13 CTest, 60/60 corpus, 300/300 quick test262 identities (589 variants), zero regressions. Report: `reports/A5.md`.
- All Phase A implementation tasks are now merged. The coordinator is expanding the initial 300-row baseline with `python scripts/test262_runner.py --all --mode interp --update-baseline --jobs 8`, then will run the full Phase A gate and independent verification.
- Full baseline attempt 1 failed safely in chunk 415: a Function.prototype.toString assertion prints multiline exception text, and `parse_failures()` rejected continuation line `// a`. Atomic update preserved the original 300 PASS rows.
- **A6 merged.** Parser now accepts continuation text only within valid failure records and still rejects malformed test262-like headers. Nine focused tests plus the real reproduction passed; coordinator quick checks passed on branch and `main`. Report: `reports/A6.md`.
- **Full baseline generated and full Phase A check passed.** Across 48,773 selected identities / 82,224 variants: 43,003 passing identities, 34 failing identities, 5,736 configured skips and 45 failed variants. The baseline contains exactly 43,003 PASS rows; full no-regression rerun checked all 43,003 with zero regressions. CTest 13/13 and JS corpus 60/60 also passed.
- Phase A opcode coverage and test262 compiled-share are not measurable yet because no native backend exists; mem/dll/stress modes were explicitly skipped as unavailable, not counted as passes.
- Independent verifier's full check passed with zero high-severity findings. It reproduced one medium false-pass path and one missing-test-integration issue. **A7 merged** with nonzero reference-exit and empty-corpus hard failures, raw diagnostic artifacts, a 60-fixture floor, and mandatory Python tests in quick/full checks. Coordinator passed 16/16 Python tests and quick checks on branch and `main`; report: `reports/A7.md`. The final full Phase A rerun is now required before tagging.
- **B1 started in parallel with the Phase A heavy gate** because its A1/A5 dependencies are merged. This keeps the critical path moving; any gate fixes will be integrated by rebasing B1 before its risky-merge review.

## Phase A gate — passed

- All Phase A tasks A1–A7 are `merged`. The independent verifier reported no high-severity findings; its medium/low harness findings were fixed by A7, and the final full `python scripts/check.py` passed afterward.
- Final gate results: 16/16 Python tests, 13/13 CTest (including all eight PDB/ABI checks), 60/60 deterministic JS fixtures, exact 300/2000 sample generation, and 300/300 quick test262 identities. Full interp test262 checked 43,003 baseline identities with zero regressions across 82,224 variants.
- Coverage table at the Phase A boundary: interpreter baseline 43,003 exact PASS identities; native opcode coverage and compiled-share are **N/A** because C1/D1 do not exist yet. mem/dll were explicitly unavailable, not treated as passes. No opcode family has been assigned beyond B1's dummy registry proof.
- Deferred Phase A items: none. Later-phase native compilation, DLL generation and stress corpora remain future scope. Documented residual limitations: LLVM pdbutil cannot dump cv2pdb's missing image-section-header data (diagnostic exit 1 preserved); function-entry boundary rows and degraded callback pointer types require D2 follow-up. No known Phase A gate failure remains open.

## Phase B

- **B1 worker completed; status review.** It reports the fixed by-value native ABI, shared interpreter done/exception teardown, generator-resume fallback, generated registries, qn-run policy/statistics and hook tests. Quick checks passed interp/mem/dll with 15/15 CTest, 60/60 raw parity and 300 test262 identities/589 variants per mode; compiled counts remain zero with universal safe fallback. Report: `reports/B1.md` on `task/B1`.
- **B1 coordinator full check passed.** Full interp and full mem each checked all 43,003 baseline identities with zero regressions (43,003 passes, 34 expected failures, 5,736 skips, 45 failed variants). The dll 2000-test sample passed 1,998 baseline identities with zero regressions across 3,847 variants; CTest 15/15 and corpus 60/60 in all modes also passed. This validates universal fallback, not native opcode compilation.
- **B1 independent review reopened the task (attempt 2).** No high findings. Medium: native entries had NULL `sf->cur_pc`, causing missing frames and undefined pointer arithmetic under Error.prepareStackTrace; hook_test omitted ENABLE_DUMPS, compiling out its advertised leak checks. Low: accepted thresholds at/above saturation could never enter native, and anonymous strict fallback printed a blank name. NULL JS_FreeCString was independently confirmed safe; all other reviewed frame/teardown/layout/serialization invariants passed.
- **B1 attempt 2 completed; status review.** Entry PC now maps bytecode offset 0 and propagates through native exception teardown; leak dumps are genuinely enabled/asserted; thresholds above 0x7ffffffe are rejected with boundary coverage; anonymous names are fixed. Worker passed 18/18 CTest, 48/48 focused repetitions, quick all-mode checks and patch reverse-apply. See `reports/B1.md` addendum on `task/B1`.
- **B1 final coordinator full check passed after the attempt-2 rebase.** Sixteen Python tests, 18/18 CTest and 60/60 all-mode corpus passed. Full interp and mem each checked all 43,003 baseline identities with zero regressions; dll checked 1,998 baseline identities across the 2000-test sample with zero regressions.
- **B1 merged.** Final independent verifier approved with no findings after checking all attempt-2 fixes and prior invariants. Final branch and `main` quick checks passed, as did patch equivalence and 48/48 focused repetitions. Report: `reports/B1.md`.
- **B2 and B3 started in parallel.** B2 owns bytecode decoding/CFG/stack/catch analysis; B3 owns native differential expectations, leak detection and opcode/fallback coverage reporting.
- Residual B1 boundaries: generated C/memory compilation belongs to C1 and DLL loading to D1; ordinary mem/dll functions still universally fall back. Native entry PC denotes bytecode offset 0 until generated code refines it before throwing/user-code helpers; full stack parity is E4. Native pointers are process-local and DLLs must never unload. Generator/async native execution remains Phase G. Atomic stats dumps are not transactional snapshots.
- **B2/B3 resumed after the provider switch.** Recovery found both task branches clean at `bb896baf`, with no implementation commits or worker reports. The OpenAI agent configuration on `main` (`e1944ffc`) is retained. The existing task branches/worktrees are reused; the Phase A tag and B1 merge do not need to be redone.
- **B3 in review.** The worker reports 60/60 fixtures with identical raw output and exit status; each native-mode run measured 871 `no_native` and 59 `generator` fallback calls, zero compilations and no opcode counters. Review is checking the raw comparisons and the separate statistics runs against the same B1 engine.
