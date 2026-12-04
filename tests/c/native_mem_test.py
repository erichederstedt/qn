#!/usr/bin/env python3
"""Strict, memory-only positive proof; not an all-mode corpus exemption."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
from qn_common import find_leaks
from qn_js_stats import parse_stats


def run(scenario, mode="mem", *, stats=True, strict=True, lint=True, threshold=0,
        source_dir=None, keep=False):
    env = dict(os.environ)
    env.update(QN_MODE=mode, QN_THRESHOLD=str(threshold), QN_STRICT=str(int(strict)),
               QN_STATS=str(int(stats)), QN_LINT=str(int(lint)), QN_DUMP="0")
    env.setdefault("QN_DIR", str(Path(sys.argv[2]) / "qn-mem-test"))
    if source_dir is not None:
        env["QN_DIR"] = str(source_dir)
    if keep:
        env["QN_KEEP_C"] = "1"
    try:
        proc = subprocess.run([sys.argv[1], scenario], env=env, capture_output=True, timeout=30)
    except subprocess.TimeoutExpired as exc:
        raise AssertionError(f"{scenario}/{mode} timed out:\n"
                             f"{exc.stdout!r}\n{exc.stderr!r}") from exc
    if proc.returncode or find_leaks(proc.stderr + proc.stdout):
        raise AssertionError(f"{scenario}/{mode} exit {proc.returncode}:\n"
                             f"{proc.stdout!r}\n{proc.stderr!r}")
    return proc


def counters(proc, *, compiled, attempts, calls, exceptions, fallbacks):
    stats = parse_stats(proc.stderr)
    expected = dict(compiled_functions=compiled, compile_attempts=attempts,
                    native_calls=calls, native_exceptions=exceptions, fallbacks=fallbacks)
    assert {key: stats[key] for key in expected} == expected, (expected, stats)
    assert sum(stats["fallback_reasons"].values()) == fallbacks, stats
    assert (stats["compile_time_ms"] > 0) == bool(attempts), stats
    print(proc.stdout.decode(), end="")
    print(expected, "compile_time_ms =", stats["compile_time_ms"])
    return stats


def focused():
    interp = run("positive", "interp", stats=False)
    mem = run("positive", "mem", stats=False)
    assert interp.stdout == mem.stdout and interp.stderr == mem.stderr == b"", (interp, mem)
    assert b"addition=42 loop=17 call=11" in mem.stdout, mem
    control = counters(run("positive", "interp"), compiled=0, attempts=0,
                       calls=0, exceptions=0, fallbacks=0)
    assert control["compiled_opcodes"] is None and control["fallback_opcodes"] is None
    native = counters(run("positive"), compiled=10, attempts=10,
                      calls=19, exceptions=7, fallbacks=0)
    # Do not let a call/loop proof silently change opcode or run only a
    # generated leaf. These observations are from successful installs.
    for op in ("add", "add_loc", "lt", "goto8", "if_false8", "call2", "call0"):
        assert native["compiled_opcodes"].get(op, 0) > 0, (op, native)
    assert native["fallback_opcodes"] is None


def exception_order(scenario, expected, *, attempts, calls, exceptions, opcodes):
    interp = run(scenario, "interp", stats=False)
    mem = run(scenario, stats=False)
    assert interp.stdout == mem.stdout and interp.stderr == mem.stderr == b"", (interp, mem)
    assert mem.stdout.splitlines() == expected, mem
    control = counters(run(scenario, "interp"), compiled=0, attempts=0,
                       calls=0, exceptions=0, fallbacks=0)
    assert control["compiled_opcodes"] is None and control["fallback_opcodes"] is None
    native = counters(run(scenario), compiled=attempts, attempts=attempts,
                      calls=calls, exceptions=exceptions, fallbacks=0)
    for op in opcodes:
        assert native["compiled_opcodes"].get(op, 0) > 0, (op, native)
    assert native["fallback_opcodes"] is None


def catchable():
    exception_order("catchable", [
        b"return=[object Object]100000 events=ASIFRBPL",
        b"catchable=original object events=ATCIONxypBRFPL",
    ], attempts=4, calls=5, exceptions=3, opcodes=("call", "call0", "put_arg0", "add"))


def uncatchable():
    exception_order("uncatchable", [
        b"uncatchable=InternalError: interrupted events=ADXILPFRB",
    ], attempts=2, calls=2, exceptions=2, opcodes=("call", "put_arg0", "if_false8", "goto8"))


def rejected():
    proc = run("negative", strict=False)
    stats = counters(proc, compiled=1, attempts=3, calls=1, exceptions=0, fallbacks=3)
    assert stats["fallback_reasons"]["compile_error"] == 2, stats
    assert stats["fallback_reasons"]["unsupported_flow"] == 1, stats
    assert stats["fallback_opcodes"] == {"catch": 1}, stats
    assert stats["compiled_opcodes"] == {"get_arg0": 1, "get_arg1": 1, "sub": 1, "return": 1}, stats
    assert b"qn_lint_invalid" in proc.stderr, proc.stderr
    assert b"qn: broken (compile_error):" in proc.stderr, proc.stderr


def rejected_opcode():
    stats = counters(run("missing_opcode", strict=False),
                     compiled=0, attempts=1, calls=0, exceptions=0, fallbacks=2)
    assert stats["fallback_reasons"]["unsupported_opcode"] == 2, stats
    assert stats["fallback_opcodes"] == {"add": 2} and stats["compiled_opcodes"] is None, stats
    print("unsupported_opcode=2; fallback_opcode.add=2")


def source_artifacts():
    with tempfile.TemporaryDirectory(prefix="qn-artifacts-", dir=sys.argv[2]) as local:
        directory = Path(local)
        stats = counters(run("source_collision", source_dir=directory, keep=True),
                         compiled=1, attempts=1, calls=1, exceptions=0, fallbacks=0)
        assert stats["compiled_opcodes"].get("add") == 1, stats
        assert stats["fallback_opcodes"] is None, stats
        files = sorted(directory.glob("qn_*.c"))
        assert len(files) == 2, files
        old, fresh = files
        assert old.name.endswith("_1.c") and fresh.name == old.name[:-3] + "2.c", files
        assert old.read_bytes() == b"int retained_source_sentinel(void) { return 271; }\r\n"
        assert b"JSValue qn_entry(" in fresh.read_bytes()
        print("retained bytes unchanged; the fresh source contains qn_entry")

        blocked = directory / "not-a-directory"
        blocked.write_bytes(b"not a directory\n")
        proc = run("source_io", strict=False, source_dir=blocked, keep=True)
        stats = counters(proc, compiled=0, attempts=1, calls=0, exceptions=0, fallbacks=2)
        assert stats["fallback_reasons"]["source_io"] == 2, stats
        assert stats["fallback_opcodes"] is None and stats["compiled_opcodes"] is None, stats
        assert proc.stderr.count(b"cannot write generated C in QN_DIR") == 1, proc.stderr
        assert blocked.read_bytes() == b"not a directory\n"
        print("source_io=2; one diagnostic, original bytes unchanged")


def workers():
    counters(run("workers", lint=os.environ.get("QN_LINT") == "1"),
             compiled=4, attempts=4, calls=12, exceptions=0, fallbacks=0)


def threshold():
    stats = counters(run("threshold", strict=False, threshold=1),
                     compiled=1, attempts=1, calls=1, exceptions=0, fallbacks=1)
    assert stats["fallback_reasons"]["threshold"] == 1 and stats["fallback_opcodes"] is None, stats


if __name__ == "__main__":
    {"focused": focused, "rejected": rejected, "workers": workers,
     "threshold": threshold, "catchable": catchable, "uncatchable": uncatchable,
     "rejected_opcode": rejected_opcode, "source_artifacts": source_artifacts}[sys.argv[3]]()
