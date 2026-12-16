#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""P7 G9. Check bundled circuits, or all 25 and Ibex with both input roots."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
RECORDS = ROOT / "docs/measurements"


def checked(path, expected):
    if hashlib.sha256(path.read_bytes()).hexdigest() != expected:
        raise SystemExit(f"input differs from the recorded circuit: {path}")
    return path


def circuits(suite, ibex):
    # The daily manifest can grow. Keep the exit set and its source hashes fixed.
    cases = json.loads((RECORDS / "2026-12-12/daily25.json").read_bytes())["cases"]
    seen = set()
    for case in cases:
        name = case["name"]
        source = Path("bench") / f"{name}.sv"
        if (ROOT / source).is_file():
            path = ROOT / source
        elif suite:
            path = suite / source
        else:
            continue
        seen.add(name)
        yield name, [checked(path, case["source"])]
    if len(seen) != (25 if suite else 12):
        raise SystemExit(f"unexpected fixed circuit set: {sorted(seen)}")
    if ibex:
        record = RECORDS / "2026-11-29/ibex-icarus14-vm-native.json"
        hashes = json.loads(record.read_bytes())["input_sha256"]
        files = ["tb.sv", *sorted(name for name in hashes if name.endswith(".v"))]
        if len(files) != 38:
            raise SystemExit("expected the testbench and 37 Ibex sources")
        yield "ibex", ["--top=top", "--timescale=1us/1us",
                       *(checked(ibex / name, hashes[name]) for name in files)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("probe", type=Path)
    parser.add_argument("compiler")
    parser.add_argument("--suite", type=Path, help="kirimasim-tests checkout")
    parser.add_argument("--ibex", type=Path, help="P3 inputs containing tb.sv and verilog/")
    args = parser.parse_args()
    if bool(args.suite) != bool(args.ibex):
        parser.error("the full G9 check requires both --suite and --ibex")
    if not args.suite:
        print("Bundled subset only. Full P7 G9 needs KIRIMASIM_G9_SUITE and KIRIMASIM_G9_IBEX.")
    loaded = 0
    with tempfile.TemporaryDirectory() as cache:
        for name, sources in circuits(args.suite, args.ibex):
            print(name, flush=True)
            result = subprocess.run([args.probe, cache, args.compiler, *sources],
                                    stdout=subprocess.PIPE, text=True, timeout=600)
            print(result.stdout, end="")
            result.check_returncode()
            # Some circuits have no eligible native bodies. A run that tested
            # only fallback models cannot establish preservation by codegen.
            loaded += "native_loaded=1" in result.stdout
    if not loaded:
        raise SystemExit("no native module was loaded")
    print(f"circuits with a loaded native module: {loaded}")


if __name__ == "__main__":
    main()
