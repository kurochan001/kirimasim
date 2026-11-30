#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Grouped zero-delay NBA issue against per-assignment records (P4 3c).

Consecutive zero-delay NBAs of one process share one queue entry, and the
NBA region applies each record in issue order with its own transitions
(SCHEDULER_SPEC 13). Race exploration keeps every record a separate entry
and keeps the NBA order. A matrix of issuers and targets is run on the VM,
natively and natively under --tier-check in both state modes, and under
--race-check. Output, the waveform and the logical counters must agree.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import subprocess
import tempfile

DESIGN = """`timescale 1ns/1ns
module top;
  bit clk;
  logic [7:0] d, e, q, r;
  logic p;
  int rises, falls, wakes;
  ISSUERS
  // Counting observers are independent of the order of processes woken
  // together, so race exploration may perturb that order.
  always @(posedge p) rises++;
  always @(negedge p) falls++;
  always @(q or r) wakes++;
  // The stimulus samples after the clocked processes (#0, before the NBA
  // region) and at the end of the time slot.
  task sample;
    #0 $display("%0t before q=%b r=%b p=%b", $time, q, r, p);
    $strobe("%0t after q=%b r=%b p=%b rises=%0d falls=%0d wakes=%0d",
            $time, q, r, p, rises, falls, wakes);
  endtask
  initial begin $dumpfile("wave.vcd"); $dumpvars(0, top); end
  initial begin
    d = 8'h5a; e = 8'h0f; #1 clk = 1; sample; #1 clk = 0;
    d = 8'b10xz_0110; e = 8'hz1; #1 clk = 1; sample; #1 clk = 0;
    d = 8'h3c; e = 8'h81; #1 clk = 1; sample; #1 clk = 0;
    d = 8'h07; e = 8'h03; #1 clk = 1; sample; #1 $finish;
  end
endmodule
"""
# The writes to q in issue order: whole values, overlapping slices,
# repeated whole writes, and bits at run-time (possibly X) indices.
TARGETS = {
    "whole": "q <= d;",
    "slices": "q[5:2] <= d[3:0]; q[3:0] <= e[7:4]; q[7:6] <= e[1:0];",
    "repeated": "q <= d; q <= ~d; q <= d ^ e;",
    "indexed": "q[d[2:0]] <= e[0]; q[e[2:0]] <= d[7]; q[d[2:0]] <= ~e[1];",
}
# r and a pulse on p: p is written twice, so each edge sees 1 and then d[0].
OTHERS = "r <= d ^ e; p <= 1'b1; p <= d[0];"
# Who issues them on the same edge: one island member; two island members;
# an island member and a process outside the island (its system task keeps
# it on the VM).
ISSUERS = {
    "one-member": "always_ff @(posedge clk) begin TARGET OTHERS end",
    "two-members": ("always_ff @(posedge clk) begin TARGET end\n"
                    "  always_ff @(posedge clk) begin OTHERS end"),
    "outside": ("always_ff @(posedge clk) begin TARGET end\n"
                "  always @(posedge clk) begin OTHERS if (e === 8'h81) $display(\"outside\"); end"),
}
COUNTERS = ("slot.writes", "slot.changes", "wait.subscriptions", "proc.wakeups",
            "nba.scheduled", "sched.events.nba", "sched.events.active", "sim.end_time")
TIERS = ("--tier=vm", "--tier=native", "--tier-check")


def simulate(exe, work, name, source, *args):
    # Each run writes its waveform and tier report into its own directory.
    run_dir = work / "-".join([name, *(a.strip("-").replace("=", "") for a in args)])
    run_dir.mkdir(exist_ok=True)
    wave = run_dir / "wave.vcd"
    wave.unlink(missing_ok=True)
    report = ("--report-tier=tiers.jsonl",) if "--race-check=3" not in args else ()
    result = subprocess.run([exe, "--stats=json", f"--cache-dir={work}/cache-{name}", *args,
                             *report, source], cwd=run_dir, capture_output=True, text=True,
                            timeout=60)
    assert result.returncode == 0, (name, args, result.stderr)
    *output, stats = result.stdout.splitlines()
    waveform = wave.read_text()
    rows = [json.loads(line) for line in (run_dir / "tiers.jsonl").read_text().splitlines()] \
        if report else []
    return {"output": output, "stderr": result.stderr, "rows": rows,
            "counters": [json.loads(stats)[k] for k in COUNTERS],
            "wave": waveform[waveform.find("$enddefinitions"):]}


def check(exe, work, issuer, target):
    name = f"{issuer}-{target}"
    source = work / f"{name}.sv"
    source.write_text(DESIGN.replace("ISSUERS", ISSUERS[issuer]).replace(
        "TARGET", TARGETS[target]).replace("OTHERS", OTHERS))
    for state in ("--state=2", "--state=4"):
        runs = {tier: simulate(exe, work, name, source, state, tier) for tier in TIERS}
        vm = runs["--tier=vm"]
        for tier in TIERS[1:]:
            for key in ("output", "counters", "wave"):
                assert runs[tier][key] == vm[key], (name, state, tier, key, vm[key],
                                                    runs[tier][key])
        # Every always_ff issued its NBAs from generated code at each of the
        # four edges; the outside process stayed on the VM.
        rows = runs["--tier=native"]["rows"]
        issuers = [r for r in rows if r["name"].startswith("top.always_ff")]
        assert len(issuers) == (2 if issuer == "two-members" else 1), (name, state, rows)
        assert all(r["island"] is not None and r["native_calls"] == 4 for r in issuers), (
            name, state, issuers)
        outside = [r for r in rows if r["name"].startswith("top.always") and r["island"] is None]
        assert len(outside) == (issuer == "outside"), (name, state, outside)
        assert all(r["vm_entries"] == 4 for r in outside), (name, state, outside)
        # Every edge pulses p, which a final-value write would hide.
        strobes = [line for line in vm["output"] if " after " in line]
        assert len(strobes) == 4 and "rises=4" in strobes[-1], (name, state, vm["output"])
        # Race exploration applies each record from its own queue entry.
        for tier in TIERS[:2]:
            raced = simulate(exe, work, name, source, state, tier, "--race-check=3")
            assert "no difference in 3 race replay(s)" in raced["stderr"], (name, raced["stderr"])
            assert raced["output"] == vm["output"] and raced["wave"] == vm["wave"], (name, tier)
        if state == "--state=4" and target in ("whole", "repeated"):
            assert any("x" in line for line in strobes), (name, strobes)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("kirimasim", type=Path)
    args = parser.parse_args()
    exe = args.kirimasim.resolve()
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        with ThreadPoolExecutor(max_workers=4) as pool:
            jobs = [pool.submit(check, exe, work, issuer, target)
                    for issuer in ISSUERS for target in TARGETS]
            for job in jobs:
                job.result()
    print(f"nba issue: {len(ISSUERS) * len(TARGETS)} designs agree on every path")


if __name__ == "__main__":
    main()
