#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Observation of the intermediates of a fused combinational region (P4 2a, 2b, 3a, 3b).

One four-member region is run on the VM, natively and natively under
--tier-check in both state modes. Each case adds an observer, an
intervention, a different stimulus or a run limit. Output, exit code, the
waveform of every signal and the logical counters must equal the VM's, and
--report-fusion must show the fused, declined or fallback path the case
expects (CODEGEN_SPEC, "Mixed VM/native execution foundations (P4)",
items 2 and 3).
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import subprocess
import sys
import tempfile

CIRCUIT = """`timescale 1ns/1ns
module top;
  logic [3:0] a, mid, lo, side, result;
  logic gate;
  always_comb mid = a ^ 4'b1000;
  always_comb lo = {2'b0, mid[1:0]};
  always_comb side = gate ? mid : 4'bz00x;
  always_comb result = lo ^ side;
  WAVE
  OBSERVER
  STIMULUS
endmodule
"""
# A middle input alone, fan-out, bits outside one consumer's sensitivity,
# X and Z, and a gate that returns the side path to its constant.
STIMULUS = """initial begin
    a = 4'b0000; gate = 0;
    #1 $display("%0t r %b", $time, result); gate = 1;
    #1 $display("%0t r %b", $time, result); a = 4'b1011;
    #1 $display("%0t r %b", $time, result); a = 4'b0111;
    #1 $display("%0t r %b", $time, result); a = 4'bx0z1;
    #1 $display("%0t r %b", $time, result); gate = 0;
    #1 $display("%0t r %b", $time, result); $finish;
  end"""
WAVE = 'initial begin $dumpfile("wave.vcd"); $dumpvars(0, top); end'
LATE_WAVE = 'initial begin #2 $dumpfile("wave.vcd"); $dumpvars(0, top); end'

# (name, observer, stimulus or None, waveform, expected path)
#   fused:    the region is bound and every batch after time 0 is fused
#   declined: binding keeps the whole design on the ordinary path
#   attached: fused batches, then an observer attached at run time
#   region:   the region is bound; the case states its own counts
CASES = (
    ("unobserved", "", None, WAVE, "fused"),
    ("late-waveform", "", None, LATE_WAVE, "fused"),
    # 2a: static observers of an intermediate.
    ("always-any", 'always @(mid) $display("%0t mid %b", $time, mid);', None, WAVE, "declined"),
    ("always-iff", 'always @(mid iff gate) $display("%0t iff %b", $time, mid);', None, WAVE,
     "declined"),
    ("always-edge-bit", 'always @(edge mid[3]) $display("%0t bit %b", $time, mid);', None, WAVE,
     "declined"),
    ("initial-wait", 'initial forever @(mid) $display("%0t mid %b", $time, mid);', None, WAVE,
     "declined"),
    ("initial-late-wait", 'initial begin #2; forever @(lo) $display("%0t lo %b", $time, lo); end',
     None, WAVE, "declined"),
    ("monitor", 'initial $monitor("%0t mon %b", $time, mid);', None, WAVE, "declined"),
    # 2b: force and release of an intermediate, the last output and the input.
    ("force-intermediate", "initial begin #2 force mid = 4'b0101; #2 release mid; end", None,
     WAVE, "declined"),
    ("force-output", "initial begin #2 force result = 4'b0101; #2 release result; end", None,
     WAVE, "declined"),
    ("force-input", "initial begin #2 force a = 4'b0101; #2 release a; end", None, WAVE,
     "declined"),
    # 3b: observers of the last output attached at run time.
    ("attach-edge",
     'initial begin #2; @(posedge result[0]); $display("%0t edge %b", $time, result); end', None,
     WAVE, "attached"),
    ("attach-any",
     'initial begin #2; forever @(result) $display("%0t any %b", $time, result); end', None,
     WAVE, "attached"),
    # An iff guard is evaluated as a subroutine, which binding declines.
    ("attach-iff",
     'initial begin #2; forever @(result iff gate) $display("%0t iff %b", $time, result); end',
     None, WAVE, "declined"),
    # 3a: time zero. 3b: $finish before and after a fused batch.
    ("time-zero", "", "initial begin a = 4'b1011; gate = 1; end", WAVE, "region"),
    # The trailing delay keeps the initial alive past the fused batch; an
    # ending process's notifications keep a batch on the ordinary path.
    ("time-zero-then", "", "initial begin a = 4'b1011; gate = 1; #1 a = 4'b0111; #1; end", WAVE,
     "region"),
    ("finish-same-step", "", "initial begin a = 0; gate = 1; #1 a = 4'b0111; $finish; end", WAVE,
     "region"),
    ("finish-next-delta", "", "initial begin a = 0; gate = 1; #1 a = 4'b0111; #0 $finish; end",
     WAVE, "region"),
)
# Exact counts where the case is about a single batch.
REGION_COUNTS = {
    # The time-zero batch keeps the ordinary path (a startup batch is only
    # partly armed); the later batch is fused.
    "time-zero": (0, {"scheduling": 1, "observation": 0}),
    "time-zero-then": (1, {"scheduling": 1, "observation": 0}),
    # $finish in the step that changes the input ends before the batch.
    "finish-same-step": (0, {"scheduling": 1, "observation": 0}),
    "finish-next-delta": (1, {"scheduling": 1, "observation": 0}),
}
COUNTERS = ("slot.writes", "slot.changes", "wait.subscriptions", "proc.wakeups",
            "island.member_evals", "nba.scheduled", "sched.events.active", "sim.end_time",
            "sim.end_reason")
