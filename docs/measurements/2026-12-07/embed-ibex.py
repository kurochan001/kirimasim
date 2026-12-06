#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Embedding M4 record: Ibex CoreMark run directly and with ibex_core embedded.

The library is made from the Ibex RTL with `ibex_core` as its top, and the
host H is the bench's testbench unchanged, compiled with the wrapper W in
place of the RTL (M4 proposal 7). Arms, all four-state on kirimasim:

  direct-vm, direct-native       kirimasim with the RTL
  emb-<host>-<inside>            kirimasim as H, tier <host>, library <inside>
  verilator                      Verilator 5.054 with the RTL, for reference
  verilator-emb-<inside>         Verilator 5.054 as H, library <inside>

Each arm runs the full workload (CRCs and the 433,198 cycles checked) and a
one-cycle control in every block, so that the time of the run alone is the
difference of the medians (PERFORMANCE 5.3). Blocks rotate the order and are
accepted only while the one-minute load stays below half the logical CPUs.

The inputs stay outside the repository, as for the other Ibex records: a
directory with tb.sv, ram.hex and verilog/*.v. The record gives their hashes.
  embed-ibex.py --kirimasim K --verilator V --inputs DIR --work DIR [--out FILE]
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import statistics
import subprocess
import sys
import time
from datetime import datetime, timezone

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools"))
from coremark_profile import FIRMWARE_SHA256, check_output, digest  # noqa: E402

CYCLES, FULL_LIMIT = 433198, 443198
BLOCKS = 5
MAX_LOAD = os.cpu_count() / 2
TIMESCALE = "--timescale=1us/1us"  # tb.sv sets one and the RTL none (3.14.2.3)
VERILATOR_FLAGS = ["--binary", "--timing", "--threads", "1", "--top-module", "top", "-Wno-fatal"]
SHARED = ".dylib" if sys.platform == "darwin" else ".so"


def run(argv, cwd, timeout=1200):
    return subprocess.run([str(a) for a in argv], cwd=cwd, capture_output=True, text=True,
                          timeout=timeout)


def first_line(argv):
    done = run(argv, ".")
    return (done.stdout or done.stderr).splitlines()[0] if done.returncode == 0 else None


def machine():
    """What PERFORMANCE 5.3 records, and nothing that names the machine."""
    info = dict(os=platform.platform(), python=platform.python_version(), cpus=os.cpu_count())
    if sys.platform == "darwin":
        for key, name in (("cpu", "machdep.cpu.brand_string"), ("memory_bytes", "hw.memsize"),
                          ("performance_cores", "hw.perflevel0.physicalcpu"),
                          ("efficiency_cores", "hw.perflevel1.physicalcpu")):
            done = run(["sysctl", "-n", name], ".")
            info[key] = done.stdout.strip() if done.returncode == 0 else None
    return info


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--kirimasim", type=Path, required=True)
    ap.add_argument("--verilator", type=Path, required=True)
    ap.add_argument("--inputs", type=Path, required=True, help="tb.sv, ram.hex and verilog/*.v")
    ap.add_argument("--work", type=Path, required=True)
    ap.add_argument("--out", type=Path, help="the record (default: <work>/embed-ibex.json)")
    ap.add_argument("--blocks", type=int, default=BLOCKS)
    args = ap.parse_args()
    kirimasim = args.kirimasim.resolve()
    verilator = args.verilator.resolve()
    inputs = args.inputs.resolve()
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    out = (args.out or work / "embed-ibex.json").resolve()
    tb = inputs / "tb.sv"
    image = inputs / "ram.hex"
    rtl = sorted((inputs / "verilog").glob("*.v"))
    if digest(image) != FIRMWARE_SHA256:
        sys.exit("the firmware does not match the recorded hash")

    record = dict(
        started=datetime.now(timezone.utc).isoformat(), machine=machine(), max_load=MAX_LOAD,
        kirimasim=first_line([kirimasim, "--version"]),
        verilator=first_line([verilator, "--version"]),
        cxx=first_line(["c++", "--version"]),
        options=dict(kirimasim=[TIMESCALE, "--state=4"], verilator=VERILATOR_FLAGS),
        input_sha256={"tb.sv": digest(tb), "ram.hex": digest(image),
                      **{f"verilog/{p.name}": digest(p) for p in rtl}},
        builds={}, warm=[], rows=[])

    def save():
        tmp = out.with_suffix(".tmp")
        tmp.write_text(json.dumps(record, indent=2) + "\n")
        tmp.replace(out)

    # The libraries and the Verilator programs, timed once.
    def build(name, argv, cwd):
        started = time.perf_counter()
        done = run(argv, cwd, timeout=3600)
        record["builds"][name] = dict(wall_s=time.perf_counter() - started,
                                      returncode=done.returncode)
        if done.returncode != 0:
            save()
            sys.exit(f"{name} failed:\n{done.stdout[-2000:]}{done.stderr[-2000:]}")

    for inside in ("vm", "native"):
        lib = work / f"lib_{inside}"
        build(f"lib-create-{inside}", [kirimasim, "lib-create", f"--tier={inside}", TIMESCALE,
                                       "--top=ibex_core", f"--out-dir={lib}", *rtl], work)
        record["builds"][f"lib-create-{inside}"]["size_bytes"] = (
            lib / f"libibex_core{SHARED}").stat().st_size
    (work / "v_direct").mkdir(exist_ok=True)
    build("verilator", [verilator, *VERILATOR_FLAGS, "-Mdir", work / "v_direct", tb, *rtl], work)
    for inside in ("vm", "native"):
        lib = work / f"lib_{inside}"
        mdir = work / f"v_emb_{inside}"
        mdir.mkdir(exist_ok=True)
        build(f"verilator-emb-{inside}",
              [verilator, *VERILATOR_FLAGS, "-Mdir", mdir, tb, lib / "ibex_core.sv", "-LDFLAGS",
               f"{lib / ('libibex_core' + SHARED)} -Wl,-rpath,{lib}"], work)
    save()

    def command(arm, cap):
        plus = [f"+image={image}", f"+cycles={cap}"]
        if arm == "verilator":
            return [work / "v_direct" / "Vtop", *plus]
        if arm.startswith("verilator-emb-"):
            return [work / f"v_emb_{arm.rsplit('-', 1)[1]}" / "Vtop", *plus]
        if arm.startswith("direct-"):
            host = arm.split("-")[1]
            return [kirimasim, f"--tier={host}", "--state=4", TIMESCALE,
                    f"--cache-dir={work / 'cache'}", "--top=top", tb, *rtl, *plus]
        _, host, inside = arm.split("-")
        lib = work / f"lib_{inside}"
        return [kirimasim, f"--tier={host}", "--state=4", TIMESCALE,
                f"--cache-dir={work / 'cache'}", "--top=top", tb, lib / "ibex_core.sv",
                "-sv_lib", lib / "libibex_core", *plus]

    arms = ["direct-vm", "direct-native", "emb-vm-vm", "emb-vm-native", "emb-native-vm",
            "emb-native-native", "verilator", "verilator-emb-vm", "verilator-emb-native"]

    def measure(arm, cap):
        load_before = os.getloadavg()
        started = time.perf_counter_ns()
        done = run(command(arm, cap), work)
        elapsed = (time.perf_counter_ns() - started) / 1e9
        load_after = os.getloadavg()
        if done.returncode != 0:
            raise RuntimeError(f"{arm} cap={cap} exited {done.returncode}\n{done.stderr[-2000:]}")
        if cap == FULL_LIMIT:
            check_output(done.stdout, CYCLES)
        elif not re.search(r"^cycle-limit 1 ", done.stdout, re.M):
            raise ValueError(f"unexpected one-cycle output from {arm}: {done.stdout[-300:]}")
        return dict(arm=arm, cap=cap, wall_s=elapsed, load_before=load_before,
                    load_after=load_after,
                    stdout_sha256=hashlib.sha256(done.stdout.encode()).hexdigest())

    # One untimed run of each arm fills the native caches and checks it.
    for arm in arms:
        record["warm"].append(measure(arm, FULL_LIMIT))
        save()
    for block in range(args.blocks):
        order = arms[block % len(arms):] + arms[:block % len(arms)]
        order = order if block % 2 == 0 else order[::-1]
        while True:
            while os.getloadavg()[0] > MAX_LOAD:
                time.sleep(10)
            rows = [measure(arm, cap) for arm in order for cap in (FULL_LIMIT, 1)]
            accepted = max(max(r["load_before"][0], r["load_after"][0]) for r in rows) <= MAX_LOAD
            for row in rows:
                row.update(block=block, accepted=accepted)
            record["rows"].extend(rows)
            save()
            print(f"block {block + 1}/{args.blocks} accepted={accepted}", flush=True)
            if accepted:
                break
    summary = {}
    for arm in arms:
        def median(cap, arm=arm):
            return statistics.median(r["wall_s"] for r in record["rows"]
                                     if r["arm"] == arm and r["cap"] == cap and r["accepted"])
        summary[arm] = dict(full_s=median(FULL_LIMIT), control_s=median(1),
                            run_s=median(FULL_LIMIT) - median(1))
    record["summary"] = summary
    record["finished"] = datetime.now(timezone.utc).isoformat()
    save()
    for arm, s in summary.items():
        print(f"{arm:22} full {s['full_s']:8.2f} s  control {s['control_s']:6.2f} s  "
              f"run {s['run_s']:8.2f} s")


if __name__ == "__main__":
    main()
