# Full-check runtime: C1 baseline and C10 probes

## What the completed gate measured

The revised C1 gate (`a40df57fd32f`, `python scripts/check.py`, jobs **8**,
`QN_LINT=1`) passed in **13,120.34 s (3 h 38 min 40 s)**. It preserved all
43,003 baseline-pass identities in full interp and mem, 82,224 variants per
mode (45 failed variants across 34 known failing identities; 5,736 configured
skips). The DLL sample preserved its 1,998 baseline passes over 3,847 variants.
Stress was absent, not a pass. An obsolete C1 gate overlapped the first part of
this run; the baseline is not an isolated throughput benchmark.

Evidence: `out/baseline/c1-r3-coord-full.log`, `c1-r3-full-timing.json`,
`c1-r3-full-test262.zip` (22,254 raw artifacts and selection lists),
`c1-r3-coord-full-results.json`, and `c1-r3-full-ctest.log`. The approved
C1 code under test is unchanged in the C10 build. No new full run was made.

After C10 integration, the coordinator's retained copies are in
`out/phase-C/` on the main checkout. `out/phase-C/c10/` holds the bounded
trial JSONL, a separate coordinator trial and the raw probe archive. The
`out/baseline/` paths above describe the worker-local staging of that evidence.

| Stage | Time (s) | What was timed |
|---|---:|---|
| Configure | 0.8 configure + 0.1 generate | CMake's own reports, not the whole process |
| Build | unknown | Ninja reported no work |
| Python tests | 3.543 | unittest report, 29 tests |
| CTest | 7.59 | CTest real time, 36/36 |
| Fixed sample validation and raw JS differential | 8.347 combined artifact gap | CTest log finish to 61/61 corpus JSON write; includes boundary overhead |
| Upstream JS suites (mem and dll) | 4.418 combined artifact gap | Corpus JSON write to first quick-sample selection write; includes boundaries/setup, not individual suite times |
| 300 interp | 1.444 | test262 selection → last chunk output |
| 300 mem | 2.486 | same |
| 300 dll | 1.301 | same |
| Full interp | 94.060 | same |
| **Full mem** | **12,954.702** | same |
| 2,000 dll | 10.214 | same |

CTest's `LastTest.log` was last written 12.421 s after the original full log
was created; corpus JSON at +20.768 s and the first test262 list at +25.186 s.
The first full interp and mem lists were written at +37.977 s and +139.942 s.
The test262 spans exclude selection/metadata/baseline setup before list write
and aggregation after last output; the six spans sum to 13,064.207 s, **not**
the whole wall. The other early steps don't have separate wall-clock markers;
the gaps above are not individual timers. Summed chunk times are not stage
walls because subprocesses overlap. Skips and final coverage printing were
not timed separately.

### The long pole was one sequential process

Full mem ran 2,690 chunks, median **0.07769 s**. The slowest, **01271**, ran
**12,764.409 s** from config write to stdout write; the next slowest took
26.959 s. Interp chunk 01271 was **1.545 s**, same 31 variants. The mem
chunk started 190.293 s after its stage's list write; all other mem chunks
(82,193 variants) were done 298.052 s after that write. Thus the pool spent
**12,656.650 s** with only this chunk outstanding, about 96.5% of the entire
gate. Increasing the pool size alone does not divide a single `-f` process.

Reconstructing 01271 from the archived all-selection lists (drop zero-variant
identities with the pinned config, then slice `[1271*16:1272*16]`) locates
`language/comments/S7.4_A5.js` and `language/comments/S7.4_A6.js` together
with 14 other identities. Each of the two loops evaluates 65,536 strings per
variant, in both strict and non-strict mode: **262,144 JS `eval` iterations**
across the pair, **not** a count of generated or linted units. The archived
selection lists are byte-equal across full interp/mem, as are all 2,690 paired
error files. Both 01271 summaries account for all 31 variants and have empty
error and stderr files.

