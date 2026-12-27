#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""What the matrix of the interface methods that modules define
(tools/gen_extern_method_matrix.py) cannot show (IEEE 1800-2023 25.7): the
name through a module that defines the task, disable, the full name of a
definition, the calls that no module answers, and what is illegal.
"""

import argparse
import re
import subprocess
import sys
import tempfile
from pathlib import Path

BUS = """`timescale 1ns/1ns
interface bus; int hits; extern forkjoin task all(input int n); extern function int one(int n = 5);
endinterface
module bank #(int D = 1)(bus b);
  task b.all(input int n); #D b.hits += D; $display("%0t %m %0d", $time, n); endtask
endmodule
module single(bus b); function int b.one(int n = 1); $display("%m"); return n; endfunction endmodule
"""
# The source after BUS, and the lines on standard output.
RUNS = {
    # 25.7.4: every definition through the interface, one through its module.
    "names": ("""module top; bus i(); bank #(3) x(i); bank #(1) y(i); single s(i);
  initial begin
    i.all(1); $display("%0t", $time); y.b.all(2); $display("%0t %0d", $time, i.hits);
    $display("%0d %0d", i.one(), s.b.one(7));
  end
endmodule
""", ["1 top.y.b.all 1", "3 top.x.b.all 1", "3", "4 top.y.b.all 2", "4 5", "top.s.b.one",
      "top.s.b.one", "5 7"]),
    # 25.7.4: disable through the interface ends every call, and through the
    # module only the one of that module.
    "disable": ("""module top; bus i(); bank #(3) x(i); bank #(1) y(i); single s(i);
  initial begin
    fork i.all(1); #2 disable i.all; join
    $display("%0t %0d", $time, i.hits);
    fork i.all(2); #2 disable x.b.all; join
    $display("%0t %0d", $time, i.hits);
    fork i.all(3); #2 disable y.b.all; join
    $display("%0t %0d", $time, i.hits);
  end
endmodule
""", ["1 top.y.b.all 1", "2 1", "3 top.y.b.all 2", "4 2", "5 top.y.b.all 3", "7 top.x.b.all 3",
      "7 6"]),
    "disable_all": ("""module top; bus i(); bank #(3) x(i); bank #(4) y(i); bank #(5) z(i);
  single s(i);
  initial begin
    fork i.all(1); #2 disable i.all; join
    $display("%0t %0d", $time, i.hits); #9 $display("%0t %0d", $time, i.hits);
  end
endmodule
""", ["2 0", "11 0"]),
    # The branches start in the order of the instances (UNSPECIFIED_BEHAVIOR.md).
    "order": ("""interface now; extern forkjoin task all(output int n); endinterface
module say #(int N = 0)(now b); task b.all(output int n); $write("%0d ", N); n = N; endtask endmodule
module top; now i(); say #(2) a(i); say #(9) c(i); for (genvar g = 4; g < 7; g++) say #(g) d(i);
  bus j(); single s(j); int r;
  initial begin i.all(r); $display("last %0d", r); end
endmodule
""", ["2 9 4 5 6 last 6"]),
    # 9.2.2.2.1: what the definition reads wakes the always_comb that calls it.
    "always_comb": ("""interface get; extern function int value(int n); endinterface
module source(get b); int k = 1; function int b.value(int n); return k + n; endfunction
  initial #5 k = 7; endmodule
module top; get i(); source s(i); bus j(); single u(j); int y;
  always_comb y = i.value(2);
  initial begin #1 $display("%0d", y); #9 $display("%0d", y); end
endmodule
""", ["3", "9"]),
    # A class that only the body of a definition uses is part of the design.
    "class_in_body": ("""interface get; extern function int value(); endinterface
module source(get b);
  class box; int n; function new(int k); n = k; endfunction
    virtual function int twice(); return 2 * n; endfunction endclass
  class more extends box; function new(int k); super.new(k); endfunction
    virtual function int twice(); return 3 * n; endfunction endclass
  function automatic int b.value(); more m = new(6); box x = m; return x.twice(); endfunction
endmodule
module top; get i(); source s(i); bus j(); single u(j); initial $display("%0d", i.value());
endmodule
""", ["18"]),
    # A module may define the methods of an interface instance of its own.
    "own_instance": ("""module top; bus i(); int k = 2; bank x(i);
  task i.all(input int n); $display("%0t %m %0d", $time, n * k); endtask
  function int i.one(int n = 1); return n * k; endfunction
  initial begin i.all(1); $display("%0t", $time); x.b.all(2); $display("%0t %0d", $time, i.one());
  end
endmodule
""", ["0 top.i.all 2", "1 top.x.b.all 1", "1", "2 top.x.b.all 2", "2 10"]),
    # Each instance of the interface has its own definitions.
    "instances": ("""module top; bus i[2](); bank #(1) x(i[0]); bank #(2) y(i[1]); bank #(4) z(i[1]);
  single s[2](i); virtual bus v;
  initial begin
    i[0].all(1); $display("%0t", $time); i[1].all(2); $display("%0t", $time);
    v = i[1]; v.all(3); $display("%0t %0d", $time, v.one(8));
  end
endmodule
""", ["1 top.x.b.all 1", "1", "3 top.y.b.all 2", "5 top.z.b.all 2", "5", "7 top.y.b.all 3",
      "9 top.z.b.all 3", "top.s[1].b.one", "9 8"]),
}
# The source, the lines on standard output, the error of the run, the exit
# code, and the exit code with --fail-on-error.
FAULTS = {
    # 25.7.4: a call of an extern forkjoin task without a definition is an
    # error that returns at once.
    "nobody": (BUS + """module top; bus i(); single s(i);
  initial begin i.all(1); $display("goes on at %0t", $time); end
endmodule
""", ["goes on at 0"], "9: error: no module defines the task 'all' [top @ 0ns]", 0, 1),
    "nobody_virtual": (BUS + """module top; bus i(); single s(i); virtual bus v = i;
  initial begin #1 v.all(1); $display("goes on at %0t", $time); end
endmodule
""", ["goes on at 1"], "9: error: no module defines the task 'all' [top @ 1ns]", 0, 1),
    # Only through a virtual interface can a call reach an instance in which
    # nothing defines what a modport exports (25.7).
    "nobody_exports": ("""interface bus; modport m(export function int go()); endinterface
module has(bus.m b); function int b.go(); return 3; endfunction endmodule
module top; bus i(), j(); has h(i); virtual bus v = i;
  initial begin $display("%0d", v.go()); v = j; $display("%0d", v.go()); end
endmodule
""", ["3"], "4: fatal: no module defines 'go' [top @ 0ns]", 1, 1),
}
REFUSED = {
    "side_effects": ("""interface bus; extern function int one(); endinterface
module put(bus b); int k; function int b.one(); k = 1; return k; endfunction endmodule
module top; bus i(); put p(i); bit c; assert property (@(posedge c) i.one() == 1); endmodule
""", "3:69: error: function 'one' is called in a concurrent assertion but writes 'k'"),
    "undefined": ("interface bus; extern task go(); endinterface\n"
                  "module top; bus i(); initial i.go(); endmodule\n",
                  "1:28: error: no implementation found for extern task bus.go"),
    "defined_twice": ("interface bus; extern task go(); endinterface\n"
                      "module m(bus b); task b.go(); endtask endmodule\n"
                      "module top; bus i(); m x(i); m y(i); initial i.go(); endmodule\n",
                      "2:25: error: more than one implementation provided for extern task b.go"),
    "broadcast_function": ("interface bus; extern forkjoin function void f(); endinterface\n"
                           "module top; bus i(); endmodule\n",
                           "1:23: error: only extern tasks can be declared 'forkjoin'"),
}


def run(exe, text, flags, work):
    (work / "x.sv").write_text(text)
    return subprocess.run([exe, *flags], cwd=work, text=True, capture_output=True, timeout=120,
                          check=False)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("kirimasim", type=lambda p: str(Path(p).resolve()))
    exe = ap.parse_args().kirimasim
    bad, count = [], 0
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        for name, (text, wanted) in RUNS.items():
            dump = run(exe, BUS + text, ["--dump-sir=1", "--top=top", "x.sv"], work).stdout.splitlines()
            (work / "x.sir").write_text("".join(r + "\n" for r in dump if r.startswith("sir 1 ")))
            for tier in ("vm", "native"):
                for model in (["--top=top", "x.sv"], ["--load-sir=x.sir"]):
                    result = run(exe, BUS + text, [f"--tier={tier}", *model], work)
                    count += 1
                    if result.returncode != 0 or result.stdout.splitlines() != wanted:
                        bad.append(f"{name} {tier} {model}: exit code {result.returncode}, "
                                   f"{result.stdout.splitlines()} {result.stderr[-300:]}")
        for name, (text, wanted, error, code, strict) in FAULTS.items():
            for tier in ("vm", "native"):
                for flags, expected in (([], code), (["--fail-on-error"], strict)):
                    result = run(exe, text, [f"--tier={tier}", "--top=top", *flags, "x.sv"], work)
                    count += 1
                    if (result.returncode != expected or result.stdout.splitlines() != wanted
                            or f"x.sv:{error}" not in result.stderr.splitlines()):
                        bad.append(f"{name} {tier} {flags}: exit code {result.returncode}, "
                                   f"{result.stdout.splitlines()} {result.stderr[-300:]}")
        for name, (text, wanted) in REFUSED.items():
            result = run(exe, text, ["x.sv"], work)
            count += 1
            errors = re.findall(r"^x\.sv:(.*error: .*)$", result.stderr, re.M)
            if result.returncode != 2 or not errors or not errors[0].startswith(wanted):
                bad.append(f"{name}: exit code {result.returncode}, {errors}")
    for line in bad:
        print(line, file=sys.stderr)
    print(f"extern methods: {count} runs, {len(bad)} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
