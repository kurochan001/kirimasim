#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The waveform matrix of embedding M4 (WAVEFORM.md 8).

One design runs as two instances of one testbench H, `tb.u1` and an escaped
instance in a generate block, `tb.g[0].\\u.2 `: once directly with its
sources, and once as a library under its wrapper W. Each instance of the
library writes a file of its own, named with W's hierarchical name; it must
hold what the direct run writes when it dumps only that instance
(`--wave-scope`), with `$date` and `$version` set aside, and with H's
generate block written as a module scope, as the model cannot see its kind.

The modes: the design's own `$dumpfile` and `$dumpvars`; `lib-create
--wave=<file>.vcd`, `.fst` (compared through the test decoder of FST), with
`--wave-glitches`, and with `--wave-scope`; and a model that stops itself
with `$stop`. Each runs with both tiers inside the library, under both tiers
of kirimasim as the host and, with --verilator, under Verilator 5.054. H
ends in a time slot of its own, after its last change has reached the model
(UNSPECIFIED_BEHAVIOR M8).

Verilator ends at `$stop` without final procedures (M14): there the model's
file must hold the direct run's lines up to the last time slot that ended
before the model stopped, as the model writes its dump out when it ends
itself.
"""

import argparse
import concurrent.futures
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

DESIGN = """`timescale 1ns/1ps
module wv_leaf(input logic clk, input logic [7:0] a, output logic [7:0] b);
  logic [7:0] r = 8'h00;
  always @(posedge clk) r <= a + 8'd1;
  assign b = r;
endmodule

module wv_dut(input logic clk, input logic [7:0] d, output logic [7:0] q, output logic p);
  int count = 0;
  real ratio = 0.0;
  logic g = 1'b0;
  wire [7:0] mid;
  wv_leaf leaf(clk, d, mid);
  always @(posedge clk) begin : body
    count <= count + 1;
    ratio <= ratio + 0.5;
    q <= mid ^ d;
    g = 1'b1;
    g = 1'b0;
  end
  assign p = ^d;
