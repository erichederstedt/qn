from __future__ import annotations

import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))

import run_js_tests  # noqa: E402


class ReferenceExecutionTests(unittest.TestCase):
    def test_nonzero_exit_is_an_execution_problem(self) -> None:
        result = run_js_tests.Execution(1, b"out", b"error")
        self.assertEqual(
            run_js_tests.execution_problem(result),
            "process exited with status 1",
        )
        self.assertIsNone(run_js_tests.execution_problem(run_js_tests.Execution(0, b"", b"")))

    def test_reference_failure_captures_raw_diagnostics(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            test = root / "case.js"
            test.write_text("print('unused');\n", encoding="utf-8")
            artifacts = root / "artifacts"
            reference = run_js_tests.Execution(
                1,
                b"reference stdout\x00\n",
                b"reference stderr\xff\n",
            )
            with mock.patch.object(run_js_tests, "execute", return_value=reference) as execute:
                record, failures = run_js_tests.run_one(
                    test,
                    "case.js",
                    [],
                    root / "qjs",
                    root / "build",
                    5.0,
                    artifacts,
                )

            execute.assert_called_once()
            self.assertEqual(record["reference"]["exit"], 1)
            self.assertEqual(len(failures), 1)
            self.assertEqual(failures[0].mode, "interp")
            self.assertIn("process exited with status 1", failures[0].message)
            self.assertIn("reference stdout", failures[0].message)
            self.assertIn("reference stderr", failures[0].message)
            self.assertEqual(
                (artifacts / "case.js.interp.stdout").read_bytes(),
                reference.stdout,
            )
            self.assertEqual(
                (artifacts / "case.js.interp.stderr").read_bytes(),
                reference.stderr,
            )


class CommandLineFailureTests(unittest.TestCase):
    def make_reference(self, directory: Path) -> Path:
        if os.name == "nt":
            reference = directory / "qjs.cmd"
            reference.write_text(
                "@echo off\r\n"
                "echo synthetic-reference-stdout\r\n"
                "echo synthetic-reference-stderr 1>&2\r\n"
                "exit /b 1\r\n",
                encoding="ascii",
            )
        else:
            reference = directory / "qjs"
            reference.write_text(
                "#!/bin/sh\n"
                "echo synthetic-reference-stdout\n"
                "echo synthetic-reference-stderr >&2\n"
                "exit 1\n",
                encoding="ascii",
            )
            reference.chmod(0o755)
        return reference

    def run_cli(self, root: Path, tests: Path) -> subprocess.CompletedProcess[bytes]:
        return subprocess.run(
            [
                sys.executable,
                str(ROOT / "scripts" / "run_js_tests.py"),
                "--mode",
                "interp",
                "--qjs",
                str(self.make_reference(root)),
                "--tests",
                str(tests),
                "--build-dir",
                str(root / "build"),
                "--report",
                str(root / "out" / "results.json"),
                "--jobs",
                "1",
                "--timeout",
                "5",
            ],
            cwd=ROOT,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            timeout=30,
            check=False,
        )

    def test_reference_exit_one_fails_with_captured_diagnostics(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            tests = root / "tests"
            tests.mkdir()
            (tests / "case.js").write_text("print('unused');\n", encoding="utf-8")

            result = self.run_cli(root, tests)

            self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn(b"process exited with status 1", result.stderr)
            self.assertIn(b"synthetic-reference-stdout", result.stderr)
            self.assertIn(b"synthetic-reference-stderr", result.stderr)
            self.assertIn(b"Result: 0/1", result.stdout)
            artifacts = root / "out" / "js-diffs"
            self.assertIn(
                b"synthetic-reference-stdout",
                (artifacts / "case.js.interp.stdout").read_bytes(),
            )
            self.assertIn(
                b"synthetic-reference-stderr",
                (artifacts / "case.js.interp.stderr").read_bytes(),
            )

    def test_empty_selected_corpus_fails(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            tests = root / "empty-tests"
            tests.mkdir()

            result = self.run_cli(root, tests)

            self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn(b"selected corpus is empty", result.stderr)
            self.assertNotIn(b"Result: 0/0", result.stdout)


if __name__ == "__main__":
    unittest.main()
