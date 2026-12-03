#!/usr/bin/env python3
"""Compile/decode qn fixtures, upstream JS files, and the fixed 2000 test262 IDs.

The primary pass uses qjs autodetection for qn fixtures and the existing
metadata-driven grammar for upstream/test262. Legacy qn Script cases are also
forced to Script in a separate pass, not counted as new primary inputs.
No JS is executed. Expected parse rejections have no bytecode; runtime and
resolution negatives are compiled only. Function counts describe analyzed
bytecode (roots and nested functions), not native compilation or execution.
"""

from __future__ import annotations

import argparse
from collections import Counter, defaultdict
from dataclasses import dataclass, replace
import json
import os
from pathlib import Path
import re
import subprocess
import sys

from qn_common import ROOT, find_leaks, find_qn_run, normalized_test_id


@dataclass(frozen=True)
class Case:
    suite: str
    path: str
    mode: str
    negative: str
    script_supplement: bool = False


_RESULT = re.compile(r"qn-decode-result (\d+) (script|strict|module|unknown) ([a-z_]+) (\d+) (\d+)")
_REJECT = re.compile(r"qn-decode-reject (\d+) ([a-z_]+) ([a-z0-9_-]+) (-?\d+)")

# QuickJS's stack-size pass ignores dead code it didn't eliminate. B2 does
# not guess a depth for such bytes. Pin exceptions to individual functions'
# diagnostics and total accepted/rejected counts, not to a whole suite. Key
# each pin by requested mode and include the actual grammar in the signature.
DEAD_BYTECODE = {
    "tests/js/generators_async/02_generator_delegation.js": {
        "auto": ("module", (2, 1), (("unreachable", "undefined", 75),)),
        "script": ("script", (2, 1), (("unreachable", "undefined", 77),)),
    },
    "third_party/quickjs-ng/tests/test_language.js": {
        "auto": ("script", (171, 2), (
            ("unreachable", "return_undef", 166),
            ("unreachable", "return_undef", 251),
        )),
    },
    "third_party/test262/test/language/expressions/async-arrow-function/try-return-finally-reject.js": {
        "script": ("script", (3, 1), (("unreachable", "undefined", 37),)),
    },
}

# The pinned engine's test262_errors.txt already records a failure in both
# modes: the parse-negative body compiles. Analyze it, but report the parser
# discrepancy separately from accepted positive inputs and expected negatives.
KNOWN_PARSER_MISMATCH = "third_party/test262/test/language/expressions/in/private-field-invalid-assignment-target.js"


def describe(suite: str, path: Path) -> Case:
    identity = path.relative_to(ROOT).as_posix()
    frontmatter = re.search(rb"/\*---(.*?)---\*/", path.read_bytes(), re.S)
    if not frontmatter and suite == "test262":
        raise ValueError(f"{identity}: missing test262 frontmatter")
    front = frontmatter[1].decode("utf-8") if frontmatter else ""
    flags = set()
    negative = ""
    header = re.search(r"^flags:", front, re.M)
    if header:
        flag_list = re.match(r"\s*\[([^\]]*)\]", front[header.end() :])
        if not flag_list:
            raise ValueError(f"{identity}: cannot parse flags")
        flags = {flag.strip() for flag in flag_list[1].split(",")}
    header = re.search(r"^negative:[ \t]*\r?\n((?:[ \t]+[^\n]*\n)+)", front, re.M)
    if header:
        fields = dict(re.findall(r"^[ \t]*(phase|type):[ \t]*(\w+)[ \t]*\r?$", header[1], re.M))
        negative = fields.get("phase", "")
        if negative not in {"parse", "early", "resolution", "runtime"} or not fields.get("type"):
            raise ValueError(f"{identity}: cannot parse negative phase/type")
        if negative in {"parse", "early"} and fields["type"] != "SyntaxError":
            raise ValueError(f"{identity}: unsupported parse-negative error type")
    elif re.search(r"^negative:", front, re.M):
        raise ValueError(f"{identity}: cannot parse negative metadata")

    if "module" in flags or path.suffix == ".mjs":
        mode = "module"
    elif "onlyStrict" in flags:
        if flags & {"noStrict", "raw"}:
            raise ValueError(f"{identity}: contradictory strict flags")
        mode = "strict"
    elif suite == "upstream" and "qjs:no-detect-module" not in flags:
        # Match the local upstream runner's auto grammar. Its detect_module/3
        # fixture specifically requires an import followed by bad module
        # syntax, so don't let the probe's failure fall back to Script there.
        mode = "module" if identity.endswith("/detect_module/3.js") else "auto"
    else:
        mode = "script"
    if suite == "qn":
        # B3 passes only the filename to qjs/qn-run. Don't infer grammar from
        # frontmatter or the absence of imports: qjs's probe also accepts
        # ordinary sources as modules. Keep B2's Script selection separately;
        # .mjs and metadata that already selected a different grammar are
        # ineligible, not "expected" Script syntax failures.
        return Case(suite, identity, "auto", negative, script_supplement=mode == "script")
    return Case(suite, identity, mode, negative)


