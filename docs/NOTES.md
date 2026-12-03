# Technical notes

## Toolchain

Recorded 2026-12-03 on Windows x64 (CMake system version 10.0.26200). All tools except Ninja were already installed. Ninja was installed per-user, non-interactively, with `winget install --id Ninja-build.Ninja --exact --scope user --silent --accept-package-agreements --accept-source-agreements --disable-interactivity`; no administrator action was required.

| Component | Exact version |
| --- | --- |
| CMake / CTest | 4.2.1 |
| Ninja | 1.13.2 |
| clang-cl | 22.1.7, LLVM commit `a255c1ed36a1d06f79bd2633ba9f8d900153007c` |
| lld-link | 22.1.7, LLVM commit `a255c1ed36a1d06f79bd2633ba9f8d900153007c` |
| llvm-pdbutil | 22.1.7 |
| Python | 3.14.3 |
| Git | 2.45.2.windows.1 |
| Visual Studio developer environment | VS 2022 Community 17.14.29, MSVC toolset 14.44.35207 (`cl` 19.44.35225) |
| Windows SDK | 10.0.28000.0 |

### quickjs-ng pin

- Latest GitHub release at project start: **v0.18.0**, published 2026-11-01T09:53:09Z.
- Release tag commit: **`d7215b0ad3fc2c562e8317fd9bca058fd4863804`** (confirmed with `git ls-remote https://github.com/quickjs-ng/quickjs.git refs/tags/v0.18.0`).
- Source: `https://codeload.github.com/quickjs-ng/quickjs/tar.gz/refs/tags/v0.18.0`; SHA-256 `28bcd89aa3683fd2a946537e5ce3f11cc46b5cbf3383c7561aaef3df5ff9f1dd`.
- `third_party/quickjs-ng/` contains the unmodified files from that release archive, not a submodule and without a nested `.git` directory. A no-index comparison against the extracted archive reported no differences. Upstream's `.gitmodules` metadata for the separate, optional test262 checkout is retained; no test262 submodule is checked out.

### Build and test configuration

Run from the VS 2022 x64 developer environment (`C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat`) with the per-user WinGet Links directory on `PATH`. The acceptance configuration is:

```text
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_LINKER=lld-link
cmake --build build
ctest --test-dir build --output-on-failure
```

The root build adds `/Zi` and `/DEBUG`; generated executables have PDBs (including `qjs_cli.pdb`, `qjsc.pdb`, and `run-test262.pdb`). quickjs-ng's `qjs` library is compiled with `ENABLE_DUMPS`. Its suite runner enables `JS_DUMP_LEAKS`, `api-test` uses `JS_ABORT_ON_LEAKS`, and the `quickjs-ng.cli-leak-check` CTest sets `QJS_DUMP_FLAGS=10C000` (`JS_ABORT_ON_LEAKS`). Tests were run with `QN_DIR=D:\Projects\qn-wt\A1\out\qn` and `TEMP=TMP=D:\Projects\qn-wt\A1\out\tmp`.

Results on 2026-12-03: configure **passed**, build **passed** (23 Ninja steps on the initial build), and CTest **passed 4/4** (`quickjs-ng.api`, `quickjs-ng.lre`, `quickjs-ng.suite`, `quickjs-ng.cli-leak-check`; 0 failed). A direct suite run reported **`Result: 0/122 errors, 9 excluded`**, exit 0, with no leak reports. The separate test262 suite is A5 scope and was not run in A1.

## TinyCC

### Pinned source and integration

- Upstream: `https://repo.or.cz/tinycc.git`, branch `mob`.
- Pin: `79ba990875c3c316f8cd06672896063e38f40887` (commit date
  2026-11-28, subject `2 reverts & 1 small fix`), version `0.9.28rc`.
  `TCC_GITHASH` embeds the full pin in the built compiler.
- The 562 tracked files under `third_party/tinycc/` came from that checkout
  (the upstream `.git` directory is not vendored). A3 subsequently made one
  source change, mirrored by
  `patches/tinycc/0001-line-directive-names-following-line.patch`.
  Every source edit must continue to have an equivalent patch there.
