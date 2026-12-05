#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Compare an external cocotb installation on Icarus 13 and both kirimasim tiers."""

import argparse
import itertools
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import xml.etree.ElementTree as ET

PROBE = Path(__file__).resolve().parents[1] / "tests/probes/cocotb"
# Each module of tests/probes/cocotb and its one test, run in its own simulation.
MODULES = (("clock_access", "follow_clock"), ("objects_access", "types_and_arrays"))


def design(width, tick):
    return f"""`timescale 1ns/{tick}ps
module storage #(parameter int WIDTH=4, parameter string LABEL="unset", parameter real SCALE=0.0);
    localparam int COUNT=WIDTH+2;
    reg [WIDTH-1:0] cells[-2:-1];
    initial begin cells[-2] = 0; cells[-1] = 0; end
endmodule
module top;
    reg clk;
    reg [{width-1}:0] drive;
    wire [{width-1}:0] link = drive;
    wire [2:0] high_bits = drive[{width-1} -: 3];
    reg reset, sampled;
    storage #(.WIDTH({width}), .LABEL("busio"), .SCALE(1.625)) leaf();
    initial begin reset = 1; sampled = 0; #7 reset = 0; end
    always @(posedge clk) sampled <= !reset;
    int count;
    bit [7:0] flags;
    byte tiny;
    real ratio;
    enum {{IDLE, BUSY, DONE}} state;
    logic [5:0] words [1:3];
    if (1) begin : g
        logic [1:0] inner;
    end
    initial begin count = 5; flags = 8'h81; tiny = -2; ratio = 0.5; state = BUSY; words[1] = 1; g.inner = 1; end
    initial begin clk = 0; drive = 0; repeat (12) #5 clk = ~clk; end
endmodule
"""


def command(executable):
    found = shutil.which(str(executable))
    if not found:
        raise ValueError(f"executable not found: {executable}")
    return str(Path(found).absolute())


def capture(args, cwd, env=None):
    result = subprocess.run(args, cwd=cwd, env=env, capture_output=True, text=True, timeout=90)
    if result.returncode:
        raise RuntimeError(f"{args[0]} exited {result.returncode}\n{result.stdout}{result.stderr}")
    return result.stdout


def run_test(command_line, env, directory, test):
    directory.mkdir()
    trace = directory / "trace.json"
    junit = directory / "results.xml"
    started = time.monotonic()
    output = capture(command_line, directory,
                     dict(env, KIRIMASIM_TEST_TRACE=str(trace), COCOTB_RESULTS_FILE=str(junit)))
    elapsed = time.monotonic() - started
    cases = ET.parse(junit).findall(".//testcase") if junit.is_file() else []
    if len(cases) != 1 or cases[0].get("name") != test or any(
        cases[0].find(tag) is not None for tag in ("failure", "error", "skipped")
    ):
        raise RuntimeError(f"cocotb did not pass {test}\n{output}")
    return json.loads(trace.read_text()), elapsed


def compare(args, root):
    exe, python = command(args.kirimasim), command(args.python)
    compiler, runtime = command(args.iverilog), command(args.vvp)
    ref_version = capture([compiler, "-V"], root).splitlines()[0]
    if "version 13.0 " not in ref_version:
        raise ValueError(f"the comparison uses Icarus 13.0, found {ref_version}")

    def config(*options):
        return capture([python, "-m", "cocotb_tools.config", *options], root).strip()

    version = config("--version")
    if version != "2.1.0":
        raise ValueError(f"the comparison uses cocotb 2.1.0, found {version}")
    plugin = config("--lib-name-path", "vpi", "icarus")
    bench_env = dict(os.environ, PYGPI_PYTHON_BIN=python, PYTHONPATH=str(PROBE),
                     GPI_USERS=config("--libpython") + ";" + config("--pygpi-entry-point"),
                     COCOTB_TOPLEVEL="top",
                     TOPLEVEL_LANG="verilog", COCOTB_ANSI_OUTPUT="0",
                     GPI_LOG_LEVEL="ERROR", COCOTB_LOG_LEVEL="WARNING")
    samples = []
    for width, tick in itertools.product((7, 33, 65), (1, 100)):
        work = root / f"w{width}p{tick}"
        work.mkdir()
        src, saved, vvp = work / "design.sv", work / "design.sir", work / "design.vvp"
        src.write_text(design(width, tick))
        env = dict(bench_env, KIRIMASIM_TEST_WIDTH=str(width), KIRIMASIM_TEST_TICK_PS=str(tick))
        capture([compiler, "-g2012", "-s", "top", "-o", str(vvp), str(src)], work)
        prefix = [exe, "--vpi=" + plugin, "--cache-dir=" + str(root / "cache")]
        saved.write_text(capture([*prefix, "--dump-sir=1", "--top=top", str(src)], work, env))
        load = "--load-sir=" + str(saved)
        if capture([exe, "--dump-sir=1", load], work) != saved.read_text():
            raise ValueError("the reflected design changed after a SIR round trip")
        for (module, test), seed in itertools.product(MODULES, (1, 73)):
            env["COCOTB_RANDOM_SEED"] = str(seed)
            env["COCOTB_TEST_MODULES"] = module
            events, seconds = run_test([runtime, "-m", plugin, str(vvp)], env,
                                       work / f"{module}-ref{seed}", test)
            samples.append(dict(width=width, tick_ps=tick, seed=seed, test=test,
                                simulator="icarus", events=events, seconds=seconds))
            for tier, mode in itertools.product(("vm", "native"), ("source", "saved")):
                flags = ["--top=top", str(src)] if mode == "source" else [load]
                actual, seconds = run_test(
                    [*prefix, "--tier=" + tier, "--seed=" + str(seed), *flags], env,
                    work / f"{module}-{tier}-{mode}-{seed}", test)
                if events != actual:
                    raise ValueError(f"{test}: {tier} {mode} seed {seed}, {width} bits at {tick} ps\n"
                                     f"Icarus {events}\nkirimasim {actual}")
                samples.append(dict(width=width, tick_ps=tick, seed=seed, test=test,
                                    simulator=tier, input=mode, events=actual, seconds=seconds))
    return dict(cocotb=version, reference=ref_version,
                simulator=capture([exe, "--version"], root).strip(), samples=samples)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", required=True)
    parser.add_argument("--python", default=sys.executable, help="Python with cocotb 2.1.0")
    parser.add_argument("--iverilog", default="iverilog")
    parser.add_argument("--vvp", default="vvp")
    parser.add_argument("--json", type=Path, help="write timings and each observed trace")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="kirimasim-cocotb-") as work:
        report = compare(args, Path(work))
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(f"{len(report['samples'])} cocotb runs passed")


if __name__ == "__main__":
    main()
