#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""What nets show at time 0 (SCHEDULER_SPEC.md 6.1, steps 2, 4, 6 and 7).

A bit that a driver writes is x until the driver first writes it. The
continuous assignments are evaluated once before any initial procedure
starts, and so are the networks that resolve joined nets, switches and nets
with strengths (#329). The standard leaves this order open (1800-2023 4.7),
so this is a test of kirimasim's own rule and no suite test.

A design for each value that a constant net drives (VALUES) has one module
for each way to drive the net (NETS) x place (PLACES). Each prints what an
initial and an always_comb read first, and every change of the net at time
0: one change, to the value, or none when the net started at it. It runs on
the VM, with native code and from saved SIR.
"""

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

VALUES = {"zero": "0", "one": "1", "z": "z"}

# name: the declarations with the drivers, which drive the net `value`, and
# the bit that is read.
NETS = {"assignment": ("wire n; assign n = value;", "n"),
        "whole net through a port": ("wire n; drive u(n, value);", "n"),
        "element through a port": ("wire n[2]; drive u(n[1], value);", "n[1]"),
        "bit through a port": ("wire [3:0] n; drive u(n[2], value);", "n[2]"),
        "part through a port": ("wire [3:0] n; drive2 u(n[2:1], value);", "n[2]"),
        "element at a port that reads":
            ("wire n[2]; drive u(n[1], value); listen v(n[1]);", "v.io"),
        "element through two ports": ("wire n[2]; pass u(n[1], value);", "n[1]"),
        "element of an interface": ("joined f(); drive u(f.n[1], value);", "f.n[1]"),
        "tran": ("wire n, m; tran (n, m); assign m = value;", "n"),
        "tranif1": ("wire n, m; tranif1 (n, m, 1'b1); assign m = value;", "n"),
        "alias of a part": ("wire [1:0] n; wire m; alias m = n[1]; assign m = value;", "n[1]"),
        "two drivers": ("wire n; assign n = value; assign n = value;", "n"),
        "two strengths": ("wire n; assign (pull0, pull1) n = value; assign n = 1'bz;", "n"),
        "wired and": ("wand n; assign n = value; assign n = 1'bz;", "n"),
        "trireg": ("trireg n; assign n = value;", "n"),
        "trireg through a port": ("trireg [1:0] n; drive u(n[1], value);", "n[1]")}

# name: what stands around the module's items, and the path to the net.
PLACES = {"module": ("{items}", "{net}"),
          "generate": ("for (genvar g = 0; g < 1; g++) begin : b {items} end", "b[0].{net}")}

SHARED = ["module drive(inout wire io, input wire i); assign io = i; endmodule",
          "module drive2(inout wire [1:0] io, input wire i); assign io = {i, i}; endmodule",
          "module listen(inout wire io); endmodule",
          "module pass(inout wire io, input wire i); drive u(io, i); endmodule",
          "interface joined; wire n[2]; endinterface"]


def started(net, value):
    """What the net holds before its drivers first write. A net behind a
    switch that a control turns on has no driver and is not joined yet."""
    return "z" if net == "tranif1" else "x"


def design(value):
    modules, places, expected = [], [], []
    for net, (items, bit) in NETS.items():
        # A trireg whose driver is off keeps the x that it starts with (6.7.1).
        shown = "x" if net.startswith("trireg") and value == "z" else value
        changes = "" if shown == started(net, value) else f" {shown}"
        for place, (around, path) in PLACES.items():
            k = len(places)
            read = path.format(net=bit)
            label = f"{net}, {place}"
            modules += [f"module m{k};", f"  wire value = 1'b{value};",
                        "  " + around.format(items=items), '  string changes = "";',
                        "  logic at_initial, at_comb; bit ran;",
                        f'  always @({read}) changes = {{changes, $sformatf(" %b", {read})}};',
                        f"  initial at_initial = {read};",
                        f"  always_comb if (!ran) begin at_comb = {read}; ran = 1; end",
                        f"  final $display(\"{label}: initial %b, always_comb %b, changes to%s\",",
                        "                 at_initial, at_comb, changes);", "endmodule"]
            places.append(f"  m{k} u{k}();")
            expected.append(f"{label}: initial {shown}, always_comb {shown}, changes to{changes}")
    return "\n".join([*SHARED, *modules, "module top;", *places, "endmodule", ""]), expected


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--kirimasim", required=True, type=lambda p: str(Path(p).resolve()))
    args = ap.parse_args()
    bad = 0
    with tempfile.TemporaryDirectory() as work:
        def run(*options):
            return subprocess.run([args.kirimasim, *options], cwd=work, capture_output=True,
                                  text=True, check=False, timeout=300)
        for name, value in VALUES.items():
            source, expected = design(value)
            (Path(work) / "x.sv").write_text(source)
            (Path(work) / "x.sir").write_text(run("--dump-sir=1", "x.sv").stdout)
            for options in (["--tier=vm", "x.sv"], ["--tier=native", "x.sv"], ["--load-sir=x.sir"]):
                p = run(*options)
                got = p.stdout.splitlines()
                if p.returncode == 0 and got == expected:
                    continue
                bad += 1
                print(f"{name} {options[0]}: exit code {p.returncode}\n{p.stderr}", file=sys.stderr)
                for line in sorted(set(got) ^ set(expected)):
                    print(("  got      " if line in got else "  expected ") + line,
                          file=sys.stderr)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
