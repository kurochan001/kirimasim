#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Exercise imported task status, copy-out, scope and time in both execution tiers."""

import argparse
import itertools
import json
import subprocess
import tempfile
from pathlib import Path


def design(width, low, size, down, token):
    high = low + size - 1
    bounds = f"{high}:{low}" if down else f"{low}:{high}"
    digits = "xz01"
    literal = f"{width}'b" + "".join(digits[(i + token) % 4] for i in reversed(range(width)))
    lines = [
        "`timescale 1ns/1ps",
        "module child;",
        '  import "DPI-C" context exercise_task = task exercise(input int token, string scope,',
        f"      input int line_no, int width, logic [{width-1}:0] data, inout logic [{width-1}:0] copy,",
        '      output int count, inout int value, inout int items[]);',
        f"  logic [{width-1}:0] copy;",
        f"  int items[{bounds}]; int count, value;",
        "  task automatic run(input string path);",
        f"    value = -{token}; copy = '0;",
        *[f"    items[{i}] = {token} + {i};" for i in range(low, high + 1)],
    ]
    call_line = len(lines) + 1
    lines += [f"    exercise({token}, path, {call_line}, {width}, {literal}, copy, count, value, items);",
              f"    if (value != {token+17} || count != {size} || copy !== {literal})",
              '      $fatal(1, "task outputs or packed bits");',
              *[f'    if (items[{i}] != {token-i}) $fatal(1, "array at {i}");'
                for i in range(low, high + 1)],
              "  endtask", "endmodule", "module top; child a(); child b();",
              '  initial begin #3; a.run("top.a"); b.run("top.b");',
              '    if ($time != 3) $fatal(1, "task time");',
              '    $display("passed"); end', "endmodule", ""]
    return "\n".join(lines)


def verify(exe, library, root):
    def run(*args, code=0):
        p = subprocess.run([exe, "--cache-dir=cache", *map(str, args)], cwd=root, text=True,
                           capture_output=True, timeout=45)
        assert p.returncode == code, (args, p.returncode, p.stderr, p.stdout)
        return p

    sv = root / "top.sv"
    sir = root / "saved.sir"
    load = "--load-sir=" + str(sir)
    def forms(source):
        sv.write_text(source)
        text = run("--dump-sir=1", sv).stdout
        sir.write_text(text)
        assert run("--dump-sir=1", load).stdout == text
        return itertools.product(("--tier=vm", "--tier=native"), (sv, load))

    for i, width in enumerate((1, 31, 32, 33, 64, 65, 97)):
        for tier, source in forms(design(width, i - 4, 2 + i % 3, i % 2, i + 1)):
            assert run(tier, "-sv_lib", library, source).stdout == "passed\n"

    for status in (0, 1, 2, -1):
        src = "\n".join(["`timescale 1ns/1ps", "module top;",
                         '  import "DPI-C" task return_status(input int status);',
                         f'  initial begin #5; return_status({status}); $display("continued"); end',
                         '  final $display("final");', "endmodule", ""])
        for tier, source in forms(src):
            p = run(tier, "-sv_lib", library, "--result=result.json", source, code=int(status != 0))
            record = json.loads((root / "result.json").read_text())
            assert record["end"]["time"] == {"steps": "5000", "precision": "1ps", "text": "5 ns"}, record
            if status:
                assert p.stdout == "final\n" and record["end"]["reason"] == "fatal", record
                assert record["reports"]["fatal"] == 1 and record["first_error"]["kind"] == "fatal"
                assert record["first_error"]["line"] == 4
                assert "DPI-C task 'return_status' returned nonzero disable status" in p.stderr
            else:
                assert p.stdout == "continued\nfinal\n" and record["end"]["reason"] == "quiescent"
            missing = run(tier, source, code=2)
            assert "unresolved DPI-C task 'return_status'" in missing.stderr

    # A result code in a formal position must not accept a saved task invocation.
    text = sir.read_text()
    assert '"Tii"' in text
    sir.write_text(text.replace('"Tii"', '"TiT"'))
    assert "DPI" in run(load, code=2).stderr

    for tier, source in forms('module child; import "DPI-C" task idle(); endmodule\n'
                              'module top; child a(); child b(); endmodule\n'):
        assert run(tier, source).stdout == ""

    forms('module top; import "DPI-C" task do_task();\n'
          '  import "DPI-C" function void do_function();\n'
          '  initial begin do_task(); do_function(); end endmodule\n')
    text = sir.read_text()
    assert '"do_task"' in text and '"do_function"' in text
    sir.write_text(text.replace('"do_function"', '"do_task"'))
    assert "conflicting DPI signatures" in run(load, code=2).stderr


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--library", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        verify(args.kirimasim.resolve(), args.library.resolve().with_suffix(""), Path(tmp))
