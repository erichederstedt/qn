#!/usr/bin/env python3
"""Build and check qn with one command.

Quick mode (``python scripts/check.py --quick``) configures and builds the Debug
clang-cl/lld-link tree, runs the Python unit tests and CTest, validates the fixed
samples, requires at least 60 JS differential fixtures, runs that corpus and the
300-test test262 sample in every genuinely available backend, and runs
quickjs-ng's own suite in available native backends.  It is intended to finish
in under ten minutes.

Full mode (the default) performs all quick steps, then runs the complete
interpreter and mem test262 suites, the fixed 2000-test dll sample, any
tests/stress corpus, and sets QN_LINT=1 throughout.  Do not confuse this with
the quick check: the full test262 suite is heavy.

Only interp exists in Phase A.  Missing mem/dll capability executables and a
missing optional stress corpus are reported as SKIP, never as passes.  Every
executed build/test command, malformed harness result, baseline regression,
timeout, and quickjs-ng leak report makes this script exit non-zero.  An initial
interpreter pass baseline must already exist; use test262_runner.py
--update-baseline explicitly to create or replace it.
"""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

from qn_common import ROOT, available_modes, find_leaks


MIN_JS_CORPUS = 60


class CheckFailure(RuntimeError):
    pass


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--quick", action="store_true", help="targeted <10 minute check; omit for full test262/stress/lint")
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build")
    parser.add_argument("--jobs", type=int, default=min(8, os.cpu_count() or 2), help="test runner parallelism")
    return parser.parse_args()


def run_step(
    name: str,
    command: list[str],
    *,
    cwd: Path = ROOT,
    env: dict[str, str] | None = None,
) -> None:
    print(f"\n=== {name} ===", flush=True)
    print("+ " + subprocess.list2cmdline(command), flush=True)
    try:
        result = subprocess.run(
            command,
            cwd=cwd,
            env=env,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            check=False,
        )
    except OSError as error:
        raise CheckFailure(f"{name}: could not execute: {error}") from error
    if result.stdout:
        sys.stdout.buffer.write(result.stdout)
        sys.stdout.buffer.flush()
    if result.stderr:
        sys.stderr.buffer.write(result.stderr)
        sys.stderr.buffer.flush()
    leaks = find_leaks(result.stdout + b"\n" + result.stderr)
    if leaks:
        raise CheckFailure(
            f"{name}: quickjs-ng leak report: " + b"; ".join(leaks).decode("utf-8", "replace")
        )
    if result.returncode != 0:
        raise CheckFailure(f"{name}: exit status {result.returncode}")
    print(f"PASS: {name}", flush=True)


