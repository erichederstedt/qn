#!/usr/bin/env python3
"""Offline Windows probe of bounded C1 test262 inputs; never runs a gate."""

import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import ctypes as C
from ctypes import wintypes as W
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import time

from qn_common import ROOT, find_leaks, mode_environment


THIRD_PARTY = ROOT / "third_party"
COMMENTS = THIRD_PARTY / "test262/test/language/comments"
UNITS = [*range(16), *range(0x2024, 0x202C), 0x7F, 0xFF, 0x100,
         0xD7FF, 0xD800, 0xDFFF, 0xE000, 0xFFFF]
LINT = ["/nologo", "/W4", "/WX", "/TC", "-fsyntax-only"]
TIMEOUT = 40  # seconds per process, not per full test


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


class JobAccounting:
    """Count real child starts, including already exited processes, without a shim."""

    class Info(C.Structure):
        _fields_ = [("times", C.c_int64 * 4), ("faults", W.DWORD),
                    ("total", W.DWORD), ("active", W.DWORD), ("terminated", W.DWORD)]

    def __init__(self):
        self.api = C.WinDLL("kernel32", use_last_error=True)
        self.api.GetCurrentProcess.restype = W.HANDLE
        self.api.CreateJobObjectW.argtypes = [C.c_void_p, W.LPCWSTR]
        self.api.CreateJobObjectW.restype = W.HANDLE
        self.api.AssignProcessToJobObject.argtypes = [W.HANDLE, W.HANDLE]
        self.api.QueryInformationJobObject.argtypes = [W.HANDLE, C.c_int, C.c_void_p, W.DWORD, C.c_void_p]
        self.handle = self.api.CreateJobObjectW(None, None)
        # This CLI owns the unnamed job and lets Windows close it at exit.
        if not self.handle or not self.api.AssignProcessToJobObject(self.handle, self.api.GetCurrentProcess()):
            raise C.WinError(C.get_last_error())

    def snapshot(self):
        info = self.Info()
        if not self.api.QueryInformationJobObject(self.handle, 1, C.byref(info), C.sizeof(info), None):
            raise C.WinError(C.get_last_error())
        require(info.active == 1, "unexpected live child at measurement boundary")
        # TotalUserTime + TotalKernelTime, minus the controller's CPU time.
        return info.total, sum(info.times[:2]) / 10_000_000 - time.process_time()

    def measure(self, action):
        before, cpu_before = self.snapshot()
        start = time.perf_counter()
        result = action()
        elapsed = time.perf_counter() - start
        after, cpu_after = self.snapshot()
        return result, {"wall_s": elapsed, "child_cpu_s": cpu_after - cpu_before,
                        "child_processes": after - before}


def make_inputs(out):
    a5 = (COMMENTS / "S7.4_A5.js").read_text(encoding="utf-8")
    head, _ = a5.split("var hex = ", 1)
    _, a5 = a5.split("        try {\n", 1)
    a5, _ = a5.rsplit("\n      }\n", 1)
    decl = "          var uu = hex[i1] + hex[i2] + hex[i3] + hex[i4];\n"
    require(a5.count(decl) == 1, "unexpected A5 body")
    codes = json.dumps([f"{n:04X}" for n in UNITS])
    a5 = head + f"for (var uu of {codes}) {{\n        try {{\n" + a5.replace(decl, "") + "\n}\n"
    a6 = (COMMENTS / "S7.4_A6.js").read_text(encoding="utf-8")
    loop = "for (var indexI = 0; indexI <= 65535; indexI++) {"
    require(a6.count(loop) == 1, "unexpected A6 loop")
    a6 = a6.replace(loop, f"for (var indexI of {UNITS}) {{")
    paths = [out / "S7.4_A5-bounded.js", out / "S7.4_A6-bounded.js"]
    for path, text in zip(paths, (a5, a6), strict=True):
        path.write_text(text, encoding="utf-8", newline="\n")
    return paths


