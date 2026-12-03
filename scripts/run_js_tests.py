#!/usr/bin/env python3
"""Run qn's JavaScript corpus and compare native modes with the interpreter.

The reference is the pinned quickjs-ng qjs executable.  For every native mode,
stdout, stderr, and the numeric exit status are compared as raw values.  The
runner never normalizes newlines or decodes output before comparing it.

``--mode all`` runs every genuinely available mode and clearly skips backends
for which no qn-run capability executable exists.  Explicitly requesting an
unavailable mem/dll backend is an error, not a successful no-op.  In this phase
that normally means only the interpreter reference is run.

Header expectations (near the start of a test):
  // qn: strict            run native code with QN_STRICT=1; fallback is an error
  // qn: min-compiled=N    require QN_STATS to report at least N compiled functions

Expectations are checked only in an actually executed native backend.  A second
native invocation collects QN_STATS so statistics text cannot contaminate the
raw differential streams.  Interpreter-only runs report those checks as
skipped, never as passed.  Empty selected corpora, non-zero reference exits,
timeouts, crashes, quickjs-ng teardown leak reports, missing statistics, and
unmet expectations all produce a non-zero exit status.  Failed reference runs
preserve raw stdout/stderr artifacts and include bounded diagnostics in failures.
"""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys

from qn_common import (
    MODES,
    ROOT,
    available_modes,
    find_leaks,
    find_qn_run,
    mode_environment,
    qjs_path,
)

HEADER_RE = re.compile(
    r"^\s*//\s*qn:\s*(strict|min-compiled\s*=\s*([0-9]+))\s*$",
    re.MULTILINE,
)
COMPILED_PATTERNS = (
    re.compile(r"(?im)^\s*compiled(?:\s+functions|\s+function count)?\s*[:=]\s*(\d+)\s*$"),
    re.compile(r"(?im)^\s*compiled_functions\s*[:=]\s*(\d+)\s*$"),
    re.compile(r'(?im)^\s*"compiled(?:_functions)?"\s*:\s*(\d+)\s*,?\s*$'),
)


@dataclass(frozen=True)
class Expectation:
    strict: bool = False
    min_compiled: int | None = None


@dataclass
class Execution:
    returncode: int | None
    stdout: bytes
    stderr: bytes
    timed_out: bool = False


@dataclass
class Failure:
    test: str
    mode: str
    message: str


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument(
        "--mode",
        choices=(*MODES, "all"),
        default="all",
        help="backend to run (default: all genuinely available backends)",
    )
    parser.add_argument("--qjs", type=Path, help="interpreter qjs executable")
    parser.add_argument("--tests", type=Path, default=ROOT / "tests" / "js", help="corpus root")
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build")
    parser.add_argument("--timeout", type=float, default=30.0, help="seconds per process")
    parser.add_argument("--jobs", type=int, default=min(8, os.cpu_count() or 2))
    parser.add_argument(
        "--report",
        type=Path,
        default=ROOT / "out" / "js-results.json",
        help="JSON summary (raw mismatch artifacts go beside it)",
    )
    return parser.parse_args()


def expectation_for(path: Path) -> Expectation:
    # Headers are deliberately bounded: a string later in a test cannot turn
    # into an instruction to the harness.
    prefix = path.read_bytes()[:16384].decode("utf-8", errors="strict")
    strict = False
    minimum: int | None = None
    for match in HEADER_RE.finditer(prefix):
        if match.group(1) == "strict":
            strict = True
        else:
            value = int(match.group(2))
            if minimum is not None and value != minimum:
                raise ValueError(f"conflicting min-compiled headers in {path}")
            minimum = value
    return Expectation(strict, minimum)


def execute(command: list[str], env: dict[str, str], timeout: float, cwd: Path) -> Execution:
    try:
        result = subprocess.run(
            command,
            cwd=cwd,
            env=env,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            timeout=timeout,
            check=False,
        )
        return Execution(result.returncode, result.stdout, result.stderr)
    except subprocess.TimeoutExpired as error:
        return Execution(
            None,
            error.stdout or b"",
            error.stderr or b"",
            timed_out=True,
        )


def execution_problem(result: Execution) -> str | None:
    if result.timed_out:
        return "process timed out"
    leaks = find_leaks(result.stdout + b"\n" + result.stderr)
    if leaks:
        return "quickjs-ng leak report: " + b"; ".join(leaks).decode("utf-8", "replace")
    if result.returncode != 0:
        return f"process exited with status {result.returncode}"
    return None


