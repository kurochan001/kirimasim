#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""always @* in static islands (4.4.2, 4.7, 9.2.2.2.2, 9.4.2.2).

The matrix crosses the position of an always @* in the dependency graph,
its body, the reader of its result and the writer of its input. Every
design runs without islands, on the VM, natively and with --tier-check, in
both state modes. CODEGEN_SPEC "Candidates and reasons" gives the rule."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import itertools
import json
from pathlib import Path
import re
import subprocess
import tempfile

BODIES = {
    "assign": "o = i + 4'd1;",
    "part": "begin o[1:0] = i[3:2]; o[3:2] = i[1:0]; end",
    "hold": "if (i[0]) o = i;",
    "case": "case (i) 4'd1: o = 4'd2; 4'd3: o = 4'd5; default: o = ~i; endcase",
    "loop": "for (k = 0; k < 4; k = k + 1) o[k] = i[3 - k];",
    "nonblocking": "o <= i ^ 4'h5;",
    "reads-own-write": "begin o = 0; if (i[0]) o = o | 4'd2; o = o + i; end",
}
# What drives i, and what carries o to the output, around the body.
POSITIONS = {
    "first": ("i = in", "always_comb mid = ~o;", "assign out = mid ^ in;"),
    "middle": ("i = in + 4'd3", "assign mid = o + in;", "always_comb out = mid;"),
    "last": ("i = ~in", "", "assign out = o;"),
    # A structural loop. x & 0 is 0, so it always settles.
    "feedback": ("i = in ^ (o & zero)", "", "assign out = o;"),
}
STEPS = ["4'd1", "4'd3", "4'bx01z", "4'd3", "4'd0", "4'd0", "4'd7", "4'bzzzz", "4'd9", "4'd1"]
WRITERS = {
    "initial": ("logic [3:0] in;", "in = {0};"),
    "ff": ("logic [3:0] in, next; logic clk = 0;\n  always_ff @(posedge clk) in <= next;",
           "next = {0}; clk = 1; #1 clk = 0;"),
    "assign": ("logic [3:0] source; wire [3:0] in = source;", "source = {0};"),
}
READERS = ("none", "always_comb", "late-event", "monitor", "waveform")
CELLS = list(itertools.product(POSITIONS, BODIES))


def run(exe, cwd, *args, code=0):
    result = subprocess.run([exe, *args], cwd=cwd, capture_output=True, text=True, timeout=60)
    if result.returncode != code:
        raise AssertionError((args, result.returncode, result.stdout[-2000:], result.stderr[-2000:]))
    return result


def design(reader, writer):
    text = []
    for n, (position, body) in enumerate(CELLS):
        source, carry, result = POSITIONS[position]
        text.append(f"""module cell{n}(input logic [3:0] in, output logic [3:0] out);
  // {position}, {body}
  logic [3:0] o, mid;
  logic [3:0] zero = 0;
  integer k;
  wire [3:0] {source};
  always @* {BODIES[body]}
  {carry}
  {result}
endmodule""")
    declaration, step = WRITERS[writer]
    text.append(f"module top;\n  {declaration}")
    for n in range(len(CELLS)):
        text.append(f"  logic [3:0] r{n}; cell{n} c{n}(.in(in), .out(r{n}));")
    values = ", ".join(f"r{n}" for n in range(len(CELLS)))
    shape = " ".join(["%b"] * len(CELLS))
    if reader == "always_comb":
        text += [f"  logic [3:0] seen{n}; always_comb seen{n} = r{n} ^ 4'd6;" for n in range(len(CELLS))]
    elif reader == "late-event":
        text += [f'  initial begin #5; forever @(r{n}) $display("event {n} %0t %b", $time, r{n}); end'
                 for n in range(len(CELLS))]
    elif reader == "monitor":
        text.append(f'  initial $monitor("monitor %0t {shape}", $time, {values});')
    elif reader == "waveform":
        text.append('  initial begin $dumpfile("wave.vcd"); $dumpvars(0, top); end')
    show = f'$display("settled %0t {shape}", $time, {values});'
    if reader == "always_comb":
        show += f' $display("settled seen {shape}", {", ".join(f"seen{n}" for n in range(len(CELLS)))});'
    text.append(f"  initial begin\n    #1 {show}")
    text += [f"    {step.format(value)} #1 {show}" for value in STEPS]
    text.append("    $finish;\n  end\nendmodule")
    return "\n".join(text) + "\n"


