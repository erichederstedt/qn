"""Parse qn-run's stderr QN_STATS trailer and summarize the JS corpus probes."""

from __future__ import annotations

from collections import Counter
import math
import re


SCALARS = (
    "compiled_functions",
    "compile_attempts",
    "native_calls",
    "native_exceptions",
    "fallbacks",
    "compile_time_ms",
)
HISTOGRAMS = {
    "fallback.": "fallback_reasons",
    "compiled_opcode.": "compiled_opcodes",
    "fallback_opcode.": "fallback_opcodes",
}
STAT_LINE = re.compile(rb"([A-Za-z_][\w-]*(?:\.[\w-]+)*):[ \t]*([0-9]+(?:\.[0-9]+)?)[ \t]*")


def parse_stats(stderr: bytes) -> dict:
    """Require one B1 summary, not arbitrary counts in the JS program's output.

    Optional compiled_opcode.<name> and fallback_opcode.<name> integer rows
    are distinct histograms. B1 emits neither; None means no rows reported,
    not an observed zero. Fallback reasons are never interpreted as opcodes.
    """
    lines = stderr.splitlines()
    headers = [i for i, line in enumerate(lines) if line == b"qn_stats:"]
    if not headers:
        raise ValueError("missing qn_stats: trailer on stderr")
    if len(headers) != 1:
        raise ValueError("multiple qn_stats: trailers on stderr")

    counters: dict[str, int | float] = {}
    for line in lines[headers[0] + 1 :]:
        if not line.strip():
            continue
        match = STAT_LINE.fullmatch(line)
        if not match:
            raise ValueError(f"malformed qn_stats row: {line[:128]!r}")
        key = match[1].decode("ascii")
        if key in counters:
            raise ValueError(f"duplicate qn_stats counter {key!r}")
        if key == "compile_time_ms":
            value = float(match[2])
            if not math.isfinite(value):
                raise ValueError("nonfinite qn_stats compile_time_ms")
            counters[key] = value
        else:
            if b"." in match[2]:
                raise ValueError(f"qn_stats counter {key!r} must be an integer")
            counters[key] = int(match[2])
    for key in ("compiled_functions", "fallbacks"):
        if key not in counters:
            raise ValueError(f"qn_stats missing required counter {key!r}")

    stats: dict = {key: counters.get(key) for key in SCALARS}
    for prefix, name in HISTOGRAMS.items():
        stats[name] = {
            key[len(prefix) :]: value for key, value in counters.items() if key.startswith(prefix)
        } or None
    return stats


def summarize_stats(records: list[dict], modes: list[str], corpus_count: int) -> dict:
    coverage = {}
    for mode in modes:
        samples = [record["stats"].get(mode) for record in records]
        samples = [sample for sample in samples if sample is not None]
        totals: dict = {"stats_tests": len(samples), "corpus_count": corpus_count}
        for key in SCALARS:
            values = [sample[key] for sample in samples]
            totals[key] = sum(values) if values and None not in values else None
        for name in HISTOGRAMS.values():
            histograms = [sample[name] for sample in samples if sample[name] is not None]
            histogram = Counter()
            for counts in histograms:
                histogram.update(counts)
            totals[name] = dict(sorted(histogram.items())) if histograms else None
            totals[f"{name}_reports"] = len(histograms)
        coverage[mode] = totals
    return coverage


def format_coverage(coverage: dict, *, interpreter_only: bool) -> str:
    if interpreter_only:
        return "QN_STATS coverage: not collected in an interpreter-only run"
    lines = ["QN_STATS coverage (separate qn-run executions):"]
    for mode, totals in coverage.items():
        reports = totals["stats_tests"]
        counts = f"{reports}/{totals['corpus_count']} tests reported"
        if not reports:
            lines.append(f"  {mode}: {counts}; no valid QN_STATS")
            continue
        native_calls = totals["native_calls"]
        lines.append(
            f"  {mode}: {counts}; compiled functions={totals['compiled_functions']}, "
            f"native calls={native_calls if native_calls is not None else 'unreported'}, "
            f"fallbacks={totals['fallbacks']}"
        )
        for name in HISTOGRAMS.values():
            histogram = totals[name]
            label = name.replace("_", " ")
            if histogram is None:
                detail = "unreported" if name == "fallback_reasons" else "uninstrumented"
            else:
                detail = ", ".join(f"{key}={value}" for key, value in histogram.items())
                measured = totals[f"{name}_reports"]
                if measured != reports:
                    detail += f" ({measured}/{reports} stats reports)"
            lines.append(f"    {label}: {detail}")
    return "\n".join(lines)
