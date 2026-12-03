from __future__ import annotations

import os
from pathlib import Path
import subprocess
import sys


def run(qn_run: Path, threshold: str) -> subprocess.CompletedProcess[bytes]:
    env = dict(os.environ)
    for name in ("QN_STRICT", "QN_STATS", "QN_DUMP", "QN_LINT"):
        env.pop(name, None)
    env["QN_MODE"] = "mem"
    env["QN_THRESHOLD"] = threshold
    return subprocess.run(
        [str(qn_run), "-e", "0"],
        stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        env=env,
        check=False,
    )


def main() -> int:
    if len(sys.argv) != 2:
        raise SystemExit("usage: policy_test.py <qn-run>")
    qn_run = Path(sys.argv[1]).resolve()

    for threshold in ("0", "1", "2147483646", "+2147483646", " \t2147483646"):
        result = run(qn_run, threshold)
        assert result.returncode == 0, (
            threshold,
            result.returncode,
            result.stdout,
            result.stderr,
        )

    for threshold in (
        "2147483647",
        "2147483648",
        "4294967295",
        "-1",
        "-18446744073709551615",
        " \t-18446744073709551615",
        "-0",
        "invalid",
    ):
        result = run(qn_run, threshold)
        expected = (
            "qn: QN_THRESHOLD must be an integer in [0, 2147483646], "
            f"got '{threshold}'"
        ).encode()
        assert result.returncode == 2, (threshold, result.returncode, result.stderr)
        assert expected in result.stderr, (threshold, result.stderr)

    print("policy_test: threshold boundaries and clear rejection diagnostics: PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
