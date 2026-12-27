#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Run the matrix of tools/gen_coverage_value_resolution.py (19.5.7) on both
tiers, from source and from saved SIR, and compare the counts of the
coverage file and the warnings of each cell with its model."""

import argparse
import importlib.util
import json
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("value_resolution",
                                              ROOT / "tools/gen_coverage_value_resolution.py")
gen = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gen)


def run(exe, work, *args):
    result = subprocess.run([exe, *args], cwd=work, capture_output=True, text=True, timeout=900)
    assert result.returncode == 0, (args, result.returncode, result.stderr[-4000:])
    return result


def counts(path):
    doc = json.loads(path.read_text())
    names = {tuple(i["id"]): i["type"].split(".")[-1].removeprefix("cg_") for i in doc["instances"]}
    out = {name: {"hits": [], "defaults": []} for name in names.values()}
    for row in doc["points"]:
        cell = out[names[tuple(row["instance"])]]
        # The bin d = default is the point's last bin.
        cell["hits"].append(row["hits"])
    for cell in out.values():
        cell["defaults"] = cell["hits"][-1:]
        cell["hits"] = cell["hits"][:-1]
    return out


def check(exe, work):
    cells = gen.cells()
    expected = {c.name: gen.expected(c) for c in cells}
    text, where = gen.design(cells)
    source = work / "resolution.sv"
    source.write_text(text)
    saved = work / "resolution.sir"
    saved.write_text(run(exe, work, "--dump-sir=1", source.name).stdout)
    for label, args in [("vm", ["--tier=vm", source.name]),
                        ("native", ["--tier=native", source.name]),
                        ("saved_vm", ["--tier=vm", "--load-sir=" + saved.name]),
                        ("saved_native", ["--tier=native", "--load-sir=" + saved.name])]:
        result = run(exe, work, f"--coverage={label}.json", *args)
        got = counts(work / f"{label}.json")
        wrong = [(name, got[name], e) for name, e in expected.items()
                 if got[name] != {k: e[k] for k in ("hits", "defaults")}]
        assert not wrong, (label, len(wrong), wrong[:6])
        if label.startswith("saved"):
            continue
        warned = {name: 0 for name in expected}
        for line in result.stderr.splitlines():
            m = re.match(r"resolution\.sv:(\d+):\d+: warning: "
                         r"(.*\(19\.5\.7\)|wildcard bin values outside the coverpoint type)", line)
            if m:
                warned[where[int(m.group(1))]] += 1
        wrong = [(name, warned[name], e["warnings"]) for name, e in expected.items()
                 if warned[name] != e["warnings"]]
        assert not wrong, (label, "warnings", len(wrong), wrong[:8])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        check(args.kirimasim.resolve(), Path(directory))
