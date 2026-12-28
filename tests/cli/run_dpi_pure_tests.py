#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Pure imported functions among sampled operands (ASSERTION_COVERAGE_SPEC.md,
"Sampled operands"; IEEE 1800-2023 16.5.1, 16.6, 35.5.2).

The axes: the type of the argument and of the result x the place of the call
(a property of a module, a match item, a property of a procedure, $past,
$sampled in a procedure, an argument of another call, the disable
condition). The clock that samples the argument also changes it, so that a
call with the present value would give other counts. Then what is refused.
"""

import argparse
import concurrent.futures
from pathlib import Path
import subprocess
import sys
import tempfile

# SV type, C type, the value at the edge k, and what C returns for x.
TYPES = [
    ("int", "int", "k * 3 - 4", "x + 1"),
    ("byte unsigned", "unsigned char", "k + 200", "x + 1"),
    ("longint", "long long", "64'h100000000 + k", "x + 1"),
    ("bit", "unsigned char", "k % 2", "!x"),
    ("logic", "unsigned char", "k % 2", "!x"),
    ("real", "double", "k + 0.25", "x + 1"),
    ("shortreal", "float", "k + 0.25", "x + 1"),
]

# name: the statement that counts, where F is the call on `v` and WANT its
# value, at the first three of six edges only.
PLACES = {
    "directive": "assert property (@(posedge clk) F == WANT) hits++; else misses++;",
    "sequence": "cover property (@(posedge clk) F == WANT ##1 F == WANT) hits++;",
    "item": "property p; T x; (1, x = F) ##0 x == WANT; endproperty\n"
            "  assert property (@(posedge clk) p) hits++; else misses++;",
    "procedure": "always @(posedge clk) assert property (F == WANT) hits++; else misses++;",
    "sampled": "always @(posedge clk) begin #0; if ($sampled(F == WANT)) hits++; else misses++; end",
    "past": "assert property (@(posedge clk) k == 0 || $past(F == WANT)) hits++; else misses++;",
    "nested": "function automatic T same(T y); return y; endfunction\n"
              "  assert property (@(posedge clk) same(same_c(F)) == WANT) hits++; else misses++;",
}
COUNTS = {"sequence": "2 0", "past": "4 2"}


def design(kind, value, place):
    known = value.replace("k", "(k)")
    wanted = {"bit": "!v", "logic": "!v"}.get(kind, "v + 1")
    text = PLACES[place].replace("F", "next(v)").replace("WANT", f"({wanted}) && k < 3")
    words = [kind if word == "T" else word for word in text.replace("(T ", "( T ").split(" ")]
    return f"""module top;
  import "DPI-C" pure function {kind} next(input {kind} x);
  import "DPI-C" pure function {kind} same_c(input {kind} x);
  bit clk; int k, hits, misses;
  {kind} v = {value.replace("k", "0")};
  {" ".join(words).replace("( ", "(")}
  always @(posedge clk) begin k = k + 1; v = {known}; end
  initial begin
    repeat (6) begin #5 clk = 1; #5 clk = 0; end
    $display("%0d %0d", hits, misses);
    $finish(0);
  end
endmodule
"""


# What a property does not call: name, declaration, call, message.
REFUSED = [
    ("plain", 'import "DPI-C" function int next(input int x);', "next(v)",
     "a sampled call of an imported function that is not pure"),
    ("context", 'import "DPI-C" context function int next(input int x);', "next(v)",
     "a sampled call of an imported function that is not pure"),
    ("string", 'import "DPI-C" pure function int next(input string x);', 'next("a")',
     "a sampled function argument other than an integral or real input"),
    ("array", 'import "DPI-C" pure function int next(input int x[2]);', "next(two)",
     "a sampled function argument other than an integral or real input"),
]


def run(options, folder, library, name, text, tier):
    source = folder / f"{name}.sv"
    source.write_text(text, encoding="utf-8")
    done = subprocess.run([options.kirimasim, f"--tier={tier}", str(source), "-sv_lib", str(library)],
                          cwd=folder, capture_output=True, text=True, check=False, timeout=120)
    return done.returncode, done.stdout.strip(), done.stderr


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--kirimasim", required=True, type=lambda p: str(Path(p).resolve()))
    parser.add_argument("--cc", required=True)
    parser.add_argument("--jobs", type=int, default=2)
    options = parser.parse_args()
    failed = []
    with tempfile.TemporaryDirectory() as name:
        folder = Path(name)
        work = []
        for at, (kind, c_type, value, result) in enumerate(TYPES):
            source = folder / f"c{at}.c"
            source.write_text(f"{c_type} next({c_type} x) {{ return ({c_type})({result}); }}\n"
                              f"{c_type} same_c({c_type} x) {{ return x; }}\n", encoding="utf-8")
            library = folder / f"c{at}{'.dylib' if sys.platform == 'darwin' else '.so'}"
            flags = ["-dynamiclib"] if sys.platform == "darwin" else ["-shared"]
            subprocess.run([options.cc, "-std=c11", "-fPIC", *flags, str(source), "-o", str(library)],
                           check=True)
            for place in PLACES:
                for tier in ("vm", "native"):
                    work.append((f"{kind.replace(' ', '_')}_{place}_{tier}", library.with_suffix(""),
                                 design(kind, value, place), tier, COUNTS.get(place, "3 3")))
        with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
            runs = [(cell, pool.submit(run, options, folder, cell[1], cell[0], cell[2], cell[3]))
                    for cell in work]
            for cell, job in runs:
                code, out, err = job.result()
                if code != 0 or out != cell[4]:
                    failed.append(f"{cell[0]}: exit {code}, '{out}', not '{cell[4]}'\n{err[:400]}")
        for name, declared, call, message in REFUSED:
            text = (f"module top;\n  {declared}\n  bit clk; int v, two[2];\n"
                    f"  assert property (@(posedge clk) {call} == 1);\nendmodule\n")
            code, out, err = run(options, folder, folder / "c0", f"refused_{name}", text, "vm")
            if code != 2 or f"refused_{name}.sv:4:" not in err or message not in err:
                failed.append(f"refused {name}: exit {code}\n{err[:400]}")
    for line in failed:
        print(line)
    print(f"{len(work) + len(REFUSED) - len(failed)} of {len(work) + len(REFUSED)} calls behave")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
