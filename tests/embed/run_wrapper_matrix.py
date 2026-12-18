#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The matrix of LIB_EXPORT_SPEC.md 7 with kirimasim (embedding M2) or
Verilator (M3) as the host.

Each generated design runs twice under the same generated testbench H: once
directly, with its sources, and once as a library under its wrapper W
(`<name>.sv` and `-sv_lib`). The lines that H and the design print must be
the same, in the same order, with the same exit code.

The matrix: port shape (scalars, vectors, signed vectors read through wider
nets, packed structures, two-state vectors) x width (1, 31, 32, 33, 63, 64,
65, 127, 128, 129) x direction, in one design per clock form (one clock and
a time scale, two clocks of unrelated periods, an asynchronous reset and a
time scale, combinational paths) x the timing of the inputs, in phases of
one testbench (all at once, in separate processes, changed again after #0,
by nonblocking assignments at a clock edge) x state mode (four-state and
--state=2) x the tier inside the library x the tier of the host. Flip-flops
of H sample the outputs at clock edges (rule 4). Beside it: the ends of
LIB_EXPORT_SPEC 4 (rules 6 and 10: $finish, $stop and $fatal in the model,
and the end of H with W's final block), and parameters that H gives the
library's values (accepted) or others (refused by W at elaboration).

With --host=verilator, H runs on Verilator, directly and with W, in place of
both tiers of kirimasim; the libraries are the same. Verilator writes its
own lines for the end that W asks for ($finish, $stop, $fatal) naming W's
position (UNSPECIFIED_BEHAVIOR M14): those lines are compared by their kind,
not their text. The test exits with 77 (CTest's skip) when Verilator is not
there.
"""

import argparse
import concurrent.futures
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import NamedTuple

import verilator_host

WIDTHS = (1, 31, 32, 33, 63, 64, 65, 127, 128, 129)
CYCLES = 12  # Each phase of the inputs runs three times.

# Each clock form: its clocks (name, first toggle, half period), whether it
# has a reset and a time scale, and which clock each width's flops use.
FORMS = {
    "sync1": {"clocks": [("clk", 11, 10)], "reset": False, "timescale": True},
    "sync2": {"clocks": [("clk_a", 11, 10), ("clk_b", 17, 14)], "reset": False,
              "timescale": False},
    "async": {"clocks": [("clk", 11, 10)], "reset": True, "timescale": True},
    "comb": {"clocks": [], "reset": False, "timescale": False},
}


def clock_of(form, index):
    clocks = FORMS[form]["clocks"]
    return clocks[index % len(clocks)][0] if clocks else None


def shifted(w):
    """A signed input shifted right arithmetically, so that its sign shows."""
    return f"is{w} >>> 1" if w > 1 else f"~is{w}"


def design(form):
    """The design of a clock form: every port shape, its outputs from flops of
    its clocks (none for comb), and comb paths beside them."""
    spec = FORMS[form]
    top = f"mx_{form}"
    lines = []
    if spec["timescale"]:
        lines.append("`timescale 1ns / 1ps")
    lines += [f"package {top}_pkg;",
              "  typedef struct packed { logic [40:0] hi; logic signed [23:0] lo; } pair_t;",
              "endpackage"]
    ports = [f"input logic {c}" for c, _, _ in spec["clocks"]]
    if spec["reset"]:
        ports.append("input logic rst_n")
    for w in WIDTHS:
        ports += [f"input logic [{w - 1}:0] iv{w}", f"input logic signed [{w - 1}:0] is{w}",
                  f"output logic [{w - 1}:0] ov{w}", f"output logic signed [{w - 1}:0] os{w}"]
    ports += ["input logic ia", "output logic oa", "input bit [64:0] ib", "output bit [64:0] ob",
              f"input {top}_pkg::pair_t ip", f"output {top}_pkg::pair_t op",
              "output logic [32:0] cv", "output logic signed [128:0] cs"]
    lines.append(f"module {top}(")
    lines.append(",\n".join("  " + p for p in ports))
    lines.append(");")
    lines.append("  logic [7:0] cnt = 0;")
    # Combinational paths in every form (rule 4, the group *now*).
    lines += ["  assign cv = iv33 + 33'd1;", "  assign cs = is129 >>> 3;"]

    def updates(index, w):
        return [f"ov{w} <= iv{w} ^ {w}'(cnt);", f"os{w} <= {shifted(w)};"]

    extra = ["oa <= ~ia;", "ob <= ib + 65'd1;",
             "op <= '{hi: ip.hi + 41'd1, lo: ip.lo >>> 2};"]
    if not spec["clocks"]:
        for w in WIDTHS:
            lines += [f"  assign ov{w} = iv{w} ^ {w}'(ia);", f"  assign os{w} = {shifted(w)};"]
        lines += ["  assign oa = ~ia;", "  assign ob = ib + 65'd1;",
                  "  always_comb op = '{hi: ip.hi + 41'd1, lo: ip.lo >>> 2};",
                  # Not at time 0, where the order of the first processes is open.
                  "  always @(ia) if ($time > 0) begin cnt = cnt + 1;",
                  "    if (cnt % 4 == 1) $display(\"dut %m t=%0t cnt=%0d iv33=%h\","
                  " $realtime, cnt, iv33); end"]
    else:
        for c, _, _ in spec["clocks"]:
            body = []
            for i, w in enumerate(WIDTHS):
                if clock_of(form, i) == c:
                    body += updates(i, w)
            if c == spec["clocks"][0][0]:
                body += extra + ["cnt <= cnt + 1;"]
            event = f"posedge {c}" + (" or negedge rst_n" if spec["reset"] else "")
            lines.append(f"  always_ff @({event})")
            if spec["reset"]:
                resets = [s.split(" <=")[0] + " <= '0;" for s in body]
                lines.append("    if (!rst_n) begin " + " ".join(resets) + " end else begin")
            else:
                lines.append("    begin")
            lines += ["      " + s for s in body]
            lines.append("    end")
        first = spec["clocks"][0][0]
        lines.append(f"  always @(posedge {first}) if (cnt % 4 == 1)")
        lines.append("    $display(\"dut %m t=%0t cnt=%0d iv33=%h\", $realtime, cnt, iv33);")
    lines += ["endmodule", ""]
    return top, "\n".join(lines)


def testbench(form):
    """H for a clock form. Inputs change at even times, clock edges are at
    odd times, and H prints with $strobe at even times, so that no line
    depends on an order that IEEE 1800-2023 leaves open (4.7)."""
    spec = FORMS[form]
    top = f"mx_{form}"
    clocks = spec["clocks"] or [("clk", 11, 10)]  # H's own clock for comb
    lines = ["`timescale 1ns / 1ps"] if spec["timescale"] else []
    lines.append("module tb;")
    for c, first, half in clocks:
        lines.append(f"  logic {c} = 0;")
        lines.append(f"  initial begin #{first}; forever begin {c} = ~{c}; #{half}; end end")
    if spec["reset"]:
        lines.append("  logic rst_n;")
    inputs = []
    for w in WIDTHS:
        lines += [f"  logic [{w - 1}:0] iv{w};", f"  logic signed [{w - 1}:0] is{w};",
                  f"  wire [{w - 1}:0] ov{w};",
                  # A wider net shows whether W's port is signed.
                  f"  wire signed [{w + 2}:0] os{w};"]
        inputs += [(f"iv{w}", w), (f"is{w}", w)]
    lines += ["  logic ia;", "  wire oa;", "  bit [64:0] ib;", "  wire [64:0] ob;",
              "  logic [64:0] ip;", "  wire [64:0] op;", "  wire [35:0] cv;",
              "  wire signed [131:0] cs;"]
    inputs += [("ia", 1), ("ib", 65), ("ip", 65)]
    connections = [f".{c}({c})" for c, _, _ in spec["clocks"]]
    if spec["reset"]:
        connections.append(".rst_n(rst_n)")
    for w in WIDTHS:
        connections += [f".iv{w}(iv{w})", f".is{w}(is{w})", f".ov{w}(ov{w})", f".os{w}(os{w})"]
    connections += [".ia(ia)", ".oa(oa)", ".ib(ib)", ".ob(ob)", ".ip(ip)", ".op(op)",
                    ".cv(cv)", ".cs(cs)"]
    lines.append(f"  {top} u(" + ", ".join(connections) + ");")
    # H's flip-flops sample outputs at the edges of the first clock: they
    # must see the values from before the edge (rule 4).
    first = clocks[0][0]
    sampled = [f"ov{w}" for w in WIDTHS] + ["os65", "op", "ob", "cv"]
    for s in sampled:
        lines.append(f"  logic [$bits({s}) - 1:0] h_{s};")
    lines.append(f"  always @(posedge {first}) begin "
                 + " ".join(f"h_{s} <= {s};" for s in sampled) + " end")
    # The same after #0, in the Inactive region: after W's call whatever the
    # order of the Active region, still before the NBA region.
    late = ["ov129", "os65", "op", "cv"]
    for s in late:
        lines.append(f"  logic [$bits({s}) - 1:0] l_{s};")
    lines.append(f"  always @(posedge {first}) begin #0; "
                 + " ".join(f"l_{s} <= {s};" for s in late) + " end")
    lines += ["  int unsigned x = 1;",
              "  function automatic logic [31:0] next();",
              "    x = x * 1103515245 + 12345;",
              "    return x;",
              "  endfunction",
              "  function automatic logic [159:0] wide();",
              "    return {next(), next(), next(), next(), next()};",
              "  endfunction"]
    half = len(inputs) // 2
    for name, chosen in (("set_all", inputs), ("set_low", inputs[:half]),
                         ("set_high", inputs[half:])):
        lines.append(f"  task automatic {name}(int k);")
        for n, w in chosen:
            lines.append(f"    {n} = {w}'(wide());")
        # x and z in some cycles; --state=2 makes them 0 in both runs.
        lines.append("    if (k % 3 == 1) begin")
        for n, w in chosen:
            if w >= 4 and n != "ib":
                lines.append(f"      {n}[3:0] = 4'bx1z0;")
        lines.append("    end")
        lines.append("  endtask")
    lines.append("  task automatic set_all_nba(int k);")
    for n, w in inputs:
        lines.append(f"    {n} <= {w}'(wide());")
    lines.append("  endtask")
    shown = ([f"ov{w}" for w in WIDTHS] + [f"os{w}" for w in WIDTHS]
             + ["oa", "ob", "op", "cv", "cs"] + [f"h_{s}" for s in sampled]
             + [f"l_{s}" for s in late])
    fmt = " ".join(f"{s}=%b" for s in shown)

    def show(when):
        return f"$strobe(\"%0t {when} {fmt}\", $realtime, " + ", ".join(shown) + ");"
    lines.append("  initial begin")
    if spec["reset"]:
        # Not 0 at time 0, where the flip-flops may not wait yet (9.2).
        lines.append("    rst_n = 1;")
    lines.append("    set_all(0);")
    lines.append(f"    for (int k = 0; k < {CYCLES}; k++) begin")
    lines.append("      #(20 * k + 4 - $time);")
    if spec["reset"]:
        lines.append("      if (k == 0) rst_n = 0;")
        lines.append("      if (k == 2) rst_n = 1;")
        lines.append("      if (k == 7) rst_n = 0;")
        lines.append("      if (k == 8) rst_n = 1;")
    # Phase 3 changes the inputs by nonblocking assignments at the edge of
    # 20 * k + 11, after the first line of the cycle. Phase 0 reads the
    # combinational outputs after #0: the Active region has updated them
    # (rule 4, the group *now*), and the NBA region has not run.
    now = ["cv", "cs", "ov65", "os129", "op"]
    lines += ["      case (k % 4)",
              "        0: begin set_all(k); #0 $display(\"%0t now "
              + " ".join(f"{s}=%b" for s in now) + "\", $realtime, " + ", ".join(now) + "); end",
              "        1: fork set_low(k); set_high(k); join",
              "        2: begin set_all(k); #0 set_all(k + 100); end",
              "        default: ;",
              "      endcase",
              "      #(20 * k + 8 - $time);",
              "      " + show("before"),
              f"      if (k % 4 == 3) begin @(posedge {first}); set_all_nba(k); end",
              "      #(20 * k + 16 - $time);",
              "      " + show("after"),
              "    end",
              f"    #(20 * {CYCLES} + 2 - $time);",
              "    $finish;",
              "  end",
              "endmodule", ""]
    return "\n".join(lines)


ENDS = """module ends_dut(input logic [1:0] sel, input logic go, output logic [7:0] n);
  initial n = 0;
  always @(posedge go) begin
    n = n + 1;
    $display("ends %m sel=%0d n=%0d t=%0t", sel, n, $time);
    case (sel)
      1: $finish;
      2: $stop;
      3: $fatal(1, "ends %m: fatal");
      default: ;
    endcase
  end
  final $display("final %m n=%0d", n);
endmodule
"""


def ends_testbench(sel):
    # H's own final procedures, before and after the instance, show where
    # M's final procedures run among them (rule 10).
    return (f"module tb;\n  logic [1:0] sel;\n  logic go;\n  wire [7:0] n;\n"
            "  final $display(\"tb final before n=%0d\", n);\n"
            f"  ends_dut u(sel, go, n);\n"
            "  final $display(\"tb final after\");\n"
            f"  initial begin\n    sel = {sel};\n    go = 0;\n"
            "    #5 go = 1;\n    #5 go = 0;\n    #5 go = 1;\n"
            "    #5 $display(\"tb end n=%0d\", n);\n    $finish;\n  end\nendmodule\n")


PARAMS = """module par_dut #(parameter N = 4, parameter real R = 2.5, parameter string S = "s%d",
                 parameter logic [7:0] B = 8'b1x0z_0101)
                (input logic [N-1:0] a, output logic [N:0] y);
  assign y = a + 1;
  initial $display("par %m N=%0d bits=%0d signed=%0d R=%g S=%s B=%b",
                   N, $bits(N), (((N & 0) - 1) < 0), R, S, B);
endmodule
"""

# The overrides that H gives, and whether W accepts them on kirimasim. On any
# host, W refuses exactly the overrides that show the top other parameters
# in the direct run on that host than it shows with none.
PARAM_CASES = {
    "none": ("", True),
    "same": ("#(.N(4), .R(2.5), .S(\"s%d\"), .B(8'b1x0z_0101))", True),
    "value": ("#(.N(5))", False),
    "width": ("#(.N(3'd4))", False),
    "real": ("#(.R(2.25))", False),
    "string": ("#(.S(\"s\"))", False),
    "bits": ("#(.B(8'b1x0x_0101))", False),
}


def param_testbench(override):
    return (f"module tb;\n  logic [3:0] a;\n  wire [4:0] y;\n  par_dut {override} u(a, y);\n"
            "  initial begin\n    a = 3;\n    #1 $display(\"y=%0d\", y);\n    a = 9;\n"
            "    #1 $display(\"y=%0d\", y);\n  end\nendmodule\n")


# Verilator's own lines: its statistics, and the lines of an end, which name
# the position of the call; an end's line is kept as its kind.
VERILATOR_LINES = [
    (re.compile(r"^- (S i m u l a t i o n|Verilator:)"), None),
    (re.compile(r"^- .*: Verilog \$finish$"), "$finish"),
    (re.compile(r"^%Error: .*: Verilog \$stop$"), "$stop"),
    (re.compile(r"^\[\d+\] %Fatal: "), "%Fatal"),
    (re.compile(r"^Aborting\.\.\.$"), "Aborting"),
]


class Outcome(NamedTuple):
    built: bool  # False when the host refused H's design before running it
    returncode: int
    stdout: str
    stderr: str


def run(command, cwd):
    done = subprocess.run([str(c) for c in command], cwd=cwd, capture_output=True, text=True,
                          timeout=900)
    return Outcome(True, done.returncode, done.stdout, done.stderr)


def verilator_run(verilator, options, d, tb, sources, build, library=None):
    """H built by Verilator (with the library, if given) and run."""
    build.mkdir(parents=True)
    command = [verilator, *options, "-Mdir", build, tb, *sources]
    if library is not None:
        command += ["-LDFLAGS", f"{library} -Wl,-rpath,{library.parent}"]
    made = run(command, d)
    if made.returncode != 0:
        return made._replace(built=False)
    return run([build / "Vtb"], d)


def shown(text, host):
    """The lines that H and the design print, and the kinds of the host's own
    lines of an end."""
    lines, ends = [], []
    for line in text.splitlines():
        if line.startswith("kirimasim: "):
            continue
        kind = next((k for pattern, k in VERILATOR_LINES if pattern.search(line)), False)
        if host != "verilator" or kind is False:
            lines.append(line)
        elif kind is not None:
            ends.append(kind)
    return lines, ends


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kirimasim", required=True)
    parser.add_argument("--host", choices=("kirimasim", "verilator"), default="kirimasim")
    parser.add_argument("--verilator", help="the Verilator executable, for --host=verilator")
    verilator_host.add_arguments(parser)
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    parser.add_argument("--keep", help="a directory to keep the files in")
    args = parser.parse_args()
    args.kirimasim = Path(args.kirimasim).resolve()
    if args.host == "verilator":
        found = args.verilator and Path(args.verilator).is_file()
        version = run([args.verilator, "--version"], ".").stdout.strip() if found else ""
        if not version.startswith("Verilator "):
            print(f"wrapper matrix: no Verilator at {args.verilator!r}; not run")
            return 77
    hosts = ("vm", "native") if args.host == "kirimasim" else ("verilator",)
    options = verilator_host.options(args)
    library = "lib{}" + (".dylib" if sys.platform == "darwin" else ".so")
    failures = []
    rows = 0

    with tempfile.TemporaryDirectory() as temp, \
            concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        work = Path(args.keep or temp)
        work.mkdir(parents=True, exist_ok=True)
        # The designs, their testbenches and their libraries.
        jobs = []  # (directory, top, design file, [testbench files], state)
        for form in FORMS:
            top, text = design(form)
            for state in ("4", "2"):
                d = work / f"{form}_{state}"
                d.mkdir()
                (d / f"{top}.sv").write_text(text)
                (d / "tb.sv").write_text(testbench(form))
                jobs.append((d, top, ["tb.sv"], state, None))
        d = work / "ends"
        d.mkdir()
        (d / "ends_dut.sv").write_text(ENDS)
        for sel in range(4):
            (d / f"tb{sel}.sv").write_text(ends_testbench(sel))
        jobs.append((d, "ends_dut", [f"tb{sel}.sv" for sel in range(4)], "4", None))
        d = work / "params"
        d.mkdir()
        (d / "par_dut.sv").write_text(PARAMS)
        for case, (override, _) in PARAM_CASES.items():
            (d / f"tb_{case}.sv").write_text(param_testbench(override))
        jobs.append((d, "par_dut", [f"tb_{case}.sv" for case in PARAM_CASES], "4", None))

        made = {}
        futures = {}
        for d, top, _, state, _ in jobs:
            for inside in ("vm", "native"):
                out = d / f"lib_{inside}"
                futures[pool.submit(run, [args.kirimasim, "lib-create", f"--tier={inside}",
                                          f"--state={state}", f"--top={top}",
                                          f"--out-dir={out}", d / f"{top}.sv"], d)] = (d, inside)
        for f in concurrent.futures.as_completed(futures):
            d, inside = futures[f]
            done = f.result()
            if done.returncode != 0:
                failures.append(f"lib-create {d.name} --tier={inside}: exit {done.returncode}\n"
                                f"{done.stderr}")
            made[(d, inside)] = done.returncode == 0

        # Every run: the direct one and, for each tier inside, the wrapped one.
        runs = {}
        for d, top, tbs, state, _ in jobs:
            for tb in tbs:
                for host in hosts:
                    key = (d, tb, host)
                    if host == "verilator":
                        build = d / "verilator" / Path(tb).stem
                        runs[(key, "direct")] = pool.submit(
                            verilator_run, args.verilator, options, d, tb, [f"{top}.sv"],
                            build / "direct")
                        for inside in ("vm", "native"):
                            if made.get((d, inside)):
                                lib = d / f"lib_{inside}"
                                runs[(key, inside)] = pool.submit(
                                    verilator_run, args.verilator, options, d, tb,
                                    [lib / f"{top}.sv"], build / inside,
                                    lib / library.format(top))
                        continue
                    # The generated modules of H go to a cache of this test's own.
                    common = [f"--tier={host}", f"--state={state}",
                              *([f"--cache-dir={work / 'cache'}"] if host == "native" else [])]
                    runs[(key, "direct")] = pool.submit(
                        run, [args.kirimasim, *common, tb, f"{top}.sv"], d)
                    for inside in ("vm", "native"):
                        if made.get((d, inside)):
                            lib = d / f"lib_{inside}"
                            runs[(key, inside)] = pool.submit(
                                run, [args.kirimasim, *common, tb, lib / f"{top}.sv",
                                      "-sv_lib", lib / f"lib{top}"], d)
        results = {k: f.result() for k, f in runs.items()}

    for (key, which), done in sorted(results.items(), key=lambda item: str(item[0])):
        if which == "direct":
            continue
        d, tb, host = key
        direct = results[(key, "direct")]
        where = f"{d.name}/{tb} host={host} inside={which}"
        rows += 1
        if not direct.built:
            failures.append(f"{where}: the direct run was not built\n{direct.stdout}"
                            f"{direct.stderr}")
            continue
        refused = False
        if d.name == "params":
            def line(outcome):
                return [x for x in outcome.stdout.splitlines() if x.startswith("par ")]
            refused = line(direct) != line(results[((d, "tb_none.sv", host), "direct")])
            if host != "verilator" and refused == PARAM_CASES[tb[3:-3]][1]:
                failures.append(f"{where}: the direct run shows {line(direct)}, which the "
                                "table does not expect")
        if refused:
            # W refuses the value at elaboration; the direct run takes it.
            if direct.returncode != 0:
                failures.append(f"{where}: the direct run failed\n{direct.stderr}")
            said = "the library was made with" in done.stdout + done.stderr
            stopped = not done.built if host == "verilator" else done.returncode == 2
            if not stopped or not said:
                failures.append(f"{where}: W did not refuse the parameter: exit "
                                f"{done.returncode}\n{done.stdout}{done.stderr}")
            continue
        if not done.built:
            failures.append(f"{where}: H with W was not built\n{done.stdout}{done.stderr}")
            continue
        if direct.returncode != done.returncode:
            failures.append(f"{where}: exit {done.returncode}, the direct run {direct.returncode}"
                            f"\n{done.stderr}")
        (got, got_ends), (want, want_ends) = shown(done.stdout, host), shown(direct.stdout, host)
        if got_ends != want_ends:
            failures.append(f"{where}: the host's ends {got_ends}, the direct run's {want_ends}")
        if got != want:
            first = next((i for i, (a, b) in enumerate(zip(got, want)) if a != b),
                         min(len(got), len(want)))
            failures.append(f"{where}: line {first + 1} differs\n"
                            f"  wrapped: {got[first] if first < len(got) else '(none)'}\n"
                            f"  direct:  {want[first] if first < len(want) else '(none)'}")
        if d.name == "ends" and tb == "tb3.sv" and "ends tb.u: fatal" not in done.stderr:
            failures.append(f"{where}: the model's message is missing\n{done.stderr}")
        if (d.name == "ends" and tb == "tb3.sv"
                and "the model of library ends_dut ended with an error"
                not in done.stdout + done.stderr):
            failures.append(f"{where}: W's message is missing\n{done.stdout}{done.stderr}")
        if not want:
            failures.append(f"{where}: the direct run printed nothing\n{direct.stderr}")
    for failure in failures:
        print(failure, file=sys.stderr)
    if failures:
        print(f"wrapper matrix: {len(failures)} failures in {rows} rows", file=sys.stderr)
        return 1
    print(f"wrapper matrix: {rows} rows as in direct runs on {args.host}"
          + (f" ({version})" if args.host == "verilator" else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