def byte_excerpt(data: bytes, limit: int = 512) -> str:
    """Render bounded diagnostics without altering the raw comparison bytes."""
    excerpt = repr(data[:limit])
    if len(data) > limit:
        excerpt += f"... ({len(data)} bytes total)"
    return excerpt


def capture_diagnostics(
    result: Execution,
    artifact_dir: Path,
    test_id: str,
    mode: str,
) -> str:
    """Preserve raw failed-process streams and return printable diagnostics."""
    for stream in ("stdout", "stderr"):
        save_artifact(artifact_dir, test_id, mode, stream, getattr(result, stream))
    return (
        f"stdout={byte_excerpt(result.stdout)}; stderr={byte_excerpt(result.stderr)}; "
        f"raw artifacts={artifact_dir}"
    )


def compiled_count(result: Execution) -> int | None:
    text = (result.stdout + b"\n" + result.stderr).decode("utf-8", "replace")
    values: list[int] = []
    for pattern in COMPILED_PATTERNS:
        values.extend(int(match.group(1)) for match in pattern.finditer(text))
    if not values:
        return None
    if any(value != values[0] for value in values):
        raise ValueError(f"conflicting compiled counts: {values}")
    return values[0]


def short_hash(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()[:16]


def save_artifact(directory: Path, test: str, mode: str, stream: str, data: bytes) -> None:
    safe_name = test.replace("/", "__")
    directory.mkdir(parents=True, exist_ok=True)
    (directory / f"{safe_name}.{mode}.{stream}").write_bytes(data)


def run_one(
    test: Path,
    test_id: str,
    native_modes: list[str],
    qjs: Path,
    build_dir: Path,
    timeout: float,
    artifact_dir: Path,
) -> tuple[dict, list[Failure]]:
    failures: list[Failure] = []
    expectation = expectation_for(test)
    reference = execute(
        [str(qjs), str(test)],
        mode_environment("interp"),
        timeout,
        ROOT,
    )
    problem = execution_problem(reference)
    if problem:
        failures.append(
            Failure(
                test_id,
                "interp",
                problem + "; " + capture_diagnostics(reference, artifact_dir, test_id, "interp"),
            )
        )

    record = {
        "test": test_id,
        "strict": expectation.strict,
        "min_compiled": expectation.min_compiled,
        "reference": {
            "exit": reference.returncode,
            "stdout_sha256": hashlib.sha256(reference.stdout).hexdigest(),
            "stderr_sha256": hashlib.sha256(reference.stderr).hexdigest(),
        },
        "modes": {},
    }
    if problem:
        return record, failures

    for mode in native_modes:
        runner = find_qn_run(build_dir)
        if runner is None:  # Defensive: availability may change during a run.
            failures.append(Failure(test_id, mode, "qn-run disappeared during testing"))
            continue
        env = mode_environment(mode, strict=expectation.strict)
        actual = execute([str(runner), str(test)], env, timeout, ROOT)
        problem = execution_problem(actual)
        if problem:
            failures.append(Failure(test_id, mode, problem))
        if actual.returncode != reference.returncode:
            failures.append(
                Failure(
                    test_id,
                    mode,
                    f"exit mismatch: interp={reference.returncode}, {mode}={actual.returncode}",
                )
            )
        for stream in ("stdout", "stderr"):
            expected_bytes = getattr(reference, stream)
            actual_bytes = getattr(actual, stream)
            if actual_bytes != expected_bytes:
                save_artifact(artifact_dir, test_id, "interp", stream, expected_bytes)
                save_artifact(artifact_dir, test_id, mode, stream, actual_bytes)
                failures.append(
                    Failure(
                        test_id,
                        mode,
                        f"raw {stream} mismatch: interp sha256={short_hash(expected_bytes)}, "
                        f"{mode} sha256={short_hash(actual_bytes)}; artifacts={artifact_dir}",
                    )
                )

        mode_record = {
            "exit": actual.returncode,
            "stdout_sha256": hashlib.sha256(actual.stdout).hexdigest(),
            "stderr_sha256": hashlib.sha256(actual.stderr).hexdigest(),
            "expectation": "not-requested",
        }

        if expectation.strict or expectation.min_compiled is not None:
            stats_result = execute(
                [str(runner), str(test)],
                mode_environment(mode, strict=expectation.strict, stats=True),
                timeout,
                ROOT,
            )
            stats_problem = execution_problem(stats_result)
            if stats_problem:
                failures.append(Failure(test_id, mode, "stats run: " + stats_problem))
            if stats_result.returncode != 0:
                failures.append(
                    Failure(
                        test_id,
                        mode,
                        f"strict/stats run exited {stats_result.returncode}; "
                        "strict fallback or test execution failed",
                    )
                )
            if expectation.min_compiled is not None:
                try:
                    count = compiled_count(stats_result)
                except ValueError as error:
                    failures.append(Failure(test_id, mode, str(error)))
                    count = None
                if count is None and not stats_result.timed_out:
                    failures.append(
                        Failure(
                            test_id,
                            mode,
                            "QN_STATS=1 did not provide an unambiguous compiled-function count",
                        )
                    )
                elif count is not None and count < expectation.min_compiled:
                    failures.append(
                        Failure(
                            test_id,
                            mode,
                            f"compiled {count} functions, required {expectation.min_compiled}",
                        )
                    )
                mode_record["compiled"] = count
            mode_record["expectation"] = "checked"
        record["modes"][mode] = mode_record
    return record, failures


def main() -> int:
    args = parse_args()
    build_dir = args.build_dir.resolve()
    qjs = (args.qjs or qjs_path(build_dir)).resolve()
    tests_root = args.tests.resolve()
    if args.timeout <= 0 or args.jobs <= 0:
        print("error: --timeout and --jobs must be positive", file=sys.stderr)
        return 2
    if not qjs.is_file():
        print(f"error: interpreter executable not found: {qjs}", file=sys.stderr)
        return 2
    if not tests_root.is_dir():
        print(f"error: corpus directory not found: {tests_root}", file=sys.stderr)
        return 2

    available = available_modes(build_dir)
    if args.mode == "all":
        selected = available
        native_modes = [mode for mode in selected if mode != "interp"]
        for mode in ("mem", "dll"):
            if mode not in available:
                print(f"SKIP {mode}: backend unavailable (no qn-run capability executable)")
    else:
        if args.mode not in available and not (args.mode == "interp" and qjs.is_file()):
            print(
                f"error: requested mode {args.mode!r} is unavailable; refusing to claim a pass",
                file=sys.stderr,
            )
            return 2
        selected = [args.mode]
        native_modes = [] if args.mode == "interp" else [args.mode]

    tests = sorted(tests_root.rglob("*.js"), key=lambda path: path.as_posix())
    if not tests:
        print(f"error: selected corpus is empty: no *.js files under {tests_root}", file=sys.stderr)
        return 2
    if "interp" not in selected:
        # A native-only request still needs its interpreter reference.
        selected.insert(0, "interp")
    print(f"Corpus: {len(tests)} tests; executed modes: {', '.join(selected) or 'none'}")
    if not native_modes:
        print("Native differential comparison: SKIP (no native backend available/selected)")
        if tests:
            print("Strict/min-compiled expectations: SKIP (not checked by an interpreter-only run)")

    records: list[dict] = []
    failures: list[Failure] = []
    artifact_dir = args.report.resolve().parent / "js-diffs"
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futures = {
            pool.submit(
                run_one,
                test,
                test.relative_to(tests_root).as_posix(),
                native_modes,
                qjs,
                build_dir,
                args.timeout,
                artifact_dir,
            ): test
            for test in tests
        }
        for future in as_completed(futures):
            test = futures[future]
            try:
                record, test_failures = future.result()
            except Exception as error:  # A harness error must never be a pass.
                failures.append(Failure(str(test), "harness", f"{type(error).__name__}: {error}"))
            else:
                records.append(record)
                failures.extend(test_failures)

    records.sort(key=lambda item: item["test"])
    failures.sort(key=lambda item: (item.test, item.mode, item.message))
    for failure in failures:
        print(f"FAIL {failure.mode} {failure.test}: {failure.message}", file=sys.stderr)

    failed_tests = {failure.test for failure in failures}
    summary = {
        "schema": 1,
        "corpus_count": len(tests),
        "executed_modes": selected,
        "native_modes": native_modes,
        "skipped_modes": [mode for mode in ("mem", "dll") if mode not in available],
        "passed": sum(1 for record in records if record["test"] not in failed_tests),
        "failures": len(failed_tests),
        "coverage": "unavailable: full-corpus QN_STATS collection requires a native backend",
        "results": records,
    }
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(f"Result: {summary['passed']}/{len(tests)} without harness/differential failures")
    print(f"JSON report: {args.report}")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
