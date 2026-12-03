from __future__ import annotations

from contextlib import redirect_stderr, redirect_stdout
import io
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))

import check as check_script  # noqa: E402


class CheckOrchestrationTests(unittest.TestCase):
    def make_root(self, parent: Path, fixture_count: int) -> Path:
        root = parent / "repo"
        corpus = root / "tests" / "js"
        corpus.mkdir(parents=True)
        for index in range(fixture_count):
            (corpus / f"case-{index:03d}.js").write_text("// fixture\n", encoding="utf-8")
        return root

    def run_main(
        self,
        root: Path,
        *,
        quick: bool,
    ) -> tuple[int, list[tuple[str, list[str]]], str, str]:
        steps: list[tuple[str, list[str]]] = []

        def successful_step(name: str, command: list[str], **kwargs: object) -> None:
            steps.append((name, command))

        argv = [
            "check.py",
            "--build-dir",
            str(root / "build"),
            "--jobs",
            "1",
        ]
        if quick:
            argv.append("--quick")
        stdout = io.StringIO()
        stderr = io.StringIO()
        with (
            mock.patch.object(check_script, "ROOT", root),
            mock.patch.object(check_script, "available_modes", return_value=["interp"]),
            mock.patch.object(check_script, "run_step", side_effect=successful_step),
            mock.patch.object(sys, "argv", argv),
            redirect_stdout(stdout),
            redirect_stderr(stderr),
        ):
            result = check_script.main()
        return result, steps, stdout.getvalue(), stderr.getvalue()

    def test_python_unit_tests_are_required_in_quick_and_full_modes(self) -> None:
        for quick in (True, False):
            with self.subTest(quick=quick), tempfile.TemporaryDirectory() as directory:
                root = self.make_root(Path(directory), check_script.MIN_JS_CORPUS)
                result, steps, _, _ = self.run_main(root, quick=quick)

                self.assertEqual(result, 0)
                python_steps = [command for name, command in steps if name == "Python unit tests"]
                self.assertEqual(len(python_steps), 1)
                self.assertEqual(
                    python_steps[0],
                    [
                        sys.executable,
                        "-m",
                        "unittest",
                        "discover",
                        "-s",
                        str(root / "tests" / "python"),
                    ],
                )

    def test_corpus_below_established_minimum_fails_check(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = self.make_root(Path(directory), check_script.MIN_JS_CORPUS - 1)
            result, _, stdout, stderr = self.run_main(root, quick=True)

            self.assertEqual(result, 1)
            self.assertIn("JavaScript corpus size: 59 (minimum 60)", stdout)
            self.assertIn("found 59 fixtures; at least 60 are required", stderr)

    def test_future_corpus_growth_is_allowed(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = self.make_root(Path(directory), check_script.MIN_JS_CORPUS + 1)
            result, _, stdout, _ = self.run_main(root, quick=True)

            self.assertEqual(result, 0)
            self.assertIn("JavaScript corpus size: 61 (minimum 60)", stdout)


if __name__ == "__main__":
    unittest.main()
