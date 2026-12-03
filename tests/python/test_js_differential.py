from __future__ import annotations

from contextlib import redirect_stderr, redirect_stdout
import hashlib
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))

import run_js_tests as runner  # noqa: E402
from qn_common import qn_run_candidates  # noqa: E402
from qn_js_stats import parse_stats  # noqa: E402


RAW = runner.Execution(0, b"out\x00\r\n", b"err\xff")  # stderr has no trailing newline


def trailer(compiled: int = 0, fallbacks: int = 0, rows: bytes = b"") -> bytes:
    return (
        b"qn_stats:\r\ncompiled_functions: %d\r\nfallbacks: %d\r\n"
        b"compile_attempts: %d\r\nnative_calls: %d\r\nnative_exceptions: 0\r\ncompile_time_ms: 0.000\r\n"
        % (compiled, fallbacks, compiled, compiled)
    ) + rows


def probe(compiled: int = 0, fallbacks: int = 0, rows: bytes = b"") -> runner.Execution:
    # The different stdout and extra stderr are deliberately outside parity.
    return runner.Execution(0, b"probe stdout", RAW.stderr + trailer(compiled, fallbacks, rows))


class DifferentialRunnerTests(unittest.TestCase):
    def setUp(self) -> None:
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        root = Path(directory.name)
        self.tests = root / "tests"
        self.tests.mkdir()
        self.qjs = root / "qjs"
        self.qjs.touch()
        self.build = root / "build"
        self.qn_run = qn_run_candidates(self.build)[0]
        self.qn_run.parent.mkdir(parents=True)
        self.qn_run.touch()
        self.report = root / "out" / "report.json"
        self.artifacts = self.report.parent / "js-diffs"
        self.calls: list[tuple[str, str, bool, str]] = []

    def fixture(self, name: str = "case.js", headers: str = "") -> None:
        (self.tests / name).write_text(headers + "print('fixture');\n", encoding="utf-8")

    def run_corpus(
        self,
        responses: dict[tuple[str, str, bool], runner.Execution] | None = None,
        *,
        selector: tuple[str, str] = ("--modes", "interp,mem"),
    ) -> tuple[int, dict, str, str]:
        responses = responses or {}
        self.calls.clear()
        self.report.unlink(missing_ok=True)

        def fake_process(command: list[str], env: dict[str, str], *_args: object) -> runner.Execution:
            test = Path(command[1]).name
            mode = env["QN_MODE"]
            measure = env["QN_STATS"] == "1"
            self.assertEqual(env["QN_THRESHOLD"], "0")
            self.assertEqual(env["QJS_DUMP_FLAGS"], "10C000")
            self.assertEqual(
                Path(command[0]), self.qjs if mode == "interp" and not measure else self.qn_run
            )
            self.calls.append((test, mode, measure, env["QN_STRICT"]))
            return responses.get((test, mode, measure), probe() if measure else RAW)

        argv = [
            "run_js_tests.py", *selector,
            "--qjs", str(self.qjs),
            "--build-dir", str(self.build),
            "--tests", str(self.tests),
            "--report", str(self.report),
            "--jobs", "1",
        ]
        stdout, stderr = io.StringIO(), io.StringIO()
        with (
            mock.patch.object(sys, "argv", argv),
            mock.patch.object(runner, "execute", side_effect=fake_process),
            mock.patch.dict(os.environ, QN_STATS="1", QN_STRICT="1", QN_THRESHOLD="42", QJS_DUMP_FLAGS="0"),
            redirect_stdout(stdout),
            redirect_stderr(stderr),
        ):
            status = runner.main()
        report = json.loads(self.report.read_text(encoding="utf-8")) if self.report.exists() else {}
        return status, report, stdout.getvalue(), stderr.getvalue()

    def test_all_modes_collect_stats_for_every_test_without_polluting_raw_output(self) -> None:
        self.fixture("plain.js")
        self.fixture("annotated.js", "// qn: strict\n// qn: min-compiled=2\n")
        status, report, stdout, stderr = self.run_corpus(
            {
                ("plain.js", "mem", True): probe(
                    fallbacks=3, rows=b"fallback.no_native: 3\r\nfallback_opcode.OP_call: 3\r\n"
                ),
                ("annotated.js", "mem", True): probe(2, rows=b"compiled_opcode.OP_add: 5\r\n"),
                ("plain.js", "dll", True): probe(fallbacks=8, rows=b"fallback.generator: 8\r\n"),
                ("annotated.js", "dll", True): probe(3, rows=b"compiled_opcode.OP_sub: 0\r\n"),
            },
            selector=("--mode", "all"),
        )

        self.assertEqual(status, 0, stderr)
        self.assertEqual(report["schema"], 1)
        self.assertEqual(report["passed"], 2)
        self.assertEqual(report["executed_modes"], ["interp", "mem", "dll"])
        self.assertEqual(report["native_modes"], ["mem", "dll"])
        self.assertFalse(report["skipped_modes"])
        self.assertCountEqual(
            self.calls,
            [
                (test, mode, measure, "1" if test == "annotated.js" and mode != "interp" else "0")
                for test in ("plain.js", "annotated.js")
                for mode in ("interp", "mem", "dll")
                for measure in (False, True)
            ],
        )
        coverage = report["coverage_by_mode"]
        self.assertEqual([coverage[mode]["stats_tests"] for mode in coverage], [2, 2, 2])
        self.assertEqual(coverage["interp"]["compiled_functions"], 0)
        self.assertEqual(coverage["mem"]["compiled_functions"], 2)
        self.assertEqual(coverage["mem"]["fallbacks"], 3)
        self.assertEqual(coverage["mem"]["fallback_reasons"], {"no_native": 3})
        self.assertEqual(coverage["mem"]["compiled_opcodes"], {"OP_add": 5})
        self.assertEqual(coverage["mem"]["compiled_opcodes_reports"], 1)
        self.assertEqual(coverage["mem"]["fallback_opcodes"], {"OP_call": 3})
        self.assertEqual(coverage["dll"]["compiled_opcodes"], {"OP_sub": 0})
        self.assertIsNone(coverage["dll"]["fallback_opcodes"])
        self.assertEqual(coverage["dll"]["fallback_reasons"], {"generator": 8})
        self.assertIn("fallback opcodes: uninstrumented", report["coverage"])
        self.assertIn(report["coverage"], stdout)

        annotated, plain = report["results"]
        self.assertEqual(annotated["modes"]["mem"]["compiled"], 2)
        self.assertEqual(annotated["modes"]["mem"]["expectation"], "checked")
        self.assertEqual(plain["modes"]["mem"]["expectation"], "not-requested")
        self.assertIsNone(plain["stats"]["mem"]["compiled_opcodes"])
        self.assertEqual(plain["stats"]["mem"]["fallback_opcodes"], {"OP_call": 3})
        self.assertEqual(plain["modes"]["mem"]["stderr_sha256"], hashlib.sha256(RAW.stderr).hexdigest())

    def test_strict_fails_on_fallback_even_if_a_js_exception_was_caught(self) -> None:
        self.fixture(headers="// qn: strict\n")
        status, report, _, stderr = self.run_corpus(
            {("case.js", "mem", True): probe(fallbacks=1, rows=b"fallback.no_native: 1\r\n")}
        )
        self.assertEqual(status, 1)
        self.assertEqual(report["passed"], 0)
        self.assertIn("strict fallback", stderr)
        self.assertIn(("case.js", "mem", False, "1"), self.calls)
        self.assertIn(("case.js", "mem", True, "1"), self.calls)
        self.assertNotIn("mismatch", stderr)

    def test_minimum_fails_on_a_real_zero_compiled_count(self) -> None:
        self.fixture(headers="// qn: min-compiled=1\n")
        status, report, _, stderr = self.run_corpus(selector=("--mode", "mem"))
        self.assertEqual(status, 1)
        self.assertIn("compiled 0 functions, required 1", stderr)
        self.assertEqual(report["results"][0]["modes"]["mem"]["compiled"], 0)

    def test_missing_native_trailer_fails_even_without_an_annotation(self) -> None:
        self.fixture()
        fake = runner.Execution(0, trailer(compiled=900), b"compiled_functions: 900\r\n")
        status, report, _, stderr = self.run_corpus({("case.js", "mem", True): fake})
        self.assertEqual(status, 1)
        self.assertIn("missing qn_stats: trailer on stderr", stderr)
        self.assertEqual(report["coverage_by_mode"]["mem"]["stats_tests"], 0)
        self.assertIsNone(report["coverage_by_mode"]["mem"]["compiled_functions"])
        self.assertEqual((self.artifacts / "case.js.mem.stats.stdout").read_bytes(), fake.stdout)

    def test_zero_exit_leak_reports_fail_in_reference_native_and_stats_runs(self) -> None:
        self.fixture()
        for mode, measure, leak in (
            ("interp", False, b"Object leaks:\r\n"),
            ("mem", False, b"String leaks:\r\n"),
            ("mem", True, b"D:\\fixture.js:1: Memory leak: 24 bytes lost in 1 block\r\n"),
        ):
            with self.subTest(mode=mode, stats=measure):
                result = runner.Execution(
                    0, RAW.stdout + leak, RAW.stderr + trailer() if measure else RAW.stderr
                )
                status, report, _, stderr = self.run_corpus({("case.js", mode, measure): result})
                self.assertEqual(status, 1)
                self.assertEqual(report["passed"], 0)
                self.assertIn(f"FAIL {mode} case.js:", stderr)
                self.assertIn("quickjs-ng leak report", stderr)
                label = f"{mode}.stats" if measure else mode
                self.assertEqual(
                    (self.artifacts / f"case.js.{label}.stdout").read_bytes(), result.stdout
                )

    def test_raw_mismatches_keep_newlines_and_invalid_bytes_in_artifacts(self) -> None:
        self.fixture()
        actual = runner.Execution(0, b"out\x00\n", b"err\xfe")
        status, report, _, stderr = self.run_corpus({("case.js", "mem", False): actual})
        self.assertEqual(status, 1)
        self.assertEqual(report["passed"], 0)
        for stream in ("stdout", "stderr"):
            self.assertIn(f"raw {stream} mismatch", stderr)
            self.assertEqual(
                (self.artifacts / f"case.js.interp.{stream}").read_bytes(), getattr(RAW, stream)
            )
            self.assertEqual(
                (self.artifacts / f"case.js.mem.{stream}").read_bytes(), getattr(actual, stream)
            )

    def test_native_exit_mismatch_fails_even_with_identical_bytes(self) -> None:
        self.fixture()
        actual = runner.Execution(3, RAW.stdout, RAW.stderr)
        status, report, _, stderr = self.run_corpus({("case.js", "mem", False): actual})
        self.assertEqual(status, 1)
        self.assertEqual(report["results"][0]["modes"]["mem"]["exit"], 3)
        self.assertIn("exit mismatch: interp=0, mem=3", stderr)
        self.assertNotIn("raw stderr mismatch", stderr)
        self.assertNotIn("raw stdout mismatch", stderr)

    def test_interpreter_only_needs_no_qn_run_and_skips_native_expectations(self) -> None:
        self.fixture(headers="// qn: strict\n// qn: min-compiled=999\n")
        self.qn_run.unlink()
        status, report, stdout, stderr = self.run_corpus(selector=("--mode", "all"))
        self.assertEqual(status, 0, stderr)
        self.assertEqual(self.calls, [("case.js", "interp", False, "0")])
        self.assertEqual(report["skipped_modes"], ["mem", "dll"])
        self.assertEqual(report["results"][0]["modes"], {})
        self.assertIn("Strict/min-compiled expectations: SKIP", stdout)

    def test_unavailable_explicit_native_requests_are_errors(self) -> None:
        self.fixture()
        self.qn_run.unlink()
        for selector in (("--mode", "dll"), ("--modes", "interp,mem")):
            with self.subTest(selector=selector):
                status, report, _, stderr = self.run_corpus(selector=selector)
                self.assertEqual(status, 2)
                self.assertFalse(report)
                self.assertFalse(self.calls)
                self.assertIn("unavailable; refusing to claim a pass", stderr)


class StatsParsingTests(unittest.TestCase):
    def test_bad_trailers_fail_closed(self) -> None:
        for data, error in (
            (b"qn_stats:\ncompiled_functions: 0\n", "missing required counter 'fallbacks'"),
            (b"qn_stats:\nfallbacks: 0\n", "missing required counter 'compiled_functions'"),
            (b"qn_stats:\ncompiled_functions: -1\nfallbacks: 0\n", "malformed qn_stats row"),
            (trailer() + b"compiled_functions: 1\n", "duplicate qn_stats counter"),
            (trailer() + trailer(), "multiple qn_stats: trailers"),
        ):
            with self.subTest(data=data), self.assertRaisesRegex(ValueError, error):
                parse_stats(data)


if __name__ == "__main__":
    unittest.main()
