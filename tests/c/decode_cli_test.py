"""Focused tests of qn-run's decode protocol, module grammar, and opt-in dump."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile


def test_locked_reads(cwd, run):
    import msvcrt

    # One full read, followed by a locked range. Both the prefix and the
    # whole file compile, so treating a read error as EOF can false-pass.
    boundary = 8192
    root = cwd / "locked-root.js"
    dep = cwd / "locked-dep.js"
    mod = cwd / "locked-import.js"
    root.write_bytes(b"function prefix() {}\r\n".ljust(boundary, b" ")
                     + b"/* binary \x1a marker */\r\nfunction tail() {}\r\n")
    dep.write_bytes(b"export const prefix = 1;\r\n".ljust(boundary, b" ")
                    + b"export const tail = 2;\r\n")
    mod.write_bytes(b"import { prefix } from './locked-dep.js';\r\n"
                    b"export function root() { return prefix; }\r\n")

    for mode, entry, locked, success, failure in (
        ("--script", root, root, b"script ok 3 0", b"unknown io_error 0 0"),
        ("--module", mod, dep, b"module ok 2 0", b"module dependency_error 0 0"),
    ):
        with locked.open("r+b", buffering=0) as f:
            length = f.seek(0, os.SEEK_END) - boundary
            f.seek(boundary)
            msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, length)
            try:
                rejected = run("--decode-only", mode, entry.name)
            finally:
                f.seek(boundary)
                msvcrt.locking(f.fileno(), msvcrt.LK_UNLCK, length)
        unlocked = run("--decode-only", mode, entry.name)
        assert unlocked.returncode == 0 and not unlocked.stderr, unlocked
        assert unlocked.stdout.splitlines() == [b"qn-decode-result 0 " + success], unlocked
        assert rejected.returncode == 1, rejected
        assert rejected.stdout.splitlines() == [b"qn-decode-result 0 " + failure], rejected


def test_rejected_parent(cwd, run):
    # The pinned compiler leaves a dead undefined in this generator's
    # try/finally. Its child is in the rejected function's own constant pool.
    (cwd / "rejected-parent.js").write_text(
        '''const trace = [];
function* rejectedParent() {
  function visitedChild(y) { return y + 1; }
  try {
    const x = yield "a";
    yield x;
    return "inner-return";
  } finally {
    trace.push("inner-finally");
  }
}
throw 'must not run';
''',
        encoding="utf-8",
    )
    result = run("--decode-only", "--script", "rejected-parent.js", dump=True)
    assert result.returncode == 1, result
    rejected, summary = result.stdout.splitlines()
    assert rejected.startswith(b"qn-decode-reject 0 unreachable undefined "), result
    assert summary == b"qn-decode-result 0 script analysis 2 1", result
    assert b"nesting 1): rejectedParent" in result.stderr, result
    assert b"rejectedParent: unreachable" in result.stderr, result
    assert b"nesting 2): visitedChild" in result.stderr, result


def main() -> None:
    exe = Path(sys.argv[1]).resolve()
    build = Path(sys.argv[2]).resolve()

    with tempfile.TemporaryDirectory(prefix="decode-cli-", dir=build) as temp:
        cwd = Path(temp)

        def run(*args: str, dump: bool = False) -> subprocess.CompletedProcess:
            env = dict(os.environ, QN_DUMP=str(int(dump)), QN_MODE="mem",
                       QN_STRICT="0", QN_STATS="0", QN_THRESHOLD="0", QJS_DUMP_FLAGS="10C000")
            return subprocess.run([str(exe), *args], cwd=cwd, env=env,
                                  stdin=subprocess.DEVNULL, capture_output=True, timeout=30)

        functions = ("function parent(x) { function never(y) { return y + 1; }"
                     " return never(x); }\n")
        (cwd / "no run.js").write_text(functions + "throw 'must not run';", encoding="utf-8")
        raw = run("--decode-only", "--script", "no run.js")
        assert raw.returncode == 0 and not raw.stderr, raw
        assert raw.stdout.splitlines() == [b"qn-decode-result 0 script ok 3 0"], raw
        dump = run("--decode-only", "--script", "no run.js", dump=True)
        assert dump.returncode == 0 and dump.stdout == raw.stdout, dump
        for needle in (b"nesting 1): parent", b"nesting 2): never",
                       b"max_depth=", b"get_arg0", b"depth="):
            assert needle in dump.stderr, dump

        # A dependency may be compiled for resolution, but nothing is linked
        # (the import doesn't exist), evaluated, or counted in the root tree.
        (cwd / "dep.js").write_text("export function dep() {} throw 'no';", encoding="utf-8")
        (cwd / "mod.js").write_text(
            "import { absent } from './dep.js';\nexport " + functions + "throw 'no';",
            encoding="utf-8",
        )
        mod = run("--decode-only", "--module", str(cwd / "mod.js"))
        assert mod.returncode == 0 and not mod.stderr, mod
        assert mod.stdout.splitlines() == [b"qn-decode-result 0 module ok 3 0"], mod
        wrong_grammar = run("--decode-only", "--script", "mod.js", "no run.js")
        assert wrong_grammar.returncode == 1, wrong_grammar
        assert wrong_grammar.stdout.splitlines() == [
            b"qn-decode-result 0 script syntax_error 0 0",
            b"qn-decode-result 1 script ok 3 0",
        ], wrong_grammar
        (cwd / "dep.js").write_text("function (", encoding="utf-8")
        bad_dep = run("--decode-only", "--module", "mod.js")
        assert bad_dep.returncode == 1, bad_dep
        assert bad_dep.stdout.splitlines() == [b"qn-decode-result 0 module dependency_error 0 0"], bad_dep

        leaked_or_missing = run("--decode-only", "--script", "does-not-exist.js")
        assert leaked_or_missing.returncode == 1, leaked_or_missing
        assert leaked_or_missing.stdout.splitlines() == [
            b"qn-decode-result 0 unknown io_error 0 0",
        ], leaked_or_missing
        usage = run("--decode-only")
        assert usage.returncode == 2 and b"usage:" in usage.stderr, usage

        if os.name == "nt":
            test_locked_reads(cwd, run)
        test_rejected_parent(cwd, run)

        # Exercise the normal (non-sweep) entry only to compare opt-in dump
        # against B1 execution output and status.
        (cwd / "call.js").write_text(
            "function called(x) { return x + 1; } console.log(called(41));",
            encoding="utf-8",
        )
        normal = run("--script", "call.js")
        normal_dump = run("--script", "call.js", dump=True)
        assert normal.returncode == normal_dump.returncode == 0, (normal, normal_dump)
        assert normal.stdout.splitlines() == [b"42"] and not normal.stderr, normal
        assert normal.stdout == normal_dump.stdout, normal_dump
        assert b"qn dump (call): called" in normal_dump.stderr, normal_dump


if __name__ == "__main__":
    main()
