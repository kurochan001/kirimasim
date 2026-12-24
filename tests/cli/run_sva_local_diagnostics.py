#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The forms of local variables, match items, sequence methods, recursive
properties and asynchronous aborts outside P5.4 and P16 M6 are diagnosed at their place (ASSERTION_COVERAGE_SPEC,
"Sequences and properties"), and the verifier rejects saved SIR whose
property names a local out of range, gives a local a value of another
type or reads the matches of a local that is no detector's end point
(SIR_SPEC, "A module-scope concurrent property")."""

from pathlib import Path
import subprocess
import sys
import tempfile

BASE = """module top;
  bit clk, a, b;
  bit [3:0] v;
  int t;
  global clocking @(posedge clk); endclocking
  function automatic void note(int x); $display("%0d %0d", t, x); endfunction
  function automatic void bump(ref int x); x++; endfunction
  task automatic slow(int x); #1 $display("%0d", x); endtask
DECLS
  assert property (@(posedge clk) SPEC);
  initial begin
    #5 clk = 1; #5 clk = 0; #5 clk = 1;
  end
endmodule
"""

# Declarations, the property, the text on the line diagnosed, and the
# diagnostic.
CASES = [
    ("  property p;\n    real r;\n    (a, r = 1.0) |-> b;\n  endproperty",
     "p", "(posedge clk) p", "an assertion local variable of this type"),
    ("  property p;\n    bit [3:0] x;\n    (a, x[0] = b) |-> b;\n  endproperty",
     "p", "x[0] = b", "a match item that assigns anything but a whole local variable"),
    ("  sequence e;\n    bit [3:0] x;\n    @(posedge clk) (a, x = v, note(x)) ##1 b;\n"
     "  endsequence", "b |-> e.triggered", "note(x)",
     "a subroutine call in a sequence whose end point is read"),
    ("", "a |-> (b, bump(t))", "bump(t)", "a match item call with an argument that is not an input"),
    ("", "a |-> (b, slow(1))", "slow(1)", "a match item call of a task that may wait"),
    ("  property p;\n    bit x = a;\n    a until b;\n  endproperty",
     "p", "a until b", "a local variable declaration assignment in this property form"),
    # Recursive properties and asynchronous aborts (P16 M6).
    ("  property r(x, y, z);\n    x and (1'b1 |=> r(y, z, x));\n  endproperty",
     "r(a, b, t == 1)", "|=> r(y, z, x)",
     "a recursive property with more than two forms of its arguments"),
    ("  property r(x, y, local input int n);\n    x and (n > 0 |=> r(y, x, n - 1));\n  endproperty",
     "r(a, b, 3)", "|=> r(y, x, n - 1)",
     "local variable arguments of a recursive property whose other arguments change"),
    ("  property r(x, y = x);\n    (x or y) and (1'b1 |=> r(x));\n  endproperty",
     "r(a, b)", "|=> r(x)",
     "a default argument that reads another argument in a recursive property"),
    ("  checker k(event c, logic d);\n    rand bit f;\n    assume property (@c accept_on (d) f);\n"
     "  endchecker\n  k free(posedge clk, a);", "a", "accept_on (d) f",
     "asynchronous accept_on or reject_on in an assumption on free variables"),
    ("", "accept_on (a) $future_gclk(b)", "accept_on (a)",
     "asynchronous accept_on or reject_on beside a function of the next global tick"),
    ("  property p;\n    bit " + ", ".join(f"l{i}" for i in range(65)) + ";\n    a |-> b;\n"
     "  endproperty", "p", "(posedge clk) p", "local variables and sequence methods in one property"),
]


def check(exe, work):
    def run(*args, code):
        result = subprocess.run([exe, *args], cwd=work, capture_output=True, text=True, timeout=60)
        assert result.returncode == code, (args, result.returncode, result.stdout, result.stderr)
        return result

    for n, (decls, spec, marker, diagnostic) in enumerate(CASES):
        source = work / f"case{n}.sv"
        text = BASE.replace("DECLS", decls).replace("SPEC", spec)
        source.write_text(text)
        line = next(i for i, s in enumerate(text.splitlines(), 1) if marker in s)
        result = run(source, code=2)
        assert f"{source.name}:{line}:" in result.stderr and diagnostic in result.stderr, \
            (n, result.stderr)

    good = work / "good.sv"
    good.write_text(BASE.replace("DECLS", "  property p;\n    bit [3:0] x;\n"
                                          "    (a, x = v) |=> (v == x);\n  endproperty")
                    .replace("SPEC", "p"))
    sir = run("--dump-sir=1", good, code=0).stdout
    assert '"(novl (delay 0 0 (b 0) (assign 1 0)) (weak (b 2)))"' in sir, sir
    for old, new, diagnostic in [("(assign 1 0)", "(assign 1 1)", "local out of range"),
                                 ("(assign 1 0)", "(call 1)", "invalid concurrent property call"),
                                 ("(b 2)", "(assign 2 0)", "has the type of its local"),
                                 ("(b 2)", "(delay 0 0 (b 2) (assign 2 0))", "has two roles"),
                                 ("(b 2)", "(ends 0)", "reads the matches of no detector")]:
        bad = work / "bad.sir"
        bad.write_text(sir.replace(old, new, 1))
        result = run("--load-sir=" + str(bad), code=2)
        assert diagnostic in result.stderr, (old, new, result.stderr)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        check(Path(sys.argv[1]).resolve(), Path(directory))
