#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""P4 exit timing: Ibex/CoreMark four-state native against the pinned P4 entry build.

Arms: entry (b1ad0cb9) and current, both four-state native; current
two-state native and Verilator 5.054 for the progress ratio. Same saved SIR
and firmware, warm caches, rotated order per block, a one-cycle control for
every arm in every block, and blocks accepted only while the one-minute load
stays below half the logical CPUs (PERFORMANCE 5.3).

The record p4-exit-ibex.json was made with this script; the binaries and the
directory for caches and samples are given on the command line:
  measure.py --entry E --current C --reference V --work DIR [--timed-only]
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import subprocess
import sys
import time
from datetime import datetime, timezone

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools"))
from coremark_profile import FIRMWARE_SHA256, check_output, digest  # noqa: E402

SIR = ROOT / "build/p3-exit/rv32/core.sir"
FIRMWARE = ROOT / "build/p3-exit/rv32/confirmed-1/ram.hex"
SIR_SHA256 = "dc4dfdc46933044766fdc65714d681145ffd8e61a36858e307b901d5357071ba"
BINARIES = {}
HERE = Path()
CYCLES, FULL_LIMIT = 433198, 443198
ARMS = (("entry", 4), ("current", 4), ("current", 2), ("reference", 2))
BLOCKS = 6
MAX_LOAD = os.cpu_count() / 2


def command(arm, state, cap):
    binary = BINARIES[arm]
    if arm == "reference":
        return [binary, f"+image={FIRMWARE}", f"+cycles={cap}"]
    return [binary, f"--load-sir={SIR}", "--tier=native", f"--state={state}",
            "--cxx=/usr/bin/clang++", f"--cache-dir={HERE / 'cache' / arm}",
            "--max-scc-iter=65536", f"+image={FIRMWARE}", f"+cycles={cap}"]


def measure(arm, state, cap):
    load_before = os.getloadavg()
    start = time.perf_counter_ns()
    result = subprocess.run(["/usr/bin/time", "-lp", *command(arm, state, cap)],
                            capture_output=True, check=True, timeout=600)
    elapsed = (time.perf_counter_ns() - start) / 1e9
    load_after = os.getloadavg()
    stdout = result.stdout.decode()
    if cap == FULL_LIMIT:
        check_output(stdout, CYCLES)
    elif "cycle-limit 1 pc=00100080" not in stdout:
        raise ValueError(f"unexpected one-cycle output from {arm}: {stdout[-300:]}")
    match = re.search(r"^\s*(\d+)  instructions retired\s*$", result.stderr.decode(), re.M)
    return dict(arm=arm, state=state, cap=cap, wall_s=elapsed, load_before=load_before,
                load_after=load_after, instructions=int(match[1]) if match else None,
                stdout_sha256=hashlib.sha256(result.stdout).hexdigest())


def order(block):
    arms = list(ARMS[block % len(ARMS):] + ARMS[:block % len(ARMS)])
    return arms if block % 2 == 0 else arms[::-1]


def main():
    global HERE
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    for arm in ("entry", "current", "reference"):
        ap.add_argument(f"--{arm}", type=Path, required=True)
    ap.add_argument("--work", type=Path, required=True)
    ap.add_argument("--timed-only", action="store_true")
    ap.add_argument("--warm-only", action="store_true")
    args = ap.parse_args()
    BINARIES.update(entry=args.entry.resolve(), current=args.current.resolve(),
                    reference=args.reference.resolve())
    HERE = args.work.resolve()
    HERE.mkdir(parents=True, exist_ok=True)
    out = HERE / "samples.json"
    if digest(SIR) != SIR_SHA256 or digest(FIRMWARE) != FIRMWARE_SHA256:
        sys.exit("the saved Ibex SIR and firmware do not match the recorded hashes")
    data = dict(started=datetime.now(timezone.utc).isoformat(), host=platform.platform(),
                cpus=os.cpu_count(), max_load=MAX_LOAD,
                binary_sha256={k: digest(v) for k, v in BINARIES.items()},
                sir_sha256=SIR_SHA256, firmware_sha256=FIRMWARE_SHA256, warm=[], rows=[])

    def save():
        tmp = out.with_suffix(".tmp")
        tmp.write_text(json.dumps(data, indent=2) + "\n")
        tmp.replace(out)

    if not args.timed_only:
        for arm, state in ARMS:
            data["warm"].append(measure(arm, state, 1))
            save()
        print("warm", flush=True)
        if args.warm_only:
            return
    for block in range(BLOCKS):
        while True:
            while os.getloadavg()[0] > MAX_LOAD:
                time.sleep(10)
            rows = []
            for arm, state in order(block):
                for cap in (FULL_LIMIT, 1):
                    rows.append(measure(arm, state, cap))
            accepted = max(max(r["load_before"][0], r["load_after"][0]) for r in rows) <= MAX_LOAD
            for row in rows:
                row.update(block=block, accepted=accepted)
            data["rows"].extend(rows)
            save()
            if accepted:
                print(f"block {block + 1}/{BLOCKS}", flush=True)
                break
    data["finished"] = datetime.now(timezone.utc).isoformat()
    save()


if __name__ == "__main__":
    main()
