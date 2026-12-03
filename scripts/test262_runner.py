#!/usr/bin/env python3
"""Run pinned test262 selections with interpreter pass-list no-regression checks.

The baseline is an exact list of ``PASS<TAB>test262/test/...js`` identities.  A
passing identity executed successfully in every applicable strict/non-strict
variant.  Failed and skipped tests are never recorded as passes.  Ordinary
test262 conformance failures are expected data: the upstream run-test262 exit
status 1 is accepted only when its per-chunk memory/variant summary and error
file account for the run exactly.  Crashes, malformed summaries, leaks,
timeouts, and baseline regressions return non-zero from this wrapper.

By default the fixed 300-test sample is run in interp mode.  Use ``--sample
tests/test262_sample_2000.txt`` for the fixed 2000-test sample or ``--all`` for
the complete configured suite.  ``--update-baseline`` is restricted to interp
and replaces the pass list only after a structurally valid run.  Native mem/dll
modes require the qn-run capability executable; unavailable modes are errors,
not passes.  QN_THRESHOLD=0 is set for every mode.
"""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
from dataclasses import dataclass
import os
from pathlib import Path
import re
import subprocess
import sys

from qn_common import (
    MODES,
    QUICKJS_NG_COMMIT,
    ROOT,
    TEST262_COMMIT,
    backend_available,
    find_leaks,
    mode_environment,
    normalized_test_id,
    run_test262_path,
)

QJS_DIR = ROOT / "third_party" / "quickjs-ng"
TEST262_DIR = ROOT / "third_party" / "test262"
CONFIG = QJS_DIR / "test262.conf"
ERROR_ID_RE = re.compile(r"^(test262/test/[^\r\n:]+\.js):(\d+):")
FRONTMATTER_RE = re.compile(r"/\*---(.*?)---\*/", re.DOTALL)


@dataclass(frozen=True)
class Config:
    enabled_features: frozenset[str]
    skipped_features: frozenset[str]
    excludes: tuple[str, ...]


@dataclass(frozen=True)
class Metadata:
    features: frozenset[str]
    flags: frozenset[str]


def parse_config(path: Path = CONFIG) -> Config:
    section = ""
    enabled: set[str] = set()
    skipped: set[str] = set()
    excludes: list[str] = []
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1]
            continue
        if section == "features":
            # Match run-test262 literally: inline comments are NOT stripped.
            # Only bare names, yes, and !tcc (for this clang build) enable a
            # feature; every other value puts it in the skip set.
            name, separator, value = line.partition("=")
            name = name.strip()
            value = value.strip()
            if not separator or value in ("yes", "!tcc"):
                enabled.add(name)
            else:
                skipped.add(name)
        elif section == "exclude":
            pattern = line.replace("\\", "/")
            if pattern:
                excludes.append(pattern)
    return Config(frozenset(enabled), frozenset(skipped), tuple(excludes))


def excluded(test_id: str, config: Config) -> bool:
    decision = False
    for raw_pattern in config.excludes:
        negate = raw_pattern.startswith("!")
        pattern = raw_pattern[1:] if negate else raw_pattern
        if pattern.endswith("/"):
            matches = test_id.startswith(pattern)
        else:
            matches = test_id == pattern
        if matches:
            decision = not negate
    return decision


def yaml_list(frontmatter: str, key: str) -> frozenset[str]:
    match = re.search(rf"(?m)^{re.escape(key)}:\s*(?:\[([^\]]*)\])?\s*$", frontmatter)
    if not match:
        return frozenset()
    if match.group(1) is not None:
        return frozenset(item.strip().strip("'\"") for item in match.group(1).split(",") if item.strip())
    values: list[str] = []
    start = match.end()
    for line in frontmatter[start:].splitlines()[1:]:
        item = re.match(r"^\s+-\s+([^#\s]+)\s*(?:#.*)?$", line)
        if item:
            values.append(item.group(1).strip("'\""))
        elif line.strip() and not line.startswith((" ", "\t")):
            break
        elif line.strip() and not re.match(r"^\s+-", line):
            # A nested mapping belongs to another key, not this sequence.
            if values:
                break
    return frozenset(values)


def metadata_for(test_id: str) -> Metadata:
    path = TEST262_DIR / Path(test_id).relative_to("test262")
    text = path.read_text(encoding="utf-8-sig")
    match = FRONTMATTER_RE.search(text)
    if not match:
        return Metadata(frozenset(), frozenset())
    frontmatter = match.group(1)
    return Metadata(yaml_list(frontmatter, "features"), yaml_list(frontmatter, "flags"))


