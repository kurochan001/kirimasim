#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Negative controls of tools/random_constraints.py (TEST_SUITE.md, "Random
constraints"): stand-ins for kirimasim run it with a changed constraint block,
while the check in the design keeps the right one, or do not run it. The tool
has to report each mistake, and none without one."""

import argparse
import os
import subprocess
import sys
import tempfile
from pathlib import Path

TOOL = Path(__file__).resolve().parents[2] / "tools" / "random_constraints.py"
STAND_IN = """#!{python}
import re, subprocess, sys
source = sys.argv[-1]
text = open(source).read()
at = text.index("constraint k {{") + len("constraint k {{")
end = text.index("\\n  }}\\n", at)
block = text[at:end]
{change}
open(source, "w").write(text[:at] + block + text[end:])
sys.exit(subprocess.run([{exe!r}, source]).returncode)
"""
# The change, and what the tool says of one of the seeds.
MISTAKES = [
    ("nothing", "", None),
    # Constraints that are not met.
    ("dropped", 'block = ""', "calls gave values that break a constraint"),
    # A call that fails though there is a solution.
    ("contradiction", 'block += "\\n    1 == 0;"', "calls failed"),
    ("wide contradiction", 'block += "\\n    1 == 0;"', "a call failed though there is a solution"),
    # Solutions that never come.
    ("one value", "block += ''.join(f'\\n    soft {name} == 0;' for name in re.findall(r'rand .* (\\w+);\\n', text[:at]))",
     "solutions came"),
    ("refused", 'block += "\\n    nonsense;"', "error"),
    ("crash", "sys.exit(134)", "exit code 134"),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--kirimasim", required=True, type=lambda p: str(Path(p).resolve()))
    ap.add_argument("--jobs", type=int, default=2)
    args = ap.parse_args()
    failures = []
    with tempfile.TemporaryDirectory() as folder:
        for name, change, says in MISTAKES:
            stand_in = Path(folder) / name.replace(" ", "_")
            stand_in.write_text(STAND_IN.format(python=sys.executable, exe=args.kirimasim, change=change),
                                encoding="utf-8")
            os.chmod(stand_in, 0o755)
            done = subprocess.run([sys.executable, "-B", str(TOOL), "--kirimasim", str(stand_in), "--count", "60",
                                   "--jobs", str(args.jobs)], capture_output=True, text=True, check=False)
            if done.returncode != (says is not None) or (says or "0 failed") not in done.stdout:
                failures.append(f"{name}: exit {done.returncode}\n{done.stdout[-600:]}{done.stderr[-300:]}")
    print("\n".join(failures) or f"random constraints: {len(MISTAKES)} stand-ins are judged")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