TIERS = ("--tier=vm", "--tier=native", "--tier-check")
# An original VPI plugin: read every change of an intermediate, then force
# and release it from the plugin.
PLUGIN = r"""
#include <vpi_user.h>
static vpiHandle mid;
static PLI_INT32 changed(p_cb_data data) {
    vpi_printf("%u vpi mid %s\n", (unsigned)data->time->low, data->value->value.str);
    return 0;
}
static PLI_INT32 later(p_cb_data data) {
    s_vpi_value value = {0};
    value.format = vpiBinStrVal;
    value.value.str = "0101";
    vpi_put_value(mid, &value, 0, data->user_data ? vpiReleaseFlag : vpiForceFlag);
    return 0;
}
static void after(PLI_UINT32 ticks, PLI_BYTE8* release) {
    static s_vpi_time time;
    time.type = vpiSimTime;
    time.low = ticks;
    s_cb_data cb = {0};
    cb.reason = cbAfterDelay;
    cb.cb_rtn = later;
    cb.time = &time;
    cb.user_data = release;
    vpi_free_object(vpi_register_cb(&cb));
}
static PLI_INT32 start(p_cb_data unused) {
    (void)unused;
    static s_vpi_time time = {vpiSimTime, 0, 0, 0};
    static s_vpi_value value = {vpiBinStrVal, {0}};
    mid = vpi_handle_by_name("top.mid", 0);
    s_cb_data cb = {0};
    cb.reason = cbValueChange;
    cb.cb_rtn = changed;
    cb.obj = mid;
    cb.time = &time;
    cb.value = &value;
    vpi_free_object(vpi_register_cb(&cb));
    after(2, 0);
    after(4, "release");
    return 0;
}
static void startup(void) {
    s_cb_data cb = {0};
    cb.reason = cbStartOfSimulation;
    cb.cb_rtn = start;
    vpi_free_object(vpi_register_cb(&cb));
}
void (*vlog_startup_routines[])(void) = {startup, 0};
"""


def simulate(exe, work, name, source, state, tier, *extra):
    # Every tier reads the same source; each writes its waveform into its
    # own directory.
    run_dir = work / f"{name}-{state}-{tier[2:]}"
    run_dir.mkdir(exist_ok=True)
    wave, fusion = run_dir / "wave.vcd", run_dir / "fusion.json"
    for path in (wave, fusion):
        path.unlink(missing_ok=True)
    result = subprocess.run(
        [exe, tier, f"--state={state}", "--stats=json", f"--cache-dir={work}/cache-{name}",
         f"--report-fusion={fusion}", *extra, source],
        cwd=run_dir, capture_output=True, text=True, timeout=60)
    *output, stats = result.stdout.splitlines() or [""]
    values = json.loads(stats) if stats.startswith("{") else {}
    waveform = wave.read_text() if wave.exists() else ""
    # The header names the date; the body after the definitions holds
    # every value change.
    waveform = waveform[waveform.find("$enddefinitions"):]
    regions = json.loads(fusion.read_text())["regions"] if fusion.exists() else None
    return {"code": result.returncode, "output": output, "stderr": result.stderr,
            "counters": [values.get(k) for k in COUNTERS], "wave": waveform,
            "regions": regions}


def compare(runs, label):
    vm = runs["--tier=vm"]
    for tier in TIERS[1:]:
        got = runs[tier]
        for key in ("code", "output", "counters", "wave"):
            assert got[key] == vm[key], (label, tier, key, vm[key], got[key], got["stderr"])
    assert vm["regions"] == [], (label, vm["regions"])