def variant_count(test_id: str, config: Config, metadata: Metadata | None = None) -> int:
    """Match run-test262 -a: zero means skipped, not a passing test."""
    metadata = metadata_for(test_id) if metadata is None else metadata
    if any(
        feature not in config.enabled_features or feature in config.skipped_features
        for feature in metadata.features
    ):
        return 0
    flags = metadata.flags
    if "module" in flags:
        return 1
    strict = not bool(flags & {"noStrict", "raw"})
    nonstrict = "onlyStrict" not in flags
    return int(strict) + int(nonstrict)


def enumerate_all(config: Config) -> list[str]:
    tests = []
    for path in (TEST262_DIR / "test").rglob("*.js"):
        # enumerate_tests() upstream excludes fixtures; explicit -f lists must
        # apply the same rule themselves.
        if path.name.endswith("_FIXTURE.js"):
            continue
        test_id = "test262/" + path.relative_to(TEST262_DIR).as_posix()
        if not excluded(test_id, config):
            tests.append(test_id)
    return sorted(tests)


def load_selection(path: Path) -> list[str]:
    identities: list[str] = []
    seen: set[str] = set()
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        test_id = normalized_test_id(line)
        if test_id in seen:
            raise ValueError(f"duplicate test identity in {path}: {test_id}")
        seen.add(test_id)
        disk_path = TEST262_DIR / Path(test_id).relative_to("test262")
        if not disk_path.is_file():
            raise ValueError(f"selected test does not exist: {test_id}")
        identities.append(test_id)
    if not identities:
        raise ValueError(f"empty test selection: {path}")
    return sorted(identities)


def load_baseline(path: Path) -> set[str]:
    passes: set[str] = set()
    commit: str | None = None
    for raw in path.read_text(encoding="utf-8").splitlines():
        if raw.startswith("# test262-commit:"):
            commit = raw.split(":", 1)[1].strip()
        elif raw and not raw.startswith("#"):
            status, separator, identity = raw.partition("\t")
            if status != "PASS" or not separator:
                raise ValueError(f"malformed baseline row in {path}: {raw!r}")
            test_id = normalized_test_id(identity)
            if test_id in passes:
                raise ValueError(f"duplicate baseline pass: {test_id}")
            passes.add(test_id)
    if commit != TEST262_COMMIT:
        raise ValueError(f"baseline test262 commit is {commit!r}, expected {TEST262_COMMIT}")
    return passes


def write_baseline(path: Path, passes: set[str], source: str) -> None:
    rows = [
        "# qn-test262-baseline-v1",
        f"# quickjs-ng-commit: {QUICKJS_NG_COMMIT}",
        f"# test262-commit: {TEST262_COMMIT}",
        "# mode: interp; variants: all; identity: PASS<TAB>exact-test262-relative-path",
        f"# source-selection: {source}",
        "# A file is listed only when every applicable executed variant passed; skips are not passes.",
    ]
    rows.extend(f"PASS\t{test_id}" for test_id in sorted(passes))
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(path.suffix + ".tmp")
    temporary.write_text("\n".join(rows) + "\n", encoding="utf-8", newline="\n")
    temporary.replace(path)


