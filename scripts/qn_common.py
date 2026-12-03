"""Shared, standard-library-only helpers for qn's test drivers."""

from __future__ import annotations

import os
from pathlib import Path
import re
from typing import Mapping

ROOT = Path(__file__).resolve().parent.parent
QUICKJS_NG_COMMIT = "d7215b0ad3fc2c562e8317fd9bca058fd4863804"
TEST262_COMMIT = "5ef1e5723be95296f36afb0386676fed0205869c"
MODES = ("interp", "mem", "dll")

# quickjs-ng's ENABLE_DUMPS teardown diagnostics.  Match bytes so a caller can
# inspect output without decoding or normalizing the child's actual streams.
LEAK_PATTERNS = tuple(
    re.compile(pattern, re.IGNORECASE | re.MULTILINE)
    for pattern in (
        rb"^Object leaks:",
        rb"^Secondary object leaks:\s*[1-9]",
        rb"^Atom leaks:",
        rb"^String leaks:",
        rb"^Memory leak:\s*[1-9][0-9]*\s+bytes lost",
        # JS_FreeRuntime prefixes allocator reports with rt_info when set.
        rb"^[^\r\n]+:1: Memory leak: -?[0-9]+ bytes lost in [1-9][0-9]* blocks?\r?$",
        rb"atom leakage:",
        rb"string leakage:",
    )
)


def executable(path: Path) -> Path:
    """Return the platform executable path, without searching the machine."""
    if os.name == "nt" and path.suffix.lower() != ".exe":
        return path.with_suffix(".exe")
    return path


def qjs_path(build_dir: Path) -> Path:
    return executable(build_dir / "third_party" / "quickjs-ng" / "qjs")


def run_test262_path(build_dir: Path) -> Path:
    return executable(build_dir / "third_party" / "quickjs-ng" / "run-test262")


def qn_run_candidates(build_dir: Path) -> tuple[Path, ...]:
    """Known CMake output locations for the future native command runner."""
    return (
        executable(build_dir / "tools" / "qn-run" / "qn-run"),
        executable(build_dir / "tools" / "qn-run" / "qn_run"),
        executable(build_dir / "qn-run"),
    )


def find_qn_run(build_dir: Path) -> Path | None:
    return next((path for path in qn_run_candidates(build_dir) if path.is_file()), None)


def backend_available(mode: str, build_dir: Path) -> bool:
    if mode == "interp":
        return qjs_path(build_dir).is_file() and run_test262_path(build_dir).is_file()
    if mode not in MODES:
        raise ValueError(f"unknown mode: {mode}")
    # qn-run is the explicit capability marker.  The presence of qjs or
    # run-test262 alone must never make an unimplemented backend look usable.
    return find_qn_run(build_dir) is not None


def available_modes(build_dir: Path) -> list[str]:
    return [mode for mode in MODES if backend_available(mode, build_dir)]


def mode_environment(
    mode: str,
    base: Mapping[str, str] | None = None,
    *,
    strict: bool = False,
    stats: bool = False,
) -> dict[str, str]:
    env = dict(os.environ if base is None else base)
    env["QN_MODE"] = mode
    env["QN_THRESHOLD"] = "0"
    if strict:
        env["QN_STRICT"] = "1"
    if stats:
        env["QN_STATS"] = "1"
    # Ask debug quickjs-ng builds to abort on all teardown leak classes.  The
    # output scan remains necessary for runners which only report leaks.
    env["QJS_DUMP_FLAGS"] = "10C000"
    return env


def find_leaks(data: bytes) -> list[bytes]:
    found: list[bytes] = []
    for pattern in LEAK_PATTERNS:
        match = pattern.search(data)
        if match:
            end = data.find(b"\n", match.start())
            if end < 0:
                end = len(data)
            line = data[match.start() : end]
            if line.endswith(b"\r"):
                line = line[:-1]
            found.append(line)
    return found


def normalized_test_id(path: str) -> str:
    """Validate and canonicalize a test262 identity, returning POSIX syntax."""
    if "\\" in path or "\t" in path or "\r" in path or "\n" in path:
        raise ValueError(f"invalid test identity: {path!r}")
    path = path.strip("/")
    parts = path.split("/")
    if (
        len(parts) < 4
        or parts[:2] != ["test262", "test"]
        or any(part in ("", ".", "..") for part in parts)
        or not parts[-1].endswith(".js")
    ):
        raise ValueError(f"invalid test262 identity: {path!r}")
    return "/".join(parts)
