#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Replay bodies that wait and run some segments between their waits in
generated code and the others on the VM (CODEGEN_SPEC, entries).

One saved SIR drives every run. Each state mode and path (VM, native, native
with --tier-check) runs once plainly and once with --stats=json and
--report-tier; the output and the tier-independent counters must match the
VM. In the native runs every process must enter generated code and the VM
exactly as many times as its entries say, and the tier report must name the
entries kept on the VM with their reasons. With --reference-only the entry
counts are only recorded, so the script can describe an earlier build.
"""

import argparse
import json
from pathlib import Path
import subprocess
import tempfile


MODES = {
    "vm": ["--tier=vm"],
    "native": ["--tier=native"],
    "check": ["--tier=native", "--tier-check"],
}

# The tags of order: 1 and 2 the chain's loop and exit, 3 and 4 the always
# body after its delay and after its edge, 5 and 6 after the named event and
# the delay after it, 7 and 8 the function call and the delay after it, 9 and
# a the loop without a wait and the delay after it, d the parent after
# disable fork. The cancelled branches would have added b and c.
TRACES = {
    4: ["t=0 branch a",
        "t=1 order=xxxxxxxxxxxxxxxx q=00000000 acc=xxxxxxxx text=",
        "t=3 order=xxxxxxxxxxxxx13d q=00000000 acc=10xx1010 text=b1",
        "t=5 order=xxxxxxxxx13d7159 q=00000001 acc=10xx1011 text=b1",
        "t=7 order=xxxx13d7159861a4 q=00010001 acc=10xx1001 text=q1",
        "t=7 chain held=10xx1001",
        "t=9 order=xx13d7159861a423 q=00010001 acc=01xx0110 text=q1"],
    2: ["t=0 branch a",
        "t=1 order=0000000000000000 q=00000000 acc=00000000 text=",
        "t=3 order=000000000000013d q=00000000 acc=10001010 text=b1",
        "t=5 order=00000000013d7159 q=00000001 acc=10001011 text=b1",
        "t=7 order=000013d7159861a4 q=00010001 acc=10001001 text=q1",
        "t=7 chain held=10001001",
        "t=9 order=0013d7159861a423 q=00010001 acc=01110110 text=q1"],
}
LOGICAL = ("sched.", "proc.", "slot.", "nba.", "wait.", "sim.")

# Per process: generated entries, VM entries, and the reasons of the entries
# kept on the VM in block order, with whether the first is the body's entry.
# Under --tier-check each round of a generated loop is an entry too (a pair).
EXPECTED = {
    # Plusarg read on entry, generated loop, report on exit.
    "top.initial0": (3, 2, ["instruction syscall", "instruction syscall"], True),
    # Generated entry and delay continuation; the edge continuation formats a string.
    "top.always1": (3, 2, ["instruction syscall"], False),
    # The VM registers the wait on the named event; its continuation is generated.
    "top.initial1": (2, 1, ["wait wait.named"], True),
    "top.initial2": (1, 1, ["instruction trigger"], False),
    # The function call and the loop without a wait are generated.
    "top.initial3": (3, 0, [], False),
    "top.initial4": ((3, 8), 0, [], False),
    # Cancelled while waiting after a VM segment.
    "top.initial5.fork0.0": (0, 1, ["instruction syscall"], True),
    "top.initial5.fork0.1": (1, 1, ["instruction syscall"], False),
    # The report loads the string text first, which has no generated storage.
    "top.initial6": (1, 6, ["instruction load", "instruction load"], False),
    # Wide XORs in generated segments; the string stays in the VM segment.
    "top.initial7": (3, 1, ["instruction syscall"], False),
}
# The parent forks, so the whole process stays on the VM.
WHOLE_VM = ["top.initial5"]


def run(binary, directory, args):
    result = subprocess.run([binary, *args], cwd=directory, capture_output=True,
                            text=True, timeout=60)
    if result.returncode:
        raise RuntimeError(f"{args}: exit {result.returncode}\n{result.stderr}")
    return result.stdout


def check_state(binary, directory, state, missing):
    reference = None
    for mode, tier in MODES.items():
        args = ["--load-sir=segments.sir", f"--state={state}", "--cache-dir=cache", *tier]
        case = f"state={state} {mode}"
        normal = run(binary, directory, args).splitlines()
        diagnostic = run(binary, directory, [*args, "--stats=json",
                         "--report-tier=segments.tier"]).splitlines()
        if normal != TRACES[state] or diagnostic[:-1] != TRACES[state]:
            raise ValueError(f"{case}: expected {TRACES[state]}, got {normal} and {diagnostic[:-1]}")
        stats = json.loads(diagnostic[-1])
        logical = {k: v for k, v in stats.items() if k.startswith(LOGICAL)}
        if reference is None:
            reference = logical
        elif logical != reference:
            raise ValueError(f"{case}: logical counters differ from VM: {reference} vs {logical}")
        if mode == "vm":
            continue
        rows = {row["name"]: row
                for row in map(json.loads, (directory / "segments.tier").read_text().splitlines())}
        for name in WHOLE_VM:
            if rows[name]["native_calls"] or rows[name]["check_native_calls"]:
                raise ValueError(f"{case}: {name} must stay on the VM: {rows[name]}")
        for name, (generated, interpreted, reasons, entry) in EXPECTED.items():
            row = rows[name]
            if isinstance(generated, tuple):
                generated = generated[mode == "check"]
            native = row["native_calls"] if mode == "native" else row["check_native_calls"]
            got = (native, row["vm_entries"], [s["reason"] for s in row["vm_segments"]],
                   bool(row["vm_segments"]) and row["vm_segments"][0]["block"] == 0)
            if got != (generated, interpreted, reasons, entry):
                missing.append(f"{case}: {name} generated, VM entries, kept reasons, entry kept "
                               f"= {got}, expected {(generated, interpreted, reasons, entry)}")
            if mode == "check" and (row["native_calls"] or row["check_vm_entries"] != generated):
                missing.append(f"{case}: {name} compares {row['check_vm_entries']} entries "
                               f"with {row['native_calls']} unchecked calls")
            if row["generation"] != "available" or row["rejection"] is not None:
                missing.append(f"{case}: {name} is {row['generation']} ({row['rejection']})")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kirimasim", type=Path)
    parser.add_argument("--reference-only", action="store_true",
                        help="record the entry counts without requiring them")
    args = parser.parse_args()
    binary = args.kirimasim.resolve()
    fixture = Path(__file__).with_name("p4_wait_segments.sv")
    missing = []
    with tempfile.TemporaryDirectory() as tmp:
        directory = Path(tmp)
        (directory / "segments.sir").write_text(
            run(binary, fixture.parent, ["--dump-sir=1", fixture.name]))
        for state in (4, 2):
            check_state(binary, directory, state, missing)
    if missing and not args.reference_only:
        raise SystemExit("Entry tiers differ from the plan:\n" + "\n".join(missing))
    for line in missing:
        print(line)
    print(f"6 replays matched the VM; {len(missing)} entry-tier differences")


if __name__ == "__main__":
    main()
