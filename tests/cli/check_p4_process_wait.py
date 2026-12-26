#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Replay ordinary initial/always bodies that wait for a fixed delay or one
slot event, and require generated entries before and after their waits.

One saved SIR drives every run. Each state mode, end point and path (VM,
native, native with --tier-check) runs once plainly and once with
--stats=json and --report-tier; the output and the tier-independent counters
must match the VM. The candidates are the processes that wait and call no
system task. The controls leave the other waits to the VM and their
continuations to generated code, cancel generated fork branches while they wait and end a program
from generated code; a delay past the largest time reports the VM's error.
With --reference-only the generated-entry requirements are only recorded, so
the script can describe a build that still runs these bodies in the VM.
"""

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

# The tags of order: 1 delay loop, 2 edge loop, 3 and 4 the always body before
# and after #0, 5 the change wait. The order within a time slot is the
# scheduler's and is taken from the VM.
TRACES = {
    4: ["t=1 order=xxxxxxxxxxxxxxxx q=00111001",
        "t=3 order=xxxxxxxxxxx51324 q=0z1x0000",
        "t=7 order=xxxxxx5132411234 q=0z1x0010",
        "t=17 order=xx51324112343434 q=0z1x0010 diff=01xx0101 clk=0"],
    2: ["t=1 order=0000000000000000 q=00111001",
        "t=3 order=0000000000051324 q=00100000",
        "t=7 order=0000005132411234 q=00100010",
        "t=17 order=0051324112343434 q=00100010 diff=01110101 clk=0"],
}
LOGICAL = ("sched.", "proc.", "slot.", "nba.", "wait.", "sim.")
ROW_KEYS = ("vm_entries", "vm_instructions", "native_calls", "check_vm_entries",
            "check_vm_instructions", "check_native_calls")


def run(binary, directory, args):
    result = subprocess.run([binary, *args], cwd=directory, capture_output=True,
                            text=True, timeout=60)
    if result.returncode:
        raise RuntimeError(f"{args}: exit {result.returncode}\n{result.stderr}")
    return result.stdout


def candidates(binary, directory, sir):
    listing = run(binary, directory, [f"--load-sir={sir}", "--dump-sir"])
    processes = re.findall(r'^process @\d+ "([^"]+)"[^\n]*\n(.*?)^\}', listing,
                           re.MULTILINE | re.DOTALL)
    return [name for name, body in processes
            if re.search(r"^\s+wait\.(delay|event) ", body, re.MULTILINE)
            and "syscall " not in body]


# Markers of the controls, printed at odd times; the program ends the run at 16.
CONTROL_TRACE = [
    "0 0 0 0 0 0 7 0 0 10 0 0 t=1",
    "0 0 0 0 0 6 7 0 0 10 0 0 t=3",
    "0 0 0 4 0 6 7 0 0 10 11 0 t=5",
    "1 2 3 4 5 6 7 0 0 10 11 0 t=7",
    "1 2 3 4 5 6 7 0 0 10 11 0 t=14",
]
# Entries on the VM: named event, iff, two items, variable delay, level wait. A
# continuation is generated, and so is a loop that waits in some rounds.
CONTROL_VM = {f"top.initial{i}": 1 for i in range(5)} | {"top.initial5": 0}
# Generated entries: the program's three, #0 after X folding, cancelled branches.
CONTROL_GENERATED = {"ending.initial0": 3, "top.initial6": 2,
                     "top.initial7.fork0.0": 1, "top.initial7.fork0.1": 1}


def run_status(binary, directory, args):
    result = subprocess.run([binary, *args], cwd=directory, capture_output=True,
                            text=True, timeout=60)
    return result.returncode, result.stdout, result.stderr


def check_controls(binary, directory, missing):
    fixture = Path(__file__).with_name("p4_process_wait_controls.sv")
    shutil.copyfile(fixture, directory / fixture.name)
    (directory / "controls.sir").write_text(run(binary, directory, ["--dump-sir=1", fixture.name]))
    reference = None
    for state in (4, 2):
        for mode, tier in MODES.items():
            args = ["--load-sir=controls.sir", f"--state={state}", "--cache-dir=cache", *tier]
            case = f"controls state={state} {mode}"
            normal = run(binary, directory, args).splitlines()
            diagnostic = run(binary, directory, [*args, "--stats=json",
                             "--report-tier=controls.tier"]).splitlines()
            if normal != CONTROL_TRACE or diagnostic[:-1] != CONTROL_TRACE:
                raise ValueError(f"{case}: expected {CONTROL_TRACE}, got {normal}")
            stats = json.loads(diagnostic[-1])
            logical = {k: v for k, v in stats.items() if k.startswith(LOGICAL)}
            if logical["sim.end_time"] != 16:
                raise ValueError(f"{case}: the program should end the run at 16: {logical}")
            if reference is None:
                reference = logical
            elif logical != reference:
                raise ValueError(f"{case}: logical counters differ from VM: {reference} vs {logical}")
            rows = {row["name"]: row
                    for row in map(json.loads, (directory / "controls.tier").read_text().splitlines())}
            if mode == "vm":
                continue
            key = "native_calls" if mode == "native" else "check_native_calls"
            for name, entries in CONTROL_VM.items():
                if rows[name]["vm_entries"] != entries or not rows[name][key]:
                    raise ValueError(f"{case}: {name} must enter the VM {entries} times: {rows[name]}")
            for name, entries in CONTROL_GENERATED.items():
                row = rows[name]
                if row[key] != entries or (mode == "native" and row["vm_instructions"]):
                    missing.append(f"{case}: {name} {key}={row[key]} "
                                   f"vm_instructions={row['vm_instructions']}, expected {entries}")


def check_overflow(binary, directory, missing):
    fixture = Path(__file__).with_name("p4_process_wait_overflow.sv")
    shutil.copyfile(fixture, directory / fixture.name)
    (directory / "overflow.sir").write_text(run(binary, directory, ["--dump-sir=1", fixture.name]))
    expected = [f"{fixture.name}:12: error: the delay takes the time past the largest time "
                "[top @ 10ns]", "kirimasim: info: error at 10 ns"]
    for state in (4, 2):
        for mode, tier in MODES.items():
            case = f"overflow state={state} {mode}"
            code, out, err = run_status(binary, directory, [
                "--load-sir=overflow.sir", f"--state={state}", "--cache-dir=cache", *tier,
                "--report-tier=overflow.tier"])
            lines = [line for line in err.splitlines() if "info: kirimasim " not in line]
            if code != 2 or out or lines != expected:
                raise ValueError(f"{case}: expected exit 2 and {expected}, got {code} {out!r} {lines}")
            if mode == "vm":
                continue
            row, = [json.loads(line) for line in (directory / "overflow.tier").read_text().splitlines()
                    if json.loads(line)["name"] == "top.initial0"]
            key = "native_calls" if mode == "native" else "check_native_calls"
            if row[key] != 2:
                missing.append(f"{case}: top.initial0 {key}={row[key]}, expected 2")


def check_case(binary, directory, sir, names, state, prefix):
    duration = "prefix" if prefix else "full"
    trace = TRACES[state][:1] if prefix else TRACES[state]
    reference = None
    counts = {}
    for mode, tier in MODES.items():
        args = [f"--load-sir={sir}", f"--state={state}", "--cache-dir=cache", *tier]
        plusargs = ["+prefix"] if prefix else []
        normal = run(binary, directory, [*args, *plusargs]).splitlines()
        report = directory / f"{state}-{duration}-{mode}.tier"
        diagnostic = run(binary, directory, [*args, "--stats=json",
                         f"--report-tier={report.name}", *plusargs]).splitlines()
        case = f"state={state} {duration} {mode}"
        if normal != trace or diagnostic[:-1] != trace:
            raise ValueError(f"{case}: expected {trace}, got {normal} and {diagnostic[:-1]}")
        stats = json.loads(diagnostic[-1])
        logical = {k: v for k, v in stats.items() if k.startswith(LOGICAL)}
        if not prefix and logical["sched.events.inactive"] != 4:
            raise ValueError(f"{case}: expected four Inactive events: {logical}")
        if reference is None:
            reference = logical
        elif logical != reference:
            raise ValueError(f"{case}: logical counters differ from VM: {reference} vs {logical}")
        rows = {row["name"]: row for row in map(json.loads, report.read_text().splitlines())}
        counts[mode] = {name: {k: rows[name][k] for k in ROW_KEYS} | {
            "exclusions": rows[name]["exclusions"], "generation": rows[name]["generation"],
            "rejection": rows[name]["rejection"]} for name in names}
    return {"trace": trace, "logical_counts": reference, "process_counts": counts}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kirimasim", type=Path)
    parser.add_argument("--reference-only", action="store_true",
                        help="record a baseline even when the candidates run in the VM")
    parser.add_argument("--output", type=Path, help="write the JSON report to this file")
    args = parser.parse_args()
    binary = args.kirimasim.resolve()
    fixture = Path(__file__).with_name("p4_process_wait.sv")
    report = {"version": run(binary, binary.parent, ["--version"]).strip()}
    missing = []
    with tempfile.TemporaryDirectory() as tmp:
        directory = Path(tmp)
        shutil.copyfile(fixture, directory / fixture.name)
        saved = run(binary, directory, ["--dump-sir=1", fixture.name])
        (directory / "wait.sir").write_text(saved)
        names = candidates(binary, directory, "wait.sir")
        if len(names) != 5:
            raise ValueError(f"expected five candidate processes, found {names}")
        report |= {"sir_sha256": hashlib.sha256(saved.encode()).hexdigest(), "candidates": names}
        for state in (4, 2):
            prefix = check_case(binary, directory, "wait.sir", names, state, True)
            full = check_case(binary, directory, "wait.sir", names, state, False)
            report[str(state)] = {"prefix": prefix, "full": full}
            for name in names:
                for mode, key in (("native", "native_calls"), ("check", "check_native_calls")):
                    before = prefix["process_counts"][mode][name][key]
                    after = full["process_counts"][mode][name][key]
                    if not 0 < before < after:
                        missing.append(f"{name} state={state} {mode}: {before} -> {after}")
                interpreted = full["process_counts"]["native"][name]["vm_instructions"]
                if interpreted:
                    missing.append(f"{name} state={state} native: {interpreted} VM instructions")
        check_controls(binary, directory, missing)
        check_overflow(binary, directory, missing)
    report["missing_native_resumptions"] = missing
    if args.output:
        args.output.write_text(json.dumps(report, indent=2) + "\n")
    checks = 2 * len(names) * 3 + 2 * 2 * len(CONTROL_GENERATED) + 2 * 2
    if missing and not args.reference_only:
        raise SystemExit("Generated entry/resumption not observed:\n" + "\n".join(missing))
    print(f"12 semantic, 6 control and 6 overflow comparisons passed; "
          f"{checks - len(missing)}/{checks} generated entry checks passed")


if __name__ == "__main__":
    main()