def check_case(exe, work, case):
    name, observer, stimulus, wave, expected = case
    source = work / f"{name}.sv"
    source.write_text(CIRCUIT.replace("WAVE", wave).replace("OBSERVER", observer)
                      .replace("STIMULUS", stimulus or STIMULUS))
    for state in (2, 4):
        runs = {tier: simulate(exe, work, name, source, state, tier) for tier in TIERS}
        label = (name, state)
        compare(runs, label)
        vm = runs["--tier=vm"]
        assert vm["code"] == 0 and vm["wave"], (label, vm)
        if observer and expected != "attached" and "force" not in name:
            # The observer itself saw each transition of the intermediate,
            # including X in the four-state run.
            seen = [line for line in vm["output"] if " r " not in line]
            assert len(seen) >= 2, (label, vm["output"])
            assert any("x" in line for line in seen) == (state == 4), (label, seen)
        for tier in TIERS[1:]:
            regions = runs[tier]["regions"]
            if expected == "declined":
                assert regions == [], (label, tier, regions)
                continue
            assert regions and len(regions) == 1, (label, tier, regions)
            region = regions[0]
            calls, fallbacks = region["fused_calls"], region["fallbacks"]
            assert region["nba_runs"] == 0 and region["observer_fallbacks"] == fallbacks[
                "observation"], (label, region)
            if expected == "region":
                assert (calls, fallbacks) == REGION_COUNTS[name], (label, tier, region)
                continue
            # The time-zero batch keeps the ordinary path; every later
            # batch of this stimulus is fused or meets the attached observer.
            assert calls > 0 and region["fused_member_evals"] > calls, (label, tier, region)
            assert fallbacks["scheduling"] == 1, (label, tier, region)
            assert (fallbacks["observation"] > 0) == (expected == "attached"), (label, tier, region)


def check_step_limits(exe, work):
    # --max-steps bounds the instructions of one activation (CLI.md 2.6). A
    # member whose body could exceed it is not generated, so binding keeps
    # the region on the ordinary path while the VM reports the limit. From
    # the first limit that every activation meets, the region is fused: no
    # limit can end inside a fused batch.
    name = "limits"
    source = work / f"{name}.sv"
    source.write_text(CIRCUIT.replace("WAVE", WAVE).replace("OBSERVER", "")
                      .replace("STIMULUS", STIMULUS))
    for state in (2, 4):
        for steps in range(1, 100):
            runs = {tier: simulate(exe, work, name, source, state, tier, f"--max-steps={steps}")
                    for tier in TIERS}
            compare(runs, (name, state, steps))
            code = runs["--tier=vm"]["code"]
            regions = runs["--tier=native"]["regions"]
            if code == 0:
                assert regions and regions[0]["fused_calls"] > 0, (state, steps, regions)
                break
            assert code == 5 and regions == [], (state, steps, code, regions)
        else:
            raise AssertionError("the step limit never reached the end")
        assert steps > 2, (state, steps)


def check_vpi(exe, work, compiler):
    # Any loaded VPI plugin keeps the whole design on the ordinary path. The
    # plugin reads an intermediate on every change, then forces and
    # releases it.
    plugin_source = work / "observe_mid.c"
    plugin_source.write_text(PLUGIN)
    plugin = work / "observe_mid.vpi"
    flags = ["-bundle", "-undefined", "dynamic_lookup"] if sys.platform == "darwin" else ["-shared"]
    root = Path(__file__).resolve().parents[2]
    subprocess.run([compiler, "-std=c11", "-fPIC", f"-I{root / 'src/kernel/include'}",
                    plugin_source, *flags, "-o", plugin], check=True, timeout=60)
    name = "vpi"
    source = work / f"{name}.sv"
    source.write_text(CIRCUIT.replace("WAVE", WAVE).replace("OBSERVER", "")
                      .replace("STIMULUS", STIMULUS))
    for state in (2, 4):
        runs = {tier: simulate(exe, work, name, source, state, tier, f"--vpi={plugin}")
                for tier in TIERS}
        compare(runs, (name, state))
        output = runs["--tier=vm"]["output"]
        seen = [line for line in output if " vpi mid " in line]
        assert len(seen) >= 3 and ("2 vpi mid 0101" in seen), output
        assert any("x" in line for line in seen) == (state == 4), seen
        for tier in TIERS[1:]:
            assert runs[tier]["regions"] == [], (state, tier, runs[tier]["regions"])


