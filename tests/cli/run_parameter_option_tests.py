#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""-G<name>=<value> overrides a parameter of the top modules (CLI.md 2.1): the kinds of parameters,
the number of top modules, the commands, and the names and forms that are errors."""
import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

KINDS = """package p;
  typedef enum logic [1:0] {A, B, C} mode_t;
  typedef struct packed {logic [3:0] hi, lo;} pair_t;
endpackage
module sub #(parameter int W = 1);
  initial #1 $display("sub %0d", W);
endmodule
module top #(parameter int W = 1, parameter logic [3:0] V = 0, parameter real R = 0.5,
             parameter string S = "x", parameter p::mode_t M = p::A,
             parameter p::pair_t P = 8'h12, parameter int Q[2] = '{1, 2},
             parameter type T = int, localparam int L = W * 2);
  localparam int INNER = W + 1;
  sub u();
  initial $display("%0d %b %g %s %s %h %0d,%0d %0d %0d", W, V, R, S, M.name(), P, Q[0], Q[1], L,
                   INNER);
endmodule
"""
DEFAULT = ["1", "0000", "0.5", "x", "A", "12", "1,2", "2", "2"]
# (the value given, the fields of the line it changes).
VALUES = {"W=5": {0: "5", 7: "10", 8: "6"}, "W=3+4": {0: "7", 7: "14", 8: "8"},
          "W=5.7": {0: "6", 7: "12", 8: "7"},  # Rounded to the type of W (6.12.1).
          "V=4'b1x0z": {1: "1x0z"}, "R=1.25": {2: "1.25"}, 'S="a b=c"': {3: "a b=c"},
          "M=p::C": {4: "C"}, "P=8'hab": {5: "ab"}, "Q='{7, 8}": {6: "7,8"}}
TWO = ("module a #(parameter W = 1); initial $display(\"a%0d\", W); endmodule\n"
       "module b #(parameter W = 1, N = 2); initial #1 $display(\"b%0d %0d\", W, N); endmodule\n")
MIXED = ("module a #(parameter W = 1); initial $display(\"a%0d\", W); endmodule\n"
         "module b #(localparam W = 1); initial #1 $display(\"b%0d\", W); endmodule\n")
# A parameter with no default has a value only from the option.
BARE = "module bare #(parameter int W); initial $display(\"%0d\", W); endmodule\n"
FORM = "it needs the form -G<name>=<value>"
# (the options, what each error says after "-G<option>: ").
ERRORS = [(["-GX=3"], ["-GX=3: no top module has a parameter 'X'"]),
          (["-Gu=3"], ["-Gu=3: no top module has a parameter 'u'"]),
          (["-GL=7"], ["-GL=7: 'L' of top module 'top' is a localparam (6.20.4)"]),
          (["-GINNER=7"], ["-GINNER=7: 'INNER' of top module 'top' is a localparam (6.20.4)"]),
          (["-GT=byte"], ["-GT=byte: 'T' of top module 'top' is a type parameter"]),
          (["-GT=p::mode_t"], ["-GT=p::mode_t: 'T' of top module 'top' is a type parameter"]),
          (["-GW"], ["-GW: " + FORM]), (["-GW="], ["-GW=: " + FORM]),
          (["-G=3"], ["-G needs a nonempty <name>=<value>"]),
          (["-G", ""], ["-G needs a nonempty <name>=<value>"]),
          (["-Gtop.W=6"], ["-Gtop.W=6: a path is not allowed; name a parameter of a top module"]),
          (["-Gtop.u.W=6"], ["-Gtop.u.W=6: a path is not allowed; name a parameter of a top module"]),
          (["-GW=2", "-G", "W=2"], ["-GW=2: 'W' is given more than once"]),
          (["-GX=1", "-GW=5", "-GL=2"],
           ["-GX=1: no top module has a parameter 'X'",
            "-GL=2: 'L' of top module 'top' is a localparam (6.20.4)"])]


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--kirimasim", required=True)
    args = parser.parse_args()
    failures = []
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        for name, text in (("kinds.sv", KINDS), ("two.sv", TWO), ("mixed.sv", MIXED),
                           ("bare.sv", BARE), ("none.sv", "package q; endpackage\n"),
                           ("options.f", "-GW=5\nkinds.sv\n")):
            (tmp / name).write_text(text)

        def run(*words: str) -> subprocess.CompletedProcess:
            return subprocess.run([args.kirimasim, *words], cwd=tmp, capture_output=True, text=True,
                                  stdin=subprocess.DEVNULL, timeout=60)

        def expect(label: str, result: subprocess.CompletedProcess, stdout: str) -> None:
            if result.returncode != 0 or result.stdout != stdout:
                failures.append(f"{label}: exit {result.returncode}, output {result.stdout!r}, "
                                f"expected {stdout!r}; {result.stderr[-300:]}")

        def line(changes: dict) -> str:
            fields = [changes.get(k, field) for k, field in enumerate(DEFAULT)]
            return " ".join(fields) + "\nsub 1\n"  # The instance below keeps its value.

        expect("no option", run("--top=top", "kinds.sv"), line({}))
        for option, changes in VALUES.items():
            expect("-G" + option, run("-G" + option, "kinds.sv"), line(changes))
            expect("-G " + option, run("kinds.sv", "-G", option), line(changes))
        together = {k: v for option, changes in VALUES.items() if not option.startswith("W=3")
                    and option != "W=5.7" for k, v in changes.items()}
        words = ["-G" + option for option in VALUES if option not in ("W=3+4", "W=5.7")]
        expect("all together", run(*words, "kinds.sv"), line(together))
        expect("in a file of options", run("-f", "options.f"), line(VALUES["W=5"]))

        # The other commands take the same option.
        for command, source in ((["parse"], "kinds.sv"), (["--dump-sir=1"], "kinds.sv")):
            result = run(*command, "-GW=5", source)
            if result.returncode != 0:
                failures.append(f"{command} -GW=5: exit {result.returncode}: {result.stderr[-300:]}")
            if command[0] == "--dump-sir=1":
                (tmp / "kinds.sir").write_text(result.stdout)
        expect("saved SIR", run("--load-sir=kinds.sir"), line(VALUES["W=5"]))
        fixed = run("--load-sir=kinds.sir", "-GW=6")
        if fixed.returncode != 2 or fixed.stdout:
            failures.append(f"--load-sir with -G: exit {fixed.returncode}, {fixed.stdout!r}")
        tree = run("inspect", "-GW=5", "kinds.sv")
        if tree.returncode != 0 or "parameter W = 5\n" not in tree.stdout:
            failures.append(f"inspect -GW=5: exit {tree.returncode}, {tree.stdout!r}")

        # Every top module that has the parameter; --top chooses among them.
        expect("two top modules", run("-GW=4", "-GN=9", "two.sv"), "a4\nb4 9\n")
        expect("one of two has it", run("-GN=9", "two.sv"), "a1\nb1 9\n")
        expect("--top", run("--top=a", "-GW=4", "mixed.sv"), "a4\n")
        expect("no default", run("-GW=9", "bare.sv"), "9\n")

        # Errors of the option: exit 2 before the simulation, one line each.
        def rejected(label: str, words: list, wanted: list) -> None:
            result = run(*words)
            lines = [text.removeprefix("kirimasim: error: ") for text in result.stderr.splitlines()
                     if text.startswith("kirimasim: error: ")]
            if result.returncode != 2 or result.stdout or lines != wanted:
                failures.append(f"{label}: exit {result.returncode}, {lines}, expected {wanted}")

        commands = {"run": [], "parse": ["parse"], "inspect": ["inspect"],
                    "lib-create": ["lib-create", "--out-dir=lib"], "--dump-sir": ["--dump-sir=1"]}
        for label, command in commands.items():
            for options, wanted in ERRORS:
                rejected(f"{label} {options}", [*command, *options, "kinds.sv"], wanted)
        rejected("a localparam of one of two", ["-GW=4", "mixed.sv"],
                 ["-GW=4: 'W' of top module 'b' is a localparam (6.20.4)"])
        rejected("a parameter of a module that is not a top", ["--top=a", "-GN=4", "two.sv"],
                 ["-GN=4: no top module has a parameter 'N'"])
        rejected("no top module", ["-GW=4", "none.sv"],
                 ["-GW=4: no top module has a parameter 'W'"])
        rejected("also in a file of options", ["-GW=2", "-f", "options.f"],
                 ["-GW=5: 'W' is given more than once"])
        # A value that is not a constant expression of the parameter's type is slang's error.
        for option in ("-GW=foo", "-GS=abc", "-GM=2"):
            result = run(option, "kinds.sv")
            if result.returncode != 2 or result.stdout or "<command-line>:1:1: error: " not in \
                    result.stderr:
                failures.append(f"{option}: exit {result.returncode}, {result.stderr[-300:]}")
    for failure in failures:
        print("FAIL: " + failure, file=sys.stderr)
    if failures:
        return 1
    print("parameter option: values, commands, top modules and errors as CLI.md 2.1 says")
    return 0


if __name__ == "__main__":
    sys.exit(main())
