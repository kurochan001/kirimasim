#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Exercise context tasks calling exported SystemVerilog tasks with C-owned storage."""
import argparse
import itertools
from pathlib import Path
import subprocess
import tempfile


def design(width, token, first, second):
    return f"""module leaf #(parameter int BASE=3);
 int entries;
 import "DPI-C" context task visit_tasks(input int token, width, input string peer, inout int value, output int checks);
 import "DPI-C" context task enter_leaf(inout int value);
 import "DPI-C" context function int call_from_function();
 import "DPI-C" task call_from_ordinary();
 export "DPI-C" apply_sv = task apply_value;
 export "DPI-C" leaf_sv = task leaf_value;
 export "DPI-C" identity_sv = function identity_value;
 function automatic int identity_value(int x); return BASE+x; endfunction
 task automatic leaf_value(inout int v); entries++; v+=BASE; endtask
 task automatic apply_value(input int x, inout int v, output logic [{width - 1}:0] bits_out);
   int result;
   entries++; v+=x; bits_out='x; bits_out[0]=x[0];
   if ($test$plusargs("nested-function")) result=call_from_function();
   else enter_leaf(v);
 endtask
 task automatic exercise();
   int v, checks; v=7; visit_tasks({token},{width},"top.b",v,checks);
   $display("values %0d %0d",v,checks);
 endtask
endmodule
module top;
 leaf #(.BASE({first})) a(); leaf #(.BASE({second})) b();
 initial begin
   if ($test$plusargs("function")) void'(a.call_from_function());
   else if ($test$plusargs("ordinary")) a.call_from_ordinary();
   else a.exercise();
   $display("entries %0d %0d",a.entries,b.entries);
 end
endmodule
"""


def expected(token, first, second):
    return f"values {7 + 2 * token + first + second} {2 * token + first + second}\nentries 2 2\n"


def run(exe, root, *args):
    return subprocess.run([exe, "--cache-dir=cache", *map(str, args)], cwd=root, timeout=90,
                          text=True, capture_output=True)


def check(exe, lib, root):
    for width, token in ((1, 8), (33, 9), (64, 12), (129, 73)):
        sv = root / 'main.sv'
        sv.write_text(design(width, token, 3, 17))
        dump = run(exe, root, "--dump-sir=1", sv)
        assert dump.returncode == 0, dump.stderr
        (root / "main.sir").write_text(dump.stdout)
        saved = "--load-sir=main.sir"
        again = run(exe, root, "--dump-sir=1", saved)
        assert again.returncode == 0 and again.stdout == dump.stdout
        for tier, form in itertools.product(("vm", "native"), (sv, saved)):
            r = run(exe, root, "--tier=" + tier, "-sv_lib", lib, form)
            assert (r.returncode, r.stdout) == (0, expected(token, 3, 17)), (r.stdout, r.stderr)
            if width == 33:
                for flag in ("function", "ordinary", "nested-function"):
                    diag = "requires a context import" if flag == "ordinary" else "requires a context task import"
                    r = run(exe, root, "--tier=" + tier, "-sv_lib", lib, form, "+" + flag)
                    assert r.returncode == 2 and not r.stdout and diag in r.stderr, (flag, r.stdout, r.stderr)
        if width == 33:
            for old, new in [('dpiSignature="Tmi"', 'dpiSignature="vmi"'),
                             ('dpiSignature="iii"', 'dpiSignature="Tii"')]:
                assert old in dump.stdout
                (root / "bad.sir").write_text(dump.stdout.replace(old, new, 1))
                r = run(exe, root, "--load-sir=bad.sir")
                assert r.returncode == 2 and "invalid or conflicting scoped DPI export" in r.stderr
    (root / "timed.sv").write_text('module top; export "DPI-C" task wait_one; task wait_one(); #1; endtask endmodule\n')
    r = run(exe, root, "--dump-sir=1", "timed.sv")
    assert r.returncode == 0 and 'dpiExport="wait_one"' in r.stdout, (r.stdout, r.stderr)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--kirimasim", type=Path, required=True)
    p.add_argument("--library", type=Path, required=True)
    args = p.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        check(args.kirimasim.resolve(), args.library.resolve().with_suffix(""), Path(tmp))