With `QN_THRESHOLD=0`, each eligible fresh eval bytecode can go through
analysis, emission, C file creation, synchronous `clang-cl /nologo /W4 /WX
/TC -fsyntax-only`, then libtcc compile/relocate and entry. The cache in C1 is
per bytecode, not per source text; a fresh unit doesn't imply new C bytes.
`run-test262 -f` executes each identity and its variants sequentially in the
process. The archive has no generated C, no per-identity timestamps, no
compiler events, and no QN statistics for those jobs. Its memory summaries
are not compile counters. It cannot say how the 12,764 s split by identity,
launch/loader, clang frontend, TCC, JS, I/O or contention.

## Bounded local reproduction

Run on the C1-derived C10 branch using the VS 2022 x64 developer environment
from [NOTES](NOTES.md#toolchain). Recorded toolchain: MSVC 14.44.35207,
SDK 10.0.28000.0, clang-cl and lld-link 22.1.7 (`a255c1ed3`), Python 3.14.3,
CMake 4.2.1, Ninja 1.13.2, quickjs-ng 0.18.0, and the staged TinyCC 0.9.28rc
(`79ba9908`). Host: Windows x64, Ryzen 5 7600X (6 cores / 12 logical CPUs).

```powershell
Set-Location 'D:\Projects\qn-wt\C10'
$env:QN_DIR = "$PWD\out\qn"
$env:TEMP = "$PWD\out\tmp"
$env:TMP = $env:TEMP
$env:CMAKE_BUILD_PARALLEL_LEVEL = '2'
New-Item -ItemType Directory -Force $env:QN_DIR, $env:TEMP | Out-Null
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_LINKER=lld-link
cmake --build build
python -u scripts/bench_test262_tail.py --out out/c10-runtime-r2 --repeats 3
python scripts/check.py --quick --jobs 2
```

Use a **new** `--out` path on each run. The script makes two bounded copies
in ignored output, using the pin `5ef1e5723`. It replaces only the iteration
domains/loop plumbing of A5 and A6, retaining their assertions, direct evals
and harness metadata. It tests 32 code units per variant: `0000–000F`,
`2024–202B`, `007F`, `00FF`, `0100`, `D7FF`, `D800`, `DFFF`, `E000`, `FFFF`.
This includes all four A5 line terminators, ordinary comment content and
surrogates. A pair still runs 2 identities × 2 variants, but just **128**
eval iterations total. It is not a substitute for either original test.

The runner command from `third_party` is
`..\build\third_party\quickjs-ng\run-test262.exe -c quickjs-ng/test262.conf -c <probe-config> -u -a -m -f <bounded-paths>`.
`<probe-config>` and its pre-created error file are per job; its harness is
the pinned `third_party/test262/harness`. The `-a` variants and leak aborts
(`QJS_DUMP_FLAGS=10C000`) are the same as the full selection. The probe checks
exit status, exactly one expected variant summary per job, empty error and
stderr files, and no leak output. The memory averages themselves need not
be the same when 4 variants are summarized in one process versus 2 each.

The comparison is one serial process containing both files versus two
independent processes containing one each (jobs 1 vs 2). The script first
audits both layouts with `QN_KEEP_C=1` in fresh output subdirectories so it
can compare **multisets of exact bytes**, not filename or hash equality.
The three timed scheduling pairs use normal deletion (`QN_KEEP_C=0`),
with alternating order, `QN_THRESHOLD=0`, `QN_LINT=1`, and a 40 s timeout per
process. The no-lint memory and interp runs are **diagnostic controls only**,
not faster gate proposals.

Windows Job Object accounting independently records all real processes
started in the probe, including exited descendants. Subtract the known
runner(s) per trial: the remaining starts are the driver's clang-cl
children, cross-checked against the retained file count and zero starts in
the no-lint controls. No fake compiler or forwarding process is on `PATH`.
Direct clang replays cross-check that one command is one process (clang-cl
22.1.7 reports an in-process `cc1`). Wall uses Python's monotonic clock;
child CPU is aggregate Windows user + kernel time minus the controller, not
wall time or a CPU profile of individual compiler phases. The probe starts
at most two runners at once. Other project worktrees may build concurrently;
the run did not reserve the machine.

## What the probes measured

The raw streams, configs and C files are under `out/c10-runtime-r2/`;
each trial's counters and elapsed times are in `out/c10-runtime-r2.jsonl`.
Before/after process snapshots showed no other clang-cl, Ninja, CMake or
test262 processes; they don't rule out a build between snapshots.

| Same two bounded files | Jobs | Wall by repeat (s) | Variants / clang-cl starts per repeat |
|---|---:|---|---:|
| Interp (no generated code) | 1 | 0.0178, 0.0134, 0.0131 | 4 / 0 |
| Mem, no-lint control, no source writes | 1 | 0.0699, 0.0670, 0.0668 | 4 / 0 |
| **Mem + real lint, one `-f` process** | **1** | **7.079, 7.092, 7.133** | **4 / 120** |
| **Mem + real lint, one identity per process** | **2** | **6.035, 6.036, 6.043** | **4 / 120** |
| Mem + real lint, retained-source audit, serial | 1 | 7.080 (once) | 4 / 120 |
| Mem + real lint, retained-source audit, split | 2 | 6.028 (once) | 4 / 120 |
| Mem, no-lint control, retained-source audit | 1 | 0.0911 (once) | 4 / 0 |

Each retained-source run produced **120 generated files, 1 distinct
exact C input** (4,968 bytes, SHA-256
`096a3e8ba2a6d939e703437c61111ec1c2f1643cf154f03989b3bcbd3a3b2543`).
The byte multisets matched across serial, split and unlinted audits. All
128 JS iterations ran, not all produced C. In the split audit, the two
PIDs in retained names accounted for 56 and 64 units. This is consistent
with A5's four line-terminator cases per variant making the eval an
assignment rather than a comment-only eval. With retention off, the
process counts still showed 120 real clang-cl launches per linted trial.
These counts characterize the probe and do not establish the distinct-byte
count of the full chunk or of later emitters.

Median wall fell from **7.092 to 6.036 s (14.9% less)** for the same
four variants and **120 independent real validations**. Neither layout
reduced compiler work: median aggregate child CPU was about 6.72 s serial
and 6.67 s split, and the split uses an extra runner. The A5/A6 split
processes overlapped but took about 5.56 s and 6.03 s individually;
observed throughput did not come close to doubling. Whether the full
gate has the same overlap and contention is unknown.

The interpreter control includes JS parsing/exec plus harness/startup.
Unlinted mem adds qn policy, decode, emission, libtcc compilation and
relocation, and runs some native code instead of interpreted code.
Together these paths took about 67 ms, not seconds. Writing and keeping
the 120 files without a compiler added only about 24 ms in one audit;
this is not an isolated filesystem timer and does not include deletion.
The lint-enabled minus unlinted contrast includes C I/O and process
work; it is not pure frontend time.

As a separate compile-path cross-check, run `qn-run` in a clean probe
environment (`QN_STATS=1 QN_THRESHOLD=0 QN_LINT=0 QN_KEEP_C=0`,
`QJS_DUMP_FLAGS=10C000`), three times per `QN_MODE=interp|mem`, one job:

```powershell
& .\build\tools\qn-run\qn-run.exe -C -e "let n=0; for(let i=0;i<120;i++) { if(eval('/* comment */') !== undefined) throw Error('eval result'); n++; } print('c10:'+n);"
```

This synthetic comment-only loop is not a test262 variant. Wall was
8.64/5.77/5.57 ms for interp and 52.95/53.51/54.36 ms for mem, with
exit 0, `c10:120`, no leaks and zero compiler subprocesses in every run.
Mem recorded 121 attempts, 120 installs and 120 native calls per run.
Its `compile_time_ms` was 44.55/45.66/46.92 ms with lint and C writes off.
That counter includes qn preparation and rejection as well as libtcc
compile/relocation, not a pure libtcc timer (`out/c10-extra-stats.log`).

### Startup versus syntax validation

With one job, the same real `D:\LLVM\bin\clang-cl.exe` was replayed on the
captured C using the driver flags. There were 12 launches in each row
of each of three rounds, after the runner trials:

| Command (besides the executable) | Wall per 12 launches (s) | Median wall per launch |
|---|---|---:|
| `--version` (no C) | 0.620, 0.603, 0.620 | 51.7 ms |
| `/nologo /W4 /WX /TC -fsyntax-only -### <captured.c>` (driver only) | 0.695, 0.694, 0.699 | 57.9 ms |
| `/nologo /W4 /WX /TC -fsyntax-only <empty.c>` (real frontend) | 0.635, 0.626, 0.635 | 52.9 ms |
| `/nologo /W4 /WX /TC -fsyntax-only <captured.c>` (real frontend) | 0.650, 0.641, 0.645 | 53.7 ms |

Real-C replay CPU was 0.125–0.156 s per 12 processes (coarse Windows process
accounting); replay wall was 0.641–0.650 s. Even version-only startup
cost almost as much wall time as full validation of this small source.
This identifies a large per-invocation cost locally, **not** a precise
loader/frontend split: version, dry-run, empty and real inputs take different
driver and output paths, and elapsed time includes scheduling and file I/O.
The slower dry-run prints the entire driver command; its time cannot be
subtracted to obtain parser time. None of these replay controls is a
replacement for real lint.

### Check the negative path too

The script runs the unchanged `qn-run.exe -C -e` with
`if (eval('/* comment */') !== undefined) throw Error('eval result'); print('c10 pass');`
once clean and once with `CL=/DQN_TAG_EXCEPTION=123`. Both run one actual
clang-cl under `/W4 /WX` and print `c10 pass`. The clean eval installs one
function and calls it natively. The negative emits the real
`[-Werror,-Wmacro-redefined]` diagnostic and driver status 1, records one
`fallback.lint_error`, and has **zero installs and native calls**. It succeeds
in non-strict JS only by using the existing interpreter fallback; this is a
pre-entry rejection guarantee, not a claim that every lint diagnostic makes
the entire non-strict test262 process exit 1. No flags or behavior change
was made to the gate.

## Recommended next task: schedule the two long mem identities separately

Make a runner-only change in `scripts/test262_runner.py` and focused Python
tests. In the full mem selection with at least two workers, put
`language/comments/S7.4_A5.js` and `language/comments/S7.4_A6.js` each in its
own **early** `-f` chunk. Remove them exactly once from the ordinary chunks;
leave any other members of their former chunk scheduled. Keep the same
bounded pool and `--jobs`, `-a`, `-m`, feature/exclusion logic, baseline
membership, timeout/leak/exit/error rules and `QN_LINT=1` pre-entry calls.
Don't change the quick samples, modes, driver, loops or lint options.

Acceptance for that task:

1. Unit-test exact selected/executable identity preservation and early
   ordering, including single-job, absent-identity, and skipped-identity
   cases. Check that results/errors from either special chunk feed the same
   fail-closed aggregation. Keep artifacts distinguishable per chunk.
2. Verify old/new scheduling on equal bounded work: same per-job variant
   totals summed, exact failing identities when a variant is deliberately
   failed, unchanged compiler diagnostics/rejection, and no loss of real
   clang-cl validations. Run the normal quick gate.
3. Only the coordinator runs the otherwise identical full gate on the
   change. Check 48,773 selected identities, 82,224 variants, 43,003 baseline
   passes and exact comparison of failure identities in each full mode;
   preserve the DLL sample and all other gates. Compare wall and tail times
   to this archive with jobs/build conditions disclosed. Changes in opcode
   coverage or drivers can change the work and confound that comparison.
   **No measured full-suite speedup yet**; the 14.9% result is for the
   bounded pair only.

Don't use byte deduplication to skip lint. Equal bytes here do not prove
equal validation context (source paths, future `#line`/prelude changes,
compiler/options/environment), and skipping calls changes the check under
study. A persistent validator that still checks each original translation
unit before entry might address launch cost more directly, but no such
equivalence or speedup was shown. A separate driver study would need to
coordinate with D1; it is not required for the scheduling change.
