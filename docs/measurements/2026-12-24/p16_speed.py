#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The cost of the forms of P16, in host instructions.

  python3 p16_speed.py --before <kirimasim of 0.7.3> --after <kirimasim>
      [--ibex <core.sir> --image <ram.hex>] [--jobs N] --out p16-speed.json

Each form of p16_speed.sv runs for a short and a long time on both tiers.
The cost of a clock cycle is the difference of the two runs over the
difference of their cycles, and the cost of a form is that less the cost of
the design without it. Instructions retired do not depend on the load of
the host, and so the runs may share it. The least of three runs counts.

With --ibex, the RV32 design of the benchmark, which has no assertion, runs
the same way with both builds.
"""
import argparse
import hashlib
import json
import platform
import re
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
# Forms that 0.7.3 runs too.
OLD = ["NONE", "POSEDGE", "PAST", "SYNC_ABORT", "UNBOUNDED", "RANDCASE", "RANDSEQUENCE"]
FORMS = ["NONE", "POSEDGE", "NEGEDGE", "IFF", "CHANGE", "CLOCKING", "PAST", "PAST_GATED",
         "IN_ALWAYS", "IN_CHECKER", "TWO_CLOCKS", "FUTURE", "SYNC_ABORT", "ASYNC_ABORT",
         "RECURSIVE", "UNBOUNDED", "OUTPUT_ARGUMENT", "RANDCASE", "RANDSEQUENCE"]
SHORT, LONG = 10000, 110000


def instructions(command):
    least, output = None, None
    for _ in range(3):
        run = subprocess.run(["/usr/bin/time", "-l", *command], capture_output=True, text=True)
        assert run.returncode == 0, (command, run.stderr[-400:])
        count = int(re.search(r"(\d+)\s+instructions retired", run.stderr)[1])
        least = count if least is None else min(least, count)
        output = run.stdout
    return least, output


def per_cycle(command, short, long):
    instructions([*command, f"+cycles={short}"])  # Fills the cache of generated code.
    low, _ = instructions([*command, f"+cycles={short}"])
    high, output = instructions([*command, f"+cycles={long}"])
    return (high - low) / (long - short), output


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    for name in ("before", "after", "ibex", "image"):
        parser.add_argument("--" + name, type=Path)
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    builds = {"before": args.before.resolve(), "after": args.after.resolve()}
    with tempfile.TemporaryDirectory() as cache, ThreadPoolExecutor(args.jobs) as pool:
        def form(key):
            build, tier, name = key
            return per_cycle([str(builds[build]), "--tier=" + tier, f"--cache-dir={cache}/{build}",
                              "+define+" + name, str(HERE / "p16_speed.sv")], SHORT, LONG)[0]

        keys = [(b, t, f) for b in builds for t in ("vm", "native")
                for f in (OLD if b == "before" else FORMS)]
        cost = dict(zip(keys, pool.map(form, keys)))
        rows = {}
        for (build, tier, name), value in cost.items():
            rows.setdefault(tier, {}).setdefault(name, {})[build] = {
                "instructions_per_cycle": round(value, 1),
                "of_the_form": round(value - cost[build, tier, "NONE"], 1)}
        result = {
            "purpose": "P16 M8: the cost of the forms of P16 (docs/notes/p16-exit.md, \"Speed\").",
            "method": "p16_speed.py: host instructions retired, the least of three runs, "
                      f"(+cycles={LONG} less +cycles={SHORT}) over the difference of the cycles.",
            "host": f"{platform.platform()}; other work ran at the same time",
            "builds": {name: {"version": subprocess.run([path, "--version"], capture_output=True,
                                                        text=True).stdout.splitlines()[0],
                              "sha256": hashlib.sha256(path.read_bytes()).hexdigest()}
                       for name, path in builds.items()},
            "forms": rows}
        if args.ibex:
            def ibex(key):
                build, tier, state = key
                return per_cycle([str(builds[build]), "--tier=" + tier, "--state=" + state,
                                  f"--cache-dir={cache}/{build}", "--load-sir=" + str(args.ibex),
                                  "--max-scc-iter=65536", f"+image={args.image}"],
                                 1000, 6000 if tier == "vm" else 20000)

            keys = [(b, t, s) for b in builds for t in ("vm", "native") for s in ("2", "4")]
            runs = dict(zip(keys, pool.map(ibex, keys)))
            result["without_assertions"] = {
                "design": "Ibex running CoreMark, as in docs/measurements/2026-12-23/"
                          "ibex-coremark.json, core.sir and ram.hex by its hashes",
                "input_sha256": {p.name: hashlib.sha256(p.read_bytes()).hexdigest()
                                 for p in (args.ibex, args.image)},
                "instructions_per_cycle": {
                    f"{tier}-{state}": {
                        "before": round(runs["before", tier, state][0]),
                        "after": round(runs["after", tier, state][0]),
                        "same_output": runs["before", tier, state][1] == runs["after", tier,
                                                                             state][1]}
                    for tier in ("vm", "native") for state in ("2", "4")}}
    args.out.write_text(json.dumps(result, indent=1) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
