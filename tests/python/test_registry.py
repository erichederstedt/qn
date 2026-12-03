"""Exercise the production registry target without editing source families."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
FAMILY_EXTENSIONS = {"emit": "c", "helpers": "def", "ops": "inc"}
HELPER_SLOTS = {"alpha": 0, "beta": 1}


class RegistryBuildTests(unittest.TestCase):
    def setUp(self) -> None:
        fixture = tempfile.TemporaryDirectory(prefix="qn-registry-")
        self.addCleanup(fixture.cleanup)
        self.root = Path(fixture.name)
        self.build_dir = self.root / "build"
        self.generated = self.build_dir / "generated"
        for directory in FAMILY_EXTENSIONS:
            (self.root / "src" / "qn" / directory).mkdir(parents=True)
        (self.root / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.24)\n"
            "project(qn_registry_fixture LANGUAGES NONE)\n"
            f'include("{(ROOT / "cmake" / "registry.cmake").as_posix()}")\n',
            encoding="utf-8",
        )

    def run_command(self, *args: str, succeeds: bool = True) -> str:
        result = subprocess.run(
            args, cwd=self.root, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, encoding="utf-8", errors="replace", timeout=60,
        )
        self.assertEqual(
            result.returncode == 0, succeeds,
            f"{subprocess.list2cmdline(args)} exited {result.returncode}:\n{result.stdout}",
        )
        return result.stdout

    def configure(self) -> None:
        self.run_command("cmake", "-S", ".", "-B", "build", "-G", "Ninja",
                         f"-DPython3_EXECUTABLE={sys.executable}")

    def build(self, *, succeeds: bool = True) -> str:
        return self.run_command("cmake", "--build", "build", "--target",
                                "qn_registry_generate", succeeds=succeeds)

    def family_file(self, directory: str, family: str) -> Path:
        return self.root / "src" / "qn" / directory / f"{family}.{FAMILY_EXTENSIONS[directory]}"

    def add_family(self, family: str) -> None:
        for directory, text in {
            "emit": f"QN_REGISTER_OP(OP_{family}, qn_emit_{family});\n",
            "helpers": f"QN_HELPER({HELPER_SLOTS[family]}, int, qn_{family}_helper, (int value))\n",
            "ops": f"#define QN_TEST_OPS_{family.upper()} 1\n",
        }.items():
            self.family_file(directory, family).write_text(text, encoding="utf-8")

    def remove_family(self, family: str) -> None:
        for directory in FAMILY_EXTENSIONS:
            self.family_file(directory, family).unlink()

    def assert_registries(self, *families: str) -> None:
        dispatch = (self.generated / "qn_emit_dispatch.inc").read_text(encoding="utf-8")
        helpers = (self.generated / "qn_helpers_all.def").read_text(encoding="utf-8")
        ops = (self.generated / "qn_ops_all.inc").read_text(encoding="utf-8")
        self.assertCountEqual(
            re.findall(r'\{\s*"(\w+)",\s*(\w+),\s*(\w+)\s*\}', dispatch),
            [(f"OP_{family}", f"qn_emit_{family}", f"QN_OP_{family}") for family in families],
        )
        self.assertCountEqual(
            re.findall(r"^extern QnEmitOpcode (\w+);$", dispatch, re.M),
            [f"qn_emit_{family}" for family in families],
        )
        self.assertRegex(dispatch, rf"\bqn_opcode_dispatch_count\s*=\s*{len(families)}\s*;")
        self.assertEqual(
            re.findall(r"^QN_HELPER\([^\n]*\)$", helpers, re.M),
            [f"QN_HELPER({HELPER_SLOTS[family]}, int, qn_{family}_helper, (int value))"
             for family in sorted(families, key=HELPER_SLOTS.__getitem__)],
        )
        self.assertCountEqual(
            re.findall(r'^#include "(.*)"$', ops, re.M),
            [self.family_file("ops", family).resolve().as_posix() for family in families]
            + ["qn_emit_dispatch.inc"],
        )
        for removed in {"alpha", "beta"} - set(families):
            self.assertNotIn(f"{removed}.c", dispatch)
            self.assertNotIn(f"{removed}.def", helpers)
            self.assertNotIn(f"{removed}.inc", ops)

    def test_incremental_remove_readd_and_empty(self) -> None:
        self.add_family("alpha")
        self.add_family("beta")
        self.configure()
        self.build()
        self.assert_registries("alpha", "beta")

        # No explicit reconfigure, clean or generator invocation from here.
        self.remove_family("beta")
        self.build()
        self.assert_registries("alpha")

        self.add_family("beta")
        self.build()
        self.assert_registries("alpha", "beta")

        self.remove_family("beta")
        self.remove_family("alpha")
        self.build()
        self.assert_registries()
        probe = self.root / "empty.c"
        probe.write_text(
            '#include <stddef.h>\n'
            'typedef int QnEmitOpcode(void *);\n'
            'typedef enum QnOpcode { QN_OP_invalid } QnOpcode;\n'
            '#include "qn_emit_dispatch.inc"\n',
            encoding="utf-8",
        )
        self.run_command("clang-cl", "/nologo", "/Zs", "/std:c11", "/clang:-pedantic-errors",
                         f"/I{self.generated}", str(probe))

    def test_content_change_preserves_unchanged_outputs(self) -> None:
        self.add_family("alpha")
        self.configure()
        self.build()
        self.assert_registries("alpha")

        unchanged = [self.generated / name for name in ("qn_emit_dispatch.inc", "qn_ops_all.inc")]
        times = [path.stat().st_mtime_ns for path in unchanged]
        before = "QN_HELPER(0, int, qn_alpha_helper, (int value))"
        after = "QN_HELPER(0, int, qn_alpha_updated_helper, (int value))"
        self.family_file("helpers", "alpha").write_text(after + "\n", encoding="utf-8")
        self.build()
        helpers = (self.generated / "qn_helpers_all.def").read_text(encoding="utf-8")
        self.assertIn(after, helpers)
        self.assertNotIn(before, helpers)
        self.assertEqual([path.stat().st_mtime_ns for path in unchanged], times)

    def test_duplicate_opcodes_and_emitters_are_rejected(self) -> None:
        self.add_family("alpha")
        self.add_family("beta")
        self.configure()
        self.build()
        for opcode, emitter, diagnostic in (
            ("OP_alpha", "qn_emit_beta", "duplicate opcode registration OP_alpha"),
            ("OP_beta", "qn_emit_alpha", "duplicate emitter registration qn_emit_alpha"),
        ):
            with self.subTest(diagnostic=diagnostic):
                self.family_file("emit", "beta").write_text(
                    f"QN_REGISTER_OP({opcode}, {emitter});\n", encoding="utf-8",
                )
                self.assertIn(diagnostic, self.build(succeeds=False))


if __name__ == "__main__":
    unittest.main()