def check_interrupt(exe, work):
    # SIGINT is taken at the same boundaries inside a fused batch as on the
    # per-member path: after each member (SCHEDULER_SPEC 16.2). A compiler
    # wrapper raises the driver's flag as the generated batch starts, so the
    # request arrives during the first member of the first fused batch. The
    # run ends with that member's effects published and none of the others'.
    compiler = work / "interrupting-c++"
    compiler.write_text(f"#!{sys.executable}\n" + """
from pathlib import Path
import os
import sys
for arg in sys.argv[1:]:
    if arg.endswith("model.cpp"):
        path = Path(arg)
        text = path.read_text()
        entry = "    const auto* interrupt = batch.interrupt;\\n"
        raise_flag = "    if (interrupt) *const_cast<volatile sig_atomic_t*>(interrupt) = 1;\\n"
        if text.count(entry) == 1:
            path.write_text(text.replace(entry, entry + raise_flag))
os.execvp("c++", ["c++", *sys.argv[1:]])
""")
    compiler.chmod(0o700)
    name = "interrupt"
    source = work / f"{name}.sv"
    # The initial stays alive past the batch at 1 ns, so that batch is fused.
    source.write_text(CIRCUIT.replace("WAVE", WAVE).replace("OBSERVER", "").replace(
        "STIMULUS", "initial begin a = 4'b0000; gate = 1; #1 a = 4'b0111; #1 $finish; end"))
    for state in (2, 4):
        vm = simulate(exe, work, name, source, state, "--tier=vm")
        cut = simulate(exe, work, name, source, state, "--tier=native", f"--cxx={compiler}")
        assert vm["code"] == 0 and cut["code"] == 130, (state, vm, cut)
        assert "interrupted at 1 ns" in cut["stderr"], cut["stderr"]
        region, = cut["regions"]
        assert (region["fused_calls"], region["fused_member_evals"]) == (1, 1), region
        # The VM's waveform continues the interrupted one, which ends with the
        # change of mid, with the changes of the three members that did not
        # run: lo, side and result.
        header = (work / f"{name}-{state}-tier=vm" / "wave.vcd").read_text().splitlines()
        ids = {words[4]: words[3] for words in map(str.split, header) if words[:1] == ["$var"]}
        full, prefix = vm["wave"].splitlines(), cut["wave"].splitlines()
        assert full[:len(prefix)] == prefix and prefix[-1].split()[-1] == ids["mid"], (full, prefix)
        rest = [line.split()[-1] for line in full[len(prefix):]]
        assert sorted(rest) == sorted(ids[n] for n in ("lo", "side", "result")), (rest, ids)


def check_cache_modes(exe, work):
    # Each state mode builds its own regular and checking binaries once and
    # reuses them, and neither mode rebuilds the other's.
    source = Path(__file__).resolve().parents[2] / "bench/comb_chain.sv"
    cache = work / "fusion-state-cache"
    report = work / "cache.json"
    def modules():
        return {p: p.stat().st_mtime_ns for p in cache.glob("native-v1/*/model.so")}
    built = {}
    for state in ("--state=2", "--state=4"):
        args = (state, f"--cache-dir={cache}", f"--report-fusion={report}", source, "+n=8")
        before = modules()
        for mode in ("--tier=native", "--tier-check"):
            subprocess.run([exe, mode, *args], check=True, capture_output=True, timeout=120)
            region, = json.loads(report.read_text())["regions"]
            assert region["fused_calls"] > 0, (state, mode, region)
        stamps = modules()
        built[state] = set(stamps) - set(before)
        assert len(built[state]) >= 2 and before.items() <= stamps.items(), (state, built)
        for mode in ("--tier-check", "--tier=native"):
            subprocess.run([exe, mode, *args], check=True, capture_output=True, timeout=120)
            assert modules() == stamps, (state, mode)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("kirimasim", type=Path)
    parser.add_argument("--cc", default="cc", help="C compiler for the VPI plugin")
    args = parser.parse_args()
    exe = args.kirimasim.resolve()
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        with ThreadPoolExecutor(max_workers=4) as pool:
            jobs = [pool.submit(check_case, exe, work, case) for case in CASES]
            jobs.append(pool.submit(check_step_limits, exe, work))
            jobs.append(pool.submit(check_vpi, exe, work, args.cc))
            jobs.append(pool.submit(check_cache_modes, exe, work))
            jobs.append(pool.submit(check_interrupt, exe, work))
            for job in jobs:
                job.result()
    print(f"comb observation: {len(CASES)} cases, step limits, VPI, cache modes and an interrupt agree")


if __name__ == "__main__":
    main()
