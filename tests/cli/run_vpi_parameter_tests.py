#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check effective parameters before and during simulation, including saved SIR."""

import argparse
from pathlib import Path
import re
import subprocess
import tempfile

from run_vpi_tests import ROOT, build_plugin


def design(width, seed):
    pattern = "".join("x01z"[(index + seed) % 4] for index in range(width))
    return f"""module leaf #(parameter int N=1,
    parameter logic [{width-1}:0] BITS='1, parameter real GAIN=3.5,
    parameter string TEXT="plain");
    localparam int OFFSET=N-10;
    if (1) begin : g localparam int COPY=OFFSET+2; end
endmodule
module top;
    leaf #(.N({seed-13}), .BITS({width}'b{pattern}), .GAIN(0.25), .TEXT("bus {seed}")) one();
    leaf #(.N({seed+23}), .TEXT("")) two();
    initial #1;
endmodule
""", pattern


def expected(width, seed, pattern):
    rows = []
    for name, n, bits, gain, text in (("one", seed - 13, pattern, "0.250", f"bus {seed}"),
                                      ("two", seed + 23, "1" * width, "3.500", "")):
        for phase in ("compile", "run"):
            for key, local, value in (("N", 0, n), ("BITS", 0, bits), ("GAIN", 0, gain),
                                      ("TEXT", 0, text), ("OFFSET", 1, n - 10),
                                      ("g.COPY", 1, n - 8)):
                rows.append(f"{phase} top.{name}.{key} {local} {value}".rstrip())
    return sorted(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--cc", required=True)
    args = parser.parse_args()
    exe = args.kirimasim.resolve()
    with tempfile.TemporaryDirectory(prefix="kirimasim-vpi-parameter-") as tmp:
        root = Path(tmp)
        lib = root / "parameters.vpi"
        build_plugin(args.cc, ROOT / "tests/probes/vpi/parameters.c", lib)
        for width, seed in ((1, 3), (33, 6), (65, 12), (129, 19)):
            sv, sir = root / "design.sv", root / "design.sir"
            source, pattern = design(width, seed)
            sv.write_text(source)
            flags = [exe, "--cache-dir=" + str(root / "cache"), "--vpi=" + str(lib)]
            def run(*opts):
                result = subprocess.run([*flags, *opts], cwd=root, text=True,
                                        capture_output=True, timeout=60)
                assert result.returncode == 0, result.stderr
                return result.stdout.splitlines()
            dump = run("--dump-sir=1", sv)
            encoded = [row for row in dump if row.startswith("sir 1 ")]
            assert len(encoded) == 1 and "parameter=" in encoded[0], dump[-3:]
            sir.write_text(encoded[0] + "\n")
            invalid = root / "invalid.sir"
            for bad, diagnostic in (
                (re.sub(r";parameter=\d+;", ";parameter=99999999;", encoded[0], count=1),
                 "parameter constant is out of range"),
                (encoded[0].replace("netWritable=false;}", "netWritable=false;localParameter=true;}", 1),
                 "local parameter flag requires a parameter"),
            ):
                assert bad != encoded[0]
                invalid.write_text(bad + "\n")
                rejected = subprocess.run([exe, "--load-sir=" + str(invalid)], cwd=root,
                                          capture_output=True, text=True, timeout=60)
                assert rejected.returncode == 2 and diagnostic in rejected.stderr, rejected.stderr
            want = expected(width, seed, pattern)
            assert sorted(line.rstrip() for line in dump if line not in encoded) == [
                line for line in want if line.startswith("compile ")]
            for tier in ("vm", "native"):
                for model in (sv, "--load-sir=" + str(sir)):
                    got = sorted(line.rstrip() for line in run("--tier=" + tier, model))
                    assert got == want, (got, want)
    print("VPI parameter values, scope and write rejection passed")


if __name__ == "__main__":
    main()
