"""Exercise the sweep's separate grammar passes and exact exception pins."""

from contextlib import redirect_stderr, redirect_stdout
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
from decode_sweep import Case, describe, main, run_batch
from qn_common import ROOT, find_qn_run


GENERATOR = "tests/js/generators_async/02_generator_delegation.js"
OVERFLOW = "tests/js/arithmetic/01_integer_overflow.js"
WITH = "tests/js/eval_dynamic/04_with.js"


def replay(mode, reason, accepted, diagnostics=(), *, stderr=b""):
    output = "".join(f"qn-decode-reject 0 {line}\n" for line in diagnostics)
    output += f"qn-decode-result 0 {mode} {reason} {accepted} {len(diagnostics)}\n"
    return subprocess.CompletedProcess([], int(reason != "ok"), output.encode(), stderr)


def replay_row(case, result):
    with patch("decode_sweep.subprocess.run", return_value=result):
        [row] = run_batch(Path("qn-run.exe"), [case])
    return row


class DecodeSweepCountsTest(unittest.TestCase):
    def test_pinned_exceptions_require_exact_function_counts(self):
        test262 = "third_party/test262/test/language/expressions/"
        cases = (
            ("qn", GENERATOR, "auto", "module", 2, ("unreachable undefined 75",)),
            ("qn", GENERATOR, "script", "script", 2, ("unreachable undefined 77",)),
            ("upstream", "third_party/quickjs-ng/tests/test_language.js", "auto", "script", 171,
             ("unreachable return_undef 251", "unreachable return_undef 166")),
            ("test262", test262 + "async-arrow-function/try-return-finally-reject.js",
             "script", "script", 3, ("unreachable undefined 37",)),
            ("test262", test262 + "in/private-field-invalid-assignment-target.js",
             "script", "script", 3, ()),
        )
        for suite, path, requested, actual, count, diagnostics in cases:
            for delta in (-1, 0, 1):
                with self.subTest(path=path, requested=requested, reported=count + delta):
                    case = Case(suite, path, requested, "" if diagnostics else "parse")
                    reason = "analysis" if diagnostics else "ok"
                    expected = "analysis_deferred" if diagnostics else "parser_deferred"
                    row = replay_row(case, replay(actual, reason, count + delta, diagnostics))
                    self.assertEqual(row["result"], expected if delta == 0 else "unexpected")

    def test_generator_pin_cannot_move_between_passes(self):
        for requested, actual, pc in (("auto", "module", 77), ("auto", "script", 77),
                                      ("script", "script", 75)):
            with self.subTest(requested=requested, actual=actual, pc=pc):
                case = Case("qn", GENERATOR, requested, "")
                row = replay_row(case, replay(actual, "analysis", 2, (f"unreachable undefined {pc}",)))
                self.assertEqual(row["result"], "unexpected")

    def test_only_declared_parse_or_early_syntax_errors_have_no_bytecode(self):
        for requested, actual in (("auto", "module"), ("script", "script")):
            for negative in ("", "parse", "early", "runtime", "resolution"):
                case = Case("qn", "tests/js/example.js", requested, negative)
                for reason in ("ok", "syntax_error", "dependency_error"):
                    with self.subTest(requested=requested, negative=negative, reason=reason):
                        row = replay_row(case, replay(actual, reason, int(reason == "ok")))
                        expected = "unexpected"
                        if negative in {"parse", "early"}:
                            if reason == "syntax_error":
                                expected = "no_bytecode"
                        elif reason == "ok":
                            expected = "accepted"
                        self.assertEqual(row["result"], expected)


