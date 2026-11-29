#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check concurrent generated callers sharing a fork-child SIR row (P4 case 1b)."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import tempfile

from check_p4_waiting_task import MODES, run


def expected_trace(state):
    early = "01zx0101" if state == 4 else "01000101"
    late = "10xz1010" if state == 4 else "10001010"
    early_q = early[:4] + "1010"
    return [
        "overlap 3 2 0 0 00111001",
        f"later 4 1 0 {early} {early} 00111001 {early_q}",
        f"earlier 5 2 1 {late} {late} {early_q} {late[:4]}0101",
    ]


def check_case(binary, work, sir, state, stage, generated):
    stops = ["+overlap", "+first_return"]
    stop = stops[stage:stage + 1]
    trace = expected_trace(state)[:stage + 1]
    results = {}
    counts = None
    for mode, tier in MODES.items():
        args = [f"--load-sir={sir}", f"--state={state}", "--cache-dir=cache", *tier]
        normal = run(binary, work, [*args, *stop]).splitlines()
        diagnostic = run(binary, work, [*args, "--report-tier=tier.jsonl",
                                        "--stats=json", *stop]).splitlines()
        case = f"{sir} state={state} {mode} stage={stage}"
        if normal != trace or diagnostic[:-1] != trace:
            raise ValueError(f"{case}: expected {trace}, got {normal} and {diagnostic[:-1]}")
        stats = json.loads(diagnostic[-1])
        logical = {k: v for k, v in stats.items()
                   if k.startswith(("sched.", "proc.", "slot.", "nba.", "wait.", "sim."))}
        if logical["nba.scheduled"] != 2 * stage or logical["sched.events.nba"] != 2 * stage:
            raise ValueError(f"{case}: expected {2 * stage} NBA issues and applications: {logical}")
        if counts is not None and counts != logical:
            raise ValueError(f"{case}: logical counters differ from VM: {counts} vs {logical}")
        counts = logical
        rows = [json.loads(line) for line in (work / "tier.jsonl").read_text().splitlines()]
        child, = [r for r in rows if r["name"] == "top.initial0.fork0.0"]
        expected = 2 + stage if generated else 0
        calls = (child["native_calls"], child["check_native_calls"])
        wanted = (expected if mode == "native" else 0, expected if mode == "check" else 0)
        if calls != wanted:
            raise ValueError(f"{case}: expected child entry counts {wanted}, got {calls}")
        results[mode] = {k: child[k] for k in ("native_calls", "check_native_calls",
                                              "vm_instructions", "check_vm_instructions")}
    return {"trace": trace, "child": results,
            "logical": {k: counts[k] for k in ("proc.wakeups", "proc.created", "proc.finished",
                                               "wait.subscriptions", "nba.scheduled",
                                               "sched.events.nba", "sim.end_time")}}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kirimasim", type=Path)
    parser.add_argument("--vm-baseline", action="store_true",
                        help="require all fork child entries to run in the VM")
    parser.add_argument("--output", type=Path, help="write semantic evidence as JSON")
    args = parser.parse_args()
    binary = args.kirimasim.resolve()
    fixture = Path(__file__).with_name("p4_waiting_task_fork.sv")
    report = {"version": run(binary, binary.parent, ["--version"]).strip(), "cases": {}}
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        shutil.copyfile(fixture, work / fixture.name)
        for variant in ("private", "parent_capture"):
            define = ["+define+CAPTURE_PARENT"] if variant == "parent_capture" else []
            saved = run(binary, work, ["--dump-sir=1", *define, fixture.name])
            sir = variant + ".sir"
            (work / sir).write_text(saved)
            case = {"sir_sha256": hashlib.sha256(saved.encode()).hexdigest()}
            report["cases"][variant] = case
            for state in (2, 4):
                generated = variant == "private" and not args.vm_baseline
                case[str(state)] = {name: check_case(binary, work, sir, state, stage, generated)
                                    for stage, name in enumerate(("overlap", "first_return", "joined"))}
    if args.output:
        args.output.write_text(json.dumps(report, indent=2) + "\n")
    print("36 fork/wait comparisons passed (private and captured frames, 2/4 states, three stops)")


if __name__ == "__main__":
    main()
