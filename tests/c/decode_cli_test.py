"""Focused tests of qn-run's decode protocol, module grammar, and opt-in dump."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile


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
