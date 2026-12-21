#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Cross H.11.5 and H.14.2 with SV directions, ranges and source / saved input."""

import argparse
import itertools
from pathlib import Path
import random
import subprocess
import tempfile


def design(version, ascending, four):
    # Strings in normalized index order make the reference independent of the host words.
    rng = random.Random(35142)
    kind = "logic" if four else "bit"
    bounds = "3:99" if ascending else "99:3"
    prefix = "move" if version == "DPI-C" else "old"
    c_name = prefix + ("_logic" if four else "_bits")
    source = [
        "module top;", f"  typedef {kind} [{bounds}] word_t;",
        f'  import "{version}" {c_name} = function void transfer(input int i, j, n,',
        "    input word_t x, output word_t y, inout word_t z);",
        "  word_t x, y, z;",
    ]
    if four:
        source += [
            f'  import "{version}" {prefix}_row = function void copy_row(inout word_t data[]);',
            "  word_t rows [1:-1];",
        ]
    source.append("  initial begin")

    def literal(bits):
        return "97'b" + bits[::-1]

    def pattern():
        return "".join(rng.choice("01xz" if four else "01") for _ in range(97))

    for width in (1, 2, 7, 19, 31, 32):
        starts = (0, 1, 30, 31, 32, 33, 63, 64, 97 - width)
        for i, j in zip(starts, reversed(starts)):
            x, z = pattern(), pattern()
            y = x[:-1] + x[i]
            changed = z[:j] + x[i:i + width] + z[j + width:]
            source += [
                f"    x = {literal(x)}; z = {literal(z)};",
                f"    transfer({i}, {j}, {width}, x, y, z);",
                f"    if (x !== {literal(x)} || y !== {literal(y)} || z !== {literal(changed)})",
                f'      $fatal(1, "field {i} to {j}, width {width}");',
            ]
    if four:
        source += [
            "    rows[-1] = x; rows[0] = z; rows[1] = '0;",
            "    copy_row(rows);",
            "    if (rows[-1] !== x || rows[0] !== z || rows[1] !== x)",
            '      $fatal(1, "open array");',
        ]
    return "\n".join([*source, '    $display("passed");', "  end", "endmodule", ""])


def check(exe, library, work):
    def run(*args):
        result = subprocess.run([exe, "--cache-dir=" + str(work / "cache"), *args],
                                cwd=work, capture_output=True, text=True, timeout=45)
        assert result.returncode == 0, (args, result.returncode, result.stdout, result.stderr)
        return result.stdout

    for version, ascending, four in itertools.product(("DPI", "DPI-C"), (False, True), (False, True)):
        stem = f"{version}_{ascending}_{four}"
        sv, saved = work / (stem + ".sv"), work / (stem + ".sir")
        sv.write_text(design(version, ascending, four))
        sir = run("--dump-sir=1", sv)
        saved.write_text(sir)
        load = "--load-sir=" + str(saved)
        assert run("--dump-sir=1", load) == sir
        for tier, arg in itertools.product(("vm", "native"), (sv, load)):
            assert run("--tier=" + tier, "-sv_lib", library, arg) == "passed\n", (stem, tier, arg)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--library", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        check(args.kirimasim.resolve(), args.library.resolve().with_suffix(""), Path(tmp))