def waves(path):
    """The value of every variable at the end of each time step."""
    names, scope, time, last = {}, [], 0, {}
    for line in path.read_text().splitlines():
        words = line.split()
        if line.startswith("$scope"):
            scope.append(words[2])
        elif line.startswith("$upscope"):
            scope.pop()
        elif line.startswith("$var"):
            names.setdefault(words[3], ".".join([*scope, words[4]]))
        elif line.startswith("#"):
            time = int(line[1:])
        elif line and line[0] in "01xz":
            last.setdefault(names[line[1:]], {})[time] = line[0]
        elif line and line[0] in "bB":
            last.setdefault(names[words[1]], {})[time] = words[0][1:]
    return {name: [(t, v) for (t, v), before in zip(changes.items(), [None, *changes.values()])
                   if v != before] for name, changes in last.items()}


def matrix(exe, root, reader):
    def one(job):
        writer, state = job
        work = root / f"{reader}-{writer}-{state}"
        work.mkdir()
        (work / "model.sv").write_text(design(reader, writer))
        results = {}
        for mode, flags in (("flat", ("--tier=vm", "--disable-pass=islands")), ("vm", ("--tier=vm",)),
                            ("native", ("--tier=native",)), ("check", ("--tier-check",))):
            output = run(exe, work, f"--state={state}", *flags, "--report-islands=islands.txt",
                         "--report-tier=tier.jsonl", "--cache-dir=cache", "model.sv").stdout.splitlines()
            wave = work / "wave.vcd"
            results[mode] = (output, waves(wave) if wave.exists() else None)
            if mode == "flat":
                continue
            report = (work / "islands.txt").read_text()
            stars = re.findall(r"^process \d+ top\.c\d+\.always0 (\S+)", report, re.M)
            assert len(stars) == len(CELLS) and all(s.startswith("island=") for s in stars), report
            if mode == "native":
                rows = [json.loads(line) for line in (work / "tier.jsonl").read_text().splitlines()]
                rows = [r for r in rows if re.fullmatch(r"top\.c\d+\.always0", r["name"])]
                assert len(rows) == len(CELLS), rows
                assert all((r["native_calls"] or r["fused_evals"]) and not r["vm_entries"]
                           for r in rows), rows
        # The order inside one time step may differ from a run without
        # islands (4.7). The settled values may not. The tiers agree in full.
        settled = [[line for line in results[mode][0] if line.startswith("settled")]
                   for mode in ("flat", "vm")]
        assert settled[0] == settled[1] and len(settled[0]) > len(STEPS), (job, settled)
        assert results["flat"][1] == results["vm"][1], job
        assert results["vm"] == results["native"] == results["check"], job
        return len(CELLS)
    with ThreadPoolExecutor(3) as pool:
        return sum(pool.map(one, itertools.product(WRITERS, (2, 4))))


def outside(exe, work):
    """Forms that stay outside, and the nearest form that does not."""
    base = """module top;
  logic [3:0] a, u, v, y;
{0}
  initial begin
    #1 $display("%b", y);
    a = 1; #2 $display("%b", y);
    a = 6; #2 $display("%b", y);
    a = 6; #2 $display("%b", y);
    $finish;
  end
endmodule
"""
    function = "  function automatic [3:0] f(input [3:0] x); f = x + {0}; endfunction\n"
    cases = (
        ("hidden read", function.format("u") + "  always @* y = f(a);\n  always @* u = ~a;", "excluded=kind"),
        # The statement names u, so all of u is in the sensitivity (9.4.2.2).
        ("same variable", function.format("u[3:2]") + "  always @* y = f(a) ^ u[1:0];\n"
         "  assign u[1:0] = 1;\n  assign u[3:2] = a[1:0];", "island="),
        ("covered read", function.format("u") + "  always @* y = f(a) ^ u;\n  assign u = ~a;", "island="),
        ("never written", function.format("u") + "  always @* y = f(a);", "island="),
        ("own write", function.format("u") + "  always @* begin u = 2; y = f(a) + u; end",
         "island=0 level=0 predecessors=( |$)"),
        ("container", "  int q[$];\n  always @* y = q.size() + a;", "excluded=kind"),
        ("force", "  always @* y = ~a;\n  initial begin #4 force y = 3; #2 release y; end",
         "excluded=override-target"),
        ("system task", '  always @* begin y = ~a; $display("run %b", a); end', "excluded=system-task"),
    )
    source = work / "outside.sv"
    for name, text, place in cases:
        source.write_text(base.format(text))
        for state in (2, 4):
            seen = []
            for flags in (("--tier=vm", "--disable-pass=islands"), ("--tier=vm",), ("--tier=native",),
                          ("--tier-check",)):
                seen.append(run(exe, work, f"--state={state}", *flags, "--report-islands=outside.txt",
                                "--cache-dir=outside-cache", source).stdout)
                report = (work / "outside.txt").read_text()
                row = next(line for line in report.splitlines() if " top.always0 " in line)
                assert "--disable-pass=islands" in flags or re.search(place, row), (name, row)
                # What it writes itself does not wake it, so it is no cycle.
                assert name != "own write" or "scc=" not in row, (name, row)
            assert len(set(seen)) == 1, (name, state, seen)


