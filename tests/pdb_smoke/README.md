# PDB smoke project

This is a standalone CTest project for the eight A3 risk checks. It deliberately
has no root-`CMakeLists.txt` dependency: the coordinator can later expose it with
one `add_subdirectory(tests/pdb_smoke)` line (or an equivalent external-project
glue line).

`smoke.c` contains named scalar locals, a named `Point` and pointer-to-`Point`, a
16-byte `Pair16` passed and returned by value, stable native and
`#line 10 "fake_source.js"` mappings, a host callback through a function pointer,
and a minimal `DllMain`. `pdb_smoke_host.c` both embeds libtcc and performs the
independent DbgHelp/Windows/ABI checks.

## Exact standalone configure/build/test

Run this PowerShell block from the **worktree root**. It initializes the VS 2022
x64 SDK environment without changing any global installation. The first
configure downloads cv2pdb 0.54 into `build/pdb_smoke/`; its ZIP is pinned to
SHA-256 `b2fc075b0b57fbf6d989bf380d91ba443bec0110b6a3e5a8d4b95a078903e02c`.
Set `-DQN_CV2PDB_DIR=<directory>` to use an existing `cv2pdb.exe` instead.

```powershell
$ErrorActionPreference = "Stop"
$env:QN_DIR = "D:\Projects\qn-wt\A3\out\qn"
$env:TEMP = "D:\Projects\qn-wt\A3\out\tmp"
$env:TMP = $env:TEMP
New-Item -ItemType Directory -Force $env:QN_DIR, $env:TEMP | Out-Null

$vcvars = "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
cmd.exe /d /s /c "`"$vcvars`" >nul && set" | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') {
        [Environment]::SetEnvironmentVariable($matches[1], $matches[2], "Process")
    }
}

cmake -S tests/pdb_smoke -B build/pdb_smoke -G Ninja `
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=clang-cl `
  -DCMAKE_LINKER=lld-link
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cmake --build build/pdb_smoke --parallel 4
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
ctest --test-dir build/pdb_smoke -C Debug --output-on-failure
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
```

For a clean reproduction, remove only `build/pdb_smoke/` before running the
block. All downloaded, generated, and diagnostic artifacts stay below `build/`.
CTest contains `pdb_smoke.01-pdb` through `pdb_smoke.08-abi16` plus A2's
`qn_tcc_mem` test. To run only the risk matrix after building:

```powershell
ctest --test-dir build/pdb_smoke -C Debug -R '^pdb_smoke\.' --output-on-failure
```

Each check is a separate process, so failure of PDB conversion cannot hide an
unwind, SEH, or ABI result. No check is marked expected-failure or skipped.

## PDB diagnostic artifact

The build always runs this equivalent command and saves stdout at
`build/pdb_smoke/artifacts/pdbutil-dump.txt`:

```powershell
llvm-pdbutil dump -all build/pdb_smoke/artifacts/pdb_smoke.pdb `
  > build/pdb_smoke/artifacts/pdbutil-dump.txt
```

With cv2pdb 0.54 and LLVM 22, this command exits 1 after producing partial
stdout: `PDB does not contain the requested image section header type`. The
build preserves that stdout, full stderr in `pdbutil-dump.txt.stderr.txt`, and
the numeric status in `pdbutil-dump.txt.exitcode.txt`; it does not claim the
pdbutil invocation passes. The other stable generated artifacts are
`pdb_smoke.dll` and `pdb_smoke.pdb` in the same directory. Rebuilding target
`pdb_smoke_artifacts` reproduces all five files.
