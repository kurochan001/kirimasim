#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Replay P4 case 1a and require entry and resumption in generated code."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


MODES = {
    "vm": ["--tier=vm"],
    "native": ["--tier=native"],
    "check": ["--tier=native", "--tier-check"],
}


def run(binary, directory, args):
    result = subprocess.run([binary, *args], cwd=directory, capture_output=True,
                            text=True, timeout=60)
    if result.returncode:
        raise RuntimeError(f"{args}: exit {result.returncode}\n{result.stderr}")
    return result.stdout


def expected_trace(wait, state, prefix):
    held = "10xz1010" if state == 4 else "10001010"
    old = "00111001"
    wake = 3 if wait == "delay" else 5
    trace = [f"suspended t=1 entered=1 returned=0 saved={held} q={old}"]
    if not prefix:
        trace.extend([
            f"returned t={wake} saved={held} source=11111111 old={old} active={old}",
            f"committed t={wake + 1} q={held[:4]}0101",
        ])
    return trace


def check_case(binary, directory, sir, caller, wait, state, prefix):
    duration = "prefix" if prefix else "full"
    trace = expected_trace(wait, state, prefix)
    reference = None
    counts = {}
    for mode, tier in MODES.items():
        args = [f"--load-sir={sir}", f"--state={state}", "--cache-dir=cache", *tier]
        plusargs = ["+prefix"] if prefix else []
        normal = run(binary, directory, [*args, *plusargs]).splitlines()
        report = directory / f"{wait}-{state}-{duration}-{mode}.tier"
        diagnostic = run(binary, directory, [*args, "--stats=json",
                         f"--report-tier={report.name}", *plusargs]).splitlines()
        case = f"{wait} state={state} {duration} {mode}"
        if normal != trace or diagnostic[:-1] != trace:
            raise ValueError(f"{case}: expected {trace}, got {normal} and {diagnostic[:-1]}")
        stats = json.loads(diagnostic[-1])
        logical = {k: v for k, v in stats.items()
                   if k.startswith(("sched.", "proc.", "slot.", "nba.", "wait.", "sim."))}
        nbas = 0 if prefix else 2
        if logical["nba.scheduled"] != nbas or logical["sched.events.nba"] != nbas:
            raise ValueError(f"{case}: expected {nbas} NBA issues and applications: {logical}")
        if reference is None:
            reference = logical
        elif logical != reference:
            raise ValueError(f"{case}: logical counters differ from VM: {reference} vs {logical}")
        rows = [json.loads(line) for line in report.read_text().splitlines()]
        row, = [row for row in rows if row["name"] == caller]
        counts[mode] = {k: row[k] for k in ("vm_entries", "vm_instructions", "native_calls",
                                            "check_native_calls", "check_vm_instructions")}
    return {"trace": trace, "logical_counts": reference, "caller_counts": counts}


def check_two_calls(binary, directory):
    # Two distinct return tokens and a caller-local X/Z value spanning both calls.
    source = Path(__file__).with_name("p4_waiting_task_calls.sv")
    shutil.copyfile(source, directory / source.name)
    for variant in ("two_waits", "IMMEDIATE_FIRST", "OUTPUT_ARG"):
        define = [] if variant == "two_waits" else [f"+define+{variant}"]
        immediate = variant == "IMMEDIATE_FIRST"
        copy_out = variant == "OUTPUT_ARG"
        for state in (2, 4):
            held = "10001010" if state == 2 else "10xz1010"
            for mode, tier in MODES.items():
                report = directory / "two_calls.tier"
                lines = run(binary, directory, [*tier, f"--state={state}", "--cache-dir=cache",
                            f"--report-tier={report.name}", *define, source.name]).splitlines()
                expected = [f"1 {int(immediate)}", f"5 2 {held} {7 if copy_out else 0}"]
                if lines != expected:
                    raise ValueError(f"{variant} {state} {mode}: expected {expected}, got {lines}")
                rows = {row["name"]: row
                        for row in map(json.loads, report.read_text().splitlines())}
                caller = rows["top.initial0"]
                calls = caller["native_calls"] + caller["check_native_calls"]
                # A synchronous call continues inside one generated invocation. The checker
                # starts a fresh shadow segment after each call, even a synchronous one.
                # A task that copies a value out returns to the VM, which hands the body over
                # for the statement after the last call.
                entries = 0 if mode == "vm" else 1 if copy_out else 3 - int(immediate and mode == "native")
                if calls != entries:
                    raise ValueError(f"{variant} {mode}: expected {entries} native entries, got {calls}")
                # The observer's entry, a lone #1, is generated; its reports keep the
                # other entries on the VM (CODEGEN_SPEC, entries).
                observer = rows["top.initial1"]
                if (observer["native_calls"] + observer["check_native_calls"] != int(mode != "vm")
                        or len(observer["vm_segments"]) != (0 if mode == "vm" else 2)):
                    raise ValueError(f"{variant} {mode}: observer entries {observer}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kirimasim", type=Path)
    parser.add_argument("--reference-only", action="store_true",
                        help="record a baseline even when the caller runs entirely in the VM")
    parser.add_argument("--output", type=Path, help="write the JSON report to this file")
    args = parser.parse_args()
    binary = args.kirimasim.resolve()
    fixture = Path(__file__).with_name("p4_waiting_task.sv")
    report = {"version": run(binary, binary.parent, ["--version"]).strip(), "cases": {}}
    missing = []
    with tempfile.TemporaryDirectory() as tmp:
        directory = Path(tmp)
        shutil.copyfile(fixture, directory / fixture.name)
        for wait in ("delay", "edge"):
            define = ["+define+EDGE_WAIT"] if wait == "edge" else []
            sir = f"{wait}.sir"
            saved = run(binary, directory, ["--dump-sir=1", *define, fixture.name])
            (directory / sir).write_text(saved)
            listing = run(binary, directory, [f"--load-sir={sir}", "--dump-sir"])
            processes = re.findall(r'^process @\d+ "([^"]+)"[^\n]*\n(.*?)^\}', listing,
                                   re.MULTILINE | re.DOTALL)
            caller, = [name for name, body in processes if "call.task " in body]
            case = {"sir_sha256": hashlib.sha256(saved.encode()).hexdigest(), "caller": caller}
            report["cases"][wait] = case
            for state in (4, 2):
                prefix = check_case(binary, directory, sir, caller, wait, state, True)
                full = check_case(binary, directory, sir, caller, wait, state, False)
                case[str(state)] = {"prefix": prefix, "full": full}
                for mode, key in (("native", "native_calls"), ("check", "check_native_calls")):
                    before = prefix["caller_counts"][mode][key]
                    after = full["caller_counts"][mode][key]
                    if not 0 < before < after:
                        missing.append(f"{wait} state={state} {mode}: {before} -> {after}")
        if not args.reference_only:
            check_two_calls(binary, directory)
    report["missing_native_resumptions"] = missing
    if args.output:
        args.output.write_text(json.dumps(report, indent=2) + "\n")
    if missing and not args.reference_only:
        raise SystemExit("Generated caller entry/resumption not observed:\n" + "\n".join(missing))
    print(f"24 semantic comparisons passed; {8 - len(missing)}/8 generated resumption checks passed")


if __name__ == "__main__":
    main()
