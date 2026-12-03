"""The decode sweep must not hide less traversal behind known exceptions."""

from pathlib import Path
import subprocess
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
from decode_sweep import Case, run_batch


class DecodeSweepCountsTest(unittest.TestCase):
    def test_pinned_exceptions_require_exact_function_counts(self):
        test262 = "third_party/test262/test/language/expressions/"
        cases = (
            ("qn", "tests/js/generators_async/02_generator_delegation.js", 2,
             ("unreachable undefined 77",)),
            ("upstream", "third_party/quickjs-ng/tests/test_language.js", 171,
             ("unreachable return_undef 251", "unreachable return_undef 166")),
            ("test262", test262 + "async-arrow-function/try-return-finally-reject.js", 3,
             ("unreachable undefined 37",)),
            ("test262", test262 + "in/private-field-invalid-assignment-target.js", 3, ()),
        )
        for suite, path, count, diagnostics in cases:
            for delta in (-1, 0, 1):
                with self.subTest(path=path, reported=count + delta):
                    rejects = len(diagnostics)
                    case = Case(suite, path, "script", "" if rejects else "parse")
                    reason = "analysis" if rejects else "ok"
                    expected = "analysis_deferred" if rejects else "parser_deferred"
                    output = "".join(f"qn-decode-reject 0 {line}\n" for line in diagnostics)
                    output += f"qn-decode-result 0 script {reason} {count + delta} {rejects}\n"
                    replay = subprocess.CompletedProcess([], int(bool(rejects)), output.encode(), b"")
                    with patch("decode_sweep.subprocess.run", return_value=replay):
                        [row] = run_batch(Path("qn-run.exe"), [case])
                    self.assertEqual(row["result"], expected if delta == 0 else "unexpected")


if __name__ == "__main__":
    unittest.main()
