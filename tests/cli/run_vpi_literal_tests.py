#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The literals among the arguments of a call of an application (IEEE
1800-2023 37.42, 38.6): vpiConstType follows the spelling of the literal, as it
does for the constants of the object model (VPI_SPEC.md, "Constants").

Every literal goes to a task and to a function, called from every kind of
scope, in both tiers, from the source and from the saved SIR."""
import argparse
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from run_vpi_tests import ROOT, build_plugin

# The spelling, the kind, the size, the sign and the value. A real number has no
# sign to ask for: it is not vpiSigned.
LITERALS = [
    ("7", "vpiDecConst", 32, 1, f"{7:032b}"),
    ("8'd7", "vpiDecConst", 8, 0, f"{7:08b}"),
    ("8'sd7", "vpiDecConst", 8, 1, f"{7:08b}"),
    ("'d9", "vpiDecConst", 32, 0, f"{9:032b}"),
    ("4'dx", "vpiDecConst", 4, 0, "xxxx"),
    ("4'b1001", "vpiBinaryConst", 4, 0, "1001"),
    ("4'Sb1z0x", "vpiBinaryConst", 4, 1, "1z0x"),
    ("6'o17", "vpiOctConst", 6, 0, "001111"),
    ("6'soz7", "vpiOctConst", 6, 1, "zzz111"),
    ("12'hA5", "vpiHexConst", 12, 0, f"{0xa5:012b}"),
    ("8 'h ?f", "vpiHexConst", 8, 0, "zzzz1111"),
    ("70'h20_0000_0000_0000_0001", "vpiHexConst", 70, 0, f"{(0x20 << 64) + 1:070b}"),
    ("'0", "vpiBinaryConst", 1, 0, "0"),
    ("'1", "vpiBinaryConst", 1, 0, "1"),
    ("'x", "vpiBinaryConst", 1, 0, "x"),
    ("2.5", "vpiRealConst", 64, 0, "2.5"),
    ("1e3", "vpiRealConst", 64, 0, "1000"),
    ("3ns", "vpiTimeConst", 64, 0, "3"),
    ("1.5us", "vpiTimeConst", 64, 0, "1500"),
    ('"ab"', "vpiStringConst", 16, 0, "ab"),
]
ARGUMENTS = ", ".join(row[0] for row in LITERALS)
CALLS = {"task": f"$literals({ARGUMENTS});", "function": f"n = $literals_of({ARGUMENTS});"}
PLACES = {
    "module": "module top; int n; initial begin {0} end endmodule",
    "generate": "module top; if (1) begin : g int n; initial begin {0} end end endmodule",
    "interface": "interface i; int n; initial begin {0} end endinterface module top; i u(); endmodule",
    "program": "program i; int n; initial begin {0} end endprogram module top; i u(); endmodule",
    "function": "module top; function automatic void f(); int n; {0} endfunction initial f(); endmodule",
    "task": "module top; task automatic f(); int n; #1 {0} endtask initial f(); endmodule",
    "fork": "module top; int n; initial fork begin {0} end join endmodule",
    "method": "class c; int n; function void f(); {0} endfunction endclass "
              "module top; c h = new; initial h.f(); endmodule",
    "package": "package p; function automatic void f(); int n; {0} endfunction endpackage "
               "module top; initial p::f(); endmodule",
}


def lines(when):
    return [f"{when} {n} type constant kind {kind} size {size} signed {signed} value {value}"
            for n, (_, kind, size, signed, value) in enumerate(LITERALS)]


def differences(got, expected):
    """The first lines that differ, and the numbers of lines."""
    wrong = [pair for pair in zip(got, expected) if pair[0] != pair[1]]
    return wrong[:4], len(got), len(expected)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--cc", default="cc")
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    with tempfile.TemporaryDirectory(prefix="vpi literals ") as tmp:
        root = Path(tmp)
        plugin = root / "literals.vpi"
        build_plugin(args.cc, ROOT / "tests/probes/vpi/literals.c", plugin)

        def run(*options):
            ran = subprocess.run([exe, "--vpi=" + str(plugin), *map(str, options)],
                                 cwd=root, capture_output=True, text=True, timeout=120)
            return ran.returncode, ran.stdout.splitlines(), ran.stderr

        def check(item):
            (place, text), (form, call) = item
            source = root / f"{place}_{form}.sv"
            source.write_text("`timescale 1ns/1ns\n" + text.format(call) + "\n")
            failed = []
            code, dump, error = run("--dump-sir=1", source)
            encoded = [line for line in dump if line.startswith("sir 1 ")]
            shown = [line for line in dump if not line.startswith("sir 1 ")]
            if code != 0 or len(encoded) != 1 or shown != lines("compile"):
                return [(place, form, "dump", code, differences(shown, lines("compile")),
                         error[-300:])]
            saved = root / f"{place}_{form}.sir"
            saved.write_text(encoded[0] + "\n")
            for tier in ("vm", "native"):
                for model in (source, f"--load-sir={saved}"):
                    code, got, error = run(f"--tier={tier}", model)
                    if code != 0 or got != lines("compile") + lines("call"):
                        failed.append((place, form, tier, code,
                                       differences(got, lines("compile") + lines("call")),
                                       error[-300:]))
            return failed

        items = [(place, call) for place in PLACES.items() for call in CALLS.items()]
        with ThreadPoolExecutor(args.jobs) as pool:
            failed = [row for rows in pool.map(check, items) for row in rows]
        # A saved kind that does not fit its value is refused.
        saved = root / "module_task.sir"
        text = saved.read_text() if saved.exists() else ""
        for kind, value, message in (("decimal-literal", "real-literal", "needs a real value"),
                                     ("real-literal", "hex-literal", "needs integral data")):
            if not text:
                break
            damaged = root / f"{value}.sir"
            assert kind in text, f"{kind} is not in the saved form"
            damaged.write_text(text.replace(kind, value))
            code, _, error = run("--load-sir=" + str(damaged))
            if code != 2 or message not in error:
                failed.append(("damaged", kind, value, code, error[-300:]))
    for row in failed:
        print(row)
    print(f"vpi literals: {len(items)} designs, {len(LITERALS)} literals, {len(failed)} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
