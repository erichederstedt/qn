"""Make an isolated copy of the real dispatch with one supported opcode absent."""

from pathlib import Path
import re
import shutil
import sys


def main(source: Path, dest: Path):
    dest.mkdir(parents=True, exist_ok=True)
    name = "qn_emit_dispatch.inc"
    dispatch = (source / name).read_text(encoding="utf-8")
    dispatch, removed = re.subn(r'^    \{ "OP_add", \w+, QN_OP_add \},\n',
                                "", dispatch, flags=re.MULTILINE)
    if removed != 1:
        raise ValueError(f"expected exactly one real OP_add registration, found {removed}")
    dispatch, counts = re.subn(
        r"^(static const size_t qn_opcode_dispatch_count = )(\d+);$",
        lambda m: f"{m[1]}{int(m[2]) - 1};", dispatch, flags=re.MULTILINE,
    )
    if counts != 1:
        raise ValueError("expected one dispatch count")
    (dest / name).write_text(dispatch, encoding="utf-8", newline="\n")
    # Its quoted include also needs to select the isolated dispatch in the
    # engine TU. Helper definitions and the prelude come from the normal build.
    shutil.copyfile(source / "qn_ops_all.inc", dest / "qn_ops_all.inc")


if __name__ == "__main__":
    main(Path(sys.argv[1]), Path(sys.argv[2]))
