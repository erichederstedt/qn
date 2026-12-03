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

Pending A2.

## PDB

Pending A3.