def main() -> int:
    args = parse_args()
    if args.jobs <= 0:
        print("error: --jobs must be positive", file=sys.stderr)
        return 2
    build_dir = args.build_dir.resolve()
    env = dict(os.environ)
    env.setdefault("QN_DIR", str(ROOT / "out" / "qn"))
    env["TEMP"] = env.get("TEMP", str(ROOT / "out" / "tmp"))
    env["TMP"] = env.get("TMP", env["TEMP"])
    Path(env["QN_DIR"]).mkdir(parents=True, exist_ok=True)
    Path(env["TEMP"]).mkdir(parents=True, exist_ok=True)
    Path(env["TMP"]).mkdir(parents=True, exist_ok=True)
    if not args.quick:
        env["QN_LINT"] = "1"

    failures: list[str] = []

    def required(name: str, command: list[str], *, cwd: Path = ROOT) -> bool:
        try:
            run_step(name, command, cwd=cwd, env=env)
            return True
        except CheckFailure as error:
            failures.append(str(error))
            print(f"FAIL: {error}", file=sys.stderr, flush=True)
            return False

    configure = [
        "cmake",
        "-S",
        str(ROOT),
        "-B",
        str(build_dir),
        "-G",
        "Ninja",
        "-DCMAKE_BUILD_TYPE=Debug",
        "-DCMAKE_C_COMPILER=clang-cl",
        "-DCMAKE_CXX_COMPILER=clang-cl",
        "-DCMAKE_LINKER=lld-link",
    ]
    if not required("configure (Debug clang-cl/lld-link)", configure):
        return 1
    if not required("build", ["cmake", "--build", str(build_dir)]):
        return 1

    required(
        "Python unit tests",
        [
            sys.executable,
            "-m",
            "unittest",
            "discover",
            "-s",
            str(ROOT / "tests" / "python"),
        ],
    )
    required("CTest", ["ctest", "--test-dir", str(build_dir), "--output-on-failure"])
    required(
        "sample uniqueness/existence/stratification",
        [sys.executable, str(ROOT / "scripts" / "generate_test262_samples.py"), "--check"],
    )

    modes = available_modes(build_dir)
    print("\nAvailable differential/test262 backends: " + (", ".join(modes) or "none"))
    for mode in ("mem", "dll"):
        if mode not in modes:
            print(f"SKIP: {mode} backend is not implemented (no qn-run capability executable)")

    js_report = ROOT / "out" / "js-results.json"
    corpus_count = sum(1 for _ in (ROOT / "tests" / "js").rglob("*.js"))
    print(f"JavaScript corpus size: {corpus_count} (minimum {MIN_JS_CORPUS})")
    if corpus_count < MIN_JS_CORPUS:
        message = (
            f"JavaScript raw differential suite: found {corpus_count} fixtures; "
            f"at least {MIN_JS_CORPUS} are required"
        )
        failures.append(message)
        print(f"FAIL: {message}", file=sys.stderr, flush=True)
    required(
        "JavaScript raw differential suite",
        [
            sys.executable,
            str(ROOT / "scripts" / "run_js_tests.py"),
            "--mode",
            "all",
            "--build-dir",
            str(build_dir),
            "--jobs",
            str(args.jobs),
            "--report",
            str(js_report),
        ],
    )

    upstream_runner = build_dir / "third_party" / "quickjs-ng" / ("run-test262.exe" if os.name == "nt" else "run-test262")
    for mode in ("mem", "dll"):
        if mode not in modes:
            continue
        native_env = dict(env, QN_MODE=mode, QN_THRESHOLD="0", QJS_DUMP_FLAGS="10C000")
        try:
            run_step(
                f"quickjs-ng suite ({mode})",
                [str(upstream_runner), "-c", "tests.conf"],
                cwd=ROOT / "third_party" / "quickjs-ng",
                env=native_env,
            )
        except CheckFailure as error:
            failures.append(str(error))
            print(f"FAIL: {error}", file=sys.stderr, flush=True)

    for mode in modes:
        required(
            f"test262 300-test no-regression sample ({mode})",
            [
                sys.executable,
                str(ROOT / "scripts" / "test262_runner.py"),
                "--mode",
                mode,
                "--build-dir",
                str(build_dir),
                "--jobs",
                str(args.jobs),
                "--timeout",
                "540",
            ],
        )

    if not args.quick:
        for mode in ("interp", "mem"):
            if mode not in modes:
                if mode == "mem":
                    print("SKIP: full test262 mem suite (backend unavailable)")
                continue
            required(
                f"full test262 no-regression suite ({mode})",
                [
                    sys.executable,
                    str(ROOT / "scripts" / "test262_runner.py"),
                    "--all",
                    "--mode",
                    mode,
                    "--build-dir",
                    str(build_dir),
                    "--jobs",
                    str(args.jobs),
                ],
            )
        if "dll" in modes:
            required(
                "test262 2000-test no-regression sample (dll)",
                [
                    sys.executable,
                    str(ROOT / "scripts" / "test262_runner.py"),
                    "--sample",
                    str(ROOT / "tests" / "test262_sample_2000.txt"),
                    "--mode",
                    "dll",
                    "--build-dir",
                    str(build_dir),
                    "--jobs",
                    str(args.jobs),
                ],
            )
        else:
            print("SKIP: test262 2000-test dll sample (backend unavailable)")
        stress = ROOT / "tests" / "stress"
        if stress.is_dir() and any(stress.rglob("*.js")):
            required(
                "stress corpus",
                [
                    sys.executable,
                    str(ROOT / "scripts" / "run_js_tests.py"),
                    "--tests",
                    str(stress),
                    "--mode",
                    "all",
                    "--build-dir",
                    str(build_dir),
                    "--jobs",
                    str(args.jobs),
                    "--report",
                    str(ROOT / "out" / "stress-results.json"),
                ],
            )
        else:
            print("SKIP: stress corpus (tests/stress/**/*.js is not present)")

    print("\n=== Opcode coverage ===")
    try:
        report = json.loads(js_report.read_text(encoding="utf-8"))
        print(report.get("coverage", "unavailable: differential report has no coverage field"))
    except (OSError, ValueError) as error:
        message = f"coverage report unreadable: {error}"
        if js_report.exists():
            failures.append(message)
        print(message)

    if failures:
        print(f"\nCHECK FAILED: {len(failures)} failing step(s)", file=sys.stderr)
        for failure in failures:
            print(f"  - {failure}", file=sys.stderr)
        return 1
    print(f"\nCHECK PASSED ({'quick' if args.quick else 'full'}; all executed steps passed)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