def time_zero(exe, work):
    """9.2.2.2.2: no evaluation at time 0. --state=2 adds one (SCHEDULER_SPEC
    6.1, step 7), since no input changes from x there."""
    source = work / "zero.sv"
    source.write_text("""module top;
  logic [3:0] idle, driven, plain, y_idle, y_driven, y_bit, y_none, y_plain;
  bit [3:0] b;
  assign driven = 4'd0;
  always @* y_idle = ~idle;
  always @* y_driven = ~driven;
  always @* y_bit = ~b;
  always @* y_none = 4'd7;
  always @* begin y_plain = ~plain; $display("run %b", plain); end
  initial plain = 0;
  initial #1 $display("%b %b %b %b %b", y_idle, y_driven, y_bit, y_none, y_plain);
endmodule
""")
    expected = {4: ["run 0000", "xxxx 1111 xxxx xxxx 1111"], 2: ["run 0000", "1111 1111 1111 0000 1111"]}
    for state, flags in itertools.product((2, 4), (
            ("--tier=vm",), ("--tier=vm", "--disable-pass=islands"), ("--tier=native",),
            ("--tier=native", "--disable-pass=islands"), ("--tier-check",))):
        output = run(exe, work, f"--state={state}", *flags, "--cache-dir=zero-cache", source).stdout
        assert output.splitlines() == expected[state], (state, flags, output)

    # An input that is 0 and pulses within one time step. The store enable
    # of a processor was lost here while a pulse alone woke the process.
    source.write_text("""module top;
  logic [1:0] a, offset; logic [3:0] enable; logic s;
  assign offset = a & {2{s}};
  always @* case (offset) 0: enable = 4'b1111; 1: enable = 4'b1110; default: enable = 4'b1000; endcase
  initial begin a = 0; s = 0; #1 $display("%b", enable); a = 1; s = 0; #1 $display("%b", enable); end
endmodule
""")
    for state, flags in itertools.product((2, 4), (("--tier=vm",), ("--tier=native",), ("--tier-check",))):
        output = run(exe, work, f"--state={state}", *flags, "--cache-dir=zero-cache", source).stdout
        assert output.split() == ["1111", "1111"], (state, flags, output)


def own_write(exe, work):
    """9.4.2.2: always @* does not wait while it runs, so a body that reads
    and writes the same variable runs once for each change of its input."""
    source = work / "own.sv"
    source.write_text("""module top;
  logic [3:0] a, sum = 0, twice = 0;
  always @* sum = sum + a;
  always @* begin twice = twice + a; twice = twice + 4'd1; end
  initial begin
    #1; a = 1; #1 $write("%0d %0d", sum, twice);
    a = 3; #1 $write(", %0d %0d", sum, twice);
    a = 2; #1 $display(", %0d %0d", sum, twice);
  end
endmodule
""")
    # The evaluation at time 0 with --state=2 adds a = 0 once more.
    expected = {4: "1 2, 4 6, 6 9", 2: "1 3, 4 7, 6 10"}
    for state, flags in itertools.product((2, 4), (
            ("--tier=vm",), ("--tier=vm", "--disable-pass=islands"), ("--tier=native",), ("--tier-check",))):
        output = run(exe, work, f"--state={state}", *flags, "--cache-dir=own-cache", source).stdout
        assert output.strip() == expected[state], (state, flags, output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--group", choices=(*READERS, "rules"))
    args = parser.parse_args()
    exe = args.kirimasim.resolve()
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        for reader in READERS:
            if args.group in (None, reader):
                print(f"{reader}: {matrix(exe, work, reader)} cells")
        if args.group in (None, "rules"):
            outside(exe, work)
            time_zero(exe, work)
            own_write(exe, work)


if __name__ == "__main__":
    main()
