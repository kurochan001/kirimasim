#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Cancel suspended mixed task calls via named disable and disable fork (P4 case 1c)."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import tempfile

from check_p4_waiting_task import MODES, run


def check_state(binary, work, state):
    q = "10xz0101" if state == 4 else "10000101"
    expected = [f"59 entered=9 resumed=1 child=0 survivor=1 q={q}"]
    reference = None
    calls = {}
    for mode, tier in MODES.items():
        args = ["--load-sir=cancel.sir", "--cache-dir=cache", "--max-procs=5", f"--state={state}", *tier]
        normal = run(binary, work, args).splitlines()
        diagnostic = run(binary, work, [*args, "--stats=json", "--report-tier=tier.jsonl"]).splitlines()
        if normal != expected or diagnostic[:-1] != expected:
            raise ValueError(f"state={state} {mode}: expected {expected}, got {normal} and {diagnostic}")
        stats = json.loads(diagnostic[-1])
        logical = {k: v for k, v in stats.items()
                   if k.startswith(("sched.", "proc.", "slot.", "nba.", "wait.", "sim."))}
        if reference is not None and logical != reference:
            raise ValueError(f"state={state} {mode}: logical counters differ from VM: {logical}")
        reference = logical
        if (logical["nba.scheduled"] != 1 or logical["sched.events.nba"] != 1
                or logical["wait.subscriptions"] != 5 or logical["proc.created"] != logical["proc.finished"]):
            raise ValueError(f"state={state} {mode}: unexpected completion or wait counts: {logical}")
        rows = {r["name"]: r for r in map(json.loads, (work / "tier.jsonl").read_text().splitlines())}
        calls[mode] = {}
        for name, process, entries in (("child", "top.initial1.fork0.0", 8),
                                       ("survivor", "top.initial0", 2)):
            row = rows[process]
            actual = [row["native_calls"], row["check_native_calls"]]
            wanted = [entries if mode == "native" else 0, entries if mode == "check" else 0]
            if actual != wanted:
                raise ValueError(f"state={state} {mode} {name}: expected {wanted}, got {actual}")
            calls[mode][name] = dict(zip(("native_calls", "check_native_calls"), actual))
    return {"trace": expected, "logical_counts": reference, "calls": calls}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kirimasim", type=Path)
    parser.add_argument("--output", type=Path, help="write the replay results as JSON")
    args = parser.parse_args()
    binary = args.kirimasim.resolve()
    fixture = Path(__file__).resolve().parents[1] / "context/model/cancel_waiting_task.sv"
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        shutil.copyfile(fixture, work / fixture.name)
        saved = run(binary, work, ["--dump-sir=1", fixture.name])
        (work / "cancel.sir").write_text(saved)
        report = {"version": run(binary, work, ["--version"]).strip(),
                  "sir_sha256": hashlib.sha256(saved.encode()).hexdigest(),
                  "states": {str(s): check_state(binary, work, s) for s in (2, 4)}}
    if args.output:
        args.output.write_text(json.dumps(report, indent=2) + "\n")
    print("6 cancellation comparisons passed (named disable and disable fork, delay and edge)")


if __name__ == "__main__":
    main()
