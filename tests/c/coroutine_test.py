"""Check real policy snapshots from isolated C API activations."""

import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
from qn_js_stats import parse_stats


CASES = {
    "generator": "generator",
    "async_function": "async_function",
    "async_generator": "async_generator",
    "async_eval": "async_function",
    "module_init": "module_init",
}


def check(exe: Path, case: str, reason: str, mode: str, strict: str) -> None:
    env = dict(os.environ, QN_MODE=mode, QN_STRICT=strict, QN_STATS="1",
               QN_THRESHOLD="0", QN_DUMP="0")
    outcome = "refuse" if mode != "interp" and strict == "1" else "allow"
    result = subprocess.run([str(exe), case, outcome], env=env, stdin=subprocess.DEVNULL,
                            capture_output=True, timeout=15, check=False)
    if result.returncode or result.stdout:
        raise ValueError(
            f"exit {result.returncode}; stdout={result.stdout!r}; stderr={result.stderr!r}"
        )
    prefix = b"qn_stats:\n"
    preamble, *blocks = result.stderr.replace(b"\r\n", b"\n").split(prefix)
    # Before any calls, after each initial call, and after its catch or resumes.
    counts = [0, 0, 0, 0, 0] if mode == "interp" else [0, 1, 1, 2, 2]
    if preamble or len(blocks) != len(counts):
        raise ValueError(f"expected only five stats snapshots, got {result.stderr!r}")
    for index, (block, count) in enumerate(zip(blocks, counts, strict=True)):
        stats = parse_stats(prefix + block)
        if any(stats[key] != 0 for key in ("compiled_functions", "compile_attempts",
                                           "native_calls", "native_exceptions")):
            raise ValueError(f"snapshot {index} unexpectedly reports native work: {stats}")
        reasons = {k: v for k, v in (stats["fallback_reasons"] or {}).items() if v}
        if stats["fallbacks"] != count or reasons != ({reason: count} if count else {}):
            raise ValueError(f"snapshot {index} expected {count} {reason} fallback(s): {stats}")


def main() -> int:
    _, exe, mode, strict = sys.argv
    failures = 0
    for case, reason in CASES.items():
        try:
            check(Path(exe).resolve(), case, reason, mode, strict)
        except (ValueError, subprocess.TimeoutExpired) as exc:
            print(f"{mode} strict={strict} {case}: {exc}", file=sys.stderr)
            failures += 1
    if not failures:
        print(f"{mode} strict={strict}: all {len(CASES)} isolated activations passed")
    return int(bool(failures))


if __name__ == "__main__":
    raise SystemExit(main())
