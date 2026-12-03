#!/usr/bin/env python3
"""Run qn's JavaScript corpus and compare native modes with the interpreter.

The reference is the pinned quickjs-ng qjs executable.  For every native mode,
stdout, stderr, and the numeric exit status are compared as raw values.  The
runner never normalizes newlines or decodes output before comparing it.

``--modes interp,mem`` selects modes explicitly; ``--mode all`` (the default)
runs every available mode and reports any missing qn-run backend as skipped.
An explicit request for an unavailable mode is an error.  Native requests
always include the interpreter reference; native mode may use interpreter
fallback and does not by itself imply any functions were compiled.

Header expectations (near the start of a test):
  // qn: strict            run native code with QN_STRICT=1; fallback is an error
  // qn: min-compiled=N    require QN_STATS to report at least N compiled functions

Expectations are checked only in executed native modes.  In differential runs
a separate qn-run invocation collects QN_STATS for every test and mode,
including interp, without mixing stats into the raw comparison.  An
interpreter-only run needs only qjs and does not check expectations or stats.
Empty selected corpora, non-zero reference exits, timeouts, crashes, quickjs-ng
teardown leak reports, missing/malformed stats and unmet expectations all fail.
Failed reference runs preserve raw artifacts and include bounded diagnostics.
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
from qn_js_stats import format_coverage, parse_stats, summarize_stats

HEADER_RE = re.compile(
    r"^\s*//\s*qn:\s*(strict|min-compiled\s*=\s*([0-9]+))\s*$",
    re.MULTILINE,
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


def parse_modes(value: str) -> list[str]:
    modes = [mode.strip() for mode in value.split(",")]
    if any(mode not in MODES for mode in modes) or len(set(modes)) != len(modes):
        raise argparse.ArgumentTypeError("expected distinct comma-separated modes: interp, mem, dll")
    return modes


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument(
        "--mode",
        choices=(*MODES, "all"),
        default="all",
        help="single mode or all available modes (default: all)",
    )
    selection.add_argument(
        "--modes",
        type=parse_modes,
        metavar="MODE[,MODE...]",
        help="explicit modes from interp,mem,dll (interp is always the reference)",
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
    leaks = find_leaks(result.stdout) + find_leaks(result.stderr)
    if leaks:
        return "quickjs-ng leak report: " + "; ".join(byte_excerpt(line) for line in leaks)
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


def js_environment(mode: str, *, strict: bool = False, stats: bool = False) -> dict[str, str]:
    # Do not let inherited stats pollute the raw streams or inherited strict
    # settings make an unannotated test ineligible for interpreter fallback.
    return dict(mode_environment(mode), QN_STRICT=str(int(strict)), QN_STATS=str(int(stats)))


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
        js_environment("interp"),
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
        "stats": {},
    }
    if problem or not native_modes:
        return record, failures

    runner = find_qn_run(build_dir)
    if runner is None:  # Defensive: availability may change during a run.
        failures.extend(
            Failure(test_id, mode, "qn-run disappeared during testing") for mode in native_modes
        )
        return record, failures
    command = [str(runner), str(test)]

    raw_stderr = {"interp": reference.stderr}
    for mode in native_modes:
        actual = execute(command, js_environment(mode, strict=expectation.strict), timeout, ROOT)
        raw_stderr[mode] = actual.stderr
        problem = execution_problem(actual)
        if problem:
            diagnostics = capture_diagnostics(actual, artifact_dir, test_id, mode)
            failures.append(Failure(test_id, mode, f"{problem}; {diagnostics}"))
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

        record["modes"][mode] = {
            "exit": actual.returncode,
            "stdout_sha256": hashlib.sha256(actual.stdout).hexdigest(),
            "stderr_sha256": hashlib.sha256(actual.stderr).hexdigest(),
            "expectation": "not-requested",
        }

    def collect_stats(mode: str, *, strict: bool = False) -> dict | None:
        result = execute(command, js_environment(mode, strict=strict, stats=True), timeout, ROOT)
        problem = execution_problem(result)
        if not problem:
            # Drop an exact, already observed program prefix if present. In
            # particular qn-run may append the trailer to a line with no LF.
            # Stats-run output never participates in the raw comparison.
            stderr = result.stderr.removeprefix(raw_stderr[mode])
            try:
                return parse_stats(stderr)
            except ValueError as error:
                problem = str(error)
        diagnostics = capture_diagnostics(result, artifact_dir, test_id, f"{mode}.stats")
        failures.append(Failure(test_id, mode, f"QN_STATS=1: {problem}; {diagnostics}"))
        return None

    # The reference remains upstream qjs, not this interpreter-mode telemetry run.
    record["stats"]["interp"] = collect_stats("interp")
    for mode in native_modes:
        mode_record = record["modes"][mode]
        stats = collect_stats(mode, strict=expectation.strict)
        record["stats"][mode] = stats
        if expectation.strict or expectation.min_compiled is not None:
            mode_record["expectation"] = "checked"
        if expectation.strict and stats is not None:
            reasons = stats["fallback_reasons"] or {}
            opcodes = stats["fallback_opcodes"] or {}
            if stats["fallbacks"] or any(reasons.values()) or any(opcodes.values()):
                # Strict can raise a JS exception the program catches. Exit
                # status/parity alone would then miss the attempted fallback.
                failures.append(
                    Failure(
                        test_id,
                        mode,
                        f"strict fallback: QN_STATS reports {stats['fallbacks']} fallback calls "
                        f"(reasons={reasons}, opcodes={opcodes})",
                    )
                )
        if expectation.min_compiled is not None:
            count = stats["compiled_functions"] if stats is not None else None
            mode_record["compiled"] = count  # Retain the schema-1 annotation field.
            if count is not None and count < expectation.min_compiled:
                failures.append(
                    Failure(
                        test_id,
                        mode,
                        f"compiled {count} functions, required {expectation.min_compiled}",
                    )
                )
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

    # Standalone --qjs does not require the separate test262 executable.
    available = ["interp", *(mode for mode in available_modes(build_dir) if mode != "interp")]
    if args.modes is None and args.mode == "all":
        requested = available
        for mode in ("mem", "dll"):
            if mode not in available:
                print(f"SKIP {mode}: backend unavailable (no qn-run capability executable)")
    else:
        requested = args.modes if args.modes is not None else [args.mode]
        for mode in requested:
            if mode not in available:
                print(
                    f"error: requested mode {mode!r} is unavailable; refusing to claim a pass",
                    file=sys.stderr,
                )
                return 2
    native_modes = [mode for mode in requested if mode != "interp"]
    selected = ["interp", *native_modes]

    tests = sorted(tests_root.rglob("*.js"), key=lambda path: path.as_posix())
    if not tests:
        print(f"error: selected corpus is empty: no *.js files under {tests_root}", file=sys.stderr)
        return 2
    print(f"Corpus: {len(tests)} tests; executed modes: {', '.join(selected)}")
    if not native_modes:
        print("Native differential comparison: SKIP (no native backend available/selected)")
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
    coverage_by_mode = summarize_stats(records, selected, len(tests))
    summary = {
        "schema": 1,
        "corpus_count": len(tests),
        "executed_modes": selected,
        "native_modes": native_modes,
        "skipped_modes": [mode for mode in ("mem", "dll") if mode not in available],
        "passed": sum(1 for record in records if record["test"] not in failed_tests),
        "failures": len(failed_tests),
        # Keep coverage a display string for check.py and other schema-1 readers.
        "coverage": format_coverage(coverage_by_mode, interpreter_only=not native_modes),
        "coverage_by_mode": coverage_by_mode,
        "results": records,
    }
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(summary["coverage"])
    print(f"Result: {summary['passed']}/{len(tests)} without harness/differential failures")
    print(f"JSON report: {args.report}")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