- TinyCC is LGPL-2.1-or-later; its `COPYING` and `RELICENSING` files are kept
  with the source.
- `cmake/tinycc.cmake` is the tracked integration entry point.  It defines
  `qn_tcc` (alias `qn::tcc`), `qn_tcc_cli`, `qn_tcc_runtime`, and, with
  `BUILD_TESTING`, `qn_tcc_mem_test`.  It does not require changes to the root
  `CMakeLists.txt` while that file is owned by A1.
- The build uses `ONE_SOURCE=1`, `TCC_TARGET_X86_64`, `TCC_TARGET_PE`, and
  `CONFIG_TCC_PREDEFS=0`.  The last setting deliberately reads vendored
  `include/tccdefs.h` directly and avoids a host `c2str` generation step.

### A3 patch notes: `#line` numbering

- Upstream set `file->line_num = n` while parsing `#line n`; consuming the
  directive's newline then incremented it, so the following source line was
  reported as `n + 1`. The A3 patch stores `n - 1` and preserves `total_lines`
  accounting. With it, the required `#line 10 "fake_source.js"` maps the next
  declaration to line 10, not 11.
- This is one time-boxed A3 fix attempt. It fixes preprocessing/debug line
  numbering only; no unwind, SEH, or ABI source changes were needed. The patch
  has not yet been submitted upstream.

### Reproducible standalone build and test (Windows x64)

Tested with clang-cl 22.1.7, CMake 4.2.1, and Visual Studio's Ninja 1.12.1.
The temporary standalone harness is under `build/` and is not tracked.  Run
this exact PowerShell block from the worktree root; removing `build/tcc`
makes the configure/build directory clean without deleting the harness.

