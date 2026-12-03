from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))

import test262_runner  # noqa: E402


ARRAY_FROM = "test262/test/built-ins/Array/from.js"
FUNCTION_TOSTRING = (
    "test262/test/built-ins/Function/prototype/toString/"
    "line-terminator-normalisation-LF.js"
)


class ParseFailuresTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary_directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary_directory.cleanup)
        self.path = Path(self.temporary_directory.name) / "errors.txt"

    def parse(self, text: str) -> tuple[set[str], int]:
        self.path.write_text(text, encoding="utf-8", newline="\n")
        return test262_runner.parse_failures(self.path)

    def test_multiline_exception_is_part_of_its_failure(self) -> None:
        failed, rows = self.parse(
            f"{FUNCTION_TOSTRING}:37: Test262Error: (function\n"
            "// a\n"
            "f\n"
            "// b\n"
            "(\n"
            "x\n"
            ")\n"
            "})\n"
        )
        self.assertEqual(failed, {FUNCTION_TOSTRING})
        self.assertEqual(rows, 1)

    def test_multiple_variants_and_blank_lines_keep_header_counts(self) -> None:
        failed, rows = self.parse(
            f"{ARRAY_FROM}:10: first failure\n"
            "first continuation\n"
            "\n"
            "continuation after a blank line\n"
            "   \n"
            f"{ARRAY_FROM}:10: strict mode: second failure\n"
            "second continuation\n"
            "\n"
            f"{FUNCTION_TOSTRING}:37: third failure\n"
        )
        self.assertEqual(failed, {ARRAY_FROM, FUNCTION_TOSTRING})
        self.assertEqual(rows, 3)

    def test_arbitrary_non_header_continuation_text_is_accepted(self) -> None:
        failed, rows = self.parse(
            f"{ARRAY_FROM}:1: failure\n"
            "Average memory statistics for 999 tests:\n"
            "PASS\tthis-is-still-exception-text\n"
            "	at runtime (native:0:0)\n"
            "unicode continuation: \u2603\n"
        )
        self.assertEqual(failed, {ARRAY_FROM})
        self.assertEqual(rows, 1)

    def test_empty_and_blank_only_outputs_have_no_failures(self) -> None:
        self.assertEqual(self.parse(""), (set(), 0))
        self.assertEqual(self.parse("\n \n\t\n"), (set(), 0))

    def test_orphan_continuations_are_hard_failures(self) -> None:
        for line in (
            "// a",
            "at runtime (native:0:0)",
            "Average memory statistics for 2 tests:",
            "PASS\ttest262/test/built-ins/Array/from.js",
        ):
            with self.subTest(line=line):
                with self.assertRaisesRegex(ValueError, "unrecognized run-test262 error row"):
                    self.parse(f"{line}\n")

    def test_malformed_or_error_looking_headers_are_hard_failures(self) -> None:
        malformed = (
            f"{ARRAY_FROM}:not-a-line: failure\n",
            f"{ARRAY_FROM}:12 failure\n",
            f"{ARRAY_FROM}:12\n",
            f"{ARRAY_FROM}:: failure\n",
            f"{ARRAY_FROM}\n",
            "test262/test/built-ins/Array/from.txt:12: failure\n",
        )
        for row in malformed:
            for prefix in ("", f"{ARRAY_FROM}:1: valid header\n// continuation\n"):
                with self.subTest(row=row, after_valid_header=bool(prefix)):
                    with self.assertRaisesRegex(ValueError, "unrecognized run-test262 error row"):
                        self.parse(prefix + row)

    def test_invalid_identity_in_header_is_not_a_continuation(self) -> None:
        with self.assertRaisesRegex(ValueError, "invalid test262 identity"):
            self.parse("test262/test/built-ins/Array/../from.js:1: failure\n")

    def test_missing_error_output_is_a_hard_failure(self) -> None:
        with self.assertRaisesRegex(ValueError, "did not create its error output"):
            test262_runner.parse_failures(self.path)


class WriteBaselineTests(unittest.TestCase):
    def test_empty_pass_set_atomically_replaces_existing_baseline(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "baseline.txt"
            path.write_text("old contents\n", encoding="utf-8")
            test262_runner.write_baseline(path, set(), "unit-test-selection")
            text = path.read_text(encoding="utf-8")
            self.assertIn("# qn-test262-baseline-v1\n", text)
            self.assertIn("# source-selection: unit-test-selection\n", text)
            self.assertNotIn("PASS\t", text)
            self.assertFalse(path.with_suffix(".txt.tmp").exists())


if __name__ == "__main__":
    unittest.main()