def supplemental_cases(primary: list[Case]) -> list[Case]:
    return [replace(case, mode="script", script_supplement=False)
            for case in primary if case.script_supplement]


def cases() -> list[Case]:
    result = []
    for suite, root, minimum in (
        ("qn", ROOT / "tests/js", 60),
        ("upstream", ROOT / "third_party/quickjs-ng/tests", 131),
    ):
        paths = sorted([*root.rglob("*.js"), *root.rglob("*.mjs")])
        if len(paths) < minimum:
            raise ValueError(f"{suite}: expected at least {minimum} JS files, found {len(paths)}")
        result.extend(describe(suite, path) for path in paths)

    sample = ROOT / "tests/test262_sample_2000.txt"
    identities = [line for line in sample.read_text(encoding="utf-8").splitlines()
                  if line and not line.startswith("#")]
    if len(identities) != 2000 or len(set(identities)) != 2000:
        raise ValueError("the fixed test262 sample must have 2000 distinct inputs")
    for identity in identities:
        if normalized_test_id(identity) != identity:
            raise ValueError(f"non-canonical test262 identity: {identity!r}")
        result.append(describe("test262", ROOT / "third_party" / identity))
    if len({case.path for case in result}) != len(result):
        raise ValueError("the primary sweep must have distinct input identities")
    requests = {(case.path, case.mode) for case in result + supplemental_cases(result)}
    pinned = {(path, mode) for path, modes in DEAD_BYTECODE.items() for mode in modes}
    missing = (pinned | {(KNOWN_PARSER_MISMATCH, "script")}) - requests
    if missing:
        details = ", ".join(f"{path} (--{mode})" for path, mode in sorted(missing))
        raise ValueError(f"pinned exceptions not selected: {details}")
    return result


def classify(case: Case, mode: str, reason: str, accepted: int,
             rejected: list[tuple[str, str, int]]) -> str:
    counts = (accepted, len(rejected))
    if case.path in DEAD_BYTECODE:
        signature = (mode, counts, tuple(sorted(rejected)))
        if (reason == "analysis" and not case.negative
                and signature == DEAD_BYTECODE[case.path].get(case.mode)):
            return "analysis_deferred"
        # Fail on changes in the signature or counts rather than silently
        # treating less traversal (or an out-of-date exception) as current.
        return "unexpected"
    if case.path == KNOWN_PARSER_MISMATCH:
        if (case.mode == mode == "script" and reason == "ok"
                and case.negative == "parse" and counts == (3, 0)):
            return "parser_deferred"
        return "unexpected"
    if case.negative in {"parse", "early"}:
        return "no_bytecode" if reason == "syntax_error" else "unexpected"
    return "accepted" if reason == "ok" else "unexpected"


def run_batch(exe: Path, batch: list[Case]) -> list[dict]:
    mode = batch[0].mode
    env = dict(os.environ, QN_DUMP="0")
    result = subprocess.run(
        [str(exe), "--decode-only", f"--{mode}", "--", *(case.path for case in batch)],
        cwd=ROOT, env=env, stdin=subprocess.DEVNULL, capture_output=True, timeout=60, check=False,
    )
    leaks = find_leaks(result.stdout + b"\n" + result.stderr)
    if leaks or result.returncode not in (0, 1):
        raise ValueError(f"qn-run exit {result.returncode} or leak: {result.stderr[-2048:]!r} {leaks!r}")

    records = []
    rejected = []
    for line in result.stdout.decode("ascii").splitlines():
        if match := _REJECT.fullmatch(line):
            index, reason, opcode, pc = match.groups()
            if int(index) != len(records):
                raise ValueError(f"out-of-order rejection: {line!r}")
            rejected.append((reason, opcode, int(pc)))
            continue
        match = _RESULT.fullmatch(line)
        if not match or len(records) >= len(batch):
            raise ValueError(f"unexpected qn-run output: {line!r}")
        case = batch[len(records)]
        index, actual_mode, reason, accept_n, reject_n = match.groups()
        accept_n, reject_n = int(accept_n), int(reject_n)
        expected_modes = {mode}
        if mode == "auto":
            expected_modes = {"module"} if case.path.endswith(".mjs") else {"script", "module"}
        if (int(index) != len(records) or reject_n != len(rejected)
                or (reason == "ok" and (not accept_n or reject_n))
                or (reason == "analysis" and not reject_n)
                or (reason not in {"ok", "analysis"} and (accept_n or reject_n))
                or (actual_mode not in expected_modes and actual_mode != "unknown")
                or (actual_mode == "unknown" and reason in {"ok", "analysis", "syntax_error"})):
            raise ValueError(f"{case.path}: inconsistent status: {line!r}")
        records.append(dict(path=case.path, suite=case.suite, mode=actual_mode,
                            negative=case.negative,
                            result=classify(case, actual_mode, reason, accept_n, rejected),
                            reason=reason, accepted_functions=accept_n,
                            rejected_functions=reject_n, rejections=rejected))
        rejected = []
    if (len(records) != len(batch) or rejected
            or result.returncode != int(any(row["reason"] != "ok" for row in records))):
        raise ValueError(f"incomplete/inconsistent qn-run results: {len(records)}/{len(batch)}; "
                         f"exit {result.returncode}, stderr {result.stderr[-2048:]!r}")
    if any(row["result"] == "unexpected" for row in records) and result.stderr:
        print(f"qn-run diagnostics for --{mode} batch starting {batch[0].path}: "
              f"{result.stderr[-4096:]!r}", file=sys.stderr)
    return records


