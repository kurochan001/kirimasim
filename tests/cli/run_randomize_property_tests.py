#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Keep the property simulations under the warning override (CLI.md 2.1)."""

import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import bounded_run  # noqa: E402
import gen_std_randomize_property_matrix as matrix  # noqa: E402


def main(exe):
    with tempfile.TemporaryDirectory() as work:
        for method in matrix.METHODS:
            for spelling in matrix.cases(method):
                if matrix.SPELLINGS[spelling][0] != "this.":
                    continue
                name = f"{matrix.PREFIX}{method}_{spelling}"
                source = matrix.OUT / f"{name}.sv"
                want = source.with_suffix(".expected").read_text()
                calls = source.read_text().count("std::randomize(this.")
                result = bounded_run.run([exe, "-Wno-error=nonstandard-randomize",
                                          "--top=top", str(source)], cwd=work)
                warnings = sum("warning:" in line and "[-Wnonstandard-randomize]" in line
                               for line in result.stderr.splitlines())
                if (result.returncode or not calls or warnings != calls or result.stdout != want):
                    print(f"{name} exit {result.returncode}, {warnings} warnings for {calls} calls",
                          result.stdout, result.stderr, file=sys.stderr)
                    return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