def parse_failures(path: Path) -> tuple[set[str], int]:
    failed: set[str] = set()
    rows = 0
    have_header = False
    if not path.exists():
        raise ValueError(f"run-test262 did not create its error output: {path}")
    for raw in path.read_text(encoding="utf-8", errors="replace").splitlines():
        if not raw.strip():
            continue
        match = ERROR_ID_RE.match(raw)
        if match:
            test_id = normalized_test_id(match.group(1))
            failed.add(test_id)
            rows += 1
            have_header = True
            continue
        # run-test262 writes an exception's complete string after its header;
        # embedded newlines therefore produce arbitrary continuation lines.
        # They are data only within such a record.  In particular, a malformed
        # test262 header must not become continuation text after a valid one.
        if not have_header or raw.startswith("test262/test/"):
            raise ValueError(f"unrecognized run-test262 error row: {raw!r}")
    return failed, rows


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    source = parser.add_mutually_exclusive_group()
    source.add_argument(
        "--sample",
        type=Path,
        default=ROOT / "tests" / "test262_sample.txt",
        help="newline-delimited fixed sample (default: tests/test262_sample.txt)",
    )
    source.add_argument("--all", action="store_true", help="run the complete configured test262 suite")
    parser.add_argument("--mode", choices=MODES, default="interp")
    parser.add_argument("--baseline", type=Path, default=ROOT / "tests" / "test262_baseline.txt")
    parser.add_argument("--update-baseline", action="store_true", help="replace baseline with proven interp passes")
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build")
    parser.add_argument("--runner", type=Path, help="run-test262 executable")
    parser.add_argument("--jobs", type=int, default=min(8, os.cpu_count() or 2), help="parallel direct-mode chunks")
    parser.add_argument("--chunk-size", type=int, default=16, help="tests per -f process (default: 16)")
    parser.add_argument("--timeout", type=float, default=0, help="per-chunk timeout in seconds; 0 disables it")
    parser.add_argument(
        "--output-dir", type=Path, default=ROOT / "out" / "test262", help="generated lists/errors/raw output"
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    build_dir = args.build_dir.resolve()
    runner = (args.runner or run_test262_path(build_dir)).resolve()
    if args.jobs <= 0 or args.chunk_size <= 0 or args.timeout < 0:
        print("error: --jobs/--chunk-size must be positive and --timeout non-negative", file=sys.stderr)
        return 2
    if not runner.is_file():
        print(f"error: run-test262 executable not found: {runner}", file=sys.stderr)
        return 2
    if not backend_available(args.mode, build_dir) and not (
        args.mode == "interp" and args.runner is not None
    ):
        print(f"error: requested backend {args.mode!r} is unavailable; not running or claiming a pass", file=sys.stderr)
        return 2
    if args.update_baseline and args.mode != "interp":
        print("error: only the interpreter may create the pass baseline", file=sys.stderr)
        return 2
    if not TEST262_DIR.is_dir():
        print(f"error: pinned test262 content missing: {TEST262_DIR}", file=sys.stderr)
        return 2

    try:
        config = parse_config()
        if args.all:
            selection = enumerate_all(config)
            source_name = "all"
        else:
            selection = load_selection(args.sample.resolve())
            source_name = args.sample.resolve().relative_to(ROOT).as_posix()
            outside = [test_id for test_id in selection if excluded(test_id, config)]
            if outside:
                raise ValueError(f"sample contains configured exclusions, first: {outside[0]}")
        variants = {test_id: variant_count(test_id, config) for test_id in selection}
        baseline = set() if args.update_baseline else load_baseline(args.baseline.resolve())
    except (OSError, ValueError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 2

    output_dir = args.output_dir.resolve()
    output_dir.mkdir(parents=True, exist_ok=True)
    tag = "all" if args.all else args.sample.stem
    list_path = output_dir / f"{tag}.{args.mode}.tests.txt"
    list_path.write_text("\n".join(selection) + "\n", encoding="utf-8", newline="\n")
    # The corpus is qn/third_party/test262, not quickjs-ng/test262.  Preserve
    # upstream's feature/mode config but override only its harness location.
    harness_relative = os.path.relpath(TEST262_DIR / "harness", output_dir).replace(os.sep, "/")
    expected_skipped = sum(1 for count in variants.values() if count == 0)
    executable_tests = [test_id for test_id in selection if variants[test_id] > 0]
    chunks = [executable_tests[index : index + args.chunk_size] for index in range(0, len(executable_tests), args.chunk_size)]
    print(
        f"test262 {TEST262_COMMIT}: {len(selection)} selected identities, "
        f"{sum(variants.values())} expected variants, mode={args.mode}; "
        f"{len(chunks)} direct-mode chunks, {expected_skipped} statically verified skips"
    )
    env = mode_environment(args.mode)
    timeout = args.timeout if args.timeout > 0 else None

    def run_chunk(index: int, tests: list[str]) -> tuple[set[str], int, int, list[str]]:
        """Use -f to avoid upstream's racy Windows directory progress thread."""
        prefix = output_dir / f"{tag}.{args.mode}.chunk-{index:05d}"
        errors_path = Path(str(prefix) + ".errors.txt")
        # The file is loaded before -u truncates it, so it must pre-exist.  Set
        # errorfile through config, not -e: upstream later free()s this pointer,
        # and its CLI -e path incorrectly leaves it pointing into argv.
        errors_path.write_bytes(b"")
        chunk_config = Path(str(prefix) + ".conf")
        chunk_config.write_text(
            f"[config]\nharnessdir={harness_relative}\nerrorfile={errors_path.name}\n",
            encoding="utf-8",
        )
        command = [
            str(runner),
            "-c",
            "quickjs-ng/test262.conf",
            "-c",
            chunk_config.as_posix(),
            "-u",
            "-a",
            "-m",
            "-f",
            *tests,
        ]
        problems: list[str] = []
        try:
            result = subprocess.run(
                command,
                cwd=ROOT / "third_party",
                env=env,
                stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                timeout=timeout,
                check=False,
            )
        except subprocess.TimeoutExpired as error:
            Path(str(prefix) + ".stdout.bin").write_bytes(error.stdout or b"")
            Path(str(prefix) + ".stderr.bin").write_bytes(error.stderr or b"")
            return set(), 0, 0, [f"chunk {index} timed out after {args.timeout} seconds"]
        Path(str(prefix) + ".stdout.bin").write_bytes(result.stdout)
        Path(str(prefix) + ".stderr.bin").write_bytes(result.stderr)
        leaks = find_leaks(result.stdout + b"\n" + result.stderr)
        if leaks:
            problems.append("quickjs-ng leak report: " + b"; ".join(leaks).decode("utf-8", "replace"))
        try:
            failed, error_rows = parse_failures(errors_path)
            unknown = failed.difference(tests)
            if unknown:
                raise ValueError(f"error output contains unselected test: {sorted(unknown)[0]}")
            memory_matches = re.findall(
                rb"Average memory statistics for (\d+) tests:", result.stdout
            )
            if len(memory_matches) != 1:
                raise ValueError(f"expected one memory summary, found {len(memory_matches)}")
            actual_count = int(memory_matches[0])
            expected_count = sum(variants[test_id] for test_id in tests)
            if actual_count != expected_count:
                raise ValueError(f"variant count mismatch: runner={actual_count}, metadata={expected_count}")
            expected_exit = int(error_rows > 0)
            if result.returncode != expected_exit:
                raise ValueError(f"unexpected exit {result.returncode}; error file implies {expected_exit}")
            return failed, error_rows, actual_count, problems
        except ValueError as error:
            problems.append(f"invalid/incomplete chunk result: {error}")
            problems.append("stderr tail: " + result.stderr[-1000:].decode("utf-8", "replace"))
            return set(), 0, 0, problems

    failed: set[str] = set()
    failed_variants = 0
    actual_variants = 0
    problems: list[str] = []
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futures = {pool.submit(run_chunk, index, tests): index for index, tests in enumerate(chunks)}
        for future in as_completed(futures):
            index = futures[future]
            try:
                chunk_failed, chunk_failed_variants, chunk_count, chunk_problems = future.result()
            except Exception as error:
                problems.append(f"chunk {index} harness error: {type(error).__name__}: {error}")
            else:
                failed.update(chunk_failed)
                failed_variants += chunk_failed_variants
                actual_variants += chunk_count
                problems.extend(f"chunk {index}: {problem}" for problem in chunk_problems)
    if problems:
        for problem in problems:
            print(f"FAIL: {problem}", file=sys.stderr)
        return 1

    current_passes = {
        test_id for test_id in selection if variants[test_id] > 0 and test_id not in failed
    }
    print(
        f"Observed: {len(current_passes)} passing identities, {len(failed)} failing identities, "
        f"{expected_skipped} skipped identities ({failed_variants}/{actual_variants} failed variants)"
    )
    if args.update_baseline:
        write_baseline(args.baseline.resolve(), current_passes, source_name)
        print(f"Updated interpreter baseline: {args.baseline} ({len(current_passes)} exact PASS identities)")
        return 0

    selected_set = set(selection)
    regressions = sorted((baseline & selected_set) - current_passes)
    if args.all:
        regressions.extend(sorted(baseline - selected_set))
    if regressions:
        print(f"FAIL: {len(regressions)} interpreter-baseline regressions", file=sys.stderr)
        for test_id in regressions[:50]:
            reason = "failing" if test_id in failed else "skipped/missing"
            print(f"  {test_id} ({reason})", file=sys.stderr)
        if len(regressions) > 50:
            print(f"  ... {len(regressions) - 50} more", file=sys.stderr)
        return 1
    checked = len(baseline & selected_set) if not args.all else len(baseline)
    print(f"Baseline no-regression: PASS ({checked} baseline identities checked; 0 regressions)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
