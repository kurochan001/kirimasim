#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""IEEE 1800-2023 38.3, 38.19 and 38.20 across the VPI C boundary."""

import argparse
import itertools
from pathlib import Path
import tempfile

from run_vpi_tests import ROOT, bounded_run, build_plugin


def design(kind, ascending, reverse):
    packed = "-2:62" if ascending else "62:-2"
    unpacked = "[-1:1][7:6]" if reverse else "[1:-1][6:7]"
    lines = [
        "module top;",
        f"  typedef {kind} [{packed}] word_t;",
        f"  word_t rows {unpacked}, other {unpacked};",
        "  int i, j, used; integer k;",
        "  function automatic int bump(); used++; return used; endfunction",
        "  task automatic aliases(ref word_t full, const ref word_t view);",
        "    $check_pair(full, view);",
        "    $check_pair(full[1], view[1]);",
        "  endtask",
        "  task automatic inspect(input int pos);",
        "    word_t data, another;",
        "    $check_pair(data, data);",
        "    $check_pair(data, another);",
        "    $check_pair(data[pos], data[pos]);",
        "    aliases(data, data);",
        "    $check_capture(data, data[pos], pos);",
        "  endtask",
        "  initial begin",
    ]
    expected = []

    def pair(a, b, same, left=True, right=True):
        lines.append(f"    $check_pair({a}, {b});")
        expected.append(f"pair {int(left)}{int(right)}{int(same)}{int(same)}")

    for i, j, k in itertools.product((-1, 0, 1), (6, 7), (-2, 29, 30, 62)):
        lines.append(f"    i = {i}; j = {j}; k = {k};")
        lines.append("    $check_path(rows[i][j], rows[i][j][k], i, j, k);")
        expected.append("path")
        pair("rows[i][j]", f"rows[{i}][{j}]", True)
        pair("rows[i][j]", "other[i][j]", False)
        pair("rows[i][j]", "rows[i][13-j]", False)
        pair("rows[i][j][k]", f"rows[{i}][{j}][{k}]", True)
        pair("rows[i][j][k]", "rows[i][j][60-k]", k == 30)
        pair("rows[i][j][k]", "rows[i][j]", False)
    # Re-enter one call site with matching, different and missing elements.
    lines += [
        "    for (i = -2; i <= 2; i++) begin",
        "      $check_pair(rows[i][7], rows[0][7]);",
        "      $check_pair(rows[i][7], rows[i][7]);",
        "    end",
    ]
    for i in range(-2, 3):
        valid = -1 <= i <= 1
        expected += [f"pair {int(valid)}1{int(i == 0)}{int(i == 0)}",
                     "pair 1111" if valid else "pair 0000"]
    lines.append("    k = 63;")
    pair("rows[0][7][k]", "rows[0][7][-2]", False, False)
    lines.append("    k = 'x;")
    pair("rows[0][7][k]", "rows[0][7][k]", False, False, False)
    pair("bump()", "bump()", False)
    lines += [
        '    if (used != 0) $fatal(1, "comparison evaluated a function");',
        "    inspect(-2); inspect(62);",
        "  end",
        "endmodule",
    ]
    expected += (["pair 1111", "pair 1100"] + ["pair 1111"] * 3 + ["live"]) * 2 + ["expired"] * 2
    return "\n".join(lines) + "\n", expected


def check(exe, compiler, work):
    plugin = work / "identity.vpi"
    build_plugin(compiler, ROOT / "tests/probes/vpi/object_identity.c", plugin)

    def run(*options):
        cmd = [str(exe), "--cache-dir=" + str(work / "cache"), "--vpi=" + str(plugin), *options]
        result = bounded_run.run(cmd, cwd=work, timeout=45)
        assert result.returncode == 0, (options, result.stderr, result.stdout[-200:])
        return result.stdout

    for args in itertools.product(("bit", "logic"), (False, True), (False, True)):
        source, expected = design(*args)
        path = work / "design.sv"
        saved = work / "design.sir"
        path.write_text(source)
        saved.write_text(run("--dump-sir=1", str(path)))
        load = "--load-sir=" + str(saved)
        assert run("--dump-sir=1", load) == saved.read_text()
        for tier, design_input in itertools.product(("vm", "native"), (str(path), load)):
            actual = run("--tier=" + tier, design_input).splitlines()
            for i, (got, want) in enumerate(itertools.zip_longest(actual, expected)):
                assert got == want, (args, tier, design_input, i, got, want, actual[-14:])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", required=True, type=Path)
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="vpi identity ") as tmp:
        check(args.kirimasim.resolve(), args.cc, Path(tmp))