class DecodeSweepPassTest(unittest.TestCase):
    def setUp(self):
        out = ROOT / "out"
        out.mkdir(exist_ok=True)
        temp = tempfile.TemporaryDirectory(prefix="decode-sweep-test-", dir=out)
        self.addCleanup(temp.cleanup)
        self.directory = Path(temp.name)

    def qn_runner(self):
        exe = find_qn_run(Path.cwd()) or find_qn_run(ROOT / "build")
        self.assertIsNotNone(exe, "build qn-run before testing (use the CMake build directory or build/)")
        return exe.resolve()

    def run_sweep(self, exe, selected):
        report_path = self.directory / "result.json"
        report_path.unlink(missing_ok=True)
        argv = ["decode_sweep.py", "--qn-run", str(exe), "--report", str(report_path)]
        stdout, stderr = io.StringIO(), io.StringIO()
        with (patch("decode_sweep.cases", return_value=selected), patch.object(sys, "argv", argv),
              redirect_stdout(stdout), redirect_stderr(stderr)):
            status = main()
        report = json.loads(report_path.read_text(encoding="utf-8")) if report_path.exists() else None
        return status, report, stdout.getvalue(), stderr.getvalue()

    def write_case(self, name, source):
        path = self.directory / name
        path.write_text(source, encoding="utf-8")
        return describe("qn", path)

    def test_compiles_execution_and_forced_script_grammar_separately(self):
        exe = self.qn_runner()
        ordinary = [describe("qn", ROOT / identity) for identity in (OVERFLOW, WITH)]
        module_source = "export const sentinel = 42; throw 'must not run';\n"
        module = self.write_case("module only.mjs", module_source)
        declared_module = self.write_case("declared.js", "/*---\nflags: [module]\n---*/\n" + module_source)
        status, report, stdout, stderr = self.run_sweep(exe, [*ordinary, module, declared_module])
        self.assertEqual(status, 0, (stdout, stderr))
        primary = report["inputs"]
        supplemental = report["supplemental"]
        self.assertEqual(len(primary), 4)
        self.assertEqual({row["path"]: row["mode"] for row in primary},
                         {OVERFLOW: "module", WITH: "script", module.path: "module",
                          declared_module.path: "module"})
        self.assertEqual(report["summary"]["qn"]["accepted_functions"], 4)
        self.assertEqual(supplemental["not_applicable"], [module.path, declared_module.path])
        self.assertEqual([(row["path"], row["mode"]) for row in supplemental["inputs"]],
                         [(OVERFLOW, "script"), (WITH, "script")])
        self.assertEqual(supplemental["summary"]["accepted_functions"], 2)

        # The function count is one in either grammar. The decoded root CFG
        # is not the same, which is why the autodetected pass matters.
        for mode, blocks in (("auto", 3), ("script", 1)):
            result = subprocess.run(
                [str(exe), "--decode-only", f"--{mode}", "--", OVERFLOW],
                cwd=ROOT, env=dict(os.environ, QN_DUMP="1"), stdin=subprocess.DEVNULL,
                capture_output=True, timeout=30, check=True,
            )
            self.assertIn(f" blocks={blocks} ".encode(), result.stderr)

    def test_positive_js_script_failure_is_not_an_expected_parse_negative(self):
        case = self.write_case("unmarked.js", "export const value = 42; throw 'must not run';")
        status, report, stdout, stderr = self.run_sweep(self.qn_runner(), [case])
        self.assertEqual(status, 1, (stdout, stderr))
        [primary] = report["inputs"]
        [script] = report["supplemental"]["inputs"]
        self.assertEqual((primary["mode"], primary["result"]), ("module", "accepted"))
        self.assertEqual((script["mode"], script["reason"], script["result"]),
                         ("script", "syntax_error", "unexpected"))
        self.assertIn("supplemental Script unexpected", stdout)

    def test_mjs_cannot_fall_back_to_script_on_a_syntax_error(self):
        case = self.write_case("with.mjs", "with ({value: 42}) { value; }")
        status, report, stdout, stderr = self.run_sweep(self.qn_runner(), [case])
        self.assertEqual(status, 1, (stdout, stderr))
        [primary] = report["inputs"]
        self.assertEqual((primary["mode"], primary["reason"], primary["result"]),
                         ("module", "syntax_error", "unexpected"))
        self.assertEqual(report["supplemental"]["inputs"], [])

    def test_primary_failure_cannot_be_rescued_by_script_success(self):
        exe = self.directory / "fake-qn-run.exe"
        exe.touch()
        case = describe("qn", ROOT / OVERFLOW)
        with patch("decode_sweep.subprocess.run",
                   side_effect=[replay("module", "dependency_error", 0), replay("script", "ok", 1)]):
            status, report, stdout, stderr = self.run_sweep(exe, [case])
        self.assertEqual(status, 1, (stdout, stderr))
        self.assertEqual(report["inputs"][0]["result"], "unexpected")
        self.assertEqual(report["supplemental"]["inputs"][0]["result"], "accepted")

    def test_supplemental_protocol_leak_and_process_failures_are_fatal(self):
        exe = self.directory / "fake-qn-run.exe"
        exe.touch()
        case = describe("qn", ROOT / OVERFLOW)
        failures = (
            subprocess.CompletedProcess([], 0, b"", b""),
            replay("module", "ok", 1),
            replay("script", "ok", 1, stderr=b"Object leaks:\n"),
            subprocess.TimeoutExpired([], 60),
        )
        for failure in failures:
            with self.subTest(failure=failure), patch(
                "decode_sweep.subprocess.run", side_effect=[replay("module", "ok", 1), failure],
            ) as process:
                status, report, stdout, stderr = self.run_sweep(exe, [case])
                self.assertEqual(status, 1, (stdout, stderr))
                self.assertIsNone(report)
                self.assertIn(f"supplemental Script batch starting {OVERFLOW}", stderr)
                self.assertEqual([call.args[0][1:3] for call in process.call_args_list],
                                 [["--decode-only", "--auto"], ["--decode-only", "--script"]])


if __name__ == "__main__":
    unittest.main()
