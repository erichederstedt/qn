#!/usr/bin/env python3
"""Deterministically generate or verify qn's stratified test262 samples.

Strata are the first two directories below test262/test (for example,
built-ins/Array and language/expressions).  Allocation is proportional with a
one-test minimum per stratum where possible.  SHA-256(path + pinned commit)
provides stable, seed-like ordering without random state.  The 300-test sample
is stratified from, and is therefore a subset of, the fixed 2000-test sample.
Only existing, configured, supported tests with at least one executed variant
are candidates.
"""

from __future__ import annotations

import argparse
from collections import defaultdict
import hashlib
import math
from pathlib import Path
import sys

from qn_common import ROOT, TEST262_COMMIT
from test262_runner import TEST262_DIR, enumerate_all, load_selection, metadata_for, parse_config, variant_count

QUICK = ROOT / "tests" / "test262_sample.txt"
FULL = ROOT / "tests" / "test262_sample_2000.txt"


def stratum(test_id: str) -> str:
    parts = test_id.split("/")[2:]
    return "/".join(parts[:2]) if len(parts) >= 2 else parts[0]


def ordered_group(items: list[str]) -> list[str]:
    return sorted(items, key=lambda item: (hashlib.sha256(f"{TEST262_COMMIT}\0{item}".encode()).digest(), item))


def allocate(groups: dict[str, list[str]], count: int) -> dict[str, int]:
    if count > sum(map(len, groups.values())):
        raise ValueError("not enough tests for requested sample")
    if len(groups) > count:
        chosen = set(ordered_group(list(groups))[:count])
        groups = {name: values for name, values in groups.items() if name in chosen}
    total = sum(map(len, groups.values()))
    allocation = {
        name: min(len(values), max(1, math.floor(count * len(values) / total)))
        for name, values in groups.items()
    }
    while sum(allocation.values()) < count:
        candidates = [name for name in groups if allocation[name] < len(groups[name])]
        if not candidates:
            raise AssertionError("sample allocation exhausted")
        # The smallest current share gets the next test (largest-remainder-like
        # proportional filling, with deterministic tie breaking).
        name = min(candidates, key=lambda item: (allocation[item] / len(groups[item]), item))
        allocation[name] += 1
    while sum(allocation.values()) > count:
        candidates = [name for name in groups if allocation[name] > 1]
        if not candidates:
            raise AssertionError("cannot reduce sample allocation")
        name = max(candidates, key=lambda item: (allocation[item] / len(groups[item]), item))
        allocation[name] -= 1
    return allocation


def select(candidates: list[str], count: int) -> list[str]:
    groups: dict[str, list[str]] = defaultdict(list)
    for test_id in candidates:
        groups[stratum(test_id)].append(test_id)
    allocation = allocate(groups, count)
    selected: list[str] = []
    for name, amount in allocation.items():
        selected.extend(ordered_group(groups[name])[:amount])
    if len(selected) != count or len(set(selected)) != count:
        raise AssertionError("stratified selection did not produce exact unique count")
    return sorted(selected)


def expected_samples() -> tuple[list[str], list[str]]:
    config = parse_config()
    candidates = []
    for test_id in enumerate_all(config):
        if variant_count(test_id, config, metadata_for(test_id)) > 0:
            candidates.append(test_id)
    full = select(candidates, 2000)
    quick = select(full, 300)
    return quick, full


def write_sample(path: Path, identities: list[str], description: str) -> None:
    rows = [
        "# qn-test262-sample-v1",
        f"# test262-commit: {TEST262_COMMIT}",
        f"# count: {len(identities)}",
        "# strata: first two directories below test262/test; proportional allocation; SHA-256 stable order",
        f"# {description}",
    ]
    rows.extend(identities)
    path.write_text("\n".join(rows) + "\n", encoding="utf-8", newline="\n")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true", help="verify exact committed content instead of rewriting it")
    args = parser.parse_args()
    try:
        quick, full = expected_samples()
        if args.check:
            actual_quick = load_selection(QUICK)
            actual_full = load_selection(FULL)
            if actual_quick != quick or actual_full != full:
                raise ValueError("committed samples differ from deterministic stratified regeneration")
            if not set(actual_quick).issubset(actual_full):
                raise ValueError("300-test sample is not a subset of the 2000-test sample")
            print(
                f"Samples: PASS ({len(actual_quick)} and {len(actual_full)} unique existing tests; "
                f"{len({stratum(item) for item in actual_quick})} quick strata; exact deterministic match)"
            )
        else:
            write_sample(FULL, full, "Fixed full-check native sample.")
            write_sample(QUICK, quick, "Fixed quick-check sample; subset of test262_sample_2000.txt.")
            print(f"Wrote {QUICK} ({len(quick)} tests, {len({stratum(item) for item in quick})} strata)")
            print(f"Wrote {FULL} ({len(full)} tests, {len({stratum(item) for item in full})} strata)")
    except (OSError, ValueError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