```powershell
$ErrorActionPreference = "Stop"
$env:QN_DIR = "$PWD\out\qn"       # D:\Projects\qn-wt\A2\out\qn in A2
$env:TEMP = "$PWD\out\tmp"        # D:\Projects\qn-wt\A2\out\tmp in A2
$env:TMP = $env:TEMP
New-Item -ItemType Directory -Force $env:QN_DIR, $env:TEMP, build\tcc-harness | Out-Null
@'
cmake_minimum_required(VERSION 3.25)
project(qn_tinycc_standalone C)
set(BUILD_TESTING ON CACHE BOOL "" FORCE)
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/tinycc.cmake")
'@ | Set-Content -Encoding ascii build\tcc-harness\CMakeLists.txt

$vcvars = "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
cmd.exe /d /s /c "`"$vcvars`" >nul && set" | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') {
        [Environment]::SetEnvironmentVariable($matches[1], $matches[2], "Process")
    }
}
$env:PATH = "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;$env:PATH"
Remove-Item -Recurse -Force build\tcc -ErrorAction SilentlyContinue
cmake -S build\tcc-harness -B build\tcc -G Ninja -DCMAKE_C_COMPILER=clang-cl -DCMAKE_BUILD_TYPE=Debug
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cmake --build build\tcc --parallel 4
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
```

Products:

- `build/tcc/tinycc/libtcc.lib`: static COFF archive; its object reports
  `Format: COFF-x86-64`, `Machine: IMAGE_FILE_MACHINE_AMD64 (0x8664)`.
- `build/tcc/tinycc/runtime/tcc.exe`: native x86_64 Windows compiler.
- `build/tcc/tinycc/runtime/include/`: generic and Win32 TCC headers plus
  `tcclib.h`.
- `build/tcc/tinycc/runtime/lib/libtcc1.a`: compiler runtime containing the
  arithmetic, atomic, alloca, coverage, stack-probe, EXE/DLL CRT, default
  `DllMain`, and Win32 exception support objects.
- Separate `runmain.o`, `bt-exe.o`, `bt-log.o`, `bt-dll.o`, and `bcheck.o`,
  plus `kernel32.def`, `msvcrt.def`, `user32.def`, `gdi32.def`, and
  `ws2_32.def` in the same `lib/` directory.

As in upstream's PE build, `libtcc1.a` and the support `.o` files contain
**ELF64 x86-64 objects** (`TCC_TARGET_PE` uses `ELF_OBJ_ONLY`); they are not
MSVC-compatible COFF objects.  TCC consumes those objects and writes the final
PE32+ AMD64 EXE/DLL.  `libtcc.lib` itself is a clang-cl COFF static library.

Run the required in-memory test and its CTest registration:

```powershell
& .\build\tcc\tinycc\tcc_mem_test.exe .\build\tcc\tinycc\runtime
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
# Expected: tcc_mem_test: qn_mem_test(19, 23) = 58
ctest --test-dir build\tcc -C Debug --output-on-failure
# Expected: 1/1 qn_tcc_mem passed, exit 0
```

Useful format/runtime inventory checks:

```powershell
llvm-readobj --file-headers .\build\tcc\tinycc\libtcc.lib
llvm-readobj --file-headers .\build\tcc\tinycc\runtime\lib\libtcc1.a
& .\build\tcc\tinycc\runtime\tcc.exe -v
Get-ChildItem .\build\tcc\tinycc\runtime\lib
```

For an embedding executable, call `tcc_set_lib_path(state, runtime_dir)` to
select the staged runtime.  The memory test does this before selecting
`TCC_OUTPUT_MEMORY`; a statically linked libtcc otherwise derives `{B}` from
the embedding executable's directory, not from `tcc.exe`.

### `TCC_OUTPUT_DLL`: runtime, imports, and minimal entry point

With normal runtime linking, `pe_add_runtime` selects `_dllstart` from
`dllcrt1.o`, resolves `DllMain` (the default no-op implementation is in
`dllmain.o`), runs constructors/destructors, and makes `libtcc1.a` and the
`msvcrt`, `kernel32`, `user32`, and `gdi32` definition files available.
Those definition files do **not** force imports by themselves: a probe DLL
exporting only `int answer(void) { return 42; }` had no import table.  Imports
are emitted for symbols actually referenced.  Any used runtime/include files
must remain in the staged `{B}/include` and `{B}/lib` layout while compiling;
the resulting DLL does not need `libtcc.lib` or `tcc.exe` at load time.

For qn's preferred minimal DLL, pass `-nostdlib -Wl,-entry=DllMain` (through
`tcc_set_options`, or the equivalent CLI options) and generate this entry in
the C source:

```c
int DllMain(void *instance, unsigned long reason, void *reserved)
{
    (void)instance; (void)reason; (void)reserved;
    return 1;
}
```

This bypasses CRT startup, constructors/destructors, `libtcc1.a`, and default
system libraries.  The probe DLL had `ImportTableRVA: 0x0`,
`ImportTableSize: 0x0`, loaded with `LoadLibrary`, and its exported `answer`
returned 42.  On x64 there is one calling convention, so no `__stdcall`
annotation is needed (and this header-free source deliberately avoids Windows
headers).  Code in this mode must not require CRT startup and must define or
explicitly link every external symbol it uses.

### `memcpy` / `memset` findings

A local 64-byte-plus-tail struct with a partial initializer produced an
undefined `memset` reference.  With normal DLL runtime linking, the generated
DLL imported exactly `msvcrt.dll!memset` and its probe returned the expected
23.  With `-nostdlib`, supplying a standard x64 `memset` implementation in the
generated source made the same probe import-free; it loaded and returned 23.
Therefore qn's no-import generated prelude should supply `memset` (and should
supply `memcpy` for generated/explicit uses) with the platform `size_t` ABI,
rather than assuming that scalar-only C needs no memory routines.

The pinned x86_64 backend defines `TCC_TARGET_NATIVE_STRUCT_COPY`.  Struct
assignment, a 64-byte-plus-tail by-value argument, and a by-value return all
used inline copies in the probes; their only implicit external memory symbol
was `memset`, and no implicit `memcpy` was observed.  Bounds-checked/generic
paths can instead call memory helpers, so bounds checking should not be
combined with the no-import prelude without providing those helpers too.
No upstream modification was needed for these results.

## PDB

### A3 standalone smoke matrix

The standalone project and its exact clean PowerShell configure/build/test
commands are in `tests/pdb_smoke/README.md`. The essential commands are:

```text
cmake -S tests/pdb_smoke -B build/pdb_smoke -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=clang-cl -DCMAKE_LINKER=lld-link
cmake --build build/pdb_smoke --parallel 4
ctest --test-dir build/pdb_smoke -C Debug --output-on-failure
```

On 2026-12-03 with clang-cl/lld-link/llvm-pdbutil 22.1.7, the pinned TinyCC,
and cv2pdb 0.54, all eight checks passed. CTest also passed A2's `qn_tcc_mem`
(9/9 tests total). No check is skipped or marked expected-failure.

| # | Result | Evidence |
|---|---|---|
| 1 | PASS | `SymGetModuleInfo64` reported `SymType == SymPdb` (3) and the existing, matched `pdb_smoke.pdb` selected by `SymLoadModuleEx`. |
| 2 | PASS | One byte inside the functions, `SymGetLineFromAddr64` returned `pdb_smoke.c:200` and `fake_source.js:10`, both displacement 1. |
| 3 | PASS | Recursive `SymSearch` found all six required local names (`local_i`, `local_d`, `local_u`, `point_local`, `point_ptr`, `pair_local`; mask `0x3f`). |
| 4 | PASS | `SymGetTypeInfo` exposed `Point.x`, `Point.y`, and `Point.tag` through both the direct local and pointer-to-struct local. |
| 5 | PASS | `RtlLookupFunctionEntry` returned the correct module entry at the entry and entry+1 of all seven exported probe functions. |
| 6 | PASS | A `StackWalk64` in the host callback walked through `stack_probe`, `check_stack_walk`, and reached `main`. |
| 7 | PASS | Host `__try/__except` caught `0xE051A3` raised in the callback across `exception_probe`. |
| 8 | PASS | The 16-byte two-64-bit-field `Pair16` matched clang-cl for a direct call/return and for a libtcc call to a clang-cl callback followed by a libtcc return. |

### Integration facts and limitations

- TinyCC implements `-g.pdb` by emitting DWARF and running `cv2pdb.exe`; it
  does not write PDB itself. The standalone configure downloads the pinned
  cv2pdb 0.54 ZIP into `build/pdb_smoke/` with SHA-256 verification. `-g.pdb`
  must be set **before** `tcc_set_output_type`, because output setup allocates
  the DWARF state only when debugging is already enabled. Reversing that order
  crashed `tcc_debug_start` in the initial harness.
- Eager DbgHelp loading is required for this test: with
  `SYMOPT_DEFERRED_LOADS`, check 1 initially reported `SymDeferred` and the
  stack walk lacked symbols. `SymEnumSymbolsForAddr` did not enumerate this
  cv2pdb PDB's lexical locals; recursive `SymSearch` with
  `SYMSEARCH_ALLITEMS` did.
- At the exact entry address of a function following another function, the PDB
  also has a row for the preceding function's closing line. The line check
  deliberately probes at entry+1, where the declared logical line is correct.
  D2 should account for this shared-boundary behavior when placing JS line
  rows and should repeat the check on real qn DLLs.
- `llvm-pdbutil dump -all` produces partial stdout but exits 1 with `PDB does
  not contain the requested image section header type` for the cv2pdb 0.54
  PDB. This is a diagnostic-reader limitation, not hidden as a passing
  pdbutil invocation. Stable reproduction creates
  `build/pdb_smoke/artifacts/pdbutil-dump.txt` (stdout),
  `pdbutil-dump.txt.stderr.txt` (full stderr), and
  `pdbutil-dump.txt.exitcode.txt` (numeric status). Rebuild target
  `pdb_smoke_artifacts` to reproduce them; `dump -symbols` and `dump -types`
  were also used successfully during diagnosis.
- Check 8 establishes parity for the exercised 16-byte layout and both call
  directions, not for every possible aggregate ABI. The PDB also degrades the
  callback parameter's function-pointer type to `int**` in pdbutil output;
  required named locals and `Point`/`Pair16` fields are present.
