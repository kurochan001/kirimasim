#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The bounds of enumerations in the object model of VPI (IEEE 1800-2023 6.19.4,
37.16 detail 28, 37.17 detail 20): those that the base type declares, and an
enumeration is a scalar or a vector as an object of its base type is.

Each design has the same objects of an enumeration and of its base type, in every
place that holds one, and asks for both by name and as arguments of a call, in
both tiers, from the source and from the saved SIR."""
import argparse
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from run_vpi_tests import ROOT, build_plugin

# The base type, its bounds (none for a scalar), its sign and whether it has x and z, and
# whether a packed array can have elements of it (7.4.1).
BASES = {
    "down": ("logic [3:0]", (3, 0), 0, True, True),
    "offset": ("logic [7:4]", (7, 4), 0, True, True),
    "up": ("bit [0:3]", (0, 3), 0, False, True),
    "negative": ("logic signed [1:-2]", (1, -2), 1, True, True),
    "one_bit_vector": ("logic [3:3]", (3, 3), 0, True, True),
    "wide": ("bit [71:8]", (71, 8), 0, False, True),
    "logic": ("logic", None, 0, True, True),
    "bit": ("bit", None, 0, False, True),
    "byte": ("byte", (7, 0), 1, False, False),
    "integer": ("integer", (31, 0), 1, True, False),
}
# How the enumeration names its base type. Without one it is int.
FORMS = ("written", "named")
PLACES = ("var", "net", "arr[1]", "us.m", "ps.m", "pk[1]", "g.var", "u.var")


def design(base, form, has_net, has_packed, value):
    kind = {"written": base, "named": "base_t", "default": ""}[form]
    net = "".join(f"  wire {t} {k}_net = {v};\n" for t, k, v in (("e_t", "e", "ONE"),
                                                                 ("base_t", "p", value))) if has_net else ""
    packed = f"  e_t [1:0] e_pk = {{2{{ONE}}}};\n  base_t [1:0] p_pk = {{2{{{value}}}}};\n" if has_packed else ""
    names = [f"{'top.' if '.' not in p or p[:2] in ('us', 'ps') else 'top.' + p.split('.')[0] + '.'}"
             f"{k}_{p if p[:2] in ('us', 'ps') else p.split('.')[-1]}"
             for p in PLACES for k in "ep" if (has_net or p != "net") and (has_packed or p != "pk[1]")]
    text = f"""`timescale 1ns/1ns
package pack;
  typedef {base} base_t;
  typedef enum {kind} {{ONE = {value}}} e_t;
endpackage
import pack::*;
interface bus;
  e_t e_var = ONE;
  base_t p_var = {value};
endinterface
module top;
  e_t e_var = ONE;
  base_t p_var = {value};
{net}  e_t e_arr[2] = '{{2{{ONE}}}};
  base_t p_arr[2] = '{{2{{{value}}}}};
  struct {{ e_t m; }} e_us = '{{ONE}};
  struct {{ base_t m; }} p_us = '{{{value}}};
  struct packed {{ e_t m; }} e_ps = ONE;
  struct packed {{ base_t m; }} p_ps = {value};
{packed}  if (1) begin : g
    e_t e_var = ONE;
    base_t p_var = {value};
  end
  bus u();
  task automatic pass(input e_t e, input base_t p);
    $bounds(e, p);
  endtask
  initial begin
    #1 $bounds(e_var, p_var, e_arr[1], p_arr[1], e_us.m, p_us.m);
    pass(e_var, p_var);
    $bounds("{' '.join(names)}");
  end
endmodule
"""
    return text, names


def described(label, bits, bounds, signed, named=False):
    line = (f"{label}: value {bits} size {len(bits)} signed {signed} "
            f"scalar {int(bounds is None)} vector {int(bounds is not None)}")
    if bounds is None:
        return line
    line += f" bounds {bounds[0]} {bounds[1]} bits " + " ".join(bits)
    if named:
        line += " names " + " ".join(bits) + f" then {'10'[int(bits[0])]}{bits[1:]}"
    return line


def expected(names, bits, bounds, signed):
    arguments = [described(str(n), bits, bounds, signed) for n in range(6)]
    passed = [described(str(n), bits, bounds, signed) for n in range(2)]
    return arguments + passed + [described(name, bits, bounds, signed, True) for name in names]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--cc", default="cc")
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    cases = [(name, form, *base) for name, base in BASES.items() for form in FORMS]
    cases.append(("default", "default", "int", (31, 0), 1, False, False))
    with tempfile.TemporaryDirectory(prefix="vpi bounds ") as tmp:
        root = Path(tmp)
        plugin = root / "bounds.vpi"
        build_plugin(args.cc, ROOT / "tests/probes/vpi/bounds.c", plugin)

        def run(*options):
            ran = subprocess.run([exe, "--vpi=" + str(plugin), *map(str, options)],
                                 cwd=root, capture_output=True, text=True, timeout=120)
            return ran.returncode, ran.stdout.splitlines(), ran.stderr

        def check(case):
            name, form, base, bounds, signed, has_net, has_packed = case
            width = abs(bounds[0] - bounds[1]) + 1 if bounds else 1
            bits = ("110100101100" * 6)[:width]
            text, names = design(base, form, has_net, has_packed,
                                 f"{width}'{'s' if signed else ''}b{bits}")
            wanted = expected(names, bits, bounds, signed)
            source = root / f"{name}_{form}.sv"
            source.write_text(text)
            code, dump, error = run("--dump-sir=1", source)
            encoded = [line for line in dump if line.startswith("sir 1 ")]
            if code != 0 or len(encoded) != 1:
                return [(name, form, "dump", code, error[-300:])]
            saved = root / f"{name}_{form}.sir"
            saved.write_text(encoded[0] + "\n")
            failed = []
            for tier in ("vm", "native"):
                for model in (source, f"--load-sir={saved}"):
                    code, got, error = run(f"--tier={tier}", model)
                    if code != 0 or got != wanted:
                        wrong = [pair for pair in zip(got, wanted) if pair[0] != pair[1]]
                        failed.append((name, form, tier, code, len(got), len(wanted), wrong[:3],
                                       error[-300:]))
            return failed

        with ThreadPoolExecutor(args.jobs) as pool:
            failed = [row for rows in pool.map(check, cases) for row in rows]
    for row in failed:
        print(row)
    print(f"vpi bounds: {len(cases)} designs, {len(failed)} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