def run_pass(exe: Path, selected: list[Case], label: str) -> list[dict]:
    groups = defaultdict(list)
    for case in selected:
        groups[case.suite, case.mode].append(case)
    records = []
    # Bound argument length on Windows and isolate per-file engine state.
    for group in groups.values():
        for i in range(0, len(group), 64):
            batch = group[i : i + 64]
            try:
                records.extend(run_batch(exe, batch))
            except (ValueError, OSError, subprocess.TimeoutExpired) as exc:
                raise ValueError(f"{label} batch starting {batch[0].path}: {exc}") from exc
    return records


def summarize(label: str, rows: list[dict]) -> dict:
    statuses = dict(sorted(Counter(row["result"] for row in rows).items()))
    modes = dict(sorted(Counter(row["mode"] for row in rows).items()))
    negatives = dict(sorted(Counter(row["negative"] for row in rows if row["negative"]).items()))
    accepted = sum(row["accepted_functions"] for row in rows)
    rejected = sum(row["rejected_functions"] for row in rows)
    print(f"{label}: {len(rows)} inputs {statuses}, modes {modes}, negatives {negatives}; "
          f"functions accepted={accepted} rejected={rejected}")
    return dict(inputs=len(rows), statuses=statuses, modes=modes, negatives=negatives,
                accepted_functions=accepted, rejected_functions=rejected)


def print_findings(label: str, rows: list[dict]) -> None:
    for row in rows:
        if row["result"] not in {"accepted", "no_bytecode"}:
            print(f"{label} {row['result']} {row['path']} ({row['mode']}): "
                  f"{row['reason']} {row['rejections']}; "
                  f"functions accepted={row['accepted_functions']} rejected={row['rejected_functions']}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qn-run", type=Path, default=find_qn_run(ROOT / "build"))
    parser.add_argument("--report", type=Path, default=ROOT / "out" / "decode-sweep.json")
    args = parser.parse_args()
    if not args.qn_run or not args.qn_run.is_file():
        parser.error("built qn-run not found; supply --qn-run")
    exe = args.qn_run.resolve()

    try:
        selected = cases()
        records = run_pass(exe, selected, "primary")
        supplemental = run_pass(exe, supplemental_cases(selected), "supplemental Script")
    except (ValueError, OSError) as exc:
        print(f"decode sweep failed: {exc}", file=sys.stderr)
        return 1

    print(f"primary: {len(records)} distinct inputs")
    summary = {
        suite: summarize(f"primary {suite}", [row for row in records if row["suite"] == suite])
        for suite in ("qn", "upstream", "test262")
    }
    not_applicable = [case.path for case in selected if case.suite == "qn" and not case.script_supplement]
    supplemental_label = "supplemental qn (forced Script)"
    supplemental_summary = summarize(supplemental_label, supplemental)
    if not_applicable:
        print(f"{supplemental_label}: {len(not_applicable)} qn inputs not eligible")
    print_findings("primary", records)
    print_findings("supplemental Script", supplemental)

    # Preserve summary/inputs as the primary evidence; never add the
    # supplemental bytecode or paths to primary totals.
    report = dict(schema=2, summary=summary, inputs=records,
                  supplemental=dict(mode="script", summary=supplemental_summary,
                                    inputs=supplemental, not_applicable=not_applicable))
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"decode results: {args.report}")
    return int(any(row["result"] == "unexpected" for row in records)
               or any(row["result"] == "unexpected" for row in supplemental))


if __name__ == "__main__":
    raise SystemExit(main())