@EXTRA@endmodule
"""

TESTBENCH = """`timescale 1ns/1ps
module tb;
  logic clk = 0;
  logic [7:0] d = 0;
  wire [7:0] q1, q2;
  wire p1, p2;
  wv_dut u1(clk, d, q1, p1);
  for (genvar i = 0; i < 1; i++) begin : g
    wv_dut \\u.2 (clk, ~d, q2, p2);
  end
  always #5 clk = ~clk;
  initial begin
    repeat (6) begin
      @(negedge clk);
      d = d + 8'd3;
    end
    #2 $finish;
  end
  final $display("q %h %h p %b %b", q1, q2, p1, p2);
endmodule
"""

INSTANCES = ("tb.u1", "tb.g[0].\\u.2 ")

OWN = '  initial begin $dumpfile("own.vcd"); $dumpvars; end\n'
# Only tb.u1 stops: its input is odd then, and tb.g[0].\\u.2's is even.
STOP = '  always @(posedge clk) if (count == 3 && d[0]) $stop;\n'

# mode: (the design's extra lines, lib-create's options, the file a direct run
# writes, the direct run's options beside --wave-scope)
MODES = {
    "own": (OWN, [], "own.vcd", []),
    "vcd": ("", ["--wave=w.vcd"], "w.vcd", ["--wave=w.vcd"]),
    "fst": ("", ["--wave=w.fst"], "w.fst", ["--wave=w.fst"]),
    "glitches": ("", ["--wave=w.vcd", "--wave-glitches"], "w.vcd",
                 ["--wave=w.vcd", "--wave-glitches"]),
    "scope": ("", ["--wave=w.vcd", "--wave-scope=*.leaf"], "w.vcd", ["--wave=w.vcd"]),
    "stop": (STOP, ["--wave=w.vcd"], "w.vcd", ["--wave=w.vcd"]),
}

VERILATOR_FLAGS = ["--binary", "--timing", "--build-jobs", "1", "-Wno-lint", "-Wno-style",
                   "--top-module", "tb"]


def run(command, cwd):
    return subprocess.run([str(c) for c in command], cwd=cwd, capture_output=True, text=True,
                          timeout=900)


def hosted(instance, host):
    """W's hierarchical name as the host's %m writes it: Verilator 5.054
    writes an escaped identifier without its backslash and its space."""
    return re.sub(r"\\(\S+) ", r"\1", instance) if host == "verilator" else instance


def components(name):
    """The components of a hierarchical name; an escaped identifier runs
    through its space (WAVEFORM.md 8)."""
    return re.findall(r"(?:\\\S+ |[^.\\])[^.]*", name)


def instance_file(name, instance):
    """WAVEFORM.md 8: the wrapper's name before the suffix, each byte other
    than a letter, a digit and _ . [ ] $ - as %XX."""
    part = "".join(c if c.isascii() and (c.isalnum() or c in "_.[]$-")
                   else "".join(f"%{b:02X}" for b in c.encode()) for c in instance)
    stem, dot, suffix = name.rpartition(".")
    return f"{stem}.{part}.{suffix}" if dot else f"{name}.{part}"


def rooted(text, instance, name):
    """The direct run's dump of `instance` with the scopes of the model's
    file: the components of W's name `name`, each a module scope."""
    chain = len(components(instance))
    lines = text.split("\n")
    first = next(i for i, line in enumerate(lines) if line.startswith("$scope "))
    out = lines[:first] + [f"$scope module {c} $end" for c in components(name)]
    out += lines[first + chain:]
    extra = len(components(name)) - chain
    return "\n".join(out).replace("$enddefinitions $end",
                                  "$upscope $end\n" * extra + "$enddefinitions $end", 1)


def prefix_of(got, want):
    """Whether `got` is `want` up to the end of one of its time slots."""
    cuts = [m.start() for m in re.finditer(r"^#\d+$", want, re.M)] + [len(want)]
    return any(want[:c] == got for c in cuts)


def body(text):
    """A dump without its $date and $version sections."""
    return re.sub(r"\$(date|version)\b.*?\$end\n", "", text, flags=re.S)


def read(path, decoder):
    if not path.is_file():
        return None
    if path.suffix == ".fst":
        done = run([decoder, "--decode", path], path.parent)
        return body(done.stdout) if done.returncode == 0 else None
    return body(path.read_text())


def kept(mode, instance):
    """The --wave-scope of a direct run that dumps what the instance does."""
    return instance + (".leaf" if mode == "scope" else "")


def stamps(text):
    return [int(line[1:]) for line in text.splitlines() if re.fullmatch(r"#\d+", line)]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kirimasim", required=True)
    parser.add_argument("--fst-decoder", required=True)
    parser.add_argument("--verilator", help="also run H on this Verilator, if it is there")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    parser.add_argument("--keep", help="a directory to keep the files in")
    args = parser.parse_args()
    args.kirimasim = Path(args.kirimasim).resolve()
    args.fst_decoder = Path(args.fst_decoder).resolve()
    hosts = ["vm", "native"]
    if args.verilator and Path(args.verilator).is_file():
        if run([args.verilator, "--version"], ".").stdout.startswith("Verilator "):
            hosts.append("verilator")
    library = "libwv_dut" + (".dylib" if sys.platform == "darwin" else ".so")
    failures = []
    rows = 0

    with tempfile.TemporaryDirectory() as temp, \
            concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        work = Path(args.keep or temp).resolve()
        work.mkdir(parents=True, exist_ok=True)
        cache = f"--cache-dir={work / 'cache'}"
        # The libraries: one per mode and tier inside.
        made = {}
        for mode, (extra, options, _, _) in MODES.items():
            d = work / mode
            d.mkdir()
            (d / "wv_dut.sv").write_text(DESIGN.replace("@EXTRA@", extra))
            (d / "tb.sv").write_text(TESTBENCH)
            for inside in ("vm", "native"):
                made[(mode, inside)] = pool.submit(
                    run, [args.kirimasim, "lib-create", f"--tier={inside}", "--top=wv_dut",
                          *options, f"--out-dir=lib_{inside}", "wv_dut.sv"], d)
        for key, future in list(made.items()):
            done = future.result()
            made[key] = done.returncode == 0
            if done.returncode != 0:
                failures.append(f"lib-create {key}: exit {done.returncode}\n{done.stderr}")
            elif sorted(p.name for p in (work / key[0] / f"lib_{key[1]}").glob("*.*")
                        if p.suffix in (".vcd", ".fst", ".kdb")):
                failures.append(f"lib-create {key}: wrote a dump or a database")

        # The direct runs: one per mode, host tier and instance, each in a
        # directory of its own; the wrapped runs: one per mode, host and tier
        # inside, each in a directory of its own.
        runs = {}
        for mode, (_, _, _, options) in MODES.items():
            d = work / mode
            for host in ("vm", "native"):
                for n, instance in enumerate(INSTANCES):
                    where = d / f"direct_{host}_{n}"
                    where.mkdir()
                    runs[(mode, "direct", host, n)] = pool.submit(
                        run, [args.kirimasim, f"--tier={host}", cache, *options,
                              f"--wave-scope={kept(mode, instance)}", d / "tb.sv",
                              d / "wv_dut.sv"], where)
            for host in hosts:
                for inside in ("vm", "native"):
                    if not made[(mode, inside)]:
                        continue
                    where = d / f"{host}_{inside}"
                    where.mkdir()
                    lib = d / f"lib_{inside}"
                    if host == "verilator":
                        build = where / "build"
                        build.mkdir()

                        def verilated(lib=lib, where=where, build=build):
                            made = run([args.verilator, *VERILATOR_FLAGS, "-Mdir", build,
                                        where.parent / "tb.sv", lib / "wv_dut.sv", "-LDFLAGS",
                                        f"{lib / library} -Wl,-rpath,{lib}"], where)
                            return made if made.returncode != 0 else run([build / "Vtb"], where)
                        runs[(mode, "wrapped", host, inside)] = pool.submit(verilated)
                    else:
                        runs[(mode, "wrapped", host, inside)] = pool.submit(
                            run, [args.kirimasim, f"--tier={host}", cache, d / "tb.sv",
                                  lib / "wv_dut.sv", "-sv_lib", lib / "libwv_dut"], where)
        results = {k: f.result() for k, f in runs.items()}

        # Each file of the model against the direct run that dumps its instance,
        # read before the temporary directory goes.
        for key, done in sorted(results.items(), key=lambda item: str(item[0])):
            mode, kind, host, inside = key
            if kind != "wrapped":
                continue
            d = work / mode
            name = MODES[mode][2]
            where = d / f"{host}_{inside}"
            direct_host = "vm" if host == "verilator" else host
            for n, instance in enumerate(INSTANCES):
                rows += 1
                label = f"{mode} host={host} inside={inside} {instance!r}"
                direct = results[(mode, "direct", direct_host, n)]
                want = read(d / f"direct_{direct_host}_{n}" / name, args.fst_decoder)
                w = hosted(instance, host)
                got = read(where / instance_file(name, w), args.fst_decoder)
                if want is None or not stamps(want):
                    failures.append(f"{label}: the direct run wrote no dump\n{direct.stderr}")
                    continue
                if got is None:
                    failures.append(f"{label}: no file {instance_file(name, w)}\n"
                                    f"{done.stdout}{done.stderr}")
                    continue
                # The scopes above the model are module scopes named by W's name.
                want = rooted(want, instance, w)
                if mode == "stop" and (n == 1 or host == "verilator"):
                    # The instance that does not stop may miss the time slot
                    # in which the other ended H (M8). Verilator runs no final
                    # procedures after $stop (M14): the file of the one that
                    # stopped ends with the last time slot before that.
                    short = n == 0 and stamps(got)[-1:] == stamps(want)[-1:]
                    if not prefix_of(got, want) or short:
                        failures.append(f"{label}: the file is not the direct run's up to a "
                                        f"time slot\n--- got\n{got}--- direct\n{want}")
                    continue
                if got != want:
                    a, b = got.splitlines(), want.splitlines()
                    first = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y),
                                 min(len(a), len(b)))
                    failures.append(f"{label}: line {first + 1} differs\n"
                                    f"  wrapped: {a[first] if first < len(a) else '(none)'}\n"
                                    f"  direct:  {b[first] if first < len(b) else '(none)'}")
            if mode != "stop" and done.returncode != 0:
                failures.append(f"{mode} host={host} inside={inside}: exit {done.returncode}\n"
                                f"{done.stderr}")

    for failure in failures:
        print(failure, file=sys.stderr)
    if failures:
        print(f"wave matrix: {len(failures)} failures in {rows} rows", file=sys.stderr)
        return 1
    print(f"wave matrix: {rows} files as in direct runs on {', '.join(hosts)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