def invoke(command, cwd, env, streams):
    with streams.with_suffix(".stdout.bin").open("wb") as stdout, streams.with_suffix(".stderr.bin").open("wb") as stderr:
        result = subprocess.run(command, cwd=cwd, env=env, stdin=subprocess.DEVNULL,
                                stdout=stdout, stderr=stderr, timeout=TIMEOUT)
    stdout = streams.with_suffix(".stdout.bin").read_bytes()
    stderr = streams.with_suffix(".stderr.bin").read_bytes()
    require(not find_leaks(stdout + b"\n" + stderr), f"leak report under {streams}")
    return result.returncode, stdout, stderr


def run_chunk(runner, paths, prefix, env):
    errors = prefix.with_suffix(".errors.txt")
    errors.write_bytes(b"")
    config = prefix.with_suffix(".conf")
    harness = Path(os.path.relpath(THIRD_PARTY / "test262/harness", prefix.parent)).as_posix()
    config.write_text(f"[config]\nharnessdir={harness}\nerrorfile={errors.name}\n", encoding="utf-8")
    command = [runner, "-c", "quickjs-ng/test262.conf", "-c", config.as_posix(), "-u", "-a", "-m", "-f",
               *(Path(os.path.relpath(path, THIRD_PARTY)).as_posix() for path in paths)]
    start = time.perf_counter()
    code, stdout, stderr = invoke(command, THIRD_PARTY, env, prefix)
    variants = [int(n) for n in re.findall(rb"Average memory statistics for (\d+) tests:", stdout)]
    require(code == 0 and not stderr and not errors.read_bytes() and variants == [2 * len(paths)],
            f"failed/invalid bounded test262 result under {prefix}")
    return {"variants": variants[0], "inputs": [p.name for p in paths], "wall_s": time.perf_counter() - start}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True, help="new directory under out/")
    parser.add_argument("--repeats", type=int, choices=range(1, 4), default=3)
    args = parser.parse_args()
    out = args.out.resolve()
    require(os.name == "nt" and out.is_relative_to(ROOT / "out") and out != ROOT / "out",
            "use Windows and a new subdirectory of this worktree's out/")
    qn_dir = ROOT / "out/qn"
    tmp = ROOT / "out/tmp"
    runner = str(ROOT / "build/third_party/quickjs-ng/run-test262.exe")
    qn_run = str(ROOT / "build/tools/qn-run/qn-run.exe")
    clang = shutil.which("clang-cl.exe")
    require(clang and Path(runner).is_file() and Path(qn_run).is_file(), "build first, put clang-cl on PATH")
    out.mkdir(parents=True)
    qn_dir.mkdir(exist_ok=True)
    tmp.mkdir(exist_ok=True)
    inputs = make_inputs(out)
    job = JobAccounting()
    base = {k: v for k, v in os.environ.items() if not k.startswith("QN_") and k not in ("CL", "_CL_")}
    base.update(QN_DIR=str(qn_dir), TEMP=str(tmp), TMP=str(tmp))

    def emit(label, row, **fields):
        print(json.dumps(dict(label=label, **row, **fields)), flush=True)

    emit("inputs", {}, clang=clang, units=UNITS, repeats=args.repeats,
         input_sha256={p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs})

    def pair(label, mode, lint, jobs=1, keep=False):
        directory = out / label
        directory.mkdir()
        source_dir = directory / "c"
        env = mode_environment(mode, base)
        env.update(QN_LINT=str(int(lint)), QN_KEEP_C=str(int(keep)))
        if keep:
            env["QN_DIR"] = str(source_dir)

        def action():
            if jobs == 1:
                return [run_chunk(runner, inputs, directory / "pair", env)]
            with ThreadPoolExecutor(max_workers=2) as pool:
                futures = [pool.submit(run_chunk, runner, [p], directory / f"part-{i}", env)
                           for i, p in enumerate(inputs)]
                return [f.result() for f in futures]

        chunks, row = job.measure(action)
        variants = sum(chunk["variants"] for chunk in chunks)
        launches = row["child_processes"] - jobs
        files = sorted(source_dir.glob("qn_*.c"))
        counts = Counter(p.read_bytes() for p in files)  # byte equality, not just digest equality
        require(variants == 4 and launches >= 0 and (lint and mode == "mem" or launches == 0),
                f"unexpected runner/child count under {directory}")
        if keep and lint:
            require(len(files) == launches > 0, f"source/child count mismatch under {directory}")
        emit(label, row, jobs=jobs, variants=variants, chunks=chunks, clang_launches=launches,
             kept_files=len(files), exact_c=[(len(b), n, hashlib.sha256(b).hexdigest())
                                             for b, n in sorted(counts.items())])
        return launches, counts, files

    expected, serial_bytes, files = pair("retained-serial", "mem", True, keep=True)
    _, parallel_bytes, _ = pair("retained-split", "mem", True, jobs=2, keep=True)
    require(parallel_bytes == serial_bytes, "split did not generate the same multiset of C bytes")
    _, unlinted_bytes, _ = pair("retained-no-lint", "mem", False, keep=True)
    require(unlinted_bytes == serial_bytes, "no-lint control did not generate the same C bytes")
    for i in range(1, args.repeats + 1):
        pair(f"interp-{i}", "interp", True)
        pair(f"mem-no-lint-{i}", "mem", False)
        order = (1, 2) if i % 2 else (2, 1)
        for jobs in order:
            count, _, _ = pair(f"lint-{jobs}jobs-{i}", "mem", True, jobs)
            require(count == expected, "unretained run did not launch the same number of compilers")

    # One representative file per distinct source, round-robin without merging TUs.
    representative = list({p.read_bytes(): p for p in files}.values())
    empty = out / "empty.c"
    empty.write_bytes(b"")
    for i in range(1, args.repeats + 1):
        for name in ("version", "driver", "empty", "real"):
            def replay():
                for index in range(12):
                    source = str(representative[index % len(representative)])
                    options = {"version": ["--version"], "driver": [*LINT, "-###", source],
                               "empty": [*LINT, str(empty)], "real": [*LINT, source]}[name]
                    code, stdout, stderr = invoke([clang, *options], THIRD_PARTY, base,
                                                  out / f"clang-{name}-{i}-{index}")
                    require(code == 0 and (name in ("version", "driver") or not (stdout or stderr)),
                            f"unexpected replay output for {name}")

            _, row = job.measure(replay)
            require(row["child_processes"] == 12, f"unexpected compiler process count: {name}")
            emit(f"clang-{name}-{i}", row, jobs=1, clang_launches=12)

    expr = "if (eval('/* comment */') !== undefined) throw Error('eval result'); print('c10 pass');"
    for bad in (False, True):
        env = mode_environment("mem", base, stats=True)
        env["QN_LINT"] = "1"
        if bad:
            env["CL"] = "/DQN_TAG_EXCEPTION=123"  # force a real /WX error in Clang only
        label = "lint-diagnostic" if bad else "lint-clean"
        (code, stdout, stderr), row = job.measure(
            lambda: invoke([qn_run, "-C", "-e", expr], ROOT, env, out / label))
        lint_error, native = int(bad), int(not bad)
        require(code == 0 and stdout.splitlines() == [b"c10 pass"] and row["child_processes"] == 2,
                "unexpected lint-control completion")
        for name, value in ((b"fallback.lint_error", lint_error), (b"native_calls", native),
                            (b"compiled_functions", native)):
            require(re.findall(rb"(?m)^" + re.escape(name) + rb": (\d+)\r?$", stderr)
                    == [str(value).encode()], f"unexpected lint-control counter: {name!r}")
        require((b"-Werror,-Wmacro-redefined" in stderr) == bad
                and (b"clang-cl syntax check failed (status 1)" in stderr) == bad,
                "real compiler diagnostic/driver status missing or unexpected")
        emit(label, row, jobs=1, clang_launches=1, lint_errors=lint_error, native_calls=native)


if __name__ == "__main__":
    main()
